#pragma once

#include "EffectsRackCore.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <limits>

namespace coresynth::effects
{
inline juce::String slotParameterId(std::size_t slot, const char* suffix)
{
    return "rack" + juce::String(static_cast<int>(slot + 1)) + "_" + suffix;
}

inline juce::String eqParameterId(std::size_t slot, int band, const char* field, bool graphic = false)
{
    return "rack" + juce::String(static_cast<int>(slot + 1))
         + (graphic ? "_graphic" : "_eq") + juce::String(band + 1) + "_" + field;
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
            p.filterFrequency = parameters.getRawParameterValue(slotParameterId(i, "filter_frequency"));
            p.filterQ = parameters.getRawParameterValue(slotParameterId(i, "filter_q"));
            for (std::size_t b = 0; b < 3; ++b)
            {
                p.eqFrequency[b] = parameters.getRawParameterValue(eqParameterId(i, static_cast<int>(b), "frequency"));
                p.eqQ[b] = parameters.getRawParameterValue(eqParameterId(i, static_cast<int>(b), "q"));
                p.eqGain[b] = parameters.getRawParameterValue(eqParameterId(i, static_cast<int>(b), "gain"));
            }
            for (std::size_t b = 0; b < 5; ++b)
                p.graphicGain[b] = parameters.getRawParameterValue(eqParameterId(i, static_cast<int>(b), "gain", true));
        }
    }

    double tailSeconds() const noexcept
    {
        const auto targets = readTargets(false);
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
        sampleRate = rate;
        // Discard the previous configuration before preparing at a new rate:
        // old filter cutoffs may not be valid at the new Nyquist frequency.
        rack = Core {};
        ready = rack.prepare(rate);
        if (!ready)
        {
            preparationError.store(true, std::memory_order_release);
            return;
        }
        const auto targets = readTargets();
        const bool unsupported = hasUnsupportedFilters(targets);
        order = targets.order;
        rack.setOrder(order);
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            auto& s = smooth[i];
            s.type = unsupported ? Core::Effect::none : targets.slot[i].effect;
            initialise(s.mix, rate, targets.slot[i].enabled ? targets.slot[i].mix : 0.0f);
            initialise(s.drive, rate, targets.slot[i].drive);
            initialise(s.bias, rate, targets.slot[i].bias);
            initialise(s.time, rate, targets.slot[i].delayMs);
            initialise(s.feedback, rate, targets.slot[i].feedback);
            initialise(s.gain, rate, targets.slot[i].gainDb);
            initialise(s.cutoff, rate, targets.slot[i].cutoffHz);
            initialise(s.filterFrequency, rate, targets.slot[i].filterFrequencyHz);
            initialise(s.filterQ, rate, targets.slot[i].filterQ);
            for (std::size_t b = 0; b < 3; ++b)
            {
                initialise(s.eqFrequency[b], rate, static_cast<float>(targets.slot[i].eqBands[b].frequencyHz));
                initialise(s.eqQ[b], rate, static_cast<float>(targets.slot[i].eqBands[b].q));
                initialise(s.eqGain[b], rate, static_cast<float>(targets.slot[i].eqBands[b].gainDb));
            }
            for (std::size_t b = 0; b < 5; ++b)
                initialise(s.graphicGain[b], rate, targets.slot[i].graphicGains[b]);
            auto initial = targets.slot[i];
            initial.effect = s.type;
            initial.enabled = targets.enabled && initial.enabled;
            initial.mix = s.mix.getCurrentValue();
            if (!rack.setSlot(i, initial))
            {
                ready = false;
                preparationError.store(true, std::memory_order_release);
                return;
            }
        }
        initialise(inputSmooth, rate, targets.levels.inputGain);
        initialise(outputSmooth, rate, targets.levels.outputGain);
        initialise(mixSmooth, rate, targets.levels.mix);
        initialise(blend, rate, targets.enabled ? 1.0f : 0.0f);
        preparationError.store(unsupported, std::memory_order_release);
    }

    void process(float* left, float* right, int count) noexcept
    {
        if (!ready || count <= 0)
            return;
        const auto targets = readTargets();
        if (hasUnsupportedFilters(targets))
        {
            preparationError.store(true, std::memory_order_release);
            return;
        }
        preparationError.store(false, std::memory_order_release);
        const auto frequencyLimit = maxFilterFrequency();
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
            s.filterFrequency.setTargetValue(t.filterFrequencyHz);
            s.filterQ.setTargetValue(t.filterQ);
            for (std::size_t b = 0; b < 3; ++b)
            {
                s.eqFrequency[b].setTargetValue(static_cast<float>(t.eqBands[b].frequencyHz));
                s.eqQ[b].setTargetValue(static_cast<float>(t.eqBands[b].q));
                s.eqGain[b].setTargetValue(static_cast<float>(t.eqBands[b].gainDb));
            }
            for (std::size_t b = 0; b < 5; ++b)
                s.graphicGain[b].setTargetValue(t.graphicGains[b]);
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
                s.filterFrequency.skip(count);
                s.filterQ.skip(count);
                for (std::size_t b = 0; b < 3; ++b)
                {
                    s.eqFrequency[b].skip(count);
                    s.eqQ[b].skip(count);
                    s.eqGain[b].skip(count);
                }
                for (auto& gain : s.graphicGain)
                    gain.skip(count);
            }
            return;
        }
        const auto configureSlot = [&](std::size_t i, float amount)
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
            slot.filterFrequencyHz = std::clamp(s.filterFrequency.getNextValue(), 20.0f,
                                                frequencyLimit);
            slot.filterQ = std::clamp(s.filterQ.getNextValue(), 0.1f, 10.0f);
            for (std::size_t b = 0; b < 3; ++b)
                slot.eqBands[b] = { std::clamp(s.eqFrequency[b].getNextValue(), 20.0f, frequencyLimit),
                                    std::clamp(s.eqQ[b].getNextValue(), 0.1f, 10.0f),
                                    std::clamp(s.eqGain[b].getNextValue(), -24.0f, 24.0f) };
            for (std::size_t b = 0; b < 5; ++b)
                slot.graphicGains[b] = std::clamp(s.graphicGain[b].getNextValue(), -24.0f, 24.0f);
            return rack.setSlot(i, slot);
        };
        const auto fail = [&]
        {
            ready = false;
            preparationError.store(true, std::memory_order_release);
        };
        // A settled rack uses the same slot and level values for every sample.
        // Keep the per-sample path for bypass, switching and all automation ramps.
        if (targets.enabled && !blend.isSmoothing() && blend.getCurrentValue() >= 1.0f
            && !inputSmooth.isSmoothing() && !outputSmooth.isSmoothing() && !mixSmooth.isSmoothing()
            && order == targets.order)
        {
            bool settled = true;
            for (std::size_t i = 0; i < slots.size(); ++i)
                settled = settled && smooth[i].type == targets.slot[i].effect && !smooth[i].isSmoothing();
            if (settled)
            {
                rack.setLevels({ inputSmooth.getNextValue(), outputSmooth.getNextValue(),
                                 mixSmooth.getNextValue() });
                for (std::size_t i = 0; i < slots.size(); ++i)
                    if (!configureSlot(i, 1.0f))
                    {
                        fail();
                        return;
                    }
                rack.process(left, right, static_cast<std::size_t>(count));
                return;
            }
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
                if (!configureSlot(i, amount))
                {
                    fail();
                    return;
                }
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
                const auto crossfade = [amount](float dry, float wet)
                {
                    constexpr double limit = std::numeric_limits<float>::max();
                    const double d = std::isfinite(dry) ? dry : 0.0;
                    const double w = std::isfinite(wet) ? wet : 0.0;
                    return static_cast<float>(std::clamp(d + (w - d) * amount, -limit, limit));
                };
                left[n] = crossfade(dryLeft, left[n]);
                right[n] = crossfade(dryRight, right[n]);
            }
        }
    }

