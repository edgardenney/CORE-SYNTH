#pragma once

#include <array>
#include <complex>
#include <cstddef>

namespace core::spectral
{
class Processor final
{
public:
    static constexpr std::size_t fftSize = 1024;
    static constexpr std::size_t binCount = fftSize / 2 + 1;

    struct Parameters
    {
        bool freeze = false;
        float blur = 0.0f;
        float shiftSemitones = 0.0f;
        float mix = 1.0f;
    };

    Processor() noexcept = default;
    Processor(const Processor&) = delete;
    Processor& operator=(const Processor&) = delete;

    // Rejects non-finite updates and preserves the previous valid settings.
    // Finite values are clamped to blur [0,1], shift [-24,+24] and mix [0,1].
    bool setParameters(const Parameters& parameters) noexcept;
    Parameters getParameters() const noexcept { return currentParameters; }

    // Processes one fixed-size mono frame. Input and output may alias.
    // No allocation, locks, I/O or dynamic memory are used.
    // Freeze captures the current frame's magnitude spectrum on its rising edge;
    // phase continues to follow the incoming signal for a sustained, playable freeze.
    void processFrame(const float* input, float* output) noexcept;
    void reset() noexcept;
    bool hasFrozenSpectrum() const noexcept { return frozenValid; }

private:
    using Spectrum = std::array<std::complex<float>, fftSize>;
    using Magnitudes = std::array<float, binCount>;

    static void transform(Spectrum& data, bool inverse) noexcept;
    static float interpolate(const Magnitudes& values, float position) noexcept;
    static std::complex<float> interpolate(const Spectrum& values, float position) noexcept;

    Parameters currentParameters {};
    Spectrum spectrum {};
    std::array<float, fftSize> dryFrame {};
    Magnitudes magnitudes {};
    Magnitudes frozenMagnitudes {};
    Magnitudes blurredMagnitudes {};
    bool previousFreeze = false;
    bool frozenValid = false;
};
}
