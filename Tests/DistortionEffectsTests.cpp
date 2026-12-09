#include "../Source/Effects/Distortion/DistortionEffects.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace coresynth::effects::distortion;

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance = 1.0e-6)
{
    return std::abs(a - b) < tolerance;
}

template <typename Effect>
void commonTests()
{
    Effect effect;
    float l = 0.3f, r = -0.2f;
    require(!effect.processSample(l, r) && l == 0.3f && r == -0.2f,
            "Unprepared processing must fail unchanged");
    require(!effect.prepare(0.0) && !effect.prepare(std::numeric_limits<double>::quiet_NaN())
            && !effect.prepare(384001.0) && !effect.isPrepared(), "Invalid sample rate accepted");
    require(effect.prepare(48000.0) && effect.isPrepared(), "Prepare failed");
    require(!effect.processSample(l, l) && l == 0.3f, "Aliased sample accepted");
    float data[4] {0.1f, 0.2f, 0.3f, 0.4f};
    require(!effect.process(data, data + 1, 3) && data[0] == 0.1f && data[1] == 0.2f,
            "Overlapping block changed audio");
    require(!effect.process(nullptr, data, 1) && effect.process(nullptr, nullptr, 0),
            "Buffer validation failed");
    require(!effect.prepare(7999.0) && effect.isPrepared(), "Invalid prepare changed configuration");
    effect.reset();
    l = 0.6f; r = 0.0f;
    effect.processSample(l, r);
    require(r == 0.0f, "Stereo crosstalk");
    float first = l;
    for (int i = 0; i < 50; ++i)
    {
        l = -0.6f; r = 0.4f;
        effect.processSample(l, r);
    }
    effect.reset();
    l = 0.6f; r = 0.0f;
    effect.processSample(l, r);
    require(near(l, first) && r == 0.0f, "Reset did not restore initial state");
    const float inputs[] {std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
                          std::numeric_limits<float>::infinity(),
                          -std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN(), 0.0f};
    for (float x : inputs)
        for (float y : inputs)
        {
            l = x; r = y;
            require(effect.processSample(l, r) && std::isfinite(l) && std::isfinite(r)
                    && std::abs(l) <= std::numeric_limits<float>::max()
                    && std::abs(r) <= std::numeric_limits<float>::max(),
                    "Extreme input produced unbounded output");
        }
    effect.reset();
    l = 0.6f; r = 0.0f;
    effect.processSample(l, r);
    require(near(l, first) && r == 0.0f, "Reset failed after extreme input");
    effect.reset();
    auto params = effect.getParameters();
    params.mix = 0.0;
    require(effect.setParameters(params), "Zero mix rejected");
    l = 0.31f; r = -0.42f;
    effect.processSample(l, r);
    require(near(l, 0.31) && near(r, -0.42), "Dry mix altered normal input");
    const float dryInputs[] {1.5f, -2.0f, std::numeric_limits<float>::max(),
                             -std::numeric_limits<float>::max()};
    for (float input : dryInputs)
    {
        l = input; r = -input;
        effect.processSample(l, r);
        require(l == input && r == -input, "Dry mix altered finite over-range input");
    }
    l = std::numeric_limits<float>::infinity();
    r = std::numeric_limits<float>::quiet_NaN();
    effect.processSample(l, r);
    require(l == 0.0f && r == 0.0f, "Nonfinite dry input was not sanitized");
    params.mix = 0.5;
    require(effect.setParameters(params), "Half mix rejected");
    l = std::numeric_limits<float>::max(); r = -l;
    effect.processSample(l, r);
    require(l == std::numeric_limits<float>::max() * 0.5f
            && r == -std::numeric_limits<float>::max() * 0.5f,
            "Large finite blend is incorrect");
    params.mix = 0.0;
    require(effect.setParameters(params), "Zero mix restore failed");
    params.mix = std::numeric_limits<double>::quiet_NaN();
    require(!effect.setParameters(params) && effect.getParameters().mix == 0.0,
            "Invalid mix changed configuration");
}

template <typename Effect>
void dryStateTests()
{
    Effect dry, wet;
    require(dry.prepare(48000) && wet.prepare(48000), "Dry state prepare failed");
    auto params = dry.getParameters();
    params.mix = 0.0;
    require(dry.setParameters(params), "Dry state settings rejected");
    for (int i = 0; i < 13; ++i)
    {
        float dl = i % 2 ? 0.75f : -0.25f, dr = 0.3f;
        float wl = dl, wr = dr;
        dry.processSample(dl, dr);
        wet.processSample(wl, wr);
    }
    params.mix = 1.0;
    require(dry.setParameters(params), "Wet state settings rejected");
    float dl = 0.12f, dr = -0.4f, wl = dl, wr = dr;
    dry.processSample(dl, dr);
    wet.processSample(wl, wr);
    require(near(dl, wl) && near(dr, wr), "Zero mix stopped or reset wet state");
    dry.reset();
    wet.reset();
    dl = wl = 0.12f; dr = wr = -0.4f;
    dry.processSample(dl, dr);
    wet.processSample(wl, wr);
    require(near(dl, wl) && near(dr, wr), "Reset after dry processing inconsistent");
}

