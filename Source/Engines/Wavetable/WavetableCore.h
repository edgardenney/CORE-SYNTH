#pragma once

#include <array>
#include <cstddef>

namespace core::wavetable
{
// Construct once off the audio thread, then share as const with voices and UI.
class Bank final
{
public:
    static constexpr std::size_t tableSize = 2048;
    static constexpr std::size_t frameCount = 2;
    static constexpr std::size_t levelCount = 10;

    Bank();
    Bank(const Bank&) = delete;
    Bank& operator=(const Bank&) = delete;
    Bank(Bank&&) = delete;
    Bank& operator=(Bank&&) = delete;

    // Phase is in cycles, position is clamped to [0, 1], and increment is
    // cycles/sample. The UI can use this same lookup at the voice's increment.
    // Increments at or above Nyquist produce silence.
    float sample(double phase, float position, double increment) const noexcept;

private:
    using Table = std::array<float, tableSize>;
    using Levels = std::array<Table, levelCount>;
    std::array<Levels, frameCount> frames {};

    float readFrame(std::size_t frame, std::size_t level, double phase) const noexcept;
};

// Each voice owns its oscillator. The bank must outlive the oscillator.
class Oscillator final
{
public:
    explicit Oscillator(const Bank& bank, double sampleRate) noexcept;
    Oscillator(const Bank&&, double) = delete;
    void setSampleRate(double sampleRate) noexcept;
    void reset(double phase = 0.0) noexcept;
    double getPhase() const noexcept { return phase; }

    // Call once per sample for sample-accurate frequency and position changes.
    // Invalid/negative frequency, invalid rate, or frequency >= Nyquist mutes
    // and holds phase. Position changes never reset phase.
    float nextSample(double frequencyHz, float position) noexcept;

    // Overwrites count samples at constant frequency and position.
    void render(float* output, std::size_t count, double frequencyHz, float position) noexcept;

private:
    const Bank& bank;
    double sampleRate = 0.0;
    double phase = 0.0;
};
}
