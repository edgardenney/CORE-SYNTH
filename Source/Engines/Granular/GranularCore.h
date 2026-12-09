#pragma once

#include "../Sample/SampleCore.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace core::granular
{
// One Player belongs to one voice/oscillator pair. It owns a reference to
// immutable sample data; construct and destroy it away from the audio thread.
// Processing state is single-thread-owned: serialize noteOn/noteOff/reset,
// process, and getStats calls on the owning audio thread.
class Player final
{
public:
    static constexpr std::size_t maxGrains = 32;
    static constexpr std::size_t windowTableSize = 2048;
    static constexpr double minOutputSampleRate = 8000.0;
    static constexpr double maxOutputSampleRate = 384000.0;
    static constexpr double minGrainSizeMs = 2.0;
    static constexpr double maxGrainSizeMs = 500.0;
    static constexpr double maxDensityHz = 200.0;
    static constexpr double maxPitchSemitones = 48.0;

    enum class Error
    {
        none,
        missingSample,
        invalidSample,
        unsupportedOutputSampleRate
    };

    enum class ParameterStatus
    {
        valid,
        // The finite update was accepted after clamping to the documented range.
        clamped,
        // The entire update was rejected; the last accepted parameters remain active.
        invalidNonFinite
    };

    struct Parameters
    {
        // Position is the normalized start position for new grains. With loop
        // off, reads outside the file hold the nearest end frame until the
        // grain's Hann window ends; position 1 selects the final frame.
        double position = 0.0;
        // Existing grains keep their duration; this controls new grains.
        double grainSizeMs = 100.0;
        // Zero launches only the initial note-on grain.
        double densityHz = 20.0;
        // Pitch affects active and newly launched grains.
        double pitchSemitones = 0.0;
        // Symmetric random offset as a fraction of the full sample length.
        // Jitter wraps with loop on and clamps to the file with loop off.
        double positionJitter = 0.0;
        // Looping wraps interpolation taps across the complete source file.
        bool loop = false;
        bool reverse = false;
    };

    struct Stats
    {
        std::size_t activeGrains = 0;
        // When the fixed pool is full, new launches are dropped (no stealing).
        std::uint64_t droppedGrainLaunches = 0;
    };

    explicit Player(std::shared_ptr<const core::sample::SampleData> sample,
                    double outputSampleRate) noexcept;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;

    bool isReady() const noexcept { return error == Error::none; }
    Error getError() const noexcept { return error; }
    ParameterStatus getParameterStatus() const noexcept { return parameterStatus; }
    Parameters getParameters() const noexcept { return currentParameters; }

    // Accepts a complete parameter set atomically. Non-finite controls reject
    // the whole update and preserve the previous valid values. Finite values
    // outside documented ranges are clamped and reported as clamped.
    bool setParameters(const Parameters& parameters) noexcept;

    // Starts a repeatable note: clears all grains and counters, seeds the
    // private PRNG, then launches one grain immediately. Returns false if the
    // sample or output rate failed validation. Mono input is duplicated to
    // stereo; stereo input channels remain independent.
    bool noteOn(const Parameters& parameters, std::uint32_t seed = 0x6D2B79F5u) noexcept;

    // Stops scheduling. Already-running grains finish their Hann windows.
    void noteOff() noexcept { noteIsActive = false; }

    // Clears all grains and scheduling state. This does not release the sample.
    void reset(std::uint32_t seed = 0x6D2B79F5u) noexcept;

    // Render one stereo frame. No allocation, locking, or sample ownership
    // changes occur here. A rejected non-finite input leaves the last accepted
    // parameter set active and exposes invalidNonFinite through status.
    core::sample::StereoSample process(const Parameters& parameters) noexcept;

    Stats getStats() const noexcept { return { activeGrainCount, droppedLaunches }; }

private:
    struct Grain
    {
        double sourcePosition = 0.0;
        std::uint32_t age = 0;
        std::uint32_t length = 0;
        bool loop = false;
        bool reverse = false;
        bool active = false;
    };

    static std::uint32_t nextRandom(std::uint32_t& state) noexcept;
    static double wrapPosition(double position, double length) noexcept;

    bool launchGrain(const Parameters& parameters) noexcept;
    float readSample(int channel, double position, bool loop) const noexcept;
    float readWindow(std::uint32_t age, std::uint32_t length) const noexcept;

    // The shared pointer pins the immutable data for this Player's lifetime.
    // Do not destroy or replace the Player on the audio thread.
    std::shared_ptr<const core::sample::SampleData> sample;
    double outputRate = 0.0;
    Error error = Error::missingSample;
    Parameters currentParameters {};
    ParameterStatus parameterStatus = ParameterStatus::valid;
    std::array<Grain, maxGrains> grains {};
    std::array<float, windowTableSize> hannWindow {};
    std::size_t activeGrainCount = 0;
    std::uint64_t droppedLaunches = 0;
    std::uint32_t randomState = 0x6D2B79F5u;
    double densityPhase = 0.0;
    bool noteIsActive = false;
};
}
