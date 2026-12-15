#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace core::sample
{
class SampleData;

struct DecodeResult
{
    std::shared_ptr<const SampleData> sample;
    std::string error;
};

// Decode off the audio thread. Files exceeding these limits are rejected, never truncated.
constexpr std::size_t maxFrames = 10'000'000;
constexpr std::size_t maxFileBytes = 256 * 1024 * 1024;
DecodeResult decodeWav(const void* bytes, std::size_t size);
// The path is UTF-8 on all platforms.
DecodeResult decodeWavFile(const std::string& path);

class SampleData final
{
public:
    double sampleRate() const noexcept { return rate; }
    int numChannels() const noexcept { return channels; }
    std::size_t numFrames() const noexcept { return frames; }
    const float* channelData(int channel) const noexcept;
    // True only when both decoded channels have identical bit patterns.
    bool hasIdenticalChannels() const noexcept { return identicalChannels; }

private:
    friend DecodeResult decodeWav(const void*, std::size_t);
    SampleData(double rateIn, int channelsIn, std::size_t framesIn);
    double rate;
    int channels;
    std::size_t frames;
    std::vector<float> data;
    bool identicalChannels = false;
};

struct StereoSample
{
    float left = 0.0f;
    float right = 0.0f;
};

// The caller must keep SampleData alive and reclaim it outside the audio thread.
// Player itself owns no sample and performs no allocation or locking.
class Player final
{
public:
    // Starts at normalized position [0,1], with 1 selecting the final frame.
    void reset(double normalizedStart = 0.0) noexcept;
    bool isActive() const noexcept { return active; }

    // scanOffset is in normalized sample lengths, independent of phase.
    // Looping wraps phase and scan; one-shot scan outside the sample is silent,
    // but phase still advances and stops after its last frame.
    // Invalid rate/pitch mutes and holds phase.
    StereoSample render(const SampleData& sample, double outputSampleRate,
                        double pitchRatio, bool loop, double scanOffset = 0.0) noexcept;

private:
    double start = 0.0;
    double phase = 0.0;
    bool pendingStart = true;
    bool active = true;
};
}
