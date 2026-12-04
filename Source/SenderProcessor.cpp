#include "SenderProcessor.h"

namespace
{
using namespace aurafield;
constexpr float quietPower = 0.000001f;

class SenderEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SenderEditor (AuraFieldSenderProcessor& sender)
        : AudioProcessorEditor (sender)
    {
        title.setText ("AURA FIELD Sender", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, juce::Colour (0xff232e31));
        status.setText (juce::String::fromUTF8 (sender.isLinkReady()
                            ? "マスターと同じグループに設定"
                            : "ローカル接続を作成できません"),
                        juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, juce::Colour (0xff586468));
        status.setFont (juce::Font (juce::FontOptions (13.0f)));
        group.addItemList ({ "Group A", "Group B", "Group C", "Group D" }, 1);
        group.setTitle ("Link group");
        addAndMakeVisible (title);
        addAndMakeVisible (status);
        addAndMakeVisible (group);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
            sender.getApvts(), "linkGroup", group);
        setSize (290, 124);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xfff4f0e7)); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (15, 12);
        title.setBounds (area.removeFromTop (26));
        status.setBounds (area.removeFromTop (23));
        area.removeFromTop (9);
        group.setBounds (area.removeFromTop (29).removeFromLeft (122));
    }

private:
    juce::Label title, status;
    juce::ComboBox group;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};
}

AuraFieldSenderProcessor::AuraFieldSenderProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AuraFieldSenderState", makeParameters())
{
    groupParam = apvts.getRawParameterValue ("linkGroup");
}

juce::AudioProcessorValueTreeState::ParameterLayout AuraFieldSenderProcessor::makeParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "linkGroup", 1 }, "Link Group", juce::StringArray { "A", "B", "C", "D" }, 0));
    return layout;
}

void AuraFieldSenderProcessor::prepareToPlay (double sampleRate, int)
{
    rate = juce::roundToInt (sampleRate);
    for (size_t bin = 0; bin < binBand.size(); ++bin)
        binBand[bin] = spatialBand (static_cast<float> (static_cast<double> (bin) * sampleRate / spatialFftSize));
    resetWindow (0);
    transport.stop();
    publisher.publishClock (transport);
}

void AuraFieldSenderProcessor::releaseResources()
{
    resetWindow (0);
    transport.stop();
    publisher.publishClock (transport);
}

bool AuraFieldSenderProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    return layout.getMainInputChannelSet() == out
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void AuraFieldSenderProcessor::resetWindow (int64_t firstSample) noexcept
{
    writeIndex = samplesInWindow = 0;
    samplesInHop = static_cast<int> ((firstSample % spatialHopSize + spatialHopSize) % spatialHopSize);
    hopPower = 0.0f;
}

void AuraFieldSenderProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    if (! publisher.isReady())
        return;

    juce::ScopedNoDenormals noDenormals;
    const int size = buffer.getNumSamples();
    const auto group = static_cast<int> (groupParam->load());
    const auto position = transport.advance (group, rate, getPlayHead(), size);
    if (position.restarted)
        resetWindow (position.firstSample);

    const auto channels = buffer.getNumChannels();
    if (position.running && channels > 0)
    {
        const bool stereo = channels > 1;
        const auto* left = buffer.getReadPointer (0);
        const auto* right = stereo ? buffer.getReadPointer (1) : left;
        for (int i = 0; i < size; ++i)
        {
            ringLeft[static_cast<size_t> (writeIndex)] = left[i];
            if (stereo)
                ringRight[static_cast<size_t> (writeIndex)] = right[i];
            writeIndex = (writeIndex + 1) % spatialFftSize;
            hopPower += 0.5f * (left[i] * left[i] + right[i] * right[i]);
            samplesInWindow = std::min (spatialFftSize, samplesInWindow + 1);
            if (++samplesInHop == spatialHopSize)
            {
                if (samplesInWindow == spatialFftSize)
                    publishAnalysis (position.firstSample + i + 1, stereo);
                samplesInHop = 0;
                hopPower = 0.0f;
            }
        }
    }
    publisher.publishClock (transport);
}

void AuraFieldSenderProcessor::publishAnalysis (int64_t endSample, bool stereo)
{
    SpatialGrid power {};
    const auto inputPower = hopPower / static_cast<float> (spatialHopSize);
    if (inputPower >= quietPower)
    {
        auto transform = [this] (const auto& ring, auto& spectrum)
        {
            const auto oldest = ring.begin() + writeIndex;
            const auto end = std::copy (oldest, ring.end(), spectrum.begin());
            std::copy (ring.begin(), oldest, end);
            window.multiplyWithWindowingTable (spectrum.data(), spatialFftSize);
            fft.performRealOnlyForwardTransform (spectrum.data(), true);
        };
        transform (ringLeft, spectrumLeft);
        if (stereo)
            transform (ringRight, spectrumRight);

        for (size_t bin = 1; bin < binBand.size(); ++bin)
        {
            const auto band = binBand[bin];
            if (band < 0)
                continue;
            const auto re = 2 * bin;
            const auto left = spectrumLeft[re] * spectrumLeft[re] + spectrumLeft[re + 1] * spectrumLeft[re + 1];
            const auto right = stereo ? spectrumRight[re] * spectrumRight[re]
                                         + spectrumRight[re + 1] * spectrumRight[re + 1] : left;
            addStereoPower (power[static_cast<size_t> (band)], left, right);
        }

        constexpr auto scale = 1.0f / static_cast<float> (spatialFftSize * spatialFftSize);
        for (auto& band : power)
            for (auto& lane : band)
                lane *= scale;
    }
    publisher.publishFrame (transport, endSample, power);
}

void AuraFieldSenderProcessor::updateTrackProperties (const TrackProperties& properties)
{
    publisher.setTrackProperties (properties);
}

juce::AudioProcessorEditor* AuraFieldSenderProcessor::createEditor() { return new SenderEditor (*this); }

void AuraFieldSenderProcessor::getStateInformation (juce::MemoryBlock& data)
{
    if (const auto state = apvts.copyState().createXml())
        copyXmlToBinary (*state, data);
}

void AuraFieldSenderProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size); xml && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}
