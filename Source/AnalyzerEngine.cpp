#include "AnalyzerEngine.h"

#if AURA_USE_GPL_ANALYZERS
 #include "Gist.h"
 #include "Chromagram.h"
 #include "ChordDetector.h"
#endif

#include <algorithm>
#include <cmath>
#include <numeric>

namespace aurafield
{

namespace
{
struct ChordTemplate
{
    const char* suffix;
    std::array<int, 4> intervals;
    int noteCount;
};

constexpr std::array<ChordTemplate, 6> kChordTemplates {{
    { "",     { 0, 4, 7, 12 }, 3 }, // Major
    { "m",    { 0, 3, 7, 12 }, 3 }, // Minor
    { "7",    { 0, 4, 7, 10 }, 4 }, // Dominant 7
    { "maj7", { 0, 4, 7, 11 }, 4 }, // Major 7
    { "m7",   { 0, 3, 7, 10 }, 4 }, // Minor 7
    { "sus4", { 0, 5, 7, 12 }, 3 }  // Sus4
}};
} // namespace

AnalyzerEngine::AnalyzerEngine()
{
    midRingBuffer.resize (kFftSize, 0.0f);
    sideRingBuffer.resize (kFftSize, 0.0f);
    fftTimeMid.resize (kFftSize * 2, 0.0f);
    fftTimeSide.resize (kFftSize * 2, 0.0f);
    prevMagnitudes.resize (kFftSize / 2 + 1, 0.0f);
}

void AnalyzerEngine::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void AnalyzerEngine::reset()
{
    std::fill (midRingBuffer.begin(), midRingBuffer.end(), 0.0f);
    std::fill (sideRingBuffer.begin(), sideRingBuffer.end(), 0.0f);
    std::fill (prevMagnitudes.begin(), prevMagnitudes.end(), 0.0f);
    smoothedBands.fill (0.0f);
    smoothedChroma.fill (0.0f);
    activeMidiNotes.fill (false);
    ringWritePos = 0;
    samplesSinceLastHop = 0;
    candidateChordIndex = -1;
    candidateHoldFrames = 0;
}

void AnalyzerEngine::setGenreProfile (GenreProfile profile)
{
    currentGenre = profile;
}

void AnalyzerEngine::setSensitivity (float sensitivity)
{
    analysisSensitivity = juce::jlimit (0.5f, 2.5f, sensitivity);
}

void AnalyzerEngine::setManualTargetZone (int zoneIndex)
{
    manualTargetZone = (zoneIndex >= 0 && zoneIndex <= 3) ? zoneIndex : -1;
}

void AnalyzerEngine::processAudio (const juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiIn)
{
    // Track incoming DAW MIDI sidechain notes
    bool midiUpdated = false;
    for (const auto metadata : midiIn)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            activeMidiNotes[static_cast<size_t> (msg.getNoteNumber())] = true;
            midiUpdated = true;
        }
        else if (msg.isNoteOff())
        {
            activeMidiNotes[static_cast<size_t> (msg.getNoteNumber())] = false;
            midiUpdated = true;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            activeMidiNotes.fill (false);
            midiUpdated = true;
        }
    }

    if (midiUpdated)
        lastMidiNoteTimestampMs = juce::Time::getMillisecondCounterHiRes();

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples == 0 || numChannels == 0)
        return;

    const float* left = buffer.getReadPointer (0);
    const float* right = numChannels > 1 ? buffer.getReadPointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left[i];
        const float r = right[i];
        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r);

        midRingBuffer[static_cast<size_t> (ringWritePos)] = mid;
        sideRingBuffer[static_cast<size_t> (ringWritePos)] = side;

        ringWritePos = (ringWritePos + 1) % kFftSize;
        ++samplesSinceLastHop;

        if (samplesSinceLastHop >= kHopSize)
        {
            samplesSinceLastHop = 0;
            runAnalysisFrame();
        }
    }
}