template <typename Effect>
void blockTests()
{
    Effect block, samples;
    require(block.prepare(44100) && samples.prepare(44100), "Block prepare failed");
    float l[] {0.5f, -0.3f, 0.1f, 0.0f, 1.0f, -1.0f};
    float r[] {-0.2f, 0.6f, 0.0f, -0.4f, -1.0f, 1.0f};
    float sampleL[6], sampleR[6];
    for (int i = 0; i < 6; ++i)
    {
        sampleL[i] = l[i]; sampleR[i] = r[i];
        samples.processSample(sampleL[i], sampleR[i]);
    }
    require(block.process(l, r, 2) && block.process(l + 2, r + 2, 4), "Block failed");
    for (int i = 0; i < 6; ++i)
        require(near(l[i], sampleL[i]) && near(r[i], sampleR[i]), "Block boundary changed output");
    require(block.prepare(44100), "Reprepare failed");
    float a = 0.5f, b = -0.2f;
    block.processSample(a, b);
    require(near(a, sampleL[0]) && near(b, sampleR[0]), "Reprepare did not reset");
}

void testTube()
{
    TubeDrive tube;
    require(tube.prepare(48000), "Tube prepare failed");
    TubeDriveParameters p;
    p.drive = 3.0; p.bias = 0.4;
    require(tube.setParameters(p), "Tube parameters rejected");
    float l = 0.2f, r = -0.2f;
    tube.processSample(l, r);
    require(near(l, std::tanh(1.0) - std::tanh(0.4))
            && near(r, std::tanh(-0.2) - std::tanh(0.4))
            && !near(l, -r, 1.0e-3), "Tube transfer or bias incorrect");
    l = r = 0.0f;
    tube.processSample(l, r);
    require(l == 0.0f && r == 0.0f, "Tube bias introduced idle DC");
    l = 2.0f; r = -2.0f;
    tube.processSample(l, r);
    require(near(l, std::tanh(6.4) - std::tanh(0.4))
            && near(r, std::tanh(-5.6) - std::tanh(0.4)),
            "Tube incorrectly clipped input or output");
    l = std::numeric_limits<float>::max(); r = -l;
    tube.processSample(l, r);
    require(near(l, 1.0 - std::tanh(0.4)) && near(r, -1.0 - std::tanh(0.4)),
            "Extreme tube wet signal lost or clipped");
    p.bias = 0.76;
    require(!tube.setParameters(p) && tube.getParameters().bias == 0.4, "Invalid tube bias accepted");
    p.bias = 0; p.drive = 20.1;
    require(!tube.setParameters(p), "Invalid tube drive accepted");
}

void testTape()
{
    TapeSaturation tape;
    require(tape.prepare(48000), "Tape prepare failed");
    TapeSaturationParameters p;
    p.drive = 2.0; p.warmth = 1.0;
    require(tape.setParameters(p), "Tape parameters rejected");
    float l = 0.3f, r = 0.0f;
    tape.processSample(l, r);
    float first = l;
    for (int i = 0; i < 4800; ++i)
    {
        l = 0.3f; r = 0.0f;
        tape.processSample(l, r);
    }
    require(l > first + 0.1f && near(l, std::tanh(1.2), 1.0e-5) && r == 0.0f,
            "Tape memory or stereo independence incorrect");
    tape.reset();
    p.drive = 1; p.warmth = 0;
    require(tape.setParameters(p), "Tape settings rejected");
    l = 2.0f; r = -2.0f;
    tape.processSample(l, r);
    require(near(l, std::tanh(2.0)) && near(r, -std::tanh(2.0)),
            "Tape input incorrectly clipped");
    p.warmth = -0.01;
    require(!tape.setParameters(p), "Invalid tape warmth accepted");
    p.warmth = 0; p.drive = std::numeric_limits<double>::infinity();
    require(!tape.setParameters(p), "Invalid tape drive accepted");
}

