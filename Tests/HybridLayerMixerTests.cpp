#include "../Source/Engines/Hybrid/LayerMixer.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
}

int main()
{
    using coresynth::hybrid::LayerMixer;
    LayerMixer mixer;
    require(!mixer.prepare(0.0), "Invalid sample rate must be rejected");
    require(mixer.prepare(48000.0, 0.0), "Mixer preparation failed");

    std::array<LayerMixer::Frame, LayerMixer::layerCount> inputs {};
    inputs[0] = { 0.25f, -0.25f };
    require(mixer.setLayer(0, { 1.0f, 0.0f, true, false }), "Layer setup failed");
    auto output = mixer.processFrame(inputs);
    require(std::abs(output.left - 0.25f) < 1.0e-6f
            && std::abs(output.right + 0.25f) < 1.0e-6f,
            "Centered layer must preserve stereo input");

    inputs[1] = { 0.5f, 0.5f };
    require(mixer.setLayer(1, { 1.0f, 1.0f, true, false }), "Second layer setup failed");
    output = mixer.processFrame(inputs);
    require(std::abs(output.left - 0.25f) < 1.0e-5f
            && std::abs(output.right - 0.25f) < 1.0e-5f,
            "Right-panned layer must attenuate its left channel");

    require(mixer.setLayer(0, { 1.0f, 0.0f, true, true }), "Solo setup failed");
    output = mixer.processFrame(inputs);
    require(std::abs(output.left - 0.25f) < 1.0e-6f
            && std::abs(output.right + 0.25f) < 1.0e-6f,
            "Solo must exclude non-solo layers");

    require(!mixer.setLayer(LayerMixer::layerCount, {}), "Out-of-range layer must be rejected");
    require(!mixer.setLayer(0, { std::numeric_limits<float>::quiet_NaN(), 0.0f, true, false }),
            "Non-finite level must be rejected");

    inputs[0] = { std::numeric_limits<float>::infinity(), 0.0f };
    output = mixer.processFrame(inputs);
    require(std::isfinite(output.left) && std::isfinite(output.right),
            "Non-finite audio input must not escape the mixer");

    std::cout << "Hybrid layer mixer tests passed\n";
    return 0;
}
