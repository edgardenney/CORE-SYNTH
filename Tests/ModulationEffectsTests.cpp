#include "../Source/Effects/Modulation/ModulationEffects.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <type_traits>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace allocationTest
{
bool tracking = false;
std::size_t count = 0;
int remaining = -1;

void record()
{
    if (tracking)
        ++count;
    if (remaining == 0)
        throw std::bad_alloc();
    if (remaining > 0)
        --remaining;
}
}

void* operator new(std::size_t size)
{
    allocationTest::record();
    if (void* p = std::malloc(size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void* operator new(std::size_t size, std::align_val_t alignment)
{
    allocationTest::record();
#if defined(_WIN32)
    if (void* p = _aligned_malloc(size == 0 ? 1 : size, static_cast<std::size_t>(alignment)))
        return p;
    throw std::bad_alloc();
#else
    void* p = nullptr;
    if (posix_memalign(&p, static_cast<std::size_t>(alignment), size == 0 ? 1 : size) != 0)
        throw std::bad_alloc();
    return p;
#endif
}
void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept
{
#if defined(_WIN32)
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void* p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }

namespace
{
using namespace coresynth::effects::modulation;
constexpr double pi = 3.14159265358979323846;
constexpr double sampleRate = 48000.0;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

auto fields(ChorusParameters& p)
{
    return std::tie(p.rateHz, p.baseDelayMs, p.depthMs, p.mix, p.stereoPhase);
}
auto fields(FlangerParameters& p)
{
    return std::tie(p.rateHz, p.baseDelayMs, p.depthMs, p.feedback, p.mix, p.stereoPhase);
}
auto fields(PhaserParameters& p)
{
    return std::tie(p.rateHz, p.minimumHz, p.maximumHz, p.depth, p.feedback, p.mix, p.stereoPhase);
}
auto fields(TremoloParameters& p) { return std::tie(p.rateHz, p.depth, p.stereoPhase); }
auto fields(VibratoParameters& p)
{
    return std::tie(p.rateHz, p.baseDelayMs, p.depthMs, p.stereoPhase);
}
auto fields(RingModulatorParameters& p) { return std::tie(p.carrierHz, p.depth, p.stereoPhase); }

template <typename Effect>
std::vector<float> render(Effect& effect, double hz, std::size_t count = 48000)
{
    std::vector<float> result(count), right(count);
    for (std::size_t i = 0; i < count; ++i)
        result[i] = right[i] = static_cast<float>(std::sin(2.0 * pi * hz * i / sampleRate));
    require(effect.process(result.data(), right.data(), count), "Render failed");
    return result;
}

double spectralAmplitude(const std::vector<float>& audio, double hz, std::size_t start = 0)
{
    double real = 0.0, imag = 0.0;
    for (std::size_t i = start; i < audio.size(); ++i)
    {
        real += audio[i] * std::cos(2.0 * pi * hz * i / sampleRate);
        imag += audio[i] * std::sin(2.0 * pi * hz * i / sampleRate);
    }
    return 2.0 * std::hypot(real, imag) / static_cast<double>(audio.size() - start);
}

double rms(const std::vector<float>& audio, std::size_t start = 4800)
{
    double energy = 0.0;
    for (std::size_t i = start; i < audio.size(); ++i)
        energy += audio[i] * audio[i];
    return std::sqrt(energy / static_cast<double>(audio.size() - start));
}

template <typename Effect>
void testContract()
{
    Effect effect;
    effect.reset();
    auto defaults = effect.getParameters();
    float left = 0.25f, right = -0.5f;
    require(!effect.isPrepared() && !effect.setParameters(defaults), "Unprepared configuration accepted");
    require(!effect.processSample(left, right) && left == 0.25f && right == -0.5f,
            "Unprepared process changed audio");
    require(!effect.process(nullptr, nullptr, 0), "Unprepared empty process accepted");
    for (const double badRate : { 0.0, -1.0, 7999.0, 384001.0,
                                  std::numeric_limits<double>::infinity(),
                                  std::numeric_limits<double>::quiet_NaN() })
        require(!effect.prepare(badRate), "Invalid sample rate accepted");
    require(effect.prepare(sampleRate) && effect.isPrepared(), "Prepare failed");

    auto rejectNonfinite = [&](double& field)
    {
        const auto old = field;
        field = std::numeric_limits<double>::quiet_NaN();
        require(!effect.setParameters(defaults), "NaN parameter accepted");
        field = std::numeric_limits<double>::infinity();
        require(!effect.setParameters(defaults), "Infinite parameter accepted");
        field = old;
    };
    std::apply([&](auto&... field) { (rejectNonfinite(field), ...); }, fields(defaults));
    defaults.stereoPhase = -0.01;
    require(!effect.setParameters(defaults), "Negative stereo phase accepted");
    defaults.stereoPhase = 1.01;
    require(!effect.setParameters(defaults), "Excess stereo phase accepted");
    defaults = effect.getParameters();

    // Rejected operations must not disturb an already-running instance.
    Effect reference;
    require(reference.prepare(sampleRate), "Reference prepare failed");
    for (int i = 0; i < 2048; ++i)
    {
        left = 0.5f; right = 0.25f;
        float referenceL = left, referenceR = right;
        effect.processSample(left, right);
        reference.processSample(referenceL, referenceR);
    }
    float audio[] { 0.1f, 0.2f, 0.3f, 0.4f };
    require(!effect.process(nullptr, audio, 1)
            && !effect.process(audio, nullptr, 1)
            && !effect.process(audio, audio, 1)
            && !effect.process(audio, audio + 1, 2)
            && !effect.process(audio + 1, audio, 2)
            && !effect.processSample(audio[0], audio[0])
            && audio[0] == 0.1f && audio[1] == 0.2f, "Invalid buffers changed audio");
    require(effect.process(nullptr, nullptr, 0), "Empty process failed");
    require(!effect.prepare(0.0), "Invalid reprepare accepted");
    auto invalid = effect.getParameters();
    invalid.stereoPhase = -1.0;
    require(!effect.setParameters(invalid), "Invalid running configuration accepted");
    require(effect.setParameters(effect.getParameters()), "Valid running configuration failed");
    float expectedL = 0.3f, expectedR = -0.2f;
    left = expectedL; right = expectedR;
    effect.processSample(left, right);
    reference.processSample(expectedL, expectedR);
    require(left == expectedL && right == expectedR, "Failed operation changed running state");

    std::array<float, 4096> firstL {}, firstR {}, secondL {}, secondR {};
    for (std::size_t i = 0; i < firstL.size(); ++i)
    {
        firstL[i] = secondL[i] = static_cast<float>(std::sin(0.1 * i));
        firstR[i] = secondR[i] = static_cast<float>(std::cos(0.073 * i));
    }
    effect.reset();
    require(effect.process(firstL.data(), firstR.data(), firstL.size()), "Block failed");
    require(effect.prepare(sampleRate), "Reprepare failed");
    for (std::size_t i = 0; i < secondL.size(); ++i)
        require(effect.processSample(secondL[i], secondR[i]), "Sample process failed");
    require(firstL == secondL && firstR == secondR, "Reset/reprepare or block/sample mismatch");
    effect.reset();
    require(effect.process(secondL.data(), secondR.data(), secondL.size()), "Reset render failed");
    effect.reset();
    left = right = 0.0f;
    effect.processSample(left, right);
    require(left == 0.0f && right == 0.0f, "Reset left stale state");

    // Independent histories; right-channel LFO offset must not inject audio.
    for (int i = 0; i < 8192; ++i)
    {
        left = static_cast<float>(std::sin(0.07 * i)); right = 0.0f;
        effect.processSample(left, right);
        require(right == 0.0f, "Left channel leaked into right");
    }
    effect.reset();
    double stereoDifference = 0.0;
    for (int i = 0; i < 24000; ++i)
    {
        left = right = static_cast<float>(std::sin(0.07 * i));
        effect.processSample(left, right);
        stereoDifference += std::abs(left - right);
    }
    require(stereoDifference > 1.0, "Stereo phase had no effect");
    defaults.stereoPhase = 0.0;
    require(effect.setParameters(defaults), "Zero stereo phase rejected");
    effect.reset();
    for (int i = 0; i < 4096; ++i)
    {
        left = right = static_cast<float>(std::sin(0.13 * i));
        effect.processSample(left, right);
        require(left == right, "Equal phases changed stereo symmetry");
    }

    // Exercise every supported sample-rate boundary and malicious sample data.
    const float extremes[] { std::numeric_limits<float>::max(),
                             -std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::quiet_NaN(),
                             std::numeric_limits<float>::infinity(), 0.0f };
    for (double rate : { 8000.0, 44100.0, 96000.0, 384000.0 })
    {
        require(effect.prepare(rate), "Supported sample rate rejected");
        for (int i = 0; i < 16000; ++i)
        {
            left = extremes[i % 5]; right = extremes[(i + 2) % 5];
            effect.processSample(left, right);
            require(std::isfinite(left) && std::isfinite(right)
                    && std::abs(left) <= std::numeric_limits<float>::max()
                    && std::abs(right) <= std::numeric_limits<float>::max(),
                    "Unsafe output for extreme samples");
        }
    }

    // Includes setting, resetting, block and sample calls in the allocation audit.
    allocationTest::count = 0;
    allocationTest::tracking = true;
    bool ok = effect.setParameters(effect.getParameters());
    effect.reset();
    ok = effect.process(firstL.data(), firstR.data(), firstL.size()) && ok;
    left = 0.1f; right = 0.2f;
    ok = effect.processSample(left, right) && ok;
    allocationTest::tracking = false;
    require(ok && allocationTest::count == 0, "Real-time path allocated");
}

constexpr float floatMaximum = std::numeric_limits<float>::max();
const std::array<float, 14> edgeSamples
{
    64.0f, -64.0f, floatMaximum, -floatMaximum,
    std::nextafter(32.0f, floatMaximum), std::nextafter(-32.0f, -floatMaximum),
    32.0f, -32.0f, 0.0f, -0.0f,
    std::numeric_limits<float>::min(), -std::numeric_limits<float>::min(),
    std::numeric_limits<float>::denorm_min(), -std::numeric_limits<float>::denorm_min()
};

void requireTransparent(float actual, float expected)
{
    require(actual == expected && std::signbit(actual) == std::signbit(expected),
            "Neutral modulation changed a finite dry sample");
}

template <typename Effect>
void testNeutralTransparency()
{
    Effect effect;
    require(effect.prepare(sampleRate), "Neutral effect prepare failed");
    // Prime the delay/all-pass histories before selecting a neutral setting.
    for (int i = 0; i < 4096; ++i)
    {
        float left = 64.0f, right = -64.0f;
        effect.processSample(left, right);
    }
    auto p = effect.getParameters();
    if constexpr (std::is_same_v<Effect, Tremolo> || std::is_same_v<Effect, RingModulator>)
        p.depth = 0.0;
    else
        p.mix = 0.0;
    require(effect.setParameters(p), "Neutral setting rejected");
    for (std::size_t i = 0; i < edgeSamples.size(); ++i)
    {
        float left = edgeSamples[i], right = edgeSamples[edgeSamples.size() - i - 1];
        require(effect.processSample(left, right), "Neutral sample process failed");
        requireTransparent(left, edgeSamples[i]);
        requireTransparent(right, edgeSamples[edgeSamples.size() - i - 1]);
    }
    auto left = edgeSamples, right = edgeSamples;
    require(effect.process(left.data(), right.data(), left.size()), "Neutral block process failed");
    for (std::size_t i = 0; i < edgeSamples.size(); ++i)
    {
        requireTransparent(left[i], edgeSamples[i]);
        requireTransparent(right[i], edgeSamples[i]);
    }
    float nonfiniteL = std::numeric_limits<float>::quiet_NaN();
    float nonfiniteR = -std::numeric_limits<float>::infinity();
    effect.processSample(nonfiniteL, nonfiniteR);
    require(nonfiniteL == 0.0f && nonfiniteR == 0.0f, "Neutral non-finite input not sanitized");
}

template <typename Effect>
void testWetSafetyAndState()
{
    Effect effect, reference;
    require(effect.prepare(sampleRate) && reference.prepare(sampleRate), "Wet state prepare failed");
    auto p = effect.getParameters();
    if constexpr (!std::is_same_v<Effect, Vibrato>)
    {
        p.mix = 0.0;
        require(effect.setParameters(p), "Wet state neutral setting failed");
        p.mix = 1.0;
        require(reference.setParameters(p), "Wet state reference setting failed");
    }

    // The muted wet path must still evolve exactly as a fully wet instance
    // fed safe input. This also verifies saturation happens before feedback.
    for (int i = 0; i < 4096; ++i)
    {
        float left = edgeSamples[static_cast<std::size_t>(i) % edgeSamples.size()];
        float right = -left;
        float expectedL = std::clamp(left, -32.0f, 32.0f), expectedR = -expectedL;
        effect.processSample(left, right);
        reference.processSample(expectedL, expectedR);
    }
    if constexpr (!std::is_same_v<Effect, Vibrato>)
        require(effect.setParameters(p), "Unmuting wet path failed");

    std::array<float, 4096> left {}, right {}, expectedL {}, expectedR {};
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        left[i] = edgeSamples[i % edgeSamples.size()];
        if (i % 7 == 0)
            left[i] = std::numeric_limits<float>::infinity();
        if (i % 11 == 0)
            left[i] = std::numeric_limits<float>::quiet_NaN();
        right[i] = -left[i];
        expectedL[i] = std::isfinite(left[i]) ? std::clamp(left[i], -32.0f, 32.0f) : 0.0f;
        expectedR[i] = -expectedL[i];
    }
    require(effect.process(left.data(), right.data(), left.size())
            && reference.process(expectedL.data(), expectedR.data(), expectedL.size()),
            "Wet state block process failed");
    require(left == expectedL && right == expectedR, "Neutral/overloaded input corrupted wet state");
    for (std::size_t i = 0; i < left.size(); ++i)
        require(std::isfinite(left[i]) && std::isfinite(right[i])
                && std::abs(left[i]) <= 32.0f && std::abs(right[i]) <= 32.0f,
                "Fully wet signal escaped internal safety bounds");
    effect.reset();
    float zeroL = 0.0f, zeroR = 0.0f;
    effect.processSample(zeroL, zeroR);
    require(zeroL == 0.0f && zeroR == 0.0f, "Reset retained overloaded wet state");
}

template <typename Effect>
void testDryWetEdges()
{
    Effect effect;
    require(effect.prepare(sampleRate), "Dry/wet edge prepare failed");
    auto p = effect.getParameters();
    for (double mix : { 0.0, std::numeric_limits<double>::denorm_min(), 0.5,
                        std::nextafter(1.0, 0.0), 1.0 })
    {
        p.mix = mix;
        require(effect.setParameters(p), "Dry/wet edge setting failed");
        effect.reset();
        float left = floatMaximum, right = -floatMaximum;
        effect.processSample(left, right);
        require(std::isfinite(left) && std::isfinite(right), "Dry/wet edge produced non-finite output");
        if (mix < 1.0)
        {
            const float expected = static_cast<float>((1.0 - mix) * floatMaximum);
            require(left == expected && right == -expected, "Dry component clipped at a mix edge");
        }
        else
            require(std::abs(left) <= 32.0f && std::abs(right) <= 32.0f,
                    "Full-wet endpoint retained extreme dry input");
    }
}

void testAmplitudeModulationExtremes()
{
    Tremolo tremolo;
    RingModulator ring;
    require(tremolo.prepare(sampleRate) && ring.prepare(sampleRate), "Amplitude edge prepare failed");
    auto t = tremolo.getParameters();
    auto r = ring.getParameters();
    for (double depth : { 0.0, std::numeric_limits<double>::denorm_min(), 0.5, 1.0 })
    {
        t.depth = r.depth = depth;
        require(tremolo.setParameters(t) && ring.setParameters(r), "Amplitude edge depth rejected");
        tremolo.reset(); ring.reset();
        float left = floatMaximum, right = -floatMaximum;
        tremolo.processSample(left, right);
        require(left == static_cast<float>((1.0 - 0.5 * depth) * floatMaximum)
                && right == static_cast<float>(-(1.0 - depth) * floatMaximum),
                "Tremolo clipped finite amplitude modulation");
        left = floatMaximum; right = -floatMaximum;
        ring.processSample(left, right);
        require(left == static_cast<float>((1.0 - depth) * floatMaximum) && right == -floatMaximum,
                "Ring modulation clipped finite amplitude modulation");
    }
}

template <typename Effect>
void testDelayAllocationFailure()
{
    Effect effect;
    allocationTest::remaining = 0;
    const bool first = effect.prepare(sampleRate);
    allocationTest::remaining = -1;
    require(!first && !effect.isPrepared(), "Initial allocation failure mishandled");
    require(effect.prepare(sampleRate), "Allocation recovery failed");
    Effect reference;
    require(reference.prepare(sampleRate), "Allocation reference prepare failed");
    for (int i = 0; i < 1000; ++i)
    {
        float left = 0.5f, right = -0.25f;
        float referenceL = left, referenceR = right;
        effect.processSample(left, right);
        reference.processSample(referenceL, referenceR);
    }
    // Failure after the first channel has successfully allocated is transactional.
    allocationTest::remaining = 1;
    const bool second = effect.prepare(96000.0);
    allocationTest::remaining = -1;
    require(!second && effect.isPrepared(), "Partial allocation failure mishandled");
    for (int i = 0; i < 2048; ++i)
    {
        float left = 0.25f, right = 0.5f, expectedL = left, expectedR = right;
        effect.processSample(left, right);
        reference.processSample(expectedL, expectedR);
        require(left == expectedL && right == expectedR, "Allocation failure lost delay state/rate");
    }
}

template <typename Effect, typename Parameters>
void rejects(Effect& effect, Parameters p, const char* message)
{
    require(!effect.setParameters(p), message);
}

void testSpecificValidation()
{
    Chorus chorus; Flanger flanger; Phaser phaser; Tremolo tremolo;
    Vibrato vibrato; RingModulator ring;
    require(chorus.prepare(sampleRate) && flanger.prepare(sampleRate)
            && phaser.prepare(sampleRate) && tremolo.prepare(sampleRate)
            && vibrato.prepare(sampleRate) && ring.prepare(sampleRate), "Validation prepare failed");
    auto c = chorus.getParameters();
    c.baseDelayMs = 5; c.depthMs = 5; rejects(chorus, c, "Chorus delay crossed zero");
    c = {}; c.rateHz = 0; rejects(chorus, c, "Chorus stopped rate accepted");
    c = {}; c.mix = 1.01; rejects(chorus, c, "Chorus invalid mix");
    c = {}; c.depthMs = 16; rejects(chorus, c, "Chorus excessive depth");
    c = {}; c.baseDelayMs = 36; rejects(chorus, c, "Chorus excessive base delay");
    auto f = flanger.getParameters();
    f.feedback = 1; rejects(flanger, f, "Unstable flanger feedback accepted");
    f.feedback = -1; rejects(flanger, f, "Negative unstable flanger feedback accepted");
    f = {}; f.baseDelayMs = 1; rejects(flanger, f, "Flanger delay crossed zero");
    f = {}; f.depthMs = 10; rejects(flanger, f, "Flanger excessive depth");
    f = {}; f.rateHz = 11; rejects(flanger, f, "Flanger excessive rate");
    f = {}; f.mix = -0.1; rejects(flanger, f, "Flanger invalid mix");
    auto p = phaser.getParameters();
    p.minimumHz = p.maximumHz; rejects(phaser, p, "Phaser unordered range accepted");
    p = {}; p.maximumHz = 23000; rejects(phaser, p, "Phaser out-of-band frequency accepted");
    p = {}; p.minimumHz = 19; rejects(phaser, p, "Phaser invalid minimum accepted");
    p = {}; p.feedback = -0.91; rejects(phaser, p, "Phaser unstable feedback accepted");
    p = {}; p.depth = -0.1; rejects(phaser, p, "Phaser negative depth");
    p = {}; p.rateHz = 11; rejects(phaser, p, "Phaser excessive rate");
    p = {}; p.mix = 2; rejects(phaser, p, "Phaser invalid mix");
    auto t = tremolo.getParameters();
    t.depth = 1.1; rejects(tremolo, t, "Tremolo excessive depth");
    t = {}; t.rateHz = 21; rejects(tremolo, t, "Tremolo excessive rate");
    auto v = vibrato.getParameters();
    v.depthMs = v.baseDelayMs; rejects(vibrato, v, "Vibrato delay crossed zero");
    v = {}; v.baseDelayMs = 31; rejects(vibrato, v, "Vibrato excessive delay");
    v = {}; v.depthMs = 11; rejects(vibrato, v, "Vibrato excessive depth");
    v = {}; v.rateHz = 13; rejects(vibrato, v, "Vibrato excessive rate");
    auto r = ring.getParameters();
    r.carrierHz = 10001; rejects(ring, r, "Ring excessive carrier");
    r = {}; r.depth = -0.1; rejects(ring, r, "Ring negative depth");
    r = {}; r.carrierHz = 8000;
    require(ring.setParameters(r) && !ring.prepare(8000), "Rate change ignored ring Nyquist limit");
    r.carrierHz = 100;
    require(ring.setParameters(r) && ring.prepare(8000), "Ring low-rate recovery failed");
    r.carrierHz = 3601; rejects(ring, r, "Ring Nyquist limit ignored");
    p = {}; p.maximumHz = 8000;
    require(phaser.setParameters(p) && !phaser.prepare(8000), "Rate change ignored phaser limit");
}

void testTremolo()
{
    Tremolo effect;
    require(effect.prepare(sampleRate), "Tremolo prepare");
    auto p = effect.getParameters();
    p.rateHz = 5; p.depth = 1; p.stereoPhase = 0.25;
    require(effect.setParameters(p), "Tremolo parameters");
    std::vector<float> envelope(48000), right(48000, 1.0f);
    std::fill(envelope.begin(), envelope.end(), 1.0f);
    effect.process(envelope.data(), right.data(), envelope.size());
    require(std::abs(envelope[0] - 0.5f) < 1e-6 && std::abs(right[0]) < 1e-6,
            "Tremolo stereo phase incorrect");
    const auto range = std::minmax_element(envelope.begin(), envelope.end());
    require(*range.first < 1e-6 && *range.second > 0.99999, "Tremolo depth did not reach zero/unity");
    require(spectralAmplitude(envelope, 5) > 0.499
            && spectralAmplitude(envelope, 10) < 1e-6, "Tremolo rate incorrect");
    p.rateHz = 10; p.depth = 0.25;
    effect.setParameters(p); effect.reset();
    std::fill(envelope.begin(), envelope.end(), 1.0f);
    std::fill(right.begin(), right.end(), 1.0f);
    effect.process(envelope.data(), right.data(), envelope.size());
    require(spectralAmplitude(envelope, 10) > 0.1249
            && spectralAmplitude(envelope, 5) < 1e-6
            && *std::min_element(envelope.begin(), envelope.end()) >= 0.75f,
            "Tremolo changed rate/depth ineffective");
    p.depth = 0;
    effect.setParameters(p);
    float left = 0.4f, r = -0.2f;
    effect.processSample(left, r);
    require(left == 0.4f && r == -0.2f, "Zero-depth tremolo not unity");
}

void testRingModulator()
{
    RingModulator effect;
    require(effect.prepare(sampleRate), "Ring prepare");
    auto p = effect.getParameters();
    p.carrierHz = 300; p.depth = 1; p.stereoPhase = 0;
    effect.setParameters(p);
    auto audio = render(effect, 1000);
    require(std::abs(spectralAmplitude(audio, 700) - 0.5) < 1e-5
            && std::abs(spectralAmplitude(audio, 1300) - 0.5) < 1e-5
            && spectralAmplitude(audio, 1000) < 1e-6, "Ring did not create sum/difference sidebands");
    p.carrierHz = 500; p.depth = 0.4;
    effect.setParameters(p); effect.reset();
    audio = render(effect, 1000);
    require(std::abs(spectralAmplitude(audio, 1000) - 0.6) < 1e-5
            && std::abs(spectralAmplitude(audio, 500) - 0.2) < 1e-5
            && std::abs(spectralAmplitude(audio, 1500) - 0.2) < 1e-5,
            "Ring frequency/depth changes ineffective");
    p.depth = 0;
    effect.setParameters(p);
    float left = -0.7f, right = 0.3f;
    effect.processSample(left, right);
    require(left == -0.7f && right == 0.3f, "Zero-depth ring not unity");
}

void testChorus()
{
    Chorus effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.depthMs = 0; p.baseDelayMs = 18; p.mix = 0.25;
    effect.setParameters(p);
    std::array<float, 1200> left {}, right {};
    left[0] = 1;
    effect.process(left.data(), right.data(), left.size());
    require(left[0] == 0.75f && std::abs(left[864] - 0.25f) < 1e-6,
            "Chorus dry/wet or base delay incorrect");
    p.rateHz = 0.05; p.depthMs = 4; p.mix = 1; p.stereoPhase = 0;
    effect.setParameters(p); effect.reset();
    left = {}; right = {}; left[0] = 1;
    effect.process(left.data(), right.data(), left.size());
    double firstVoice = 0, secondVoice = 0;
    for (int i = 800; i < 930; ++i) firstVoice += left[static_cast<std::size_t>(i)];
    for (int i = 1000; i < 1100; ++i) secondVoice += left[static_cast<std::size_t>(i)];
    require(firstVoice > 0.49 && firstVoice < 0.51
            && secondVoice > 0.49 && secondVoice < 0.51 && left[0] == 0,
            "Chorus did not produce two phased delay voices");
}

void testFlanger()
{
    Flanger effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.depthMs = 0; p.baseDelayMs = 1; p.mix = 0.5; p.feedback = 0.5;
    effect.setParameters(p);
    std::array<float, 240> left {}, right {};
    left[0] = 1;
    effect.process(left.data(), right.data(), left.size());
    require(left[0] == 0.5f && left[48] == 0.5f && left[96] == 0.25f
            && left[144] == 0.125f, "Flanger comb/feedback impulse incorrect");
    p.feedback = -0.5;
    effect.setParameters(p); effect.reset();
    left = {}; right = {}; left[0] = 1;
    effect.process(left.data(), right.data(), left.size());
    require(left[96] == -0.25f && left[144] == 0.125f, "Flanger feedback sign ignored");
    p.feedback = 0;
    effect.setParameters(p); effect.reset();
    const double notch = rms(render(effect, 500));
    effect.reset();
    const double pass = rms(render(effect, 1000));
    require(notch < 1e-5 && pass > 0.70, "Flanger comb cancellation missing");
}

void testPhaser()
{
    Phaser effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.minimumHz = 400; p.maximumHz = 1600; p.depth = 0; p.feedback = 0; p.mix = 0.5;
    effect.setParameters(p);
    const double notch = rms(render(effect, 800));
    effect.reset();
    const double pass = rms(render(effect, 100));
    require(notch < 1e-5 && pass > 0.4, "Six-stage phaser notch missing");
    p.mix = 1;
    effect.setParameters(p); effect.reset();
    require(std::abs(rms(render(effect, 800)) - std::sqrt(0.5)) < 1e-4,
            "Wet phaser is not all-pass");
    p.mix = 0.5; p.feedback = 0.7;
    effect.setParameters(p); effect.reset();
    const double feedback = rms(render(effect, 800));
    require(feedback > notch + 0.05, "Phaser feedback ineffective");
}

double vibratoFrequencyExcursion(double rateHz, double depthMs)
{
    Vibrato effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.rateHz = rateHz; p.depthMs = depthMs; p.stereoPhase = 0;
    effect.setParameters(p);
    const auto audio = render(effect, 1000, 96000);
    double previousCrossing = -1, sum = 0;
    int count = 0;
    for (std::size_t i = 4801; i < audio.size(); ++i)
    {
        if (audio[i - 1] <= 0 && audio[i] > 0)
        {
            const double crossing = static_cast<double>(i - 1)
                - audio[i - 1] / static_cast<double>(audio[i] - audio[i - 1]);
            if (previousCrossing >= 0)
            {
                const double frequency = sampleRate / (crossing - previousCrossing);
                const double midpoint = (crossing + previousCrossing) * 0.5;
                sum += (frequency - 1000) * std::cos(2 * pi * rateHz * midpoint / sampleRate);
                ++count;
            }
            previousCrossing = crossing;
        }
    }
    require(rms(audio) > 0.69 && rms(audio) < 0.72, "Vibrato modulated amplitude instead of pitch");
    return -2 * sum / count;
}

void testVibrato()
{
    Vibrato effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.depthMs = 0; p.baseDelayMs = 10;
    effect.setParameters(p);
    std::array<float, 600> left {}, right {};
    left[0] = 1;
    effect.process(left.data(), right.data(), left.size());
    require(left[0] == 0 && left[480] == 1, "Vibrato must be delayed and fully wet");
    const double small = vibratoFrequencyExcursion(5, 1);
    const double deep = vibratoFrequencyExcursion(5, 3);
    const double fast = vibratoFrequencyExcursion(10, 3);
    require(small > 29 && small < 34 && deep > 88 && deep < 101
            && fast > 174 && fast < 203, "Vibrato pitch excursion did not follow depth and rate");
}

template <typename Effect>
void testSweepParameters()
{
    Effect effect;
    effect.prepare(sampleRate);
    auto p = effect.getParameters();
    p.rateHz = 0.1;
    effect.setParameters(p);
    auto slow = render(effect, 711);
    p.rateHz = 2;
    effect.setParameters(p); effect.reset();
    auto fast = render(effect, 711);
    double difference = 0;
    for (std::size_t i = 4800; i < fast.size(); ++i)
        difference += std::abs(slow[i] - fast[i]);
    require(difference > 100, "Swept effect rate did not change audio");
    if constexpr (std::is_same_v<Effect, Phaser>)
        p.depth = 0;
    else
        p.depthMs = 0;
    effect.setParameters(p); effect.reset();
    auto stationary = render(effect, 711);
    difference = 0;
    for (std::size_t i = 4800; i < fast.size(); ++i)
        difference += std::abs(stationary[i] - fast[i]);
    require(difference > 100, "Swept effect depth did not change audio");
}

void testFeedbackExtremes()
{
    Flanger flanger;
    Phaser phaser;
    flanger.prepare(8000); phaser.prepare(8000);
    auto f = flanger.getParameters();
    auto p = phaser.getParameters();
    f.baseDelayMs = 0.1; f.depthMs = 0.05; f.mix = 1; f.rateHz = 10;
    p.minimumHz = 20; p.maximumHz = 3600; p.rateHz = 10; p.mix = 1;
    for (double sign : { -1.0, 1.0 })
    {
        f.feedback = sign * 0.95; p.feedback = sign * 0.9;
        require(flanger.setParameters(f) && phaser.setParameters(p), "Feedback endpoint rejected");
        flanger.reset(); phaser.reset();
        for (int i = 0; i < 64000; ++i)
        {
            float l = i % 2 == 0 ? floatMaximum : -floatMaximum, r = l;
            flanger.processSample(l, r);
            require(std::isfinite(l) && std::isfinite(r) && std::abs(l) <= 32 && std::abs(r) <= 32,
                    "Flanger feedback escaped rails");
            l = i % 2 == 0 ? floatMaximum : -floatMaximum; r = l;
            phaser.processSample(l, r);
            require(std::isfinite(l) && std::isfinite(r) && std::abs(l) <= 32 && std::abs(r) <= 32,
                    "Phaser feedback escaped rails");
        }
    }
}
}

int main()
{
    try
    {
        testContract<Chorus>(); testContract<Flanger>(); testContract<Phaser>();
        testContract<Tremolo>(); testContract<Vibrato>(); testContract<RingModulator>();
        testNeutralTransparency<Chorus>(); testNeutralTransparency<Flanger>();
        testNeutralTransparency<Phaser>(); testNeutralTransparency<Tremolo>();
        testNeutralTransparency<RingModulator>();
        testWetSafetyAndState<Chorus>(); testWetSafetyAndState<Flanger>();
        testWetSafetyAndState<Phaser>(); testWetSafetyAndState<Vibrato>();
        testDryWetEdges<Chorus>(); testDryWetEdges<Flanger>(); testDryWetEdges<Phaser>();
        testAmplitudeModulationExtremes();
        testDelayAllocationFailure<Chorus>(); testDelayAllocationFailure<Flanger>();
        testDelayAllocationFailure<Vibrato>();
        testSpecificValidation();
        testTremolo(); testRingModulator(); testChorus(); testFlanger(); testPhaser(); testVibrato();
        testSweepParameters<Chorus>(); testSweepParameters<Flanger>(); testSweepParameters<Phaser>();
        testFeedbackExtremes();
        std::cout << "Modulation effects tests passed\n";
    }
    catch (const std::exception& e)
    {
        allocationTest::tracking = false;
        allocationTest::remaining = -1;
        std::cerr << e.what() << '\n';
        return 1;
    }
}
