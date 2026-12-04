#include "SenderLink.h"

#if JUCE_MAC
 #include <unistd.h>
#endif

namespace aurafield::sender_link
{
static_assert (std::atomic<uint64_t>::is_always_lock_free && std::atomic<float>::is_always_lock_free,
               "The shared link requires lock-free atomics");

juce::File directory()
{
    const auto user = juce::String::toHexString (juce::SystemStats::getLogonName().hashCode());
    const auto name = "aura-field-links-v1-" + user;
   #if JUCE_MAC
    // JUCE's macOS temporary directory is scoped to the host executable.
    char path[4096] {};
    const auto length = ::confstr (_CS_DARWIN_USER_TEMP_DIR, path, sizeof (path));
    if (length > 0 && length <= sizeof (path))
        return juce::File (juce::String::fromUTF8 (path)).getChildFile (name);
    return juce::File ("/tmp").getChildFile (name);
   #else
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
   #endif
}

size_t slotIndex (int64_t endSample) noexcept
{
    constexpr auto length = static_cast<int64_t> (historyLength);
    return static_cast<size_t> (((endSample / spatialHopSize) % length + length) % length);
}

BlockPosition Clock::advance (int nextGroup, int nextRate, juce::AudioPlayHead* playhead, int numSamples) noexcept
{
    int64_t blockStart = 0;
    auto nextState = ClockState::noClock;
    if (playhead != nullptr)
        if (const auto position = playhead->getPosition())
            if (const auto sample = position->getTimeInSamples())
            {
                blockStart = *sample;
                nextState = position->getIsPlaying() ? ClockState::running : ClockState::stopped;
            }

    const bool running = nextState == ClockState::running;
    const bool restarted = nextState != state || nextGroup != group || nextRate != rate
        || (running && blockStart != end);
    if (restarted)
    {
        ++generation;
        epochStart = blockStart;
    }

    group = nextGroup;
    rate = nextRate;
    state = nextState;
    end = blockStart + numSamples;
    lastCallback = juce::Time::getMillisecondCounter();
    return { blockStart, running, running && restarted };
}

void Clock::stop() noexcept
{
    ++generation;
    state = ClockState::stopped;
    lastCallback = juce::Time::getMillisecondCounter();
}

void PublishedClock::write (const Clock& clock) noexcept
{
    // Sequentially consistent atomics keep the sequence and payload ordered across CPUs.
    ++sequence;
    group.store (clock.group);
    rate.store (clock.rate);
    epochStart.store (clock.epochStart);
    end.store (clock.end);
    generation.store (clock.generation);
    lastCallback.store (clock.lastCallback);
    state.store (clock.state);
    ++sequence;
}

std::optional<Clock> PublishedClock::read() const noexcept
{
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const auto before = sequence.load();
        if ((before & 1u) != 0)
            continue;

        Clock copy { group.load(), rate.load(), epochStart.load(), end.load(),
                     generation.load(), lastCallback.load(), state.load() };
        if (sequence.load() == before)
            return copy;
    }
    return {};
}

void Slot::write (const Clock& clock, int64_t endSample, const SpatialGrid& input) noexcept
{
    ++sequence;
    end.store (endSample);
    generation.store (clock.generation);
    for (size_t band = 0; band < input.size(); ++band)
        for (size_t lane = 0; lane < input[band].size(); ++lane)
            power[band][lane].store (input[band][lane]);
    ++sequence;
}

bool Slot::read (const Clock& clock, int64_t endSample, size_t band, LanePowers& output) const noexcept
{
    const auto before = sequence.load();
    if ((before & 1u) != 0 || generation.load() != clock.generation || end.load() != endSample)
        return false;

    for (size_t lane = 0; lane < output.size(); ++lane)
        output[lane] = power[band][lane].load();
    return sequence.load() == before;
}
} // namespace aurafield::sender_link