void AnalyzerEngine::runAnalysisFrame()
{
    // Unroll circular ring buffer into contiguous FFT buffers
    std::fill (fftTimeMid.begin(), fftTimeMid.end(), 0.0f);
    std::fill (fftTimeSide.begin(), fftTimeSide.end(), 0.0f);

    double sumSqMid = 0.0;
    double sumSqSide = 0.0;

    for (int i = 0; i < kFftSize; ++i)
    {
        const int idx = (ringWritePos + i) % kFftSize;
        const float m = midRingBuffer[static_cast<size_t> (idx)];
        const float s = sideRingBuffer[static_cast<size_t> (idx)];
        fftTimeMid[static_cast<size_t> (i)] = m;
        fftTimeSide[static_cast<size_t> (i)] = s;
        sumSqMid += static_cast<double> (m * m);
        sumSqSide += static_cast<double> (s * s);
    }

    const float frameRms = static_cast<float> (std::sqrt ((sumSqMid + sumSqSide) / static_cast<double> (kFftSize)));
    const float stereoRatio = static_cast<float> (
        std::sqrt (sumSqSide + 1e-12) / (std::sqrt (sumSqMid + 1e-12) + std::sqrt (sumSqSide + 1e-12)));

    window.multiplyWithWindowingTable (fftTimeMid.data(), kFftSize);
    window.multiplyWithWindowingTable (fftTimeSide.data(), kFftSize);

    fft.performFrequencyOnlyForwardTransform (fftTimeMid.data());
    fft.performFrequencyOnlyForwardTransform (fftTimeSide.data());

    const int numBins = kFftSize / 2 + 1;
    const float binWidth = static_cast<float> (currentSampleRate) / static_cast<float> (kFftSize);

    auto bandIndexForFreq = [] (float freq) -> int
    {
        if (freq >= 20.0f && freq < 80.0f)     return 0; // Sub Foundation
        if (freq >= 150.0f && freq < 500.0f)   return 1; // Warmth & Body
        if (freq >= 1000.0f && freq < 4000.0f) return 2; // Presence & Lead
        if (freq >= 6000.0f && freq <= 16000.0f) return 3; // Air & Shimmer
        return -1;
    };

    std::array<float, 4> midBandSum { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> sideBandSum { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<int, 4> bandBinCounts { 0, 0, 0, 0 };

    float totalMag = 0.0f;
    float weightedFreqSum = 0.0f;
    float fluxSum = 0.0f;

    for (int bin = 1; bin < numBins; ++bin)
    {
        const float freq = static_cast<float> (bin) * binWidth;
        const float magM = fftTimeMid[static_cast<size_t> (bin)] / static_cast<float> (kFftSize);
        const float magS = fftTimeSide[static_cast<size_t> (bin)] / static_cast<float> (kFftSize);
        const float magTotal = magM + magS;

        totalMag += magTotal;
        weightedFreqSum += freq * magTotal;

        const float diff = magTotal - prevMagnitudes[static_cast<size_t> (bin)];
        if (diff > 0.0f)
            fluxSum += diff;
        prevMagnitudes[static_cast<size_t> (bin)] = magTotal;

        const int zone = bandIndexForFreq (freq);
        if (zone >= 0)
        {
            midBandSum[static_cast<size_t> (zone)] += magM;
            sideBandSum[static_cast<size_t> (zone)] += magS;
            ++bandBinCounts[static_cast<size_t> (zone)];
        }
    }

    // Normalize band energies into perceptual 0..1 range
    std::array<float, 4> midNorm {};
    std::array<float, 4> sideNorm {};
    for (int b = 0; b < 4; ++b)
    {
        const float count = static_cast<float> (std::max (1, bandBinCounts[static_cast<size_t> (b)]));
        const float avgM = midBandSum[static_cast<size_t> (b)] / count;
        const float avgS = sideBandSum[static_cast<size_t> (b)] / count;

        // Apply gentle log compression for visual & comparison stability
        midNorm[static_cast<size_t> (b)] = juce::jlimit (0.0f, 1.0f, std::log1p (avgM * 180.0f * analysisSensitivity) / 3.2f);
        sideNorm[static_cast<size_t> (b)] = juce::jlimit (0.0f, 1.0f, std::log1p (avgS * 220.0f * analysisSensitivity) / 3.2f);
    }

    const float centroidHz = totalMag > 1e-6f ? (weightedFreqSum / totalMag) : 1000.0f;
    const float centroidNorm = juce::jlimit (0.0f, 1.0f, (std::log10 (std::max (40.0f, centroidHz)) - 1.6f) / 2.4f);
    const float fluxNorm = juce::jlimit (0.0f, 1.0f, fluxSum * 12.0f);

    updateChromagramAndChord (fftTimeMid.data(), numBins);

    {
        const juce::SpinLock::ScopedLockType lock (snapshotLock);
        latestSnapshot.rms = juce::jlimit (0.0f, 1.0f, frameRms * 3.5f);
        latestSnapshot.spectralCentroidNorm = centroidNorm;
        latestSnapshot.spectralFlux = fluxNorm;
        latestSnapshot.stereoWidth = stereoRatio;
        latestSnapshot.needsSustain = (fluxNorm < 0.28f) || (latestSnapshot.rms < 0.18f);
    }

    updatePocketScoring (midNorm, sideNorm);
}

void AnalyzerEngine::updateChromagramAndChord (const float* magnitudes, int numBins)
{
    // Check if DAW MIDI sidechain notes are currently held
    std::vector<int> heldNotes;
    for (int n = 0; n < 128; ++n)
    {
        if (activeMidiNotes[static_cast<size_t> (n)])
            heldNotes.push_back (n);
    }

    if (! heldNotes.empty())
    {
        std::array<float, 12> midiChroma {};
        for (int n : heldNotes)
            midiChroma[static_cast<size_t> (n % 12)] = 1.0f;

        const int root = heldNotes.front() % 12;
        bool hasMin3 = midiChroma[static_cast<size_t> ((root + 3) % 12)] > 0.5f;
        bool hasMaj3 = midiChroma[static_cast<size_t> ((root + 4) % 12)] > 0.5f;
        bool hasMin7 = midiChroma[static_cast<size_t> ((root + 10) % 12)] > 0.5f;
        bool hasMaj7 = midiChroma[static_cast<size_t> ((root + 11) % 12)] > 0.5f;

        int tplIdx = 0;
        if (hasMin3 && hasMin7)       tplIdx = 4; // m7
        else if (hasMaj3 && hasMaj7)  tplIdx = 3; // maj7
        else if (hasMaj3 && hasMin7)  tplIdx = 2; // 7
        else if (hasMin3)             tplIdx = 1; // m

        const auto& tpl = kChordTemplates[static_cast<size_t> (tplIdx)];

        const juce::SpinLock::ScopedLockType lock (snapshotLock);
        latestSnapshot.chordRoot = root;
        latestSnapshot.chordIntervals = tpl.intervals;
        latestSnapshot.chordNoteCount = tpl.noteCount;
        latestSnapshot.chordName = noteNumberToName (root) + tpl.suffix;
        latestSnapshot.chordConfidence = 1.0f;
        latestSnapshot.usingMidiSidechain = true;
        return;
    }

    // Audio-based 12-bin chromagram extraction (70 Hz .. 2000 Hz)
    std::array<float, 12> frameChroma {};
    const float binWidth = static_cast<float> (currentSampleRate) / static_cast<float> (kFftSize);

    for (int bin = 1; bin < numBins; ++bin)
    {
        const float freq = static_cast<float> (bin) * binWidth;
        if (freq < 65.0f || freq > 2200.0f)
            continue;

        const float mag = magnitudes[bin] / static_cast<float> (kFftSize);
        const float midiFloat = 69.0f + 12.0f * std::log2 (freq / 440.0f);
        const int midiNote = static_cast<int> (std::lround (midiFloat));
        const int pitchClass = ((midiNote % 12) + 12) % 12;
        frameChroma[static_cast<size_t> (pitchClass)] += mag * mag;
    }

    float maxC = 1e-9f;
    for (int p = 0; p < 12; ++p)
    {
        smoothedChroma[static_cast<size_t> (p)] = 0.78f * smoothedChroma[static_cast<size_t> (p)] + 0.22f * frameChroma[static_cast<size_t> (p)];
        maxC = std::max (maxC, smoothedChroma[static_cast<size_t> (p)]);
    }

    // Template matching across 12 roots * 6 chord qualities = 72 candidates
    int bestRoot = 0;
    int bestTpl = 0;
    float bestScore = -1.0f;

    for (int root = 0; root < 12; ++root)
    {
        for (int t = 0; t < static_cast<int> (kChordTemplates.size()); ++t)
        {
            const auto& tpl = kChordTemplates[static_cast<size_t> (t)];
            float inChord = 0.0f;
            float outChord = 0.0f;
            std::array<bool, 12> mask {};
            for (int k = 0; k < tpl.noteCount; ++k)
                mask[static_cast<size_t> ((root + tpl.intervals[static_cast<size_t> (k)]) % 12)] = true;

            for (int p = 0; p < 12; ++p)
            {
                const float normVal = smoothedChroma[static_cast<size_t> (p)] / maxC;
                if (mask[static_cast<size_t> (p)])
                    inChord += normVal;
                else
                    outChord += normVal * 0.45f;
            }

            const float score = (inChord / static_cast<float> (tpl.noteCount)) - (outChord / 8.0f);
            if (score > bestScore)
            {
                bestScore = score;
                bestRoot = root;
                bestTpl = t;
            }
        }
    }

    const int flatIndex = bestRoot * static_cast<int> (kChordTemplates.size()) + bestTpl;
    if (flatIndex == candidateChordIndex)
    {
        ++candidateHoldFrames;
    }
    else
    {
        candidateChordIndex = flatIndex;
        candidateHoldFrames = 1;
    }

    // Commit new chord after ~6 analysis frames (~70 ms) to prevent jitter
    if (candidateHoldFrames >= 6 && maxC > 1e-7f)
    {
        const auto& tpl = kChordTemplates[static_cast<size_t> (bestTpl)];
        const juce::SpinLock::ScopedLockType lock (snapshotLock);
        latestSnapshot.chordRoot = bestRoot;
        latestSnapshot.chordIntervals = tpl.intervals;
        latestSnapshot.chordNoteCount = tpl.noteCount;
        latestSnapshot.chordName = noteNumberToName (bestRoot) + tpl.suffix;
        latestSnapshot.chordConfidence = juce::jlimit (0.0f, 1.0f, bestScore);
        latestSnapshot.usingMidiSidechain = false;
    }
}

void AnalyzerEngine::updatePocketScoring (const std::array<float, 4>& midEnergies,
                                          const std::array<float, 4>& sideEnergies)
{
    // Zone-specific weighting matching specification:
    // 0: Sub Foundation (Mid)
    // 1: Warmth & Body (Mid + Side)
    // 2: Presence & Lead (Mid)
    // 3: Air & Shimmer (Side)
    const std::array<float, 4> currentZoneEnergy {
        midEnergies[0],
        0.6f * midEnergies[1] + 0.4f * sideEnergies[1],
        midEnergies[2],
        0.3f * midEnergies[3] + 0.7f * sideEnergies[3]
    };

    const auto targets = getGenreTargets (currentGenre);

    int worstZone = 1;
    float maxDeficit = -1.0f;
    std::array<float, 4> deficits {};

    for (int i = 0; i < 4; ++i)
    {
        smoothedBands[static_cast<size_t> (i)] =
            0.84f * smoothedBands[static_cast<size_t> (i)] + 0.16f * currentZoneEnergy[static_cast<size_t> (i)];

        const float target = targets[static_cast<size_t> (i)];
        const float deficit = juce::jlimit (0.0f, 1.0f, (target - smoothedBands[static_cast<size_t> (i)]) / std::max (0.1f, target));
        deficits[static_cast<size_t> (i)] = deficit;

        if (deficit > maxDeficit)
        {
            maxDeficit = deficit;
            worstZone = i;
        }
    }

    bool needsSustainNow = true;
    {
        const juce::SpinLock::ScopedLockType lock (snapshotLock);
        needsSustainNow = latestSnapshot.needsSustain;
    }

    // Collect all deficient spots (multi-pocket support), sorted by deficit descending
    std::vector<PocketRecommendation> spots;
    constexpr float kSpotThreshold = 0.20f;
    for (int i = 0; i < 4; ++i)
    {
        if (deficits[static_cast<size_t> (i)] >= kSpotThreshold)
            spots.push_back (buildPocketRecommendation (static_cast<PocketZone> (i), deficits[static_cast<size_t> (i)], needsSustainNow));
    }

    if (spots.empty())
        spots.push_back (buildPocketRecommendation (static_cast<PocketZone> (worstZone), maxDeficit, needsSustainNow));

    std::sort (spots.begin(), spots.end(), [] (const PocketRecommendation& a, const PocketRecommendation& b)
    {
        return a.deficit > b.deficit;
    });

    const int activeZoneIdx = (manualTargetZone >= 0 && manualTargetZone <= 3) ? manualTargetZone : worstZone;
    const auto primaryPocket = buildPocketRecommendation (static_cast<PocketZone> (activeZoneIdx),
                                                          deficits[static_cast<size_t> (activeZoneIdx)],
                                                          needsSustainNow);

    const juce::SpinLock::ScopedLockType lock (snapshotLock);
    latestSnapshot.bandEnergy = smoothedBands;
    latestSnapshot.bandDeficit = deficits;
    latestSnapshot.missingPocket = primaryPocket;
    latestSnapshot.activePockets = std::move (spots);
    latestSnapshot.selectedTargetZone = manualTargetZone;
}

PocketRecommendation AnalyzerEngine::buildPocketRecommendation (PocketZone zone, float deficit, bool needsSustainNow)
{
    PocketRecommendation rec;
    rec.zone = zone;
    rec.deficit = deficit;

    switch (zone)
    {
        case PocketZone::SubFoundation:
            rec.zoneName = "Sub Foundation";
            rec.freqRangeLabel = "20 - 80 Hz";
            rec.preferredTag = "Bass";
            rec.lowHz = 28.0f;
            rec.highHz = 95.0f;
            rec.midiMinNote = 28; // E1
            rec.midiMaxNote = 43; // G2
            rec.centerX = 0.21f;
            rec.centerY = 0.62f;
            break;

        case PocketZone::WarmthBody:
            rec.zoneName = "Warmth & Body";
            rec.freqRangeLabel = "150 - 500 Hz";
            rec.preferredTag = needsSustainNow ? "Pad" : "Keys";
            rec.lowHz = 150.0f;
            rec.highHz = 500.0f;
            rec.midiMinNote = 48; // C3
            rec.midiMaxNote = 60; // C4
            rec.centerX = 0.41f;
            rec.centerY = 0.48f;
            break;

        case PocketZone::PresenceLead:
            rec.zoneName = "Presence & Lead";
            rec.freqRangeLabel = "1k - 4k Hz";
            rec.preferredTag = needsSustainNow ? "Lead" : "Pluck";
            rec.lowHz = 1000.0f;
            rec.highHz = 4000.0f;
            rec.midiMinNote = 60; // C4
            rec.midiMaxNote = 76; // E5
            rec.centerX = 0.62f;
            rec.centerY = 0.39f;
            break;

        case PocketZone::AirShimmer:
            rec.zoneName = "Air & Shimmer";
            rec.freqRangeLabel = "6k - 16k Hz";
            rec.preferredTag = needsSustainNow ? "Atmosphere" : "Arp";
            rec.lowHz = 5500.0f;
            rec.highHz = 15000.0f;
            rec.midiMinNote = 72; // C5
            rec.midiMaxNote = 88; // E6
            rec.centerX = 0.80f;
            rec.centerY = 0.30f;
            break;
    }

    return rec;
}

std::array<float, 4> AnalyzerEngine::getGenreTargets (GenreProfile profile)
{
    switch (profile)
    {
        case GenreProfile::Electronic: return { 0.78f, 0.62f, 0.65f, 0.68f };
        case GenreProfile::PopRnB:     return { 0.70f, 0.68f, 0.72f, 0.62f };
        case GenreProfile::Rock:       return { 0.58f, 0.74f, 0.76f, 0.56f };
        case GenreProfile::LoFi:       return { 0.64f, 0.76f, 0.52f, 0.40f };
        case GenreProfile::Cinematic:  return { 0.74f, 0.72f, 0.60f, 0.66f };
    }
    return { 0.70f, 0.66f, 0.66f, 0.60f };
}

juce::String AnalyzerEngine::noteNumberToName (int pitchClass)
{
    static constexpr std::array<const char*, 12> names {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    return names[static_cast<size_t> (((pitchClass % 12) + 12) % 12)];
}

AnalysisSnapshot AnalyzerEngine::getSnapshot() const
{
    const juce::SpinLock::ScopedLockType lock (snapshotLock);
    return latestSnapshot;
}

} // namespace aurafield
