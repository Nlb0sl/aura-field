#pragma once

#include "SenderLink.h"

namespace aurafield
{
struct OverlapRegion
{
    size_t band = 0;
    size_t firstLane = 0;
    size_t lastLane = 0;
};

struct OverlapTrack
{
    int id = 0;
    juce::String name;
    juce::Colour colour;
    double share = 0.0;
};

struct OverlapResult
{
    enum class Status { noSenders, stopped, noClock, waiting, quiet, separate, single, overlap };
    Status status = Status::noSenders;
    int connected = 0;
    int synced = 0;
    std::vector<OverlapTrack> tracks {};
};

class SenderReceiver
{
public:
    void publishMasterClock (const sender_link::Clock& clock) noexcept { masterClock.write (clock); }
    OverlapResult getOverlap (int group, const OverlapRegion&) const;

private:
    struct Remote
    {
        juce::File file;
        std::unique_ptr<juce::MemoryMappedFile> mapping;
        const sender_link::SharedHistory* history = nullptr;
    };

    struct Source;
    void discoverSenders (uint32_t now) const;
    static void accumulateOverlap (std::vector<Source>&, const sender_link::Clock&, const OverlapRegion&);
    static OverlapResult summarizeOverlap (const std::vector<Source>&);

    sender_link::PublishedClock masterClock;
    mutable std::vector<Remote> remotes;
    mutable std::optional<uint32_t> lastScan;
};
} // namespace aurafield
