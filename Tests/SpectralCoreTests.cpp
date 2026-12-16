#include "../Source/Engines/Spectral/SpectralCore.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

namespace
{
using core::spectral::Processor;
constexpr float sampleRate = 48000.0f;

std::array<float, Processor::fftSize> makeTone(float frequency, float phase = 0.0f)
{
    std::array<float, Processor::fftSize> frame {};
    for (std::size_t i = 0; i < frame.size(); ++i)
        frame[i] = 0.7f * std::sin(2.0f * 3.14159265358979323846f * frequency
                                  * static_cast<float>(i) / sampleRate + phase);
    return frame;
}

bool allFinite(const std::array<float, Processor::fftSize>& frame)
{
    for (const auto value : frame)
        if (!std::isfinite(value))
            return false;
    return true;
}

double energy(const std::array<float, Processor::fftSize>& frame)
{
    double result = 0.0;
    for (const auto value : frame)
        result += static_cast<double>(value) * value;
    return result;
}

int zeroCrossings(const std::array<float, Processor::fftSize>& frame)
{
    int count = 0;
    for (std::size_t i = 1; i < frame.size(); ++i)
        if ((frame[i - 1] < 0.0f) != (frame[i] < 0.0f))
            ++count;
    return count;
}
}

int main()
{
    Processor processor;
    std::array<float, Processor::fftSize> output {};

    // Mix at zero is a transparent, sample-exact bypass.
    const auto input = makeTone(750.0f);
    Processor::Parameters parameters;
    parameters.mix = 0.0f;
    assert(processor.setParameters(parameters));
    processor.processFrame(input.data(), output.data());
    for (std::size_t i = 0; i < input.size(); ++i)
        assert(std::abs(output[i] - input[i]) < 1.0e-6f);

    // A one-octave shift doubles the zero-crossing rate without cascading
    // through bins already rewritten by the same remapping pass.
    parameters.mix = 1.0f;
    parameters.shiftSemitones = 12.0f;
    parameters.blur = 0.0f;
    assert(processor.setParameters(parameters));
    processor.processFrame(input.data(), output.data());
    assert(allFinite(output));
    assert(energy(output) > 1.0);
    const auto shiftedCrossings = zeroCrossings(output);
    const auto originalCrossings = zeroCrossings(input);
    assert(shiftedCrossings > originalCrossings * 18 / 10
           && shiftedCrossings < originalCrossings * 22 / 10);

    // Combined shift and blur also produce finite, non-silent output.
    parameters.shiftSemitones = 7.0f;
    parameters.blur = 0.35f;
    assert(processor.setParameters(parameters));
    processor.processFrame(input.data(), output.data());
    assert(allFinite(output));
    assert(energy(output) > 1.0);

    // Freeze captures a spectrum once; subsequent frames retain that spectral
    // envelope while following the phase of the incoming signal.
    parameters.freeze = true;
    parameters.shiftSemitones = 0.0f;
    parameters.blur = 0.0f;
    assert(processor.setParameters(parameters));
    processor.processFrame(input.data(), output.data());
    assert(processor.hasFrozenSpectrum());

    const auto differentTone = makeTone(3000.0f, 0.37f);
    processor.processFrame(differentTone.data(), output.data());
    assert(allFinite(output));
    assert(energy(output) > 1.0);

    // Invalid settings are rejected without replacing the last good settings.
    const auto previous = processor.getParameters();
    parameters.blur = NAN;
    assert(!processor.setParameters(parameters));
    assert(processor.getParameters().blur == previous.blur);

    // Non-finite input is contained; reset clears the frozen state.
    auto invalidFrame = input;
    invalidFrame[17] = NAN;
    parameters = previous;
    assert(processor.setParameters(parameters));
    processor.processFrame(invalidFrame.data(), output.data());
    assert(allFinite(output));
    processor.reset();
    assert(!processor.hasFrozenSpectrum());

    std::cout << "CORE//SYNTH spectral core tests passed\n";
    return 0;
}
