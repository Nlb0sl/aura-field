#pragma once

#include "SenderLink.h"

namespace aurafield
{
class SenderPublisher
{
public:
    SenderPublisher();
    ~SenderPublisher();

    bool isReady() const noexcept { return history != nullptr; }
    void publishClock (const sender_link::Clock&) noexcept;
    void publishFrame (const sender_link::Clock&, int64_t endSample, const SpatialGrid&) noexcept;
    void setTrackProperties (const juce::AudioProcessor::TrackProperties&);

private:
    juce::File file;
    std::unique_ptr<juce::MemoryMappedFile> mapping;
    sender_link::SharedHistory* history = nullptr;
};
} // namespace aurafield
