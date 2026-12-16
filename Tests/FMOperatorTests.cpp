#include "../Source/Engines/FM/FMOperator.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    core::fm::Operator a, b;
    const core::fm::Operator::Parameters settings { 2.0, 3.5, 0.2 };
    double energy = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const auto x = a.nextSample(110.0, 48000.0, settings);
        const auto y = b.nextSample(110.0, 48000.0, settings);
        assert(std::isfinite(x));
        assert(x == y);
        energy += static_cast<double>(x) * x;
    }
    assert(energy > 1.0);
    assert(a.nextSample(24000.0, 48000.0, settings) == 0.0f);
    assert(a.nextSample(-1.0, 48000.0, settings) == 0.0f);

    a.reset();
    b.reset();
    for (int i = 0; i < 1024; ++i)
        assert(a.nextSample(220.0, 48000.0, { 1.5, 4.0, 0.1 })
               == b.nextSample(220.0, 48000.0, { 1.5, 4.0, 0.1 }));
    std::cout << "FM operator tests passed\n";
}
