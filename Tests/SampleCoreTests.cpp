#include "../Source/Engines/Sample/SampleCore.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

namespace
{
using namespace core::sample;
using Bytes = std::vector<unsigned char>;

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 1.0e-6; }
void put16(Bytes& b, std::uint16_t v)
{
    b.push_back(static_cast<unsigned char>(v));
    b.push_back(static_cast<unsigned char>(v >> 8));
}
void put32(Bytes& b, std::uint32_t v)
{
    put16(b, static_cast<std::uint16_t>(v));
    put16(b, static_cast<std::uint16_t>(v >> 16));
}
void set32(Bytes& b, std::size_t offset, std::uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i)
        b[offset + i] = static_cast<unsigned char>(v >> (8 * i));
}
void text(Bytes& b, const char* s) { b.insert(b.end(), s, s + 4); }

Bytes wav(unsigned channels, unsigned bits, unsigned encoding, const Bytes& data, unsigned rate = 48000)
{
    Bytes b;
    text(b, "RIFF"); put32(b, static_cast<std::uint32_t>(36 + data.size() + (data.size() & 1)));
    text(b, "WAVE"); text(b, "fmt "); put32(b, 16);
    put16(b, static_cast<std::uint16_t>(encoding)); put16(b, static_cast<std::uint16_t>(channels));
    put32(b, rate); put32(b, rate * channels * bits / 8);
    put16(b, static_cast<std::uint16_t>(channels * bits / 8)); put16(b, static_cast<std::uint16_t>(bits));
    text(b, "data"); put32(b, static_cast<std::uint32_t>(data.size()));
    b.insert(b.end(), data.begin(), data.end());
    if (data.size() & 1) b.push_back(0);
    return b;
}

DecodeResult decode(const Bytes& b) { return decodeWav(b.data(), b.size()); }

void testDecoding()
{
    Bytes data;
    for (auto v : {0, 32767, -32768, 16384, 8192, -8192})
        put16(data, static_cast<std::uint16_t>(v));
    auto b = wav(2, 16, 1, data, 44100);
    auto r = decode(b);
    require(r.sample && r.error.empty(), "stereo PCM decode");
    const auto& s = *r.sample;
    require(s.numFrames() == 3 && s.numChannels() == 2 && s.sampleRate() == 44100, "metadata");
    require(near(s.channelData(0)[0], 0) && near(s.channelData(1)[0], 32767.0 / 32768), "stereo frame 0");
    require(near(s.channelData(0)[1], -1) && near(s.channelData(1)[1], 0.5), "stereo frame 1");
    require(s.channelData(-1) == nullptr && s.channelData(2) == nullptr, "invalid channel");

    r = decode(wav(1, 8, 1, {0, 128, 255}));
    require(r.sample && near(r.sample->channelData(0)[0], -1) && near(r.sample->channelData(0)[1], 0)
            && near(r.sample->channelData(0)[2], 127.0 / 128), "8-bit unsigned and odd padding");
    r = decode(wav(1, 24, 1, {0, 0, 128, 255, 255, 127}));
    require(r.sample && near(r.sample->channelData(0)[0], -1) && near(r.sample->channelData(0)[1], 8388607.0 / 8388608), "24-bit PCM");
    r = decode(wav(1, 32, 1, {0, 0, 0, 128, 0, 0, 0, 64}));
    require(r.sample && near(r.sample->channelData(0)[0], -1) && near(r.sample->channelData(0)[1], 0.5), "32-bit PCM");
    r = decode(wav(1, 32, 3, {0, 0, 0, 63, 0, 0, 128, 191}));
    require(r.sample && near(r.sample->channelData(0)[0], 0.5) && near(r.sample->channelData(0)[1], -1), "float PCM");
    r = decode(wav(1, 64, 3, {0, 0, 0, 0, 0, 0, 224, 63}));
    require(r.sample && near(r.sample->channelData(0)[0], 0.5), "double PCM");

    // WAVE_FORMAT_EXTENSIBLE, PCM subtype.
    b = wav(1, 16, 1, {0, 64});
    b[16] = 40; b[20] = 0xfe; b[21] = 0xff;
    Bytes extension;
    put16(extension, 22); put16(extension, 16); put32(extension, 4);
    put32(extension, 1);
    extension.insert(extension.end(), {0, 0, 16, 0, 128, 0, 0, 170, 0, 56, 155, 113});
    b.insert(b.begin() + 36, extension.begin(), extension.end());
    b[4] = static_cast<unsigned char>(b[4] + extension.size());
    r = decode(b);
    require(r.sample && near(r.sample->channelData(0)[0], 0.5), "extensible PCM");
    b[38] = 12;
    require(!decode(b).sample, "unsupported valid bits must fail");
}

