#include "SampleCore.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <new>

namespace core::sample
{
namespace
{
using Byte = unsigned char;

std::uint16_t u16(const Byte* p) noexcept
{
    return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}

std::uint32_t u32(const Byte* p) noexcept
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8)
         | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

bool tag(const Byte* p, const char* text) noexcept { return std::memcmp(p, text, 4) == 0; }
DecodeResult fail(const char* message) { return { {}, message }; }

double wrap(double x, double length) noexcept
{
    x = std::fmod(x, length);
    if (x < 0.0)
        x += length;
    return x >= length ? 0.0 : x;
}
}

SampleData::SampleData(double rateIn, int channelsIn, std::size_t framesIn)
    : rate(rateIn), channels(channelsIn), frames(framesIn),
      data(framesIn * static_cast<std::size_t>(channelsIn))
{
}

const float* SampleData::channelData(int channel) const noexcept
{
    return channel >= 0 && channel < channels ? data.data() + frames * static_cast<std::size_t>(channel) : nullptr;
}

DecodeResult decodeWav(const void* bytes, std::size_t size)
{
    if (bytes == nullptr || size < 12 || size > maxFileBytes)
        return fail("WAV file is empty, incomplete, or exceeds the file size limit.");
    const auto* p = static_cast<const Byte*>(bytes);
    if (!tag(p, "RIFF") || !tag(p + 8, "WAVE"))
        return fail("Not a little-endian RIFF/WAVE file.");
    const auto end64 = static_cast<std::uint64_t>(u32(p + 4)) + 8;
    if (end64 < 12)
        return fail("Truncated or invalid RIFF container.");

    const Byte* format = nullptr;
    const Byte* audio = nullptr;
    std::size_t formatSize = 0, audioSize = 0;
    bool retryable = false;
    const auto scanChunks = [&](std::size_t end) -> const char*
    {
        format = nullptr;
        audio = nullptr;
        formatSize = audioSize = 0;
        retryable = false;
        for (std::size_t pos = 12; pos < end;)
        {
            if (end - pos < 8)
            {
                retryable = true;
                return "Incomplete WAV chunk header.";
            }
            const auto chunkSize = static_cast<std::size_t>(u32(p + pos + 4));
            const auto payload = pos + 8;
            if (chunkSize > end - payload)
            {
                retryable = true;
                return "Truncated WAV chunk.";
            }
            auto padding = chunkSize & 1u;
            if (padding > end - payload - chunkSize)
            {
                // Python's wave writer, among others, can omit the final pad
                // byte. The complete audio payload must end at physical EOF.
                if (end == size && tag(p + pos, "data"))
                    padding = 0;
                else
                {
                    retryable = true;
                    return "Truncated WAV chunk.";
                }
            }
            if (tag(p + pos, "fmt "))
            {
                if (format != nullptr)
                    return "Multiple WAV format chunks are not supported.";
                format = p + payload;
                formatSize = chunkSize;
            }
            else if (tag(p + pos, "data"))
            {
                if (audio != nullptr)
                    return "Multiple WAV data chunks are not supported.";
                audio = p + payload;
                audioSize = chunkSize;
            }
            pos = payload + chunkSize + padding;
        }
        if (format == nullptr || formatSize < 16 || audio == nullptr)
        {
            retryable = format == nullptr || audio == nullptr;
            return "WAV requires format and data chunks.";
        }
        return nullptr;
    };

    // Some writers leave the outer RIFF length inaccurate. Never use it to
    // extend past the actual buffer, and still require complete chunks.
    const auto declaredEnd = static_cast<std::size_t>(std::min<std::uint64_t>(end64, size));
    auto* scanError = scanChunks(declaredEnd);
    if (scanError != nullptr && retryable && declaredEnd < size)
        scanError = scanChunks(size);
    if (scanError != nullptr)
        return fail(scanError);

    auto encoding = u16(format);
    const auto channels = u16(format + 2);
    const auto rate = u32(format + 4);
    const auto byteRate = u32(format + 8);
    const auto blockAlign = u16(format + 12);
    const auto bits = u16(format + 14);
    if (encoding == 0xfffe)
    {
        static constexpr Byte guidTail[] = { 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 };
        if (formatSize < 40 || u16(format + 16) < 22 || static_cast<std::size_t>(u16(format + 16)) > formatSize - 18
            || u16(format + 18) != bits || std::memcmp(format + 28, guidTail, sizeof(guidTail)) != 0
            || u32(format + 24) > 0xffff)
            return fail("Unsupported WAV extensible format or valid bit depth.");
        encoding = static_cast<std::uint16_t>(u32(format + 24));
    }
    if ((channels != 1 && channels != 2) || rate == 0 || rate > 768000)
        return fail("WAV must have one or two channels and a valid sample rate.");
    if (!((encoding == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))
          || (encoding == 3 && (bits == 32 || bits == 64))))
        return fail("Unsupported WAV encoding or bit depth.");
    const auto bytesPerSample = static_cast<unsigned>(bits / 8);
    if (blockAlign != channels * bytesPerSample || byteRate != static_cast<std::uint64_t>(rate) * blockAlign)
        return fail("Invalid WAV block alignment or byte rate.");
    if (audioSize == 0 || audioSize % blockAlign != 0)
        return fail("WAV data is empty or contains an incomplete frame.");
    const auto frames = audioSize / blockAlign;
    if (frames > maxFrames)
        return fail("WAV exceeds the maximum sample length.");

    try
    {
        auto sample = std::shared_ptr<SampleData>(new SampleData(rate, channels, frames));
        for (std::size_t i = 0; i < frames; ++i)
        {
            for (std::size_t c = 0; c < channels; ++c)
            {
                const auto* src = audio + i * blockAlign + c * bytesPerSample;
                double value = 0.0;
                if (encoding == 1)
                {
                    if (bits == 8)
                        value = (static_cast<int>(src[0]) - 128) / 128.0;
                    else
                    {
                        std::uint32_t raw = 0;
                        for (unsigned b = 0; b < bytesPerSample; ++b)
                            raw |= static_cast<std::uint32_t>(src[b]) << (8 * b);
                        const auto sign = std::uint64_t{1} << (bits - 1);
                        const auto signedValue = static_cast<std::int64_t>(raw) - ((raw & sign) ? static_cast<std::int64_t>(sign * 2) : 0);
                        value = static_cast<double>(signedValue) / static_cast<double>(sign);
                    }
                }
                else if (bits == 32)
                {
                    const auto raw = u32(src);
                    float f;
                    std::memcpy(&f, &raw, sizeof(f));
                    value = f;
                }
                else
                {
                    const auto raw = static_cast<std::uint64_t>(u32(src)) | (static_cast<std::uint64_t>(u32(src + 4)) << 32);
                    std::memcpy(&value, &raw, sizeof(value));
                }
                if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
                    return fail("WAV contains non-finite or out-of-range floating point audio.");
                sample->data[c * frames + i] = static_cast<float>(value);
            }
        }
        if (channels == 2)
            sample->identicalChannels = std::memcmp(sample->data.data(), sample->data.data() + frames,
                                                    frames * sizeof(float)) == 0;
        return { std::move(sample), {} };
    }
    catch (const std::bad_alloc&)
    {
        return fail("Insufficient memory to decode WAV.");
    }
}

