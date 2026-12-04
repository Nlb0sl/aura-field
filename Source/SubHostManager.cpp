#include "SubHostManager.h"
#include "BinaryData.h"

#include <algorithm>
#include <cmath>

namespace aurafield
{

class SubHostManager::HostedEditorWindow : public juce::DocumentWindow
{
public:
    HostedEditorWindow (const juce::String& title, std::unique_ptr<juce::AudioProcessorEditor> editor)
        : DocumentWindow (title,
                          juce::Colour (0xff0e1118),
                          DocumentWindow::closeButton | DocumentWindow::minimiseButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor.release(), true);
        setResizable (true, false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        setVisible (false);
    }
};

class SubHostManager::ScanThread : public juce::Thread
{
public:
    ScanThread (SubHostManager& ownerIn)
        : juce::Thread ("AuraFieldPluginScanner"), owner (ownerIn)
    {
    }

    void run() override
    {
        owner.scanning.store (true);
        owner.scanProgress.store (0.0f);

        juce::KnownPluginList tempList;

        const int numFormats = owner.formatManager.getNumFormats();
        for (int f = 0; f < numFormats; ++f)
        {
            if (threadShouldExit())
                break;

            auto* format = owner.formatManager.getFormat (f);
            if (format == nullptr)
                continue;

            auto paths = format->getDefaultLocationsToSearch();
            juce::PluginDirectoryScanner scanner (tempList,
                                                  *format,
                                                  paths,
                                                  true,
                                                  juce::File(),
                                                  true);

            juce::String pluginBeingScanned;
            while (! threadShouldExit() && scanner.scanNextFile (true, pluginBeingScanned))
            {
                const float base = static_cast<float> (f) / static_cast<float> (std::max (1, numFormats));
                const float span = 1.0f / static_cast<float> (std::max (1, numFormats));
                owner.scanProgress.store (base + span * scanner.getProgress());
            }
        }

        if (! threadShouldExit())
        {
            const juce::ScopedLock lock (owner.listLock);
            owner.knownPlugins.clear();
            for (const auto& desc : tempList.getTypes())
                owner.knownPlugins.addType (desc);
        }

        owner.scanProgress.store (1.0f);
        owner.scanning.store (false);
    }

private:
    SubHostManager& owner;
};

SubHostManager::SubHostManager()
{
    formatManager.addDefaultFormats();
    loadDictionary();
}

SubHostManager::~SubHostManager()
{
    if (scanThread != nullptr)
        scanThread->stopThread (3000);

    unloadPlugin();
}

void SubHostManager::loadDictionary()
{
    dictionary.clear();

    const juce::String jsonText = juce::String::fromUTF8 (BinaryData::plugin_dictionary_json,
                                                          BinaryData::plugin_dictionary_jsonSize);
    auto parsed = juce::JSON::parse (jsonText);
    if (auto* rootObj = parsed.getDynamicObject())
    {
        auto pluginsVar = rootObj->getProperty ("plugins");
        if (auto* pluginsObj = pluginsVar.getDynamicObject())
        {
            for (const auto& prop : pluginsObj->getProperties())
            {
                DictionaryEntry entry;
                entry.patternLower = prop.name.toString().toLowerCase();

                if (auto* arr = prop.value.getArray())
                {
                    for (const auto& item : *arr)
                        entry.tags.add (item.toString());
                }

                dictionary.push_back (std::move (entry));
            }
        }
    }
}

void SubHostManager::prepare (double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentBlockSize = std::max (64, maxBlockSize);

    hostRenderBuffer.setSize (2, currentBlockSize);
    hostRenderBuffer.clear();

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (currentBlockSize);
    spec.numChannels = 2;

    pocketHpf.prepare (spec);
    pocketHpf.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    pocketHpf.setCutoffFrequency (currentLowHz);

    pocketLpf.prepare (spec);
    pocketLpf.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    pocketLpf.setCutoffFrequency (currentHighHz);

    const juce::SpinLock::ScopedLockType lock (hostLock);
    if (hostedPlugin != nullptr)
        hostedPlugin->prepareToPlay (currentSampleRate, currentBlockSize);
}

void SubHostManager::releaseResources()
{
    const juce::SpinLock::ScopedLockType lock (hostLock);
    if (hostedPlugin != nullptr)
        hostedPlugin->releaseResources();
}

void SubHostManager::startBackgroundScan()
{
    if (scanning.load())
        return;

    if (scanThread != nullptr)
        scanThread->stopThread (2000);

    scanThread = std::make_unique<ScanThread> (*this);
    scanThread->startThread();
}

juce::StringArray SubHostManager::lookupTagsForPlugin (const juce::String& pluginName) const
{
    const auto lowerName = pluginName.toLowerCase();
    for (const auto& entry : dictionary)
    {
        if (lowerName.contains (entry.patternLower))
            return entry.tags;
    }

    return { "Synth", "Pad" };
}

std::vector<RecommendedPlugin> SubHostManager::getRecommendations (const PocketRecommendation& pocket, int maxResults) const
{
    std::vector<RecommendedPlugin> results;

    const juce::ScopedLock lock (listLock);
    const auto types = knownPlugins.getTypes();

    for (const auto& desc : types)
    {
        if (! desc.isInstrument)
            continue;

        RecommendedPlugin rec;
        rec.identifier = desc.createIdentifierString();
        rec.name = desc.name;
        rec.manufacturer = desc.manufacturerName;
        rec.formatName = desc.pluginFormatName;
        rec.tags = lookupTagsForPlugin (desc.name);

        int score = 10;
        if (rec.tags.contains (pocket.preferredTag, true))
            score += 60;
        if (rec.tags.contains ("Synth", true))
            score += 15;

        // Zone-specific secondary affinities
        switch (pocket.zone)
        {
            case PocketZone::SubFoundation:
                if (rec.tags.contains ("Bass", true) || rec.tags.contains ("Sub", true))
                    score += 40;
                break;
            case PocketZone::WarmthBody:
                if (rec.tags.contains ("Pad", true) || rec.tags.contains ("Keys", true) || rec.tags.contains ("Strings", true))
                    score += 35;
                break;
            case PocketZone::PresenceLead:
                if (rec.tags.contains ("Lead", true) || rec.tags.contains ("Pluck", true))
                    score += 35;
                break;
            case PocketZone::AirShimmer:
                if (rec.tags.contains ("Atmosphere", true) || rec.tags.contains ("Arp", true) || rec.tags.contains ("Pad", true))
                    score += 35;
                break;
        }

        rec.matchScore = score;
        results.push_back (std::move (rec));
    }

    std::sort (results.begin(), results.end(), [] (const RecommendedPlugin& a, const RecommendedPlugin& b)
    {
        if (a.matchScore != b.matchScore)
            return a.matchScore > b.matchScore;
        return a.name.compareIgnoreCase (b.name) < 0;
    });

    if (static_cast<int> (results.size()) > maxResults)
        results.resize (static_cast<size_t> (maxResults));

    return results;
}

void SubHostManager::loadPluginAsync (const juce::String& identifier,
                                      std::function<void (bool, const juce::String&)> onComplete)
{
    std::optional<juce::PluginDescription> targetDesc;
    {
        const juce::ScopedLock lock (listLock);
        for (const auto& desc : knownPlugins.getTypes())
        {
            if (desc.createIdentifierString() == identifier)
            {
                targetDesc = desc;
                break;
            }
        }
    }

    if (! targetDesc.has_value())
    {
        if (onComplete)
            onComplete (false, "Plugin not found in scanned list.");
        return;
    }

    formatManager.createPluginInstanceAsync (
        *targetDesc,
        currentSampleRate,
        currentBlockSize,
        [this, desc = *targetDesc, cb = std::move (onComplete)] (std::unique_ptr<juce::AudioPluginInstance> instance,
                                                                 const juce::String& error) mutable
        {
            if (instance == nullptr)
            {
                if (cb)
                    cb (false, error.isNotEmpty() ? error : "Failed to instantiate plugin.");
                return;
            }

            instance->enableAllBuses();
            instance->prepareToPlay (currentSampleRate, currentBlockSize);

            std::unique_ptr<juce::AudioPluginInstance> previous;
            {
                const juce::SpinLock::ScopedLockType lock (hostLock);
                previous = std::move (hostedPlugin);
                hostedPlugin = std::move (instance);
                loadedPluginName = desc.name;
                hasHostedInstance.store (true);
                activeHeldCount = 0;
                activeHeldNotes.fill (-1);
                lastSentChordRoot = -1;
            }

            editorWindow.reset();
            if (previous != nullptr)
                previous->releaseResources();

            if (cb)
                cb (true, desc.name);
        });
}

void SubHostManager::unloadPlugin()
{
    editorWindow.reset();

    std::unique_ptr<juce::AudioPluginInstance> previous;
    {
        const juce::SpinLock::ScopedLockType lock (hostLock);
        previous = std::move (hostedPlugin);
        loadedPluginName.clear();
        hasHostedInstance.store (false);
        activeHeldCount = 0;
        activeHeldNotes.fill (-1);
    }

    if (previous != nullptr)
        previous->releaseResources();
}

juce::String SubHostManager::getLoadedPluginName() const
{
    const juce::SpinLock::ScopedLockType lock (hostLock);
    return loadedPluginName;
}

void SubHostManager::openHostedPluginEditor()
{
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::String title;

    {
        const juce::SpinLock::ScopedLockType lock (hostLock);
        if (hostedPlugin == nullptr || ! hostedPlugin->hasEditor())
            return;

        editor.reset (hostedPlugin->createEditorIfNeeded());
        title = "AURA FIELD // " + loadedPluginName;
    }

    if (editor != nullptr)
        editorWindow = std::make_unique<HostedEditorWindow> (title, std::move (editor));
}

void SubHostManager::releaseAllHeldNotes (juce::MidiBuffer& midiOut)
{
    for (int i = 0; i < activeHeldCount; ++i)
    {
        const int note = activeHeldNotes[static_cast<size_t> (i)];
        if (note >= 0 && note <= 127)
            midiOut.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        activeHeldNotes[static_cast<size_t> (i)] = -1;
    }
    activeHeldCount = 0;
}

void SubHostManager::updateMidiNotesForSnapshot (const AnalysisSnapshot& snapshot,
                                                 juce::MidiBuffer& midiOut,
                                                 bool enabled)
{
    if (! enabled)
    {
        if (wasAutoFillEnabled || activeHeldCount > 0)
            releaseAllHeldNotes (midiOut);

        wasAutoFillEnabled = false;
        return;
    }

    const bool changed = (! wasAutoFillEnabled)
                      || (snapshot.chordRoot != lastSentChordRoot)
                      || (snapshot.chordName != lastSentChordName)
                      || (snapshot.missingPocket.zone != lastSentZone);

    wasAutoFillEnabled = true;

    if (! changed)
        return;

    releaseAllHeldNotes (midiOut);

    const int minNote = snapshot.missingPocket.midiMinNote;
    const int maxNote = snapshot.missingPocket.midiMaxNote;
    const int count = (snapshot.missingPocket.zone == PocketZone::SubFoundation)
                          ? 1
                          : std::min (4, snapshot.chordNoteCount);

    for (int i = 0; i < count; ++i)
    {
        const int pitchClass = (snapshot.chordRoot + snapshot.chordIntervals[static_cast<size_t> (i)]) % 12;
        int midiNote = minNote + ((pitchClass - (minNote % 12) + 12) % 12);
        while (midiNote > maxNote && midiNote - 12 >= 24)
            midiNote -= 12;

        midiNote = juce::jlimit (24, 108, midiNote);
        activeHeldNotes[static_cast<size_t> (activeHeldCount++)] = midiNote;
        midiOut.addEvent (juce::MidiMessage::noteOn (1, midiNote, 0.72f), 0);
    }

    lastSentChordRoot = snapshot.chordRoot;
    lastSentChordName = snapshot.chordName;
    lastSentZone = snapshot.missingPocket.zone;
}

void SubHostManager::processAutoFill (juce::AudioBuffer<float>& outputBuffer,
                                      const juce::AudioBuffer<float>& inputDryBuffer,
                                      const AnalysisSnapshot& snapshot,
                                      bool enabled,
                                      float mix,
                                      float duckingDepth)
{
    const int numSamples = outputBuffer.getNumSamples();
    if (numSamples == 0 || ! hasHostedInstance.load())
        return;

    const juce::SpinLock::ScopedTryLockType tryLock (hostLock);
    if (! tryLock.isLocked() || hostedPlugin == nullptr)
        return;

    if (hostRenderBuffer.getNumSamples() < numSamples)
        hostRenderBuffer.setSize (2, numSamples, false, false, true);

    hostRenderBuffer.clear();
    hostMidiBuffer.clear();

    updateMidiNotesForSnapshot (snapshot, hostMidiBuffer, enabled);

    if (! enabled && activeHeldCount == 0)
        return;

    const int pluginOutChannels = std::min (2, hostedPlugin->getTotalNumOutputChannels());
    if (pluginOutChannels <= 0)
        return;

    hostedPlugin->processBlock (hostRenderBuffer, hostMidiBuffer);

    // Smoothly tune Auto-Pocket bandpass filter to the missing pocket range
    const float targetLow = juce::jlimit (20.0f, 12000.0f, snapshot.missingPocket.lowHz);
    const float targetHigh = juce::jlimit (targetLow + 60.0f, 18000.0f, snapshot.missingPocket.highHz);

    if (std::abs (targetLow - currentLowHz) > 2.0f)
    {
        currentLowHz = 0.9f * currentLowHz + 0.1f * targetLow;
        pocketHpf.setCutoffFrequency (currentLowHz);
    }

    if (std::abs (targetHigh - currentHighHz) > 5.0f)
    {
        currentHighHz = 0.9f * currentHighHz + 0.1f * targetHigh;
        pocketLpf.setCutoffFrequency (currentHighHz);
    }

    juce::dsp::AudioBlock<float> block (hostRenderBuffer.getArrayOfWritePointers(),
                                        2,
                                        static_cast<size_t> (numSamples));
    juce::dsp::ProcessContextReplacing<float> context (block);
    pocketHpf.process (context);
    pocketLpf.process (context);

    // Dynamic ducking envelope follower against dry mix
    const float* dryL = inputDryBuffer.getReadPointer (0);
    const float* dryR = inputDryBuffer.getNumChannels() > 1 ? inputDryBuffer.getReadPointer (1) : dryL;

    float* wetL = hostRenderBuffer.getWritePointer (0);
    float* wetR = hostRenderBuffer.getWritePointer (1);
    float* outL = outputBuffer.getWritePointer (0);
    float* outR = outputBuffer.getNumChannels() > 1 ? outputBuffer.getWritePointer (1) : nullptr;

    const float attackCoeff = std::exp (-1.0f / (0.012f * static_cast<float> (currentSampleRate)));
    const float releaseCoeff = std::exp (-1.0f / (0.180f * static_cast<float> (currentSampleRate)));
    const float wetMix = juce::jlimit (0.0f, 1.0f, mix);
    const float depth = juce::jlimit (0.0f, 1.0f, duckingDepth);

    for (int i = 0; i < numSamples; ++i)
    {
        const float dryLevel = 0.5f * (std::abs (dryL[i]) + std::abs (dryR[i]));
        const float envCoeff = (dryLevel > inputEnvelope) ? attackCoeff : releaseCoeff;
        inputEnvelope = envCoeff * inputEnvelope + (1.0f - envCoeff) * dryLevel;

        // Higher input energy pushes the hosted synth down; gaps allow it to bloom
        const float targetDuck = juce::jlimit (1.0f - depth * 0.85f, 1.0f, 1.0f - inputEnvelope * 2.4f * depth);
        smoothedDuckGain = 0.995f * smoothedDuckGain + 0.005f * targetDuck;

        const float gain = wetMix * smoothedDuckGain;
        outL[i] += wetL[i] * gain;
        if (outR != nullptr)
            outR[i] += wetR[i] * gain;
    }
}

} // namespace aurafield
