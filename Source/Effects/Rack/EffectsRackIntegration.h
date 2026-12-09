#pragma once

#include "EffectsRackCore.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

namespace coresynth::effects
{
inline juce::String slotParameterId(std::size_t slot, const char* suffix)
{
    return "rack" + juce::String(static_cast<int>(slot + 1)) + "_" + suffix;
}

// All parameter pointers are resolved off the audio thread. The rack itself is
// owned exclusively by the audio thread after prepare().
class EffectsRackIntegration
{
public:
    explicit EffectsRackIntegration(juce::AudioProcessorValueTreeState& parameters)
    {
        enabled = parameters.getRawParameterValue("rack_enabled");
        input = parameters.getRawParameterValue("rack_input");
        output = parameters.getRawParameterValue("rack_output");
        mix = parameters.getRawParameterValue("rack_mix");
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            auto& p = slots[i];
            p.type = parameters.getRawParameterValue(slotParameterId(i, "type"));
            p.enabled = parameters.getRawParameterValue(slotParameterId(i, "enabled"));
            p.mix = parameters.getRawParameterValue(slotParameterId(i, "mix"));
            p.drive = parameters.getRawParameterValue(slotParameterId(i, "drive"));
            p.bias = parameters.getRawParameterValue(slotParameterId(i, "bias"));
            p.time = parameters.getRawParameterValue(slotParameterId(i, "time"));
            p.feedback = parameters.getRawParameterValue(slotParameterId(i, "feedback"));
            p.position = parameters.getRawParameterValue(slotParameterId(i, "position"));
            p.gain = parameters.getRawParameterValue(slotParameterId(i, "gain_db"));
            p.cutoff = parameters.getRawParameterValue(slotParameterId(i, "dc_cutoff"));
        }
    }

    double tailSeconds() const noexcept
    {
        const auto targets = readTargets();
        if (!targets.enabled || targets.levels.mix <= 0.0f)
            return 0.0;
        double result = 0.0;
        for (const auto& slot : targets.slot)
            if (slot.enabled && slot.effect == Core::Effect::delay && slot.mix > 0.0f)
            {
                const double feedback = std::abs(static_cast<double>(slot.feedback));
                const double repeats = feedback > 0.0
                    ? std::ceil(std::log(0.001) / std::log(feedback)) : 1.0;
                result += repeats * slot.delayMs / 1000.0;
            }
        return result;
    }

    bool hasPreparationError() const noexcept
    {
        return preparationError.load(std::memory_order_acquire);
    }

    void prepare(double rate)
    {
        ready = rack.prepare(rate);
        if (!ready)
        {
            preparationError.store(true, std::memory_order_release);
            return;
        }
        const auto targets = readTargets();
        order = targets.order;
        rack.setOrder(order);
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            auto& s = smooth[i];
            s.type = targets.slot[i].effect;
            initialise(s.mix, rate, targets.slot[i].enabled ? targets.slot[i].mix : 0.0f);
            initialise(s.drive, rate, targets.slot[i].drive);
            initialise(s.bias, rate, targets.slot[i].bias);
            initialise(s.time, rate, targets.slot[i].delayMs);
            initialise(s.feedback, rate, targets.slot[i].feedback);
            initialise(s.gain, rate, targets.slot[i].gainDb);
            initialise(s.cutoff, rate, targets.slot[i].cutoffHz);
            auto initial = targets.slot[i];
            initial.enabled = targets.enabled && initial.enabled;
            initial.mix = s.mix.getCurrentValue();
            rack.setSlot(i, initial);
        }
        initialise(inputSmooth, rate, targets.levels.inputGain);
        initialise(outputSmooth, rate, targets.levels.outputGain);
        initialise(mixSmooth, rate, targets.levels.mix);
        initialise(blend, rate, targets.enabled ? 1.0f : 0.0f);
        preparationError.store(false, std::memory_order_release);
    }

    void process(float* left, float* right, int count) noexcept
    {
        if (!ready || count <= 0)
            return;
        const auto targets = readTargets();
        inputSmooth.setTargetValue(targets.levels.inputGain);
        outputSmooth.setTargetValue(targets.levels.outputGain);
        mixSmooth.setTargetValue(targets.levels.mix);
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            auto& s = smooth[i];
            const auto& t = targets.slot[i];
            s.mix.setTargetValue(t.enabled ? t.mix : 0.0f);
            s.drive.setTargetValue(t.drive);
            s.bias.setTargetValue(t.bias);
            s.time.setTargetValue(t.delayMs);
            s.feedback.setTargetValue(t.feedback);
            s.gain.setTargetValue(t.gainDb);
            s.cutoff.setTargetValue(t.cutoffHz);
        }
        if (!targets.enabled && !blend.isSmoothing() && blend.getCurrentValue() <= 0.0f
            && std::all_of(smooth.begin(), smooth.end(), [](const SlotSmooth& s)
                           { return s.type == Core::Effect::none; })
            && std::all_of(targets.slot.begin(), targets.slot.end(), [](const Core::Slot& s)
                           { return s.effect == Core::Effect::none; }))
        {
            order = targets.order;
            rack.setOrder(order);
            inputSmooth.skip(count);
            outputSmooth.skip(count);
            mixSmooth.skip(count);
            for (auto& s : smooth)
            {
                s.mix.skip(count);
                s.drive.skip(count);
                s.bias.skip(count);
                s.time.skip(count);
                s.feedback.skip(count);
                s.gain.skip(count);
                s.cutoff.skip(count);
            }
            return;
        }
        for (int n = 0; n < count; ++n)
        {
            bool changing = order != targets.order;
            for (std::size_t i = 0; i < slots.size(); ++i)
                changing = changing || smooth[i].type != targets.slot[i].effect;
            blend.setTargetValue(changing ? 0.0f : (targets.enabled ? 1.0f : 0.0f));
            const auto amount = blend.getNextValue();
            if (changing && !blend.isSmoothing() && amount <= 0.0f)
            {
                order = targets.order;
                rack.setOrder(order);
                for (std::size_t i = 0; i < slots.size(); ++i)
                    smooth[i].type = targets.slot[i].effect;
            }
            rack.setLevels({ inputSmooth.getNextValue(), outputSmooth.getNextValue(),
                             mixSmooth.getNextValue() });
            for (std::size_t i = 0; i < slots.size(); ++i)
            {
                auto& s = smooth[i];
                EffectsRackCore::Slot slot;
                slot.effect = s.type;
                slot.mix = s.mix.getNextValue();
                // Feed during fade-out, then advance old tails without new input.
                // A zero wet setting alone is not a bypass.
                slot.enabled = (targets.enabled || amount > 0.0f)
                            && (targets.slot[i].enabled || slot.mix > 0.0f);
                slot.drive = s.drive.getNextValue();
                slot.bias = s.bias.getNextValue();
                slot.delayMs = s.time.getNextValue();
                slot.feedback = s.feedback.getNextValue();
                slot.gainDb = s.gain.getNextValue();
                slot.cutoffHz = s.cutoff.getNextValue();
                rack.setSlot(i, slot);
            }
            const float dryLeft = left[n], dryRight = right[n];
            if (amount > 0.0f || std::any_of(smooth.begin(), smooth.end(), [](const SlotSmooth& s)
                                             { return s.type != Core::Effect::none; }))
                rack.process(left + n, right + n, 1);
            // Avoid even roundoff changes to the legacy path at full bypass.
            if (amount <= 0.0f)
            {
                left[n] = dryLeft;
                right[n] = dryRight;
            }
            else if (amount < 1.0f)
            {
                left[n] = dryLeft + (left[n] - dryLeft) * amount;
                right[n] = dryRight + (right[n] - dryRight) * amount;
            }
        }
    }

