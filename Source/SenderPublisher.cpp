#include "SenderPublisher.h"
#include <cstring>
#include <new>

namespace aurafield
{
using namespace sender_link;

SenderPublisher::SenderPublisher()
{
    const auto folder = directory();
    if (folder.createDirectory().failed())
        return;

    file = folder.getChildFile (juce::Uuid().toString() + ".sender");
    {
        juce::FileOutputStream output (file);
        if (! output.openedOk() || ! output.writeRepeatedByte (0, sizeof (SharedHistory)))
            return;
        output.flush();
    }

    mapping = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readWrite);
    if (mapping->getSize() != sizeof (SharedHistory) || mapping->getData() == nullptr)
        return;

    history = new (mapping->getData()) SharedHistory {};
    history->id = juce::Random::getSystemRandom().nextInt (900000) + 100000;
    for (auto& character : history->name)
        character.store (0);

    Clock initialClock;
    initialClock.stop();
    publishClock (initialClock);
    history->version.store (version);
}

SenderPublisher::~SenderPublisher()
{
    if (history != nullptr)
        history->version.store (0);
    mapping.reset();
    if (file != juce::File())
        file.deleteFile();
}

void SenderPublisher::publishClock (const Clock& clock) noexcept
{
    if (history != nullptr)
        history->clock.write (clock);
}

void SenderPublisher::publishFrame (const Clock& clock, int64_t endSample, const SpatialGrid& power) noexcept
{
    if (history != nullptr && clock.state == ClockState::running
        && endSample - clock.epochStart >= spatialFftSize && endSample % spatialHopSize == 0)
        history->slots[slotIndex (endSample)].write (clock, endSample, power);
}

void SenderPublisher::setTrackProperties (const juce::AudioProcessor::TrackProperties& properties)
{
    if (history == nullptr)
        return;

    // At most 31 Unicode code points fit in the fixed-size UTF-8 field.
    const auto name = properties.name.substring (0, 31);
    const auto* utf8 = name.toRawUTF8();
    const auto length = std::strlen (utf8);
    ++history->metadataSequence;
    history->colour.store (properties.colour.getARGB());
    for (size_t i = 0; i < trackNameBytes; ++i)
        history->name[i].store (i < length ? static_cast<unsigned char> (utf8[i]) : 0);
    ++history->metadataSequence;
}
} // namespace aurafield
