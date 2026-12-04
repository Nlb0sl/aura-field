#pragma once

#include "AnalyzerEngine.h"
#include "SenderReceiver.h"
#include <JuceHeader.h>

class AuraFieldAudioProcessor : public juce::AudioProcessor
{
public:
    AuraFieldAudioProcessor();
    ~AuraFieldAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }

    aurafield::AnalysisSnapshot getLatestSnapshot() const { return analyzer.getSnapshot(); }
    aurafield::OverlapResult getOverlap (const aurafield::OverlapRegion&) const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState apvts;
    aurafield::AnalyzerEngine analyzer;
    aurafield::sender_link::Clock transport;
    aurafield::SenderReceiver senderReceiver;

    std::atomic<float>* genreParam = nullptr;
    std::atomic<float>* sensitivityParam = nullptr;
    std::atomic<float>* targetZoneParam = nullptr;
    std::atomic<float>* linkGroupParam = nullptr;
    int processingRate = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AuraFieldAudioProcessor)
};
