#include "../Source/Engines/PhaseDistortion/PhaseDistortion.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    double energy = 0.0;
    double distortedEnergy = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const double phase = static_cast<double>(i) / 48000.0;
        const auto sine = core::pd::Oscillator::nextSample(phase, 110.0 / 48000.0, 0.5);
        const auto pd = core::pd::Oscillator::nextSample(phase, 110.0 / 48000.0, 0.2);
        assert(std::isfinite(sine) && std::isfinite(pd));
        energy += sine * sine;
        distortedEnergy += pd * pd;
    }
    assert(energy > 1000.0 && distortedEnergy > 1000.0);
    assert(core::pd::Oscillator::nextSample(0.0, 0.5, 0.5) == 0.0f);
    assert(core::pd::Oscillator::nextSample(0.0, 0.1, NAN) == 0.0f);
    const auto normal = core::pd::Oscillator::nextSample(0.25, 1e-8, 0.5);
    const auto shaped = core::pd::Oscillator::nextSample(0.25, 1e-8, 0.2);
    assert(std::abs(normal - shaped) > 0.5f);
    std::cout << "Phase distortion tests passed\n";
}