void testFailures()
{
    auto b = wav(1, 16, 1, {0, 0});
    b.pop_back();
    require(!decode(b).sample && !decode(b).error.empty(), "truncation must fail");
    b = wav(3, 16, 1, {0, 0, 0, 0, 0, 0});
    require(!decode(b).sample, "multichannel must fail");
    b = wav(1, 16, 1, {0, 0, 1});
    require(!decode(b).sample, "partial frame must fail");
    b = wav(1, 32, 3, {0, 0, 128, 127});
    require(!decode(b).sample, "nonfinite float must fail");
    b = wav(1, 8, 1, {128});
    b.insert(b.end(), {'d', 'a', 't', 'a', 1, 0, 0, 0, 128, 0});
    b[4] = static_cast<unsigned char>(b[4] + 10);
    require(!decode(b).sample, "multiple data chunks must not be silently discarded");
    b = wav(1, 8, 1, Bytes(maxFrames + 1, 128));
    require(!decode(b).sample && !decode(b).error.empty(), "too many frames must fail");
    require(!decodeWav(b.data(), maxFileBytes + 1).sample, "oversized file must fail before reading");
    require(!decodeWav(nullptr, 0).sample, "null data must fail");
    require(!decodeWavFile("this-file-does-not-exist.wav").sample, "missing file must fail");
}

void testRiffSizeMismatches()
{
    auto bytes = wav(1, 16, 1, {0, 0, 0, 64, 0, 192});
    for (const auto extra : {1u, 8u, 60u, 8192u})
    {
        auto oversized = bytes;
        set32(oversized, 4, static_cast<std::uint32_t>(bytes.size() - 8 + extra));
        const auto result = decode(oversized);
        require(result.sample && result.sample->numFrames() == 3
                && near(result.sample->channelData(0)[1], 0.5)
                && near(result.sample->channelData(0)[2], -0.5), "oversized RIFF with complete audio");
    }

    // Include a padded metadata chunk before stereo audio and one after it.
    auto metadata = wav(2, 8, 1, {128, 192, 0, 64});
    metadata.insert(metadata.begin() + 36, {'J', 'U', 'N', 'K', 1, 0, 0, 0, 42, 0});
    metadata.insert(metadata.end(), {'L', 'I', 'S', 'T', 2, 0, 0, 0, 12, 34});
    set32(metadata, 4, static_cast<std::uint32_t>(metadata.size() - 8 + 37));
    auto result = decode(metadata);
    require(result.sample && result.sample->numFrames() == 2
            && near(result.sample->channelData(1)[0], 0.5), "oversized RIFF with metadata");
    auto incomplete = metadata;
    incomplete.pop_back();
    require(!decode(incomplete).sample, "truncated metadata chunk must fail");

    for (const auto declaredEnd : {20u, 36u, 47u})
    {
        auto undersized = bytes;
        set32(undersized, 4, declaredEnd - 8);
        require(decode(undersized).sample != nullptr, "undersized RIFF with complete chunks");
    }

    auto truncated = wav(1, 16, 1, Bytes(100, 0));
    truncated.resize(truncated.size() - 60);
    require(!decode(truncated).sample, "truncated audio must fail even with oversized RIFF");
    auto partialHeader = bytes;
    partialHeader.insert(partialHeader.end(), {'J', 'U', 'N', 'K'});
    set32(partialHeader, 4, static_cast<std::uint32_t>(partialHeader.size() + 100));
    require(!decode(partialHeader).sample, "partial trailing chunk header must fail");
    auto missingPad = wav(1, 8, 1, {0, 128, 255});
    missingPad.pop_back();
    set32(missingPad, 4, static_cast<std::uint32_t>(missingPad.size() - 8));
    result = decode(missingPad);
    require(result.sample && result.sample->numFrames() == 3
            && near(result.sample->channelData(0)[2], 127.0 / 128), "Python wave unpadded final data");
    missingPad.pop_back();
    require(!decode(missingPad).sample, "missing final audio byte must fail");
    auto missingMetadataPad = metadata;
    missingMetadataPad.insert(missingMetadataPad.end(), {'J', 'U', 'N', 'K', 1, 0, 0, 0, 42});
    set32(missingMetadataPad, 4, static_cast<std::uint32_t>(missingMetadataPad.size() - 8));
    require(!decode(missingMetadataPad).sample, "missing metadata pad must fail");
    auto tooShort = bytes;
    set32(tooShort, 4, 3);
    require(!decode(tooShort).sample, "invalid RIFF size must fail");
}

