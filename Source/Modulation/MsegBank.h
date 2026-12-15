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

    // Checked access avoids silently routing an invalid lane index to lane 0.
    Mseg* tryLane(std::size_t index) noexcept
    {
        return index < LaneCount ? &lanes[index] : nullptr;
    }

    const Mseg* tryLane(std::size_t index) const noexcept
    {
        return index < LaneCount ? &lanes[index] : nullptr;
    }

    // Convenience access for statically validated indices. Out-of-range
    // access returns lane 0 for compatibility; prefer tryLane for user input.
    Mseg& lane(std::size_t index) noexcept { return lanes[index < LaneCount ? index : 0]; }
    const Mseg& lane(std::size_t index) const noexcept { return lanes[index < LaneCount ? index : 0]; }

    bool trigger(std::size_t index) noexcept
    {
        if (auto* selected = tryLane(index))
        {
            selected->trigger();
            return true;
        }
        return false;
    }

    bool stop(std::size_t index) noexcept
    {
        if (auto* selected = tryLane(index))
        {
            selected->stop();
            return true;
        }
        return false;
    }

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

    double processLane(std::size_t index) noexcept
    {
        if (auto* selected = tryLane(index))
            return selected->process();
        return 0.0;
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