void testAnalog()
{
    AnalogDistortion analog;
    require(analog.prepare(48000), "Analog prepare failed");
    AnalogDistortionParameters p;
    p.drive = 5; p.toneHz = 1000;
    require(analog.setParameters(p), "Analog parameters rejected");
    float l = 0.8f, r = -0.8f;
    analog.processSample(l, r);
    const double coefficient = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 1000 / 48000);
    require(near(l, coefficient) && near(r, -coefficient), "Hard clip/tone response incorrect");
    for (int i = 0; i < 1000; ++i)
    {
        l = 0.8f; r = -0.8f;
        analog.processSample(l, r);
    }
    require(near(l, 1.0) && near(r, -1.0), "Hard clipping did not settle");
    p.toneHz = 3501;
    require(!analog.setParameters(p), "Invalid tone accepted");
    p.toneHz = 1000; p.drive = 0.99;
    require(!analog.setParameters(p), "Invalid analog drive accepted");
}

void testCrusher()
{
    BitCrusher crusher;
    require(crusher.prepare(48000), "Crusher prepare failed");
    BitCrusherParameters p;
    p.bits = 3; p.holdSamples = 3;
    require(crusher.setParameters(p), "Crusher parameters rejected");
    const float left[] {0.5f, -1.0f, 0.0f, -0.8f, 1.0f, 1.0f, 0.1f};
    const float right[] {-0.4f, 1.0f, 1.0f, 0.7f, -1.0f, -1.0f, 0.0f};
    const double expectedL[] {2.0/3, 2.0/3, 2.0/3, -2.0/3, -2.0/3, -2.0/3, 0};
    const double expectedR[] {-1.0/3, -1.0/3, -1.0/3, 2.0/3, 2.0/3, 2.0/3, 0};
    for (int i = 0; i < 7; ++i)
    {
        float l = left[i], r = right[i];
        crusher.processSample(l, r);
        require(near(l, expectedL[i]) && near(r, expectedR[i]), "Quantization/hold incorrect");
    }
    crusher.reset();
    float a = 0.5f, b = 0;
    crusher.processSample(a, b);
    p.bits = 16; p.holdSamples = 1;
    require(crusher.setParameters(p), "Crusher update rejected");
    a = 0.1f; crusher.processSample(a, b);
    require(near(a, 2.0/3), "Crusher update changed held value");
    a = 0.1f; crusher.processSample(a, b);
    a = 0.1f; crusher.processSample(a, b);
    require(near(a, 0.1, 1.0 / 32767), "Crusher update did not apply on next capture");
    p.holdSamples = 3;
    p.bits = 1;
    require(!crusher.setParameters(p), "Invalid resolution accepted");
    p.bits = 16; p.holdSamples = 0;
    require(!crusher.setParameters(p), "Invalid hold accepted");
    p.holdSamples = 1;
    require(crusher.setParameters(p), "High resolution rejected");
    crusher.reset();
    float l = 0.12345f, r = -0.12345f;
    crusher.processSample(l, r);
    require(near(l, 0.12345, 1.0 / 32767) && near(r, -0.12345, 1.0 / 32767),
            "High-resolution quantization incorrect");
    l = 2.0f; r = -2.0f;
    crusher.processSample(l, r);
    require(l == 1.0f && r == -1.0f, "Crusher failed to clip normalized quantizer input");
}

void testFolder()
{
    Wavefolder folder;
    require(folder.prepare(48000), "Folder prepare failed");
    WavefolderParameters p;
    p.drive = 4;
    require(folder.setParameters(p), "Folder parameters rejected");
    float l = 0.5f, r = -0.5f;
    folder.processSample(l, r);
    require(near(l, 0.0) && near(r, 0.0), "First fold incorrect");
    l = 0.75f; r = -0.75f;
    folder.processSample(l, r);
    require(near(l, -1.0) && near(r, 1.0), "Multiple fold incorrect");
    p.drive = 1;
    require(folder.setParameters(p), "Unity folder drive rejected");
    l = 1.5f; r = -1.5f;
    folder.processSample(l, r);
    require(near(l, 0.5) && near(r, -0.5), "Folder clipped before folding");
    p.drive = 4;
    require(folder.setParameters(p), "Folder drive rejected");
    p.drive = 0.5;
    require(!folder.setParameters(p) && folder.getParameters().drive == 4,
            "Invalid folder drive changed parameters");
}
}

int main()
{
    try
    {
        commonTests<TubeDrive>();
        commonTests<TapeSaturation>();
        commonTests<AnalogDistortion>();
        commonTests<BitCrusher>();
        commonTests<Wavefolder>();
        blockTests<TubeDrive>();
        blockTests<TapeSaturation>();
        blockTests<AnalogDistortion>();
        blockTests<BitCrusher>();
        blockTests<Wavefolder>();
        dryStateTests<TubeDrive>();
        dryStateTests<TapeSaturation>();
        dryStateTests<AnalogDistortion>();
        dryStateTests<BitCrusher>();
        dryStateTests<Wavefolder>();
        testTube(); testTape(); testAnalog(); testCrusher(); testFolder();
        std::cout << "Distortion effects tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
