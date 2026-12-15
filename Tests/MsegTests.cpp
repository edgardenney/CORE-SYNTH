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
    return 0;
}
