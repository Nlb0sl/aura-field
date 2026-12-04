#include "SenderReceiver.h"
#include <algorithm>

namespace aurafield
{
using namespace sender_link;

namespace
{
using Status = OverlapResult::Status;
constexpr uint32_t discoveryIntervalMs = 200;
constexpr uint32_t connectionTimeoutMs = 10000;
constexpr uint32_t callbackTimeoutMs = 750;
constexpr double overlapWindowSeconds = 0.24;
constexpr float absoluteFloor = 0.000001f;
constexpr float relativeFloor = 0.0631f; // -12 dB in power

OverlapTrack readTrack (const SharedHistory& history)
{
    OverlapTrack track { history.id, "Sender " + juce::String (history.id), {}, 0.0 };
    std::array<char, trackNameBytes> bytes {};
    const auto before = history.metadataSequence.load();
    if ((before & 1u) != 0)
        return track;

    const auto colour = history.colour.load();
    for (size_t i = 0; i + 1 < bytes.size(); ++i)
        bytes[i] = static_cast<char> (history.name[i].load());
    if (history.metadataSequence.load() == before)
    {
        if (bytes.front() != 0)
            track.name = juce::String::fromUTF8 (bytes.data());
        track.colour = juce::Colour (colour);
    }
    return track;
}
} // namespace

struct SenderReceiver::Source
{
    const SharedHistory* history;
    Clock clock;
    bool current;
    LanePowers powers {};
    bool synced = false;
    double energy = 0.0;
    double sharedEnergy = 0.0;
};

void SenderReceiver::discoverSenders (uint32_t now) const
{
    if (lastScan && now - *lastScan < discoveryIntervalMs)
        return;
    lastScan = now;

    auto old = std::move (remotes);
    remotes.clear();
    for (const auto& file : directory().findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles,
                                                        false, "*.sender"))
    {
        if (file.getSize() != static_cast<int64_t> (sizeof (SharedHistory)))
            continue;

        const auto existing = std::find_if (old.begin(), old.end(), [&file] (const auto& remote) { return remote.file == file; });
        if (existing != old.end())
        {
            if (existing->history->version.load() == version)
                remotes.push_back (std::move (*existing));
            continue;
        }

        auto mapping = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readOnly);
        if (mapping->getSize() != sizeof (SharedHistory) || mapping->getData() == nullptr)
            continue;
        const auto* history = static_cast<const SharedHistory*> (mapping->getData());
        if (history->version.load() == version)
            remotes.push_back ({ file, std::move (mapping), history });
    }
}

OverlapResult SenderReceiver::getOverlap (int group, const OverlapRegion& region) const
{
    if (region.band >= frequencyBands || region.firstLane > region.lastLane || region.lastLane >= stereoLanes)
        return {};

    discoverSenders (juce::Time::getMillisecondCounter());
    std::vector<Source> sources;
    for (const auto& remote : remotes)
    {
        if (remote.history->version.load() != version)
            continue;

        if (const auto clock = remote.history->clock.read(); clock && clock->group == group)
        {
            const auto age = juce::Time::getMillisecondCounter() - clock->lastCallback;
            if (age < connectionTimeoutMs)
                sources.push_back ({ remote.history, *clock, clock->state == ClockState::running && age < callbackTimeoutMs });
        }
    }

    const auto connected = static_cast<int> (sources.size());
    if (sources.empty())
        return {};

    const auto master = masterClock.read();
    if (! master || master->state == ClockState::noClock)
        return { Status::noClock, connected };
    if (master->state == ClockState::stopped
        || juce::Time::getMillisecondCounter() - master->lastCallback >= callbackTimeoutMs)
        return { Status::stopped, connected };
    if (master->group != group || master->rate <= 0)
        return { Status::waiting, connected };

    accumulateOverlap (sources, *master, region);
    return summarizeOverlap (sources);
}

void SenderReceiver::accumulateOverlap (std::vector<Source>& sources, const Clock& master, const OverlapRegion& region)
{
    const auto end = master.end - (master.end % spatialHopSize + spatialHopSize) % spatialHopSize;
    const auto first = std::max (master.epochStart + spatialFftSize,
                                 end - static_cast<int64_t> (master.rate * overlapWindowSeconds));
    for (auto sample = end; sample >= first; sample -= spatialHopSize)
    {
        for (auto& source : sources)
        {
            source.powers.fill (0.0f);
            const auto& clock = source.clock;
            if (! source.current || clock.rate != master.rate
                || sample - clock.epochStart < spatialFftSize || sample > clock.end)
                continue;

            const auto& slot = source.history->slots[slotIndex (sample)];
            if (LanePowers powers {}; slot.read (clock, sample, region.band, powers))
            {
                source.powers = powers;
                source.synced = true;
            }
        }

        for (size_t lane = region.firstLane; lane <= region.lastLane; ++lane)
        {
            float strongest = 0.0f;
            for (const auto& source : sources)
                strongest = std::max (strongest, source.powers[lane]);

            const auto threshold = std::max (absoluteFloor, strongest * relativeFloor);
            size_t count = 0;
            for (auto& source : sources)
            {
                if (source.powers[lane] >= threshold)
                {
                    source.energy += source.powers[lane];
                    ++count;
                }
            }
            if (count >= 2)
                for (auto& source : sources)
                    if (source.powers[lane] >= threshold)
                        source.sharedEnergy += source.powers[lane];
        }
    }
}

OverlapResult SenderReceiver::summarizeOverlap (const std::vector<Source>& sources)
{
    OverlapResult result { Status::waiting, static_cast<int> (sources.size()) };
    const Source* active = nullptr;
    int activeCount = 0;
    double sharedTotal = 0.0;
    for (const auto& source : sources)
    {
        if (source.synced)
            ++result.synced;
        if (source.energy > 0.0)
        {
            ++activeCount;
            active = &source;
        }
        sharedTotal += source.sharedEnergy;
    }
    if (result.synced == 0)
        return result;

    if (sharedTotal > 0.0)
    {
        result.status = Status::overlap;
        for (const auto& source : sources)
        {
            if (source.sharedEnergy > 0.0)
            {
                auto track = readTrack (*source.history);
                track.share = source.sharedEnergy / sharedTotal;
                result.tracks.push_back (std::move (track));
            }
        }
        std::stable_sort (result.tracks.begin(), result.tracks.end(), [] (const auto& a, const auto& b)
        {
            return a.share > b.share;
        });
    }
    else if (activeCount == 1)
    {
        result.status = Status::single;
        result.tracks.push_back (readTrack (*active->history));
    }
    else
    {
        result.status = activeCount > 1 ? Status::separate : Status::quiet;
    }
    return result;
}
} // namespace aurafield
