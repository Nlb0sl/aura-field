#pragma once

#include "SpatialGrid.h"
#include <JuceHeader.h>
#include <optional>

namespace aurafield::sender_link
{
inline constexpr uint32_t version = 0x41554601u;
inline constexpr size_t historyLength = 256;
inline constexpr size_t trackNameBytes = 128;
using LanePowers = SpatialGrid::value_type;

enum class ClockState : uint32_t { stopped, noClock, running };

struct BlockPosition
{
    int64_t firstSample;
    bool running;
    bool restarted;
};

struct Clock
{
    BlockPosition advance (int group, int rate, juce::AudioPlayHead*, int numSamples) noexcept;
    void stop() noexcept;

    int group = 0;
    int rate = 0;
    int64_t epochStart = 0;
    int64_t end = 0;
    uint64_t generation = 0;
    uint32_t lastCallback = 0;
    ClockState state = ClockState::stopped;
};

// These field layouts form the versioned protocol shared by the plug-in binaries.
struct PublishedClock
{
    void write (const Clock&) noexcept;
    std::optional<Clock> read() const noexcept;

    std::atomic<uint64_t> sequence { 0 };
    std::atomic<int32_t> group { 0 }, rate { 0 };
    std::atomic<int64_t> epochStart { 0 }, end { 0 };
    std::atomic<uint64_t> generation { 0 };
    std::atomic<uint32_t> lastCallback { 0 };
    std::atomic<ClockState> state { ClockState::stopped };
};

struct Slot
{
    void write (const Clock&, int64_t endSample, const SpatialGrid&) noexcept;
    bool read (const Clock&, int64_t endSample, size_t band, LanePowers&) const noexcept;

    std::atomic<uint64_t> sequence { 0 };
    std::atomic<int64_t> end { 0 };
    std::atomic<uint64_t> generation { 0 };
    std::array<std::array<std::atomic<float>, stereoLanes>, frequencyBands> power {};
};

struct SharedHistory
{
    std::atomic<uint32_t> version { 0 };
    int32_t id = 0;
    PublishedClock clock;
    std::atomic<uint32_t> metadataSequence { 0 };
    std::atomic<uint32_t> colour { 0 };
    std::array<std::atomic<unsigned char>, trackNameBytes> name {};
    std::array<Slot, historyLength> slots;
};

juce::File directory();
size_t slotIndex (int64_t endSample) noexcept;
} // namespace aurafield::sender_link
