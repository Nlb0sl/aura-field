#include "PluginProcessor.h"
#include "SenderProcessor.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
constexpr int sampleRate = 48000;
constexpr int blockSize = 512;
constexpr int testBlocks = 36;
using Status = aurafield::OverlapResult::Status;

class PlayHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    juce::Optional<PositionInfo> position;
};

void check (bool pass, const char* detail)
{
    if (! pass)
        throw std::runtime_error (detail);
}

template <typename Processor>
struct Instance
{
    explicit Instance (const juce::String& name)
    {
        processor.setPlayHead (&playhead);
        processor.prepareToPlay (sampleRate, blockSize);
        processor.updateTrackProperties ({ name, juce::Colours::blue });
    }

    void process (int64_t start, int size, float gain, double frequency, int pan = 0,
                  bool includePosition = true, bool playing = true)
    {
        juce::AudioPlayHead::PositionInfo info;
        info.setIsPlaying (playing);
        if (includePosition)
            info.setTimeInSamples (start);
        playhead.position = info;

        juce::AudioBuffer<float> buffer (2, size);
        for (int i = 0; i < size; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * frequency * static_cast<double> (start + i) / sampleRate;
            const auto sample = gain * static_cast<float> (std::sin (phase));
            buffer.setSample (0, i, pan > 0 ? 0.0f : sample);
            buffer.setSample (1, i, pan < 0 ? 0.0f : sample);
        }
        juce::AudioBuffer<float> dry;
        dry.makeCopyOf (buffer);
        juce::MidiBuffer midi;
        processor.processBlock (buffer, midi);
        for (int ch = 0; ch < 2; ++ch)
            check (std::equal (dry.getReadPointer (ch), dry.getReadPointer (ch) + size, buffer.getReadPointer (ch)),
                   "Analysis changed the audio output");
    }

    PlayHead playhead;
    Processor processor;
};

void testSenderOverlap()
{
    Instance<AuraFieldAudioProcessor> master ("Master");
    Instance<AuraFieldSenderProcessor> bass ("Bass");
    Instance<AuraFieldSenderProcessor> keys ("Keys");
    check (bass.processor.isLinkReady() && keys.processor.isLinkReady(), "Failed to create the local sender mapping");
    constexpr aurafield::OverlapRegion centre { 1, 2, 2 };
    constexpr aurafield::OverlapRegion allWarmth { 1, 0, 4 };
    int64_t sample = 97; // Deliberately unaligned to the FFT hop.

    auto block = [&] (float gainA, float gainB, int panA = 0, int panB = 0, bool keysClock = true)
    {
        bass.process (sample, blockSize, gainA, 281.25, panA);
        keys.process (sample, 192, gainB, 351.5625, panB, keysClock);
        keys.process (sample + 192, blockSize - 192, gainB, 351.5625, panB, keysClock);
        master.process (sample, blockSize, 0.25f, 281.25);
        sample += blockSize;
    };
    auto forWindow = [&] (float gainA, float gainB, int panA = 0, int panB = 0)
    {
        for (int n = 0; n < testBlocks; ++n)
            block (gainA, gainB, panA, panB);
    };

    forWindow (0.40f, 0.20f);
    auto result = master.processor.getOverlap (centre);
    check (result.status == Status::overlap && result.synced == 2 && result.tracks.size() == 2,
           "Two simultaneous tracks with different block sizes were not matched");
    check (result.tracks[0].name == "Bass" && result.tracks[1].name == "Keys", "Tracks were not ranked by shared power");
    check (result.tracks[0].colour == juce::Colours::blue && std::abs (result.tracks[0].share - 0.80) < 0.03,
           "Track metadata or energy share was incorrect");

    forWindow (0.40f, 0.0f);
    result = master.processor.getOverlap (centre);
    check (result.status == Status::single && result.tracks.size() == 1 && result.tracks[0].name == "Bass",
           "The muted sender remained in the overlap");

    for (int n = 0; n < testBlocks; ++n)
    {
        const auto beat = n % 12;
        block (beat < 5 ? 0.4f : 0.0f, beat >= 6 && beat < 11 ? 0.2f : 0.0f);
    }
    result = master.processor.getOverlap (centre);
    check (result.status == Status::separate && result.tracks.empty(), "Alternating audio was reported as simultaneous");

    forWindow (0.40f, 0.20f, -1, 1);
    check (master.processor.getOverlap (allWarmth).status == Status::separate, "Opposite sides were merged into one overlap");

    auto* group = keys.processor.getApvts().getParameter ("linkGroup");
    group->setValueNotifyingHost (group->convertTo0to1 (1.0f));
    forWindow (0.40f, 0.20f);
    result = master.processor.getOverlap (centre);
    check (result.connected == 1 && result.status == Status::single, "A different group appeared in the report");
    group->setValueNotifyingHost (group->convertTo0to1 (0.0f));

    for (int n = 0; n < testBlocks; ++n)
        block (0.40f, 0.20f, 0, 0, false);
    result = master.processor.getOverlap (centre);
    check (result.connected == 2 && result.synced == 1 && result.status == Status::single,
           "A sender without position was included in the overlap");

    sample = 97;
    block (0.40f, 0.20f);
    check (master.processor.getOverlap (centre).status == Status::waiting, "A seek reused an earlier timeline window");
    forWindow (0.40f, 0.20f);
    check (master.processor.getOverlap (centre).status == Status::overlap, "Senders failed to resync after a seek");

    master.process (sample, blockSize, 0.0f, 281.25, 0, true, false);
    check (master.processor.getOverlap (centre).status == Status::stopped, "A stopped transport showed stale overlap");
}

