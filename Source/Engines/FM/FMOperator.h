#pragma once

namespace core::fm
{
// Allocation-free two-operator FM voice. One instance belongs to one
// oscillator/unison voice and is processed only by its owning audio thread.
class Operator final
{
public:
    struct Parameters
    {
        double ratio = 2.0;
        double index = 2.0;
        double feedback = 0.0;
    };

    void reset(double carrierPhase = 0.0, double modulatorPhase = 0.0) noexcept;
    float nextSample(double carrierHz, double sampleRate,
                     const Parameters& parameters) noexcept;

private:
    double carrierPhase = 0.0;
    double modulatorPhase = 0.0;
    double previousModulator = 0.0;
};
}
