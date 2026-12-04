#pragma once

#include "SenderPublisher.h"

class AuraFieldSenderProcessor final : public juce::AudioProcessor
{
public:
    AuraFieldSenderProcessor();
    void prepareToPlay (double sampleRate, int maxBlockSize) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void updateTrackProperties (const TrackProperties&) override;

    const juce::String getName() const override { return "AURA FIELD Sender"; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int sizeInBytes) override;
    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }
    bool isLinkReady() const noexcept { return publisher.isReady(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();
    void resetWindow (int64_t firstSample) noexcept;
    void publishAnalysis (int64_t endSample, bool stereo);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* groupParam = nullptr;
    aurafield::sender_link::Clock transport;
    aurafield::SenderPublisher publisher;
    juce::dsp::FFT fft { aurafield::spatialFftOrder };
    juce::dsp::WindowingFunction<float> window { aurafield::spatialFftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, aurafield::spatialFftSize> ringLeft {}, ringRight {};
    std::array<float, aurafield::spatialFftSize * 2> spectrumLeft {}, spectrumRight {};
    std::array<int, aurafield::spatialFftSize / 2 + 1> binBand {};
    int rate = 0;
    int writeIndex = 0;
    int samplesInWindow = 0;
    int samplesInHop = 0;
    float hopPower = 0.0f;
};
