#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace coresynth::effects
{
// Standalone stereo, in-place, zero-latency core; not connected to the plugin.
// One owner must serialize prepare, configuration, and processing. For audio
// use, apply configuration on the audio thread or synchronize outside process().
// No preset/state, parameter smoothing, oversampling or latency compensation is
// provided. The existing plugin effects and the larger effect catalog are separate.
//
// The rack dry signal is the input after inputGain. Output is
// outputGain * lerp(dry, serialSlotOutput, mix). Thus an empty or bypassed rack
// passes inputGain * outputGain * input regardless of rack mix.
// All gains are linear [0,4], mixes [0,1], drive [0,20], bias [-1,1].
// Finite out-of-range values are clamped; non-finite configurations are
// rejected without changing the existing slot or levels.
// Non-finite input samples become zero and overflowing output is saturated to
// the finite float range. The saturator can alias because it is not oversampled.
class EffectsRackCore
{
public:
    static constexpr std::size_t slotCount = 8;
    using Order = std::array<std::size_t, slotCount>;

    enum class Effect { none, saturator };

    struct Slot
    {
        Effect effect = Effect::none;
        bool enabled = false;
        float mix = 1.0f;
        float drive = 1.0f;
        float bias = 0.0f;
    };

    struct Levels
    {
        float inputGain = 1.0f;
        float outputGain = 1.0f;
        float mix = 1.0f;
    };

    // Invalid preparation disables processing until a valid call to prepare.
    bool prepare(double sampleRate) noexcept
    {
        prepared = std::isfinite(sampleRate) && sampleRate > 0.0;
        return prepared;
    }

    bool isPrepared() const noexcept { return prepared; }

    // Slot IDs are fixed array indices, independent of their processing order.
    bool setSlot(std::size_t id, Slot slot) noexcept
    {
        if (id >= slotCount || (slot.effect != Effect::none && slot.effect != Effect::saturator)
            || !std::isfinite(slot.mix) || !std::isfinite(slot.drive) || !std::isfinite(slot.bias))
            return false;
        slot.mix = std::clamp(slot.mix, 0.0f, 1.0f);
        slot.drive = std::clamp(slot.drive, 0.0f, 20.0f);
        slot.bias = std::clamp(slot.bias, -1.0f, 1.0f);
        slots[id] = slot;
        return true;
    }

    // Returns nullptr for an invalid identity. The pointer remains valid for
    // this object's lifetime, but must not be used concurrently with mutation.
    const Slot* getSlot(std::size_t id) const noexcept
    {
        return id < slotCount ? &slots[id] : nullptr;
    }

    bool setOrder(const Order& proposed) noexcept
    {
        std::array<bool, slotCount> seen {};
        for (auto id : proposed)
        {
            if (id >= slotCount || seen[id])
                return false;
            seen[id] = true;
        }
        order = proposed;
        return true;
    }

    Order getOrder() const noexcept { return order; }

    bool setLevels(Levels value) noexcept
    {
        if (!std::isfinite(value.inputGain) || !std::isfinite(value.outputGain)
            || !std::isfinite(value.mix))
            return false;
        value.inputGain = std::clamp(value.inputGain, 0.0f, 4.0f);
        value.outputGain = std::clamp(value.outputGain, 0.0f, 4.0f);
        value.mix = std::clamp(value.mix, 0.0f, 1.0f);
        levels = value;
        return true;
    }

    Levels getLevels() const noexcept { return levels; }

    // Channels must point to separate, non-overlapping arrays of at least count
    // floats. Any block size is supported. A zero-length block needs no pointers.
    // On failure neither channel is touched. No allocation, locks or I/O here.
    bool process(float* left, float* right, std::size_t count) const noexcept
    {
        if (!prepared || (count != 0 && (left == nullptr || right == nullptr || left == right)))
            return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            left[i] = processSample(left[i]);
            right[i] = processSample(right[i]);
        }
        return true;
    }

private:
    float processSample(float input) const noexcept
    {
        const double dry = (std::isfinite(input) ? static_cast<double>(input) : 0.0)
                           * levels.inputGain;
        double wet = dry;
        for (const auto id : order)
        {
            const auto& slot = slots[id];
            if (slot.enabled && slot.effect == Effect::saturator && slot.mix > 0.0f)
            {
                const double bias = slot.bias;
                const double effected = std::tanh(wet * slot.drive + bias) - std::tanh(bias);
                wet = wet * (1.0 - slot.mix) + effected * slot.mix;
            }
        }
        const double output = (dry * (1.0 - levels.mix) + wet * levels.mix) * levels.outputGain;
        constexpr double limit = std::numeric_limits<float>::max();
        return static_cast<float>(std::clamp(output, -limit, limit));
    }

    bool prepared = false;
    std::array<Slot, slotCount> slots {};
    Order order { 0, 1, 2, 3, 4, 5, 6, 7 };
    Levels levels {};
};
} // namespace coresynth::effects