constexpr int64_t crossProcessStart = 970013;
const auto remoteBass = juce::String::fromUTF8 ("別プロセス Bass");
const auto remoteKeys = juce::String::fromUTF8 ("別プロセス Keys");

void publishRemoteSenders (const juce::File& directory)
{
    Instance<AuraFieldSenderProcessor> bass (remoteBass);
    Instance<AuraFieldSenderProcessor> keys (remoteKeys);
    check (bass.processor.isLinkReady() && keys.processor.isLinkReady(), "Child could not create its sender mappings");
    for (int n = 0; n < testBlocks; ++n)
    {
        const auto start = crossProcessStart + n * blockSize;
        bass.process (start, blockSize, 0.40f, 281.25);
        keys.process (start, blockSize, 0.20f, 351.5625);
    }
    check (directory.getChildFile ("ready").create().wasOk(), "Child could not signal readiness");
    for (int i = 0; i < 300 && ! directory.getChildFile ("done").existsAsFile(); ++i)
        juce::Thread::sleep (10);
}

void testAcrossProcesses (const juce::String& executable)
{
    const auto directory = juce::File::getCurrentWorkingDirectory().getChildFile ("sender-test-" + juce::Uuid().toString());
    check (directory.createDirectory().wasOk(), "Could not create the cross-process test directory");
    struct Cleanup
    {
        juce::File directory;
        juce::ChildProcess child;
        ~Cleanup()
        {
            directory.getChildFile ("done").create();
            if (! child.waitForProcessToFinish (1000))
                child.kill();
            directory.getChildFile ("ready").deleteFile();
            directory.getChildFile ("done").deleteFile();
            directory.deleteFile();
        }
    } fixture { directory, {} };

    check (fixture.child.start (juce::StringArray { executable, "--publish", directory.getFullPathName() }),
           "Could not start sender child");
    for (int i = 0; i < 150 && ! directory.getChildFile ("ready").existsAsFile(); ++i)
        juce::Thread::sleep (10);
    check (directory.getChildFile ("ready").existsAsFile(), "Sender child did not become ready");

    Instance<AuraFieldAudioProcessor> master ("Master");
    for (int n = 0; n < testBlocks; ++n)
        master.process (crossProcessStart + n * blockSize, blockSize, 0.25f, 281.25);
    const auto report = master.processor.getOverlap ({ 1, 2, 2 });
    check (report.status == Status::overlap && report.tracks.size() == 2,
           "Master did not detect the independently published overlap");
    check (report.tracks[0].name == remoteBass && report.tracks[1].name == remoteKeys,
           "Master did not receive the UTF-8 track names");
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    try
    {
        if (argc == 3 && juce::String (argv[1]) == "--publish")
        {
            publishRemoteSenders (juce::File (juce::String::fromUTF8 (argv[2])));
            return 0;
        }
        testSenderOverlap();
        testAcrossProcesses (juce::String::fromUTF8 (argv[0]));
        std::cout << "Dedicated sender, cross-process link, track attribution, muting, stereo isolation and seek passed.\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