void testReportedLibraryLayout()
{
    Bytes audio(1'344'000, 0);
    audio[2] = 0; audio[3] = 64;
    auto file = wav(2, 16, 1, audio, 44100);
    require(file.size() == 1'344'044, "reported audio layout");

    text(file, "LIST"); put32(file, 272); text(file, "INFO");
    text(file, "INAM"); put32(file, 260);
    file.insert(file.end(), 260, 0);
    require(file.size() == 1'344'324, "reported file length");
    set32(file, 4, static_cast<std::uint32_t>(file.size() - 8 + 4));
    const auto original = file;
    const auto result = decode(file);
    require(result.sample && result.sample->numFrames() == 336'000
            && result.sample->sampleRate() == 44100
            && near(result.sample->channelData(1)[0], 0.5), "reported RIFF size mismatch");
    require(file == original, "decoding must not change original WAV bytes");

    auto truncatedAudio = file;
    truncatedAudio.resize(1'344'042);
    require(!decode(truncatedAudio).sample, "reported layout with incomplete audio must fail");
    auto truncatedMetadata = file;
    truncatedMetadata.pop_back();
    require(!decode(truncatedMetadata).sample, "reported layout with incomplete metadata must fail");
    auto corruptMetadata = file;
    set32(corruptMetadata, 1'344'048, 281);
    require(!decode(corruptMetadata).sample, "reported layout with invalid metadata size must fail");
}

void testUnicodeFilePath()
{
    const auto bytes = wav(1, 8, 1, {128, 192});
    std::random_device random;
    std::string name;
    std::filesystem::path path;
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        name = "sample-core-\xc3\xa5-\xe9\x9f\xb3-" + std::to_string(random()) + ".wav";
        path = std::filesystem::u8path(name);
        if (!std::filesystem::exists(path))
            break;
        name.clear();
    }
    require(!name.empty(), "could not choose Unicode fixture path");
    {
        std::ofstream file(path, std::ios::binary);
        require(static_cast<bool>(file), "could not create Unicode fixture");
        struct Cleanup
        {
            std::filesystem::path path;
            ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
        } cleanup {path};
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        file.close();
        require(static_cast<bool>(file), "could not write Unicode fixture");
        auto result = decodeWavFile(name);
        require(result.sample && result.sample->numFrames() == 2
                && near(result.sample->channelData(0)[1], 0.5), "UTF-8 WAV file path");
    }
}

void testPlayback()
{
    auto r = decode(wav(1, 8, 1, {128, 192, 0, 64}, 4));
    require(static_cast<bool>(r.sample), "playback fixture decode");
    const auto& s = *r.sample;
    Player p;
    auto a = p.render(s, 8, 1, false);
    require(near(a.left, 0) && near(a.right, 0), "mono duplication");
    require(near(p.render(s, 8, 1, false).left, 0.25), "half-rate interpolation");
    require(near(p.render(s, 8, 1, false).left, 0.5), "pitch advancement");
    p.reset(1.0);
    require(near(p.render(s, 4, 1, false).left, -0.5) && !p.isActive(), "last-frame one shot");
    require(near(p.render(s, 4, 1, false).left, 0), "one shot stops");
    p.reset();
    require(near(p.render(s, 4, 1, true, 0.25).left, 0.5), "scan offset");
    require(near(p.render(s, 4, 1, true, -0.25).left, 0), "scan does not alter phase");
    p.reset(1.0);
    require(near(p.render(s, 8, 1, true).left, -0.5), "loop start");
    require(near(p.render(s, 8, 1, true).left, -0.25), "loop interpolation across boundary");
    require(near(p.render(s, 8, 1, true).left, 0), "loop wraps");
    p.reset();
    require(near(p.render(s, 4, 1, false, 1).left, 0), "positive out-of-range scan is silent");
    require(near(p.render(s, 4, 1, false, -0.5).left, 0), "negative out-of-range scan is silent");
    require(near(p.render(s, 4, 1, false).left, -1), "silent scan advances phase");
    require(near(p.render(s, 4, 1, false).left, -0.5) && !p.isActive(),
            "out-of-range scan preserves one-shot lifetime");
    p.reset();
    p.render(s, 0, 1, false);
    p.render(s, 4, std::numeric_limits<double>::infinity(), false);
    require(near(p.render(s, 4, 1, false).left, 0), "invalid parameters hold phase");
    p.reset();
    require(near(p.render(s, 4, 1000001, true, std::numeric_limits<double>::quiet_NaN()).left, 0),
            "invalid scan offset");
    require(near(p.render(s, 4, 1, true).left, 0.5), "large pitch wraps phase");

    auto single = decode(wav(1, 8, 1, {192}, 4));
    p.reset(1);
    require(near(p.render(*single.sample, 8, 1, true, -0.5).left, 0.5), "single frame loop");
    require(near(p.render(*single.sample, 8, 1, true).left, 0.5), "single frame interpolation");

    auto stereo = decode(wav(2, 8, 1, {128, 255, 0, 64}, 4));
    p.reset();
    a = p.render(*stereo.sample, 4, 1, false);
    require(near(a.left, 0) && near(a.right, 127.0 / 128), "stereo channels preserved");
}
}

int main()
{
    try
    {
        testDecoding();
        testFailures();
        testRiffSizeMismatches();
        testReportedLibraryLayout();
        testUnicodeFilePath();
        testPlayback();
        std::cout << "Sample core tests passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Sample core test failed: " << e.what() << '\n';
        return 1;
    }
}
