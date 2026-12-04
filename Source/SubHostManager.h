#pragma once

#include "AnalyzerEngine.h"
#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <vector>

namespace aurafield
{

struct RecommendedPlugin
{
    juce::String identifier; // PluginDescription::createIdentifierString()
    juce::String name;
    juce::String manufacturer;
    juce::String formatName;
    juce::StringArray tags;
    int matchScore = 0;
};

/**
 * Manages third-party VST3/AU plugin scanning, dictionary tag matching,
 * internal sub-hosting, chord-to-MIDI routing, Auto-Pocket bandpass EQ,
 * and dynamic ducking against the main mix.
 */
class SubHostManager
{
public:
    SubHostManager();
    ~SubHostManager();

    void prepare (double sampleRate, int maxBlockSize);
    void releaseResources();

    /** Starts an asynchronous scan of system VST3/AU plugin directories. */
    void startBackgroundScan();
    bool isScanning() const noexcept { return scanning.load(); }
    float getScanProgress() const noexcept { return scanProgress.load(); }

    /** Returns owned instrument plugins ranked for the given missing pocket. */
    std::vector<RecommendedPlugin> getRecommendations (const PocketRecommendation& pocket, int maxResults = 8) const;

    /** Loads a scanned plugin by its PluginDescription identifier string. */
    void loadPluginAsync (const juce::String& identifier, std::function<void (bool, const juce::String&)> onComplete);
    void unloadPlugin();

    juce::String getLoadedPluginName() const;
    bool hasLoadedPlugin() const noexcept { return hasHostedInstance.load(); }

    /** Opens or focuses the hosted plugin's own native GUI window (if it has an editor). */
    void openHostedPluginEditor();

    /**
     * Real-time audio processing for the hosted instrument:
     * 1. Generates voice-led MIDI notes from the detected chord in the missing pocket's register
     * 2. Renders audio from the hosted VST3/AU instrument
     * 3. Applies Auto-Pocket bandpass filtering (HPF + LPF)
     * 4. Applies Dynamic Ducking against inputDryBuffer
     * 5. Mixes wet signal into outputBuffer
     */
    void processAutoFill (juce::AudioBuffer<float>& outputBuffer,
                          const juce::AudioBuffer<float>& inputDryBuffer,
                          const AnalysisSnapshot& snapshot,
                          bool enabled,
                          float mix,
                          float duckingDepth);

private:
    class ScanThread;
    class HostedEditorWindow;

    void loadDictionary();
    juce::StringArray lookupTagsForPlugin (const juce::String& pluginName) const;
    void updateMidiNotesForSnapshot (const AnalysisSnapshot& snapshot, juce::MidiBuffer& midiOut, bool enabled);
    void releaseAllHeldNotes (juce::MidiBuffer& midiOut);

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    mutable juce::CriticalSection listLock;

    struct DictionaryEntry
    {
        juce::String patternLower;
        juce::StringArray tags;
    };
    std::vector<DictionaryEntry> dictionary;

    std::unique_ptr<ScanThread> scanThread;
    std::atomic<bool> scanning { false };
    std::atomic<float> scanProgress { 0.0f };

    // Hosted plugin instance + audio-thread safe lock
    juce::SpinLock hostLock;
    std::unique_ptr<juce::AudioPluginInstance> hostedPlugin;
    std::atomic<bool> hasHostedInstance { false };
    juce::String loadedPluginName;

    std::unique_ptr<HostedEditorWindow> editorWindow;

    // Buffers & DSP for hosted synth
    juce::AudioBuffer<float> hostRenderBuffer;
    juce::MidiBuffer hostMidiBuffer;
    std::array<int, 4> activeHeldNotes { -1, -1, -1, -1 };
    int activeHeldCount = 0;
    int lastSentChordRoot = -1;
    juce::String lastSentChordName;
    PocketZone lastSentZone = PocketZone::WarmthBody;
    bool wasAutoFillEnabled = false;

    // Auto-Pocket Bandpass EQ (HPF -> LPF cascade)
    juce::dsp::StateVariableTPTFilter<float> pocketHpf;
    juce::dsp::StateVariableTPTFilter<float> pocketLpf;
    float currentLowHz = 150.0f;
    float currentHighHz = 500.0f;

    // Dynamic ducking envelope follower
    float inputEnvelope = 0.0f;
    float smoothedDuckGain = 1.0f;
};

} // namespace aurafield