private:
    using Smooth = juce::SmoothedValue<float>;
    using Core = EffectsRackCore;
    struct Parameters
    {
        std::atomic<float> *type {}, *enabled {}, *mix {}, *drive {}, *bias {},
                           *time {}, *feedback {}, *position {}, *gain {}, *cutoff {};
    };
    struct SlotSmooth
    {
        Core::Effect type = Core::Effect::none;
        Smooth mix, drive, bias, time, feedback, gain, cutoff;
    };
    struct Targets
    {
        bool enabled = false;
        Core::Levels levels;
        std::array<Core::Slot, Core::slotCount> slot;
        Core::Order order;
    };

    static void initialise(Smooth& value, double rate, float target)
    {
        value.reset(rate, 0.02);
        value.setCurrentAndTargetValue(target);
    }

    Targets readTargets() const noexcept
    {
        Targets t;
        const auto read = [](const std::atomic<float>* value, float low, float high, float fallback)
        {
            const auto v = value->load(std::memory_order_relaxed);
            return std::isfinite(v) ? std::clamp(v, low, high) : fallback;
        };
        t.enabled = read(enabled, 0.0f, 1.0f, 0.0f) >= 0.5f;
        t.levels = { read(input, 0.0f, 4.0f, 1.0f), read(output, 0.0f, 4.0f, 1.0f),
                     read(mix, 0.0f, 1.0f, 1.0f) };
        std::array<int, Core::slotCount> positions {};
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            const auto& p = slots[i];
            auto& s = t.slot[i];
            const int type = static_cast<int>(read(p.type, 0.0f, 127.0f, 0.0f));
            s.effect = type == 1 ? Core::Effect::saturator
                     : type == 2 ? Core::Effect::delay
                     : type == 3 ? Core::Effect::gain
                     : type == 4 ? Core::Effect::dcRemover : Core::Effect::none;
            s.enabled = read(p.enabled, 0.0f, 1.0f, 0.0f) >= 0.5f;
            s.mix = read(p.mix, 0.0f, 1.0f, 1.0f);
            s.drive = read(p.drive, 0.0f, 20.0f, 1.0f);
            s.bias = read(p.bias, -1.0f, 1.0f, 0.0f);
            s.delayMs = read(p.time, 1.0f, 2000.0f, 250.0f);
            s.feedback = read(p.feedback, -0.95f, 0.95f, 0.35f);
            s.gainDb = read(p.gain, -60.0f, 24.0f, 0.0f);
            s.cutoffHz = read(p.cutoff, 1.0f, 30.0f, 10.0f);
            positions[i] = static_cast<int>(read(p.position, 0.0f, 7.0f, static_cast<float>(i)));
            t.order[i] = i;
        }
        // Stable insertion sort avoids the allocation permitted by stable_sort.
        for (std::size_t i = 1; i < t.order.size(); ++i)
        {
            const auto id = t.order[i];
            auto j = i;
            while (j > 0 && positions[t.order[j - 1]] > positions[id])
            {
                t.order[j] = t.order[j - 1];
                --j;
            }
            t.order[j] = id;
        }
        return t;
    }

    Core rack;
    bool ready = false;
    std::atomic<bool> preparationError { false };
    std::atomic<float> *enabled {}, *input {}, *output {}, *mix {};
    std::array<Parameters, Core::slotCount> slots;
    std::array<SlotSmooth, Core::slotCount> smooth;
    Core::Order order {};
    Smooth inputSmooth, outputSmooth, mixSmooth, blend;
};
} // namespace coresynth::effects
