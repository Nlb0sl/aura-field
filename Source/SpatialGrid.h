#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace aurafield
{
inline constexpr size_t frequencyBands = 4;
inline constexpr size_t stereoLanes = 5;
inline constexpr int spatialFftOrder = 11;
inline constexpr int spatialFftSize = 1 << spatialFftOrder;
inline constexpr int spatialHopSize = 512;
using SpatialGrid = std::array<std::array<float, stereoLanes>, frequencyBands>;

inline int spatialBand (float frequency) noexcept
{
    if (frequency >= 20.0f && frequency < 80.0f) return 0;
    if (frequency >= 150.0f && frequency < 500.0f) return 1;
    if (frequency >= 1000.0f && frequency < 4000.0f) return 2;
    if (frequency >= 6000.0f && frequency <= 16000.0f) return 3;
    return -1;
}

inline void addStereoPower (std::array<float, stereoLanes>& bins, float left, float right) noexcept
{
    const auto power = left + right;
    if (power <= 1e-8f)
        return;
    constexpr auto last = stereoLanes - 1;
    const auto position = std::clamp (right / power, 0.0f, 1.0f) * static_cast<float> (last);
    const auto lane = static_cast<size_t> (position);
    const auto fraction = position - static_cast<float> (lane);
    bins[lane] += 0.5f * power * (1.0f - fraction);
    bins[std::min (last, lane + 1)] += 0.5f * power * fraction;
}
} // namespace aurafield
