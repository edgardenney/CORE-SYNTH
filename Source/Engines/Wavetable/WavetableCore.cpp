#include "WavetableCore.h"

#include <algorithm>
#include <cmath>

namespace core::wavetable
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr std::size_t maxHarmonics = 512;

double wrapPhase(double phase) noexcept
{
    if (!std::isfinite(phase))
        return 0.0;
    const auto wrapped = phase - std::floor(phase);
    return wrapped < 1.0 ? wrapped : 0.0;
}

float clampPosition(float position) noexcept
{
    return std::isfinite(position) ? std::clamp(position, 0.0f, 1.0f) : 0.0f;
}
}

Bank::Bank()
{
    // Analytic sine and additive saw frames, normalized with one fixed gain
    // across levels so switching bandwidth does not renormalize the sound.
    constexpr double sawGain = 0.5;
    for (std::size_t i = 0; i < tableSize; ++i)
    {
        const auto angle = twoPi * static_cast<double>(i) / static_cast<double>(tableSize);
        const auto fundamental = static_cast<float>(std::sin(angle) * sawGain);
        double saw = 0.0;
        std::size_t level = levelCount;
        for (std::size_t harmonic = 1; harmonic <= maxHarmonics; ++harmonic)
        {
            saw += std::sin(angle * static_cast<double>(harmonic)) / static_cast<double>(harmonic);
            if ((harmonic & (harmonic - 1)) == 0)
            {
                --level;
                frames[0][level][i] = fundamental;
                frames[1][level][i] = static_cast<float>(saw * sawGain);
            }
        }
    }
}

float Bank::readFrame(std::size_t frame, std::size_t level, double phase) const noexcept
{
    const auto index = wrapPhase(phase) * static_cast<double>(tableSize);
    const auto first = static_cast<std::size_t>(index) % tableSize;
    const auto second = (first + 1) % tableSize;
    const auto fraction = static_cast<float>(index - static_cast<double>(first));
    const auto& table = frames[frame][level];
    return table[first] + fraction * (table[second] - table[first]);
}

float Bank::sample(double phase, float position, double increment) const noexcept
{
    if (!std::isfinite(increment) || increment < 0.0 || increment >= 0.5)
        return 0.0f;

    // Each level contains 512, 256, ... 1 harmonics. Crossfade only when
    // the richer table's highest partial is below Nyquist.
    std::size_t level = 0;
    const auto harmonicLimit = increment > 0.0 ? 0.5 / increment : 1.0e300;
    std::size_t harmonics = maxHarmonics;
    while (level + 1 < levelCount && static_cast<double>(harmonics) >= harmonicLimit)
    {
        harmonics /= 2;
        ++level;
    }
    const auto morph = clampPosition(position);
    const auto frameSample = [this, phase, morph](std::size_t selectedLevel) noexcept
    {
        const auto a = readFrame(0, selectedLevel, phase);
        const auto b = readFrame(1, selectedLevel, phase);
        return a + morph * (b - a);
    };

    const auto rich = frameSample(level);
    if (level + 1 == levelCount)
        return rich;
    const auto blend = static_cast<float>(std::clamp(harmonicLimit / static_cast<double>(harmonics) - 1.0, 0.0, 1.0));
    const auto lean = frameSample(level + 1);
    return lean + blend * (rich - lean);
}

Oscillator::Oscillator(const Bank& source, double rate) noexcept : bank(source)
{
    setSampleRate(rate);
}

void Oscillator::setSampleRate(double rate) noexcept
{
    sampleRate = std::isfinite(rate) && rate > 0.0 ? rate : 0.0;
}

void Oscillator::reset(double newPhase) noexcept
{
    phase = wrapPhase(newPhase);
}

float Oscillator::nextSample(double frequencyHz, float position) noexcept
{
    if (sampleRate <= 0.0 || !std::isfinite(frequencyHz) || frequencyHz < 0.0)
        return 0.0f;
    const auto increment = frequencyHz / sampleRate;
    if (!std::isfinite(increment) || increment >= 0.5)
        return 0.0f;
    const auto result = bank.sample(phase, position, increment);
    phase += increment;
    if (phase >= 1.0)
        phase -= 1.0;
    return result;
}

void Oscillator::render(float* output, std::size_t count, double frequencyHz, float position) noexcept
{
    if (output == nullptr)
        return;
    for (std::size_t i = 0; i < count; ++i)
        output[i] = nextSample(frequencyHz, position);
}
}
