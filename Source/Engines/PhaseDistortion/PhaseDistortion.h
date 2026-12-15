#pragma once

namespace core::pd
{
class Oscillator final
{
public:
    // phase and phaseIncrement are normalized to the host sample rate.
    // Four internal evaluations reduce high-frequency folding; this is not
    // claimed to be a perfect band-limited oscillator.
    static float nextSample(double phase, double phaseIncrement, double shape) noexcept;
};
}
