#include "../Source/Modulation/Mseg.h"

#include <array>
#include <cassert>
#include <cmath>
#include <limits>

using core::modulation::Mseg;

int main()
{
    Mseg mseg;
    assert(mseg.prepare(48000.0));
    assert(!mseg.prepare(0.0));
    assert(mseg.prepare(48000.0));
    assert(mseg.setDuration(0.01));
    assert(!mseg.setDuration(std::numeric_limits<double>::quiet_NaN()));
    assert(mseg.setDuration(0.0)); // Clamp to the documented minimum.
    assert(mseg.setDuration(0.01));

    const std::array<Mseg::Point, 3> shape {{
        { 0.0, -1.0, Mseg::Curve::linear },
        { 0.5, 1.0, Mseg::Curve::smooth },
        { 1.0, 0.0, Mseg::Curve::linear }
    }};
    assert(mseg.setShape(shape.data(), shape.size()) == Mseg::ShapeStatus::valid);
    assert(mseg.getPointCount() == 3);

    mseg.trigger();
    assert(mseg.isActive());
    assert(std::abs(mseg.process() - (-1.0)) < 1.0e-9);
    for (int i = 0; i < 240; ++i)
        (void) mseg.process();
    const auto midpoint = mseg.process();
    assert(std::isfinite(midpoint));
    assert(midpoint > 0.9);

    for (int i = 0; i < 300; ++i)
        (void) mseg.process();
    assert(!mseg.isActive());
    assert(std::abs(mseg.process()) < 1.0e-9);

    auto invalid = shape;
    invalid[1].position = std::numeric_limits<double>::quiet_NaN();
    assert(mseg.setShape(invalid.data(), invalid.size()) == Mseg::ShapeStatus::invalidPoint);
    invalid = shape;
    invalid[1].position = 0.0;
    assert(mseg.setShape(invalid.data(), invalid.size()) == Mseg::ShapeStatus::invalidOrder);
    invalid = shape;
    invalid[0].position = 0.01;
    assert(mseg.setShape(invalid.data(), invalid.size()) == Mseg::ShapeStatus::invalidEndpoints);
    invalid = shape;
    invalid[2].position = 0.99;
    assert(mseg.setShape(invalid.data(), invalid.size()) == Mseg::ShapeStatus::invalidEndpoints);

    assert(mseg.setShape(shape.data(), shape.size()) == Mseg::ShapeStatus::valid);
    assert(mseg.setLooping(true));
    mseg.trigger();
    for (int i = 0; i < 500; ++i)
    {
        const auto value = mseg.process();
        assert(std::isfinite(value));
        assert(mseg.isActive());
    }

    mseg.stop();
    assert(!mseg.isActive());
    assert(mseg.process() == 0.0);

    // Sustain-loop must hold inside the selected segment while the gate is
    // held, then continue to the envelope end after note-off.
    const std::array<Mseg::Point, 4> loopShape {{
        { 0.0, 0.0, Mseg::Curve::linear },
        { 0.25, 1.0, Mseg::Curve::smooth },
        { 0.5, 0.25, Mseg::Curve::linear },
        { 1.0, 0.0, Mseg::Curve::linear }
    }};
    assert(mseg.setShape(loopShape.data(), loopShape.size()) == Mseg::ShapeStatus::valid);
    assert(!mseg.setSustainLoop(2, 1));
    assert(!mseg.setSustainLoop(0, 4));
    assert(mseg.setSustainLoop(1, 2));
    assert(mseg.setDuration(0.1));
    mseg.trigger();
    // Reach the sustain-loop end once before checking that the phase is held.
    for (int i = 0; i < 25000; ++i)
        (void) mseg.process();
    for (int i = 0; i < 5000; ++i)
    {
        (void) mseg.process();
        assert(mseg.isActive());
        assert(mseg.getPhase() >= 0.25 && mseg.getPhase() < 0.501);
    }
    assert(mseg.isGateHeld());
    mseg.noteOff();
    assert(!mseg.isGateHeld());
    for (int i = 0; i < 10000 && mseg.isActive(); ++i)
        (void) mseg.process();
    assert(!mseg.isActive());
    assert(std::abs(mseg.process()) < 1.0e-9);

    // Replacing a shape must not retain sustain-loop positions from the old
    // point layout. The new shape should run through its full duration.
    const std::array<Mseg::Point, 2> risingShape {{
        { 0.0, -1.0, Mseg::Curve::linear },
        { 1.0, 1.0, Mseg::Curve::linear }
    }};
    assert(mseg.setShape(risingShape.data(), risingShape.size()) == Mseg::ShapeStatus::valid);
    assert(!mseg.isGateHeld());
    assert(mseg.setDuration(0.1));
    mseg.trigger();
    for (int i = 0; i < 30000; ++i)
        (void) mseg.process();
    assert(mseg.getPhase() > 0.6);
    return 0;
}