private:
    using Smooth = juce::SmoothedValue<float>;
    using Core = EffectsRackCore;
    struct Parameters
    {
        std::atomic<float> *type {}, *enabled {}, *mix {}, *drive {}, *bias {},
                           *time {}, *feedback {}, *position {}, *gain {}, *cutoff {},
                           *filterFrequency {}, *filterQ {};
        std::array<std::atomic<float>*, 3> eqFrequency {}, eqQ {}, eqGain {};
        std::array<std::atomic<float>*, 5> graphicGain {};
    };
    struct SlotSmooth
    {
        Core::Effect type = Core::Effect::none;
        Smooth mix, drive, bias, time, feedback, gain, cutoff, filterFrequency, filterQ;
        std::array<Smooth, 3> eqFrequency, eqQ, eqGain;
        std::array<Smooth, 5> graphicGain;

        bool isSmoothing() const noexcept
        {
            if (mix.isSmoothing() || drive.isSmoothing() || bias.isSmoothing()
                || time.isSmoothing() || feedback.isSmoothing() || gain.isSmoothing()
                || cutoff.isSmoothing() || filterFrequency.isSmoothing() || filterQ.isSmoothing())
                return true;
            const auto running = [](const Smooth& value) { return value.isSmoothing(); };
            return std::any_of(eqFrequency.begin(), eqFrequency.end(), running)
                || std::any_of(eqQ.begin(), eqQ.end(), running)
                || std::any_of(eqGain.begin(), eqGain.end(), running)
                || std::any_of(graphicGain.begin(), graphicGain.end(), running);
        }
    };
    struct Targets
    {
        bool enabled = false;
        Core::Levels levels;
        std::array<Core::Slot, Core::slotCount> slot;
        Core::Order order;
    };

    bool hasUnsupportedFilters(const Targets& targets) const noexcept
    {
        return sampleRate < 8000.0
            && std::any_of(targets.slot.begin(), targets.slot.end(), [](const Core::Slot& slot)
            {
                return slot.effect == Core::Effect::lowPass || slot.effect == Core::Effect::highPass
                    || slot.effect == Core::Effect::bandPass || slot.effect == Core::Effect::notch
                    || slot.effect == Core::Effect::parametricEQ || slot.effect == Core::Effect::graphicEQ;
            });
    }

    float maxFilterFrequency() const noexcept
    {
        return sampleRate >= 8000.0 && sampleRate <= 384000.0
            ? std::min(20000.0f, std::nextafter(static_cast<float>(sampleRate * 0.49), 0.0f))
            : 20000.0f;
    }

    static void initialise(Smooth& value, double rate, float target)
    {
        value.reset(rate, 0.02);
        value.setCurrentAndTargetValue(target);
    }

    // Tail queries can run concurrently with prepare and do not need the
    // audio-thread sample rate or Nyquist-limited filter values.
    Targets readTargets(bool limitFilterFrequency = true) const noexcept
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
                     : type == 4 ? Core::Effect::dcRemover
                     : type == 5 ? Core::Effect::lowPass
                     : type == 6 ? Core::Effect::highPass
                     : type == 7 ? Core::Effect::bandPass
                     : type == 8 ? Core::Effect::notch
                     : type == 9 ? Core::Effect::parametricEQ
                     : type == 10 ? Core::Effect::graphicEQ
                     : type == 11 ? Core::Effect::wavefolder : Core::Effect::none;
            s.enabled = read(p.enabled, 0.0f, 1.0f, 0.0f) >= 0.5f;
            s.mix = read(p.mix, 0.0f, 1.0f, 1.0f);
            s.drive = read(p.drive, 0.0f, 20.0f, 1.0f);
            s.bias = read(p.bias, -1.0f, 1.0f, 0.0f);
            s.delayMs = read(p.time, 1.0f, 2000.0f, 250.0f);
            s.feedback = read(p.feedback, -0.95f, 0.95f, 0.35f);
            s.gainDb = read(p.gain, -60.0f, 24.0f, 0.0f);
            s.cutoffHz = read(p.cutoff, 1.0f, 30.0f, 10.0f);
            s.filterFrequencyHz = std::min(read(p.filterFrequency, 20.0f, 20000.0f, 1000.0f),
                                           limitFilterFrequency ? maxFilterFrequency() : 20000.0f);
            s.filterQ = read(p.filterQ, 0.1f, 10.0f, 0.70710678f);
            constexpr std::array<float, 3> defaults {200, 1000, 3000};
            for (std::size_t b = 0; b < 3; ++b)
                s.eqBands[b] = { std::min(read(p.eqFrequency[b], 20, 20000, defaults[b]),
                                           limitFilterFrequency ? maxFilterFrequency() : 20000.0f),
                                 read(p.eqQ[b], 0.1f, 10, 1),
                                 read(p.eqGain[b], -24, 24, 0) };
            for (std::size_t b = 0; b < 5; ++b)
                s.graphicGains[b] = read(p.graphicGain[b], -24, 24, 0);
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
    double sampleRate = 0.0;
    bool ready = false;
    std::atomic<bool> preparationError { false };
    std::atomic<float> *enabled {}, *input {}, *output {}, *mix {};
    std::array<Parameters, Core::slotCount> slots;
    std::array<SlotSmooth, Core::slotCount> smooth;
    Core::Order order {};
    Smooth inputSmooth, outputSmooth, mixSmooth, blend;
};
} // namespace coresynth::effects
