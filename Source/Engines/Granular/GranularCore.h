#pragma once

#include "../Sample/SampleCore.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace core::granular
{
// One Player belongs to one voice/oscillator pair. Processing state is
// single-thread-owned: serialize prepare/noteOn/noteOff/reset/process/getStats
// calls on the owning audio thread. It never retains a sample pointer; callers
// must pin the immutable sample for each process call and through that call.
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
        notPrepared,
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

    Player() noexcept;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;

    bool isReady() const noexcept { return error == Error::none; }
    Error getError() const noexcept { return error; }
    bool prepare(double outputSampleRate) noexcept;
    ParameterStatus getParameterStatus() const noexcept { return parameterStatus; }
    Parameters getParameters() const noexcept { return currentParameters; }

    // Accepts a complete parameter set atomically. Non-finite controls reject
    // the whole update and preserve the previous valid values. Finite values
    // outside documented ranges are clamped and reported as clamped.
    bool setParameters(const Parameters& parameters) noexcept;

    // Starts a repeatable note: clears all grains and counters, seeds the
    // private PRNG, and schedules one immediate grain on the next process call.
    // Returns false if preparation or parameter validation failed.
    bool noteOn(const Parameters& parameters, std::uint32_t seed = 0x6D2B79F5u) noexcept;

    // Stops scheduling. Already-running grains finish their Hann windows.
    void noteOff() noexcept { noteIsActive = false; initialLaunchPending = false; }

    // Clears all grains and scheduling state. This does not release the sample.
    void reset(std::uint32_t seed = 0x6D2B79F5u) noexcept;

    // Render one stereo frame from a caller-pinned immutable sample. Mono input
    // is duplicated; stereo channels remain independent. No allocation,
    // locking, or asset ownership changes occur here. A rejected non-finite
    // input leaves the last accepted parameters active and reports status.
    core::sample::StereoSample process(const core::sample::SampleData& sample,
                                       const Parameters& parameters) noexcept;

    Stats getStats() const noexcept { return { activeGrainCount, droppedLaunches }; }

private:
    struct Grain
    {
        double sourcePosition = 0.0;
        double wrapOffset = 0.0;
        double windowScale = 0.0;
        std::size_t wrapLength = 0;
        std::uint32_t age = 0;
        std::uint32_t length = 0;
        bool loop = false;
        bool reverse = false;
        bool active = false;
    };

    static std::uint32_t nextRandom(std::uint32_t& state) noexcept;
    static double wrapPosition(double position, double length) noexcept;

    bool launchGrain(const core::sample::SampleData& sample,
                     const Parameters& parameters) noexcept;
    core::sample::StereoSample readSample(const float* left, const float* right,
                                          std::size_t frames, Grain& grain) const noexcept;
    float readWindow(std::uint32_t age, double scale) const noexcept;

    double outputRate = 0.0;
    Error error = Error::notPrepared;
    Parameters currentParameters {};
    Parameters initialLaunchParameters {};
    ParameterStatus parameterStatus = ParameterStatus::valid;
    std::array<Grain, maxGrains> grains {};
    std::array<float, windowTableSize> hannWindow {};
    std::size_t activeGrainCount = 0;
    std::uint64_t droppedLaunches = 0;
    std::uint32_t randomState = 0x6D2B79F5u;
    double densityPhase = 0.0;
    double pitchRatio = 1.0;
    bool noteIsActive = false;
    bool initialLaunchPending = false;
};
}
