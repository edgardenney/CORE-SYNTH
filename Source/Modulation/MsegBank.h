#pragma once

#include "Mseg.h"
#include <array>
#include <cstddef>

namespace core::modulation
{
// Fixed-capacity collection of independent MSEG lanes.
// Configuration is expected off the audio thread or while the owning voice is
// inactive. process() is allocation-free and advances every lane once.
template <std::size_t LaneCount>
class MsegBank final
{
public:
    static_assert(LaneCount > 0, "MSEG bank must contain at least one lane");

    bool prepare(double sampleRate) noexcept
    {
        bool success = true;
        for (auto& lane : lanes)
            success = lane.prepare(sampleRate) && success;
        return success;
    }

    Mseg& lane(std::size_t index) noexcept { return lanes[index < LaneCount ? index : 0]; }
    const Mseg& lane(std::size_t index) const noexcept { return lanes[index < LaneCount ? index : 0]; }

    void triggerAll() noexcept
    {
        for (auto& item : lanes)
            item.trigger();
    }

    void stopAll() noexcept
    {
        for (auto& item : lanes)
            item.stop();
    }

    std::array<double, LaneCount> process() noexcept
    {
        std::array<double, LaneCount> values {};
        for (std::size_t i = 0; i < LaneCount; ++i)
            values[i] = lanes[i].process();
        return values;
    }

private:
    std::array<Mseg, LaneCount> lanes {};
};
}
