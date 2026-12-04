#pragma once

#include <JuceHeader.h>
#include "SpatialGrid.h"
#include <array>
#include <vector>

namespace aurafield
{

enum class PocketZone : int
{
    SubFoundation = 0, // 20 - 80 Hz (Mid)
    WarmthBody    = 1, // 150 - 500 Hz (Mid & Side)
    PresenceLead  = 2, // 1k - 4k Hz (Mid)
    AirShimmer    = 3  // 6k - 16k Hz (Side)
};

enum class GenreProfile : int
{
    Electronic = 0,
    PopRnB     = 1,
    Rock       = 2,
    LoFi       = 3,
    Cinematic  = 4
};

struct PocketRecommendation
{
    PocketZone zone = PocketZone::WarmthBody;
    juce::String zoneName { "Warmth & Body" };
    juce::String freqRangeLabel { "150 - 500 Hz" };
    juce::String preferredTag { "Pad" };
    float lowHz = 150.0f;
    float highHz = 500.0f;
    int midiMinNote = 48; // C3
    int midiMaxNote = 60; // C4
    float deficit = 0.0f; // 0.0 (full) -> 1.0 (completely empty)
    float centerX = 0.35f; // Normalized UI coordinate for gravity vortex
    float centerY = 0.55f;
};

struct AnalysisSnapshot
{
    static constexpr size_t frequencyBands = aurafield::frequencyBands;
    static constexpr size_t stereoLanes = aurafield::stereoLanes;
    using SpatialGrid = aurafield::SpatialGrid;
    std::array<float, 4> bandEnergy { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> bandDeficit { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> bandBalance {}; // -1 = left, +1 = right
    std::array<float, 4> bandWidth {};
    std::array<float, 4> bandReference {};
    SpatialGrid spatialEnergy {};
    float rms = 0.0f;
    float spectralCentroidNorm = 0.5f;
    float spectralFlux = 0.0f;
    float stereoWidth = 0.5f;
    bool needsSustain = true; // true -> Pad/Strings/Drone, false -> Pluck/Perc/Arp

    PocketRecommendation missingPocket;
    int selectedTargetZone = -1; // -1 = Auto (highest deficit), 0..3 = pinned zone

    int chordRoot = 0;            // 0..11 (C..B)
    juce::String chordName { "Cm7" };
    std::array<int, 4> chordIntervals { 0, 3, 7, 10 };
    int chordNoteCount = 4;
    float chordConfidence = 0.0f;
    bool usingMidiSidechain = false;
};

/**
 * Real-time acoustic pocket & chord analyzer.
 *
 * By default uses built-in MIT-clean JUCE FFT DSP (spectral band energies,
 * spectral flux, centroid, 12-bin chromagram, and template chord detection).
 * When compiled with AURA_USE_GPL_ANALYZERS=1, delegates core feature/chord
 * extraction to adamstark/Gist and adamstark/Chord-Detector-and-Chromagram.
 */
class AnalyzerEngine
{
public:
    static constexpr int kFftOrder = spatialFftOrder;
    static constexpr int kFftSize = spatialFftSize;
    static constexpr int kHopSize = spatialHopSize;

    AnalyzerEngine();
    ~AnalyzerEngine() = default;

    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    void setGenreProfile (GenreProfile profile);
    void setSensitivity (float sensitivity); // 0.5 .. 2.0
    void setManualTargetZone (int zoneIndex); // -1 = Auto, 0..3 = specific zone
    /** Feed stereo audio & optional DAW MIDI sidechain notes from processBlock. */
    void processAudio (const juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiIn);

    AnalysisSnapshot getSnapshot() const;

private:
    void runAnalysisFrame();
    void updateChromagramAndChord (const float* magnitudes, int numBins);
    void updatePocketScoring (const std::array<float, 4>& midEnergies,
                              const std::array<float, 4>& sideEnergies);

    static std::array<float, 4> getGenreTargets (GenreProfile profile);
    static PocketRecommendation buildPocketRecommendation (PocketZone zone, float deficit, bool needsSustain);
    static juce::String noteNumberToName (int pitchClass);

    double currentSampleRate = 44100.0;
    GenreProfile currentGenre = GenreProfile::Electronic;
    float analysisSensitivity = 1.0f;
    int manualTargetZone = -1;

    juce::dsp::FFT fft { kFftOrder };
    juce::dsp::WindowingFunction<float> window { kFftSize, juce::dsp::WindowingFunction<float>::hann };

    std::vector<float> midRingBuffer;
    std::vector<float> sideRingBuffer;
    int ringWritePos = 0;
    int samplesSinceLastHop = 0;

    std::vector<float> fftTimeMid;
    std::vector<float> fftTimeSide;
    std::array<float, kFftSize / 2 + 1> midMagnitudes {};
    std::vector<float> prevMagnitudes;
    std::array<float, 4> smoothedBands { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> smoothedBalance {};
    std::array<float, 4> smoothedWidth {};
    decltype (AnalysisSnapshot::spatialEnergy) smoothedSpatial {};
    std::array<float, 12> smoothedChroma {};

    // MIDI sidechain tracking
    std::array<bool, 128> activeMidiNotes {};
    double lastMidiNoteTimestampMs = 0.0;

    // Chord hysteresis
    int candidateChordIndex = -1;
    int candidateHoldFrames = 0;

    mutable juce::SpinLock snapshotLock;
    AnalysisSnapshot latestSnapshot;
};

} // namespace aurafield
