#pragma once

#include "PluginProcessor.h"
#include <JuceHeader.h>

class AuraFieldAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit AuraFieldAudioProcessorEditor (AuraFieldAudioProcessor&);
    ~AuraFieldAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    std::optional<juce::WebBrowserComponent::Resource> provideResource (const juce::String& url);
    juce::var buildStatePayload() const;
    void setParamFromUi (const juce::String& paramId, float value);

    AuraFieldAudioProcessor& audioProcessor;
    std::unique_ptr<juce::WebBrowserComponent> webBrowser;
    std::optional<aurafield::OverlapRegion> overlapRegion;
    bool uiReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AuraFieldAudioProcessorEditor)
};
