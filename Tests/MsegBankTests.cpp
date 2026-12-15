#include "../Source/Modulation/MsegBank.h"

#include <array>
#include <cassert>
#include <cmath>

int main()
{
    core::modulation::MsegBank<4> bank;
    assert(bank.prepare(48000.0));

    using Mseg = core::modulation::Mseg;
    const std::array<Mseg::Point, 2> rising {{
        { 0.0, -1.0, Mseg::Curve::linear },
        { 1.0, 1.0, Mseg::Curve::linear }
    }};
    const std::array<Mseg::Point, 3> peaked {{
        { 0.0, 0.0, Mseg::Curve::linear },
        { 0.25, 1.0, Mseg::Curve::smooth },
        { 1.0, 0.0, Mseg::Curve::linear }
    }};

    assert(bank.tryLane(0) != nullptr);
    assert(bank.tryLane(3) != nullptr);
    assert(bank.tryLane(4) == nullptr);
    assert(!bank.trigger(4));
    assert(!bank.stop(4));
    assert(bank.processLane(4) == 0.0);

    for (std::size_t i = 0; i < 4; ++i)
        assert(bank.lane(i).setDuration(0.1));
    assert(bank.lane(0).setShape(rising.data(), rising.size()) == Mseg::ShapeStatus::valid);
    assert(bank.lane(1).setShape(peaked.data(), peaked.size()) == Mseg::ShapeStatus::valid);
    assert(bank.lane(2).setShape(rising.data(), rising.size()) == Mseg::ShapeStatus::valid);
    assert(bank.lane(3).setShape(peaked.data(), peaked.size()) == Mseg::ShapeStatus::valid);
    assert(bank.lane(2).setLooping(true));

    assert(bank.stop(1));
    assert(!bank.lane(1).isActive());
    assert(bank.trigger(1));
    bank.triggerAll();
    for (int sample = 0; sample < 4800; ++sample)
    {
        const auto values = bank.process();
        for (const auto value : values)
            assert(std::isfinite(value));
        assert(bank.lane(2).isActive());
    }

    assert(!bank.lane(0).isActive());
    assert(!bank.lane(1).isActive());
    assert(!bank.lane(3).isActive());
    assert(bank.lane(2).isActive());
    bank.stopAll();
    for (std::size_t i = 0; i < 4; ++i)
        assert(!bank.lane(i).isActive());

    // Lanes own independent state: configuring or retriggering one lane must
    // not reset the phase of another lane.
    assert(bank.lane(0).setDuration(0.1));
    assert(bank.lane(1).setDuration(0.1));
    assert(bank.lane(0).setShape(rising.data(), rising.size()) == Mseg::ShapeStatus::valid);
    assert(bank.lane(1).setShape(rising.data(), rising.size()) == Mseg::ShapeStatus::valid);
    assert(bank.trigger(0));
    for (int i = 0; i < 1200; ++i)
        (void) bank.processLane(0);
    const auto lane0Phase = bank.lane(0).getPhase();
    assert(lane0Phase > 0.2 && lane0Phase < 0.3);
    assert(bank.trigger(1));
    assert(bank.lane(1).getPhase() == 0.0);
    assert(bank.lane(0).getPhase() == lane0Phase);
    return 0;
}
