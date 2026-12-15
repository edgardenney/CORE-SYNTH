#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace coresynth::hybrid
{
// Five-source stereo summing stage for the Hybrid Engine.
// Source generation remains owned by the existing oscillator/sample engines.
// Configure on the control thread, then publish/copy settings at a safe block
// boundary before audio processing. processFrame() performs no allocation.
class LayerMixer final
{
public:
    static constexpr std::size_t layerCount = 5;

    struct Frame
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    struct LayerSettings
    {
        float level = 0.0f; // Linear gain [0, 2].
        float pan = 0.0f;   // Stereo balance [-1, 1].
        bool enabled = false;
        bool solo = false;
    };

    bool prepare(double sampleRate, double smoothingMilliseconds = 10.0) noexcept
    {
        if (!std::isfinite(sampleRate) || sampleRate < 8000.0 || sampleRate > 384000.0
            || !std::isfinite(smoothingMilliseconds)
            || smoothingMilliseconds < 0.0 || smoothingMilliseconds > 100.0)
        {
            prepared = false;
            return false;
        }

        const auto seconds = smoothingMilliseconds * 0.001;
        smoothingCoefficient = seconds <= 0.0
            ? 0.0f
            : static_cast<float>(std::exp(-1.0 / (seconds * sampleRate)));
        prepared = true;
        reset();
        return true;
    }

    bool setLayer(std::size_t index, LayerSettings settings) noexcept
    {
        if (index >= layerCount || !std::isfinite(settings.level) || !std::isfinite(settings.pan))
            return false;

        settings.level = clamp(settings.level, 0.0f, 2.0f);
        settings.pan = clamp(settings.pan, -1.0f, 1.0f);
        targets[index] = settings;
        return true;
    }

    const LayerSettings* getLayer(std::size_t index) const noexcept
    {
        return index < layerCount ? &targets[index] : nullptr;
    }

    void reset() noexcept
    {
        for (std::size_t i = 0; i < layerCount; ++i)
        {
            currentLevel[i] = targets[i].enabled ? targets[i].level : 0.0f;
            currentPan[i] = targets[i].pan;
        }
    }

    bool isPrepared() const noexcept { return prepared; }

    Frame processFrame(const std::array<Frame, layerCount>& inputs) noexcept
    {
        if (!prepared)
            return {};

        bool anySolo = false;
        for (const auto& layer : targets)
            anySolo = anySolo || (layer.enabled && layer.solo);

        Frame output {};
        for (std::size_t i = 0; i < layerCount; ++i)
        {
            const auto& settings = targets[i];
            const bool active = settings.enabled && (!anySolo || settings.solo);
            const float targetLevel = active ? settings.level : 0.0f;
            currentLevel[i] = targetLevel + smoothingCoefficient * (currentLevel[i] - targetLevel);
            currentPan[i] = settings.pan + smoothingCoefficient * (currentPan[i] - settings.pan);

            const auto& input = inputs[i];
            const float left = std::isfinite(input.left) ? input.left : 0.0f;
            const float right = std::isfinite(input.right) ? input.right : 0.0f;
            const float pan = clamp(currentPan[i], -1.0f, 1.0f);
            const float leftBalance = pan > 0.0f ? std::cos(pan * halfPi) : 1.0f;
            const float rightBalance = pan < 0.0f ? std::cos(-pan * halfPi) : 1.0f;
            output.left += left * currentLevel[i] * leftBalance;
            output.right += right * currentLevel[i] * rightBalance;
        }

        if (!std::isfinite(output.left)) output.left = 0.0f;
        if (!std::isfinite(output.right)) output.right = 0.0f;
        return output;
    }

private:
    static constexpr float halfPi = 1.57079632679489661923f;

    static float clamp(float value, float low, float high) noexcept
    {
        return value < low ? low : value > high ? high : value;
    }

    std::array<LayerSettings, layerCount> targets {};
    std::array<float, layerCount> currentLevel {};
    std::array<float, layerCount> currentPan {};
    float smoothingCoefficient = 0.0f;
    bool prepared = false;
};
}
