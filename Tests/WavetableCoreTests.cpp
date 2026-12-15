#include "../Source/Engines/Wavetable/WavetableCore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
using core::wavetable::Bank;
using core::wavetable::Oscillator;
constexpr double pi = 3.14159265358979323846;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance = 1.0e-6)
{
    return std::abs(a - b) <= tolerance;
}

void testFramesAndWrap(const Bank& bank)
{
    double difference = 0.0;
    for (int i = 0; i < 2048; ++i)
    {
        const auto phase = static_cast<double>(i) / 2048.0;
        const auto a = bank.sample(phase, 0.0f, 0.001);
        const auto b = bank.sample(phase, 1.0f, 0.001);
        difference += std::abs(a - b);
        require(near(bank.sample(phase, 0.25f, 0.001), a * 0.75 + b * 0.25), "Frame morph is not linear");
        require(near(bank.sample(phase + 2.0, 0.4f, 0.001),
                     bank.sample(phase - 1.0, 0.4f, 0.001)), "Cycle wrap failed");
    }
    require(difference / 2048.0 > 0.1, "Frames are not meaningfully different");
    require(near(bank.sample(-1.0e-320, 1.0f, 0.001), bank.sample(0.0, 1.0f, 0.001)),
            "Tiny negative phase must wrap safely");
    require(near(bank.sample(0.71, -3.0f, 0.001), bank.sample(0.71, 0.0f, 0.001)), "Low position clamp");
    require(near(bank.sample(0.71, 3.0f, 0.001), bank.sample(0.71, 1.0f, 0.001)), "High position clamp");
    require(near(bank.sample(1.0 - 1.0e-9, 1.0f, 0.001), bank.sample(0.0, 1.0f, 0.001), 1.0e-5),
            "Interpolation across end of cycle failed");
    for (int harmonic = 2; harmonic <= 512; harmonic *= 2)
    {
        const auto boundary = 0.5 / harmonic;
        require(near(bank.sample(0.13, 1.0f, boundary * (1.0 - 1.0e-8)),
                     bank.sample(0.13, 1.0f, boundary * (1.0 + 1.0e-8)), 1.0e-5),
                "Mip transition is discontinuous");
    }
    std::cout << "Mean frame difference: " << difference / 2048.0 << '\n';
}

void testPitchAndPhase(const Bank& bank)
{
    Oscillator oscillator(bank, 48000.0);
    for (int i = 0; i < 48000; ++i)
    {
        const auto phase = oscillator.getPhase();
        const auto position = static_cast<float>(i % 101) / 100.0f;
        require(near(oscillator.nextSample(440.0, position), bank.sample(phase, position, 440.0 / 48000.0)),
                "Voice and UI bank lookup disagree");
    }
    require(near(oscillator.getPhase(), 0.0, 1.0e-9) || near(oscillator.getPhase(), 1.0, 1.0e-9),
            "Pitch phase accumulation incorrect");

    oscillator.reset(0.125);
    oscillator.nextSample(1000.0, 0.0f);
    const auto phase = oscillator.getPhase();
    oscillator.nextSample(1000.0, 1.0f);
    require(near(oscillator.getPhase(), phase + 1000.0 / 48000.0, 1.0e-12),
            "Position change interrupted phase");

    Oscillator block(bank, 48000.0), sample(bank, 48000.0);
    std::array<float, 257> buffer {};
    block.render(buffer.data(), buffer.size(), 731.0, 0.4f);
    for (auto value : buffer)
        require(near(value, sample.nextSample(731.0, 0.4f)), "Block and sample renders differ");
}

void testBoundaries(const Bank& bank)
{
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto inf = std::numeric_limits<double>::infinity();
    Oscillator oscillator(bank, 48000.0);
    oscillator.reset(0.123);
    for (const auto frequency : {-1.0, nan, inf, 24000.0, 1.0e300})
    {
        require(oscillator.nextSample(frequency, 1.0f) == 0.0f, "Invalid/high frequency not muted");
        require(near(oscillator.getPhase(), 0.123), "Muted frequency advanced phase");
    }
    oscillator.setSampleRate(0.0);
    require(oscillator.nextSample(440.0, 0.5f) == 0.0f, "Invalid sample rate not muted");
    oscillator.setSampleRate(nan);
    require(oscillator.nextSample(440.0, 0.5f) == 0.0f, "NaN sample rate not muted");
    oscillator.setSampleRate(192000.0);
    for (int i = 0; i < 30000; ++i)
    {
        const auto frequency = 0.001 + (i % 95999);
        const auto position = static_cast<float>(i % 150) / 100.0f;
        const auto output = oscillator.nextSample(frequency, position);
        require(std::isfinite(output) && std::abs(output) <= 1.1f, "Unstable output");
    }
    require(std::isfinite(bank.sample(inf, std::numeric_limits<float>::quiet_NaN(), 0.0)),
            "Invalid display inputs produced non-finite output");
    require(bank.sample(0.2, 1.0f, nan) == 0.0f, "Invalid increment not muted");
    oscillator.render(nullptr, 20, 440.0, 0.5f);
}

// Coherent DFT: discard the valid fundamental and second/third harmonic;
// all remaining non-DC bins measure folded partials and interpolation images.
constexpr int fftSize = 4096;
constexpr int fundamentalBin = 641;

double aliasRms(const std::array<float, fftSize>& signal)
{
    double power = 0.0;
    for (int bin = 1; bin <= fftSize / 2; ++bin)
    {
        if (bin == fundamentalBin || bin == fundamentalBin * 2 || bin == fundamentalBin * 3)
            continue;
        double re = 0.0, im = 0.0;
        for (int i = 0; i < fftSize; ++i)
        {
            const auto angle = 2.0 * pi * bin * i / fftSize;
            re += signal[static_cast<std::size_t>(i)] * std::cos(angle);
            im -= signal[static_cast<std::size_t>(i)] * std::sin(angle);
        }
        power += (re * re + im * im) * (bin == fftSize / 2 ? 1.0 : 2.0)
                 / (static_cast<double>(fftSize) * fftSize);
    }
    return std::sqrt(power);
}

void testAliasing(const Bank& bank)
{
    constexpr double increment = static_cast<double>(fundamentalBin) / fftSize;
    std::array<float, fftSize> filtered {}, unfiltered {};
    for (int i = 0; i < fftSize; ++i)
    {
        const auto phase = std::fmod(i * increment, 1.0);
        filtered[static_cast<std::size_t>(i)] = bank.sample(phase, 1.0f, increment);
        unfiltered[static_cast<std::size_t>(i)] = bank.sample(phase, 1.0f, 0.0);
    }
    const auto filteredAlias = aliasRms(filtered);
    const auto unfilteredAlias = aliasRms(unfiltered);
    require(unfilteredAlias > 0.02, "Alias reference too weak");
    require(filteredAlias < unfilteredAlias * 0.05, "Mip tables did not suppress aliases");
    std::cout << "Alias RMS filtered: " << filteredAlias << ", unfiltered: " << unfilteredAlias
              << ", reduction: " << 20.0 * std::log10(unfilteredAlias / filteredAlias) << " dB\n";
}
}

int main()
{
    try
    {
        const Bank bank;
        testFramesAndWrap(bank);
        testPitchAndPhase(bank);
        testBoundaries(bank);
        testAliasing(bank);
        std::cout << "Wavetable core tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "Wavetable core test failed: " << error.what() << '\n';
        return 1;
    }
}
