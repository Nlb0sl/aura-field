#include "PluginProcessor.h"
#include "PluginEditor.h"

AuraFieldAudioProcessor::AuraFieldAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AuraFieldState", createParameterLayout())
{
    genreParam       = apvts.getRawParameterValue ("genre");
    sensitivityParam = apvts.getRawParameterValue ("sensitivity");
    targetZoneParam  = apvts.getRawParameterValue ("targetZone");
    linkGroupParam   = apvts.getRawParameterValue ("linkGroup");
}

juce::AudioProcessorValueTreeState::ParameterLayout AuraFieldAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "genre", 1 },
        "Genre Profile",
        juce::StringArray { "Electronic", "Pop / R&B", "Rock", "Lo-Fi", "Cinematic" },
        0));

    // Keep these legacy IDs in the state layout for older sessions and automation.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "autoFill", 1 },
        "Auto-Fill",
        false));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 },
        "Auto-Fill Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.38f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ducking", 1 },
        "Dynamic Ducking",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.65f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sensitivity", 1 },
        "Pocket Sensitivity",
        juce::NormalisableRange<float> (0.5f, 2.0f, 0.01f),
        1.0f));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "targetZone", 1 },
        "Target Zone",
        juce::StringArray { "Auto", "Sub Foundation", "Warmth & Body", "Presence & Lead", "Air & Shimmer" },
        0));

    // The retired role parameter remains readable in projects saved before Sender became a separate plug-in.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "linkRole", 1 }, "Link Role",
        juce::StringArray { "Master", "Sender" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "linkGroup", 1 }, "Link Group",
        juce::StringArray { "A", "B", "C", "D" }, 0));

    return { params.begin(), params.end() };
}

void AuraFieldAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    processingRate = juce::roundToInt (sampleRate);
    transport.stop();
    senderReceiver.publishMasterClock (transport);
    analyzer.prepare (sampleRate, samplesPerBlock);
}

void AuraFieldAudioProcessor::releaseResources()
{
    transport.stop();
    senderReceiver.publishMasterClock (transport);
    analyzer.reset();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool AuraFieldAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    return true;
}
#endif

void AuraFieldAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels  = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    const int genreIndex = static_cast<int> (genreParam->load());
    analyzer.setGenreProfile (static_cast<aurafield::GenreProfile> (juce::jlimit (0, 4, genreIndex)));
    analyzer.setSensitivity (sensitivityParam->load());
    analyzer.setManualTargetZone (static_cast<int> (targetZoneParam->load()) - 1);

    const auto group = static_cast<int> (linkGroupParam->load());
    transport.advance (group, processingRate, getPlayHead(), buffer.getNumSamples());

    // The analysis plug-in is an audio pass-through.
    analyzer.processAudio (buffer, midiMessages);
    senderReceiver.publishMasterClock (transport);
}

aurafield::OverlapResult AuraFieldAudioProcessor::getOverlap (const aurafield::OverlapRegion& region) const
{
    return senderReceiver.getOverlap (static_cast<int> (linkGroupParam->load()), region);
}

juce::AudioProcessorEditor* AuraFieldAudioProcessor::createEditor()
{
    return new AuraFieldAudioProcessorEditor (*this);
}

void AuraFieldAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void AuraFieldAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AuraFieldAudioProcessor();
}