DecodeResult decodeWavFile(const std::string& path)
{
    try
    {
        std::ifstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
        if (!file)
            return fail("Could not open WAV file.");
        const auto length = file.tellg();
        if (length < 0 || static_cast<std::uint64_t>(length) > maxFileBytes)
            return fail("Could not determine WAV size or file exceeds the size limit.");
        std::vector<Byte> bytes(static_cast<std::size_t>(length));
        file.seekg(0);
        if (!file || (!bytes.empty() && !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))))
            return fail("Could not read the entire WAV file.");
        return decodeWav(bytes.data(), bytes.size());
    }
    catch (const std::bad_alloc&)
    {
        return fail("Insufficient memory to read WAV file.");
    }
    catch (const std::exception&)
    {
        return fail("Invalid or inaccessible UTF-8 WAV path.");
    }
}

void Player::reset(double normalizedStart) noexcept
{
    start = std::isfinite(normalizedStart) ? std::clamp(normalizedStart, 0.0, 1.0) : 0.0;
    phase = 0.0;
    pendingStart = true;
    active = true;
}

StereoSample Player::render(const SampleData& sample, double outputSampleRate,
                            double pitchRatio, bool loop, double scanOffset) noexcept
{
    if (!active || !std::isfinite(outputSampleRate) || outputSampleRate <= 0.0
        || !std::isfinite(pitchRatio) || pitchRatio <= 0.0)
        return {};
    const auto step = (sample.sampleRate() / outputSampleRate) * pitchRatio;
    if (!std::isfinite(step) || step <= 0.0)
        return {};
    const auto count = sample.numFrames();
    if (count == 0)
        return {};
    const auto length = static_cast<double>(count);
    if (pendingStart)
    {
        phase = start * static_cast<double>(count - 1);
        pendingStart = false;
    }
    if (loop)
        phase = wrap(phase, length);
    else if (phase >= length)
    {
        active = false;
        return {};
    }
    if (!std::isfinite(scanOffset))
        scanOffset = 0.0;
    double readPosition;
    if (loop)
        readPosition = wrap(phase + wrap(scanOffset, 1.0) * length, length);
    else
        readPosition = phase + std::clamp(scanOffset, -1.0, 1.0) * length;
    StereoSample result;
    if (readPosition >= 0.0 && readPosition < length)
    {
        const auto index = static_cast<std::size_t>(readPosition);
        const auto next = index + 1 < count ? index + 1 : (loop ? 0 : index);
        const auto fraction = static_cast<float>(readPosition - static_cast<double>(index));
        const auto interpolate = [index, next, fraction](const float* data) noexcept
        {
            return data[index] * (1.0f - fraction) + data[next] * fraction;
        };
        result.left = interpolate(sample.channelData(0));
        result.right = sample.numChannels() == 1 ? result.left : interpolate(sample.channelData(1));
    }
    if (loop)
        phase = wrap(phase + std::fmod(step, length), length);
    else if (step >= length - phase)
    {
        phase = length;
        active = false;
    }
    else
        phase += step;
    return result;
}
}
