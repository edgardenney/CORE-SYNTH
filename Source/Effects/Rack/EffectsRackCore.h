#pragma once

#include "../Filters/FilterEffects.h"
#include "../Utility/UtilityEffects.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace coresynth::effects
{
// Stereo, in-place, zero-latency core.
// One owner must serialize prepare, configuration, and processing. For audio
// use, apply configuration on the audio thread or synchronize outside process().
// No preset/state, parameter smoothing, oversampling or latency compensation is
// provided. The existing plugin effects and the larger effect catalog are separate.
//
// The rack dry signal is the input after inputGain. Output is
// outputGain * lerp(dry, serialSlotOutput, mix). Thus an empty or bypassed rack
// passes inputGain * outputGain * input regardless of rack mix.
// All gains are linear [0,4], mixes [0,1], drive [0,20], bias [-1,1].
// The stereo delay has a common time in milliseconds [1,2000] and independent
// channel feedback [-0.95,0.95]. Preparing resets all tails and allocates for
// rates up to 384 kHz; changing an effect type clears that slot's delay tail.
// Disabled delay slots advance their tails silently without accepting input;
// zero slot/rack mix still runs the delay and feeds it normally.
// Gain is in dB [-60,24]. DC removal has a cutoff in Hz [1,30]; changing
// cutoff preserves history, while preparation or changing type resets it.
// Disabled DC filters advance with silence; zero mix still feeds them.
// The four biquad filters use filterFrequencyHz [10, 0.49 * sample rate]
// and filterQ [0.1,10]. They require rates [8000,384000] Hz. Other effects
// retain the rack's existing (0,384000] Hz range. A filter may be configured
// before prepare, but prepare fails if its rate or frequency is incompatible.
// Invalid prepare disables the rack; setSlot rejects invalid filter values.
// Parametric EQ has three peaking bands with frequency/Q/gain; graphic EQ has
// five fixed centres (100, 250, 500, 1000, 2000 Hz), Q 1.4 and gain per band.
// EQ gain is [-24,24] dB and EQ rates and variable frequency limits match the
// filters. EQ histories and bypass behave like the filters.
// Each slot has independent stereo history. Type changes and prepare clear
// it; frequency/Q updates retain it. Disabled filters advance on silence;
// zero slot/rack mix still feeds them. No smoothing or crossfade is provided:
// callers must smooth automation to reduce clicks and switching transients.
// Finite out-of-range values are clamped; non-finite configurations are
// rejected without changing the existing slot or levels. Filter parameters
// are instead rejected when outside their ranges.
// Non-finite input samples become zero and overflowing output is saturated to
// the finite float range. The saturator can alias because it is not oversampled.
class EffectsRackCore
{
public:
    static constexpr std::size_t slotCount = 8;
    using Order = std::array<std::size_t, slotCount>;

    enum class Effect { none, saturator, delay, gain, dcRemover,
                        lowPass, highPass, bandPass, notch, parametricEQ, graphicEQ, wavefolder };

    struct Slot
    {
        Effect effect = Effect::none;
        bool enabled = false;
        float mix = 1.0f;
        float drive = 1.0f;
        float bias = 0.0f;
        float delayMs = 250.0f;
        float feedback = 0.35f;
        float gainDb = 0.0f;
        float cutoffHz = 10.0f;
        float filterFrequencyHz = 1000.0f;
        float filterQ = 0.70710678f;
        std::array<filters::EQBand, 3> eqBands {{{200, 1, 0}, {1000, 1, 0}, {3000, 1, 0}}};
        std::array<float, 5> graphicGains {};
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
        prepared = false;
        if (!std::isfinite(sampleRate) || sampleRate <= 0.0 || sampleRate > 384000.0)
            return false;
        for (const auto& slot : slots)
            if ((isFilter(slot.effect) || isEQ(slot.effect))
                && (!filters::detail::validRate(sampleRate)
                    || (isFilter(slot.effect) && !filters::detail::validFrequency(slot.filterFrequencyHz, sampleRate))
                    || (slot.effect == Effect::parametricEQ && !validBands(slot, sampleRate))))
                return false;
        try
        {
            std::array<DelayState, slotCount> fresh;
            const auto length = std::max<std::size_t>(
                2, static_cast<std::size_t>(std::ceil(sampleRate * 2.0)) + 1);
            for (auto& state : fresh)
            {
                state.left.assign(length, 0.0f);
                state.right.assign(length, 0.0f);
            }
            delayStates = std::move(fresh);
            rate = sampleRate;
            for (std::size_t i = 0; i < slotCount; ++i)
            {
                dcStates[i].prepare(rate, slots[i].cutoffHz);
                gainStates[i].setGainDb(slots[i].gainDb);
                filterStates[i].reset();
                parametricStates[i] = filters::ParametricEQ {};
                graphicStates[i] = filters::GraphicEQ {};
                if (filters::detail::validRate(rate))
                {
                    parametricStates[i].prepare(rate);
                    graphicStates[i].prepare(rate);
                    if (slots[i].effect == Effect::parametricEQ)
                        for (std::size_t b = 0; b < slots[i].eqBands.size(); ++b)
                            parametricStates[i].setBand(b, slots[i].eqBands[b]);
                    if (slots[i].effect == Effect::graphicEQ)
                        for (std::size_t b = 0; b < slots[i].graphicGains.size(); ++b)
                            graphicStates[i].setBand(b, graphicFrequencies[b], slots[i].graphicGains[b]);
                }
                if (isFilter(slots[i].effect))
                    filterStates[i].coefficients = filters::detail::design(
                        filterType(slots[i].effect), rate, slots[i].filterFrequencyHz,
                        slots[i].filterQ);
            }
            prepared = true;
            return true;
        }
        catch (const std::bad_alloc&)
        {
            return false;
        }
        catch (const std::length_error&)
        {
            return false;
        }
    }

    bool isPrepared() const noexcept { return prepared; }

    // Slot IDs are fixed array indices, independent of their processing order.
    bool setSlot(std::size_t id, Slot slot) noexcept
    {
        if (id >= slotCount || (slot.effect != Effect::none && slot.effect != Effect::saturator
                                && slot.effect != Effect::delay && slot.effect != Effect::gain
                                && slot.effect != Effect::dcRemover && slot.effect != Effect::wavefolder && !isFilter(slot.effect)
                                && !isEQ(slot.effect))
            || !std::isfinite(slot.mix) || !std::isfinite(slot.drive) || !std::isfinite(slot.bias)
            || !std::isfinite(slot.delayMs) || !std::isfinite(slot.feedback)
            || !std::isfinite(slot.gainDb) || !std::isfinite(slot.cutoffHz)
            || !std::isfinite(slot.filterFrequencyHz) || !std::isfinite(slot.filterQ)
            || slot.filterFrequencyHz < 10.0f || slot.filterFrequencyHz > 384000.0 * 0.49
            || !filters::detail::validQ(slot.filterQ)
            || !validBands(slot, prepared && slot.effect == Effect::parametricEQ ? rate : 384000.0)
            || !std::all_of(slot.graphicGains.begin(), slot.graphicGains.end(),
                            [](float gain) { return filters::detail::validGain(gain); })
            || (isEQ(slot.effect) && prepared && !filters::detail::validRate(rate))
            || (isFilter(slot.effect) && prepared
                && (!filters::detail::validRate(rate)
                    || !filters::detail::validFrequency(slot.filterFrequencyHz, rate))))
            return false;
        slot.mix = std::clamp(slot.mix, 0.0f, 1.0f);
        slot.drive = std::clamp(slot.drive, 0.0f, 20.0f);
        slot.bias = std::clamp(slot.bias, -1.0f, 1.0f);
        slot.delayMs = std::clamp(slot.delayMs, 1.0f, 2000.0f);
        slot.feedback = std::clamp(slot.feedback, -0.95f, 0.95f);
        slot.gainDb = std::clamp(slot.gainDb, -60.0f, 24.0f);
        slot.cutoffHz = std::clamp(slot.cutoffHz, 1.0f, 30.0f);
        if (slots[id].effect != slot.effect)
        {
            auto& state = delayStates[id];
            state.position = 0;
            state.valid = 0;
            dcStates[id].reset();
            filterStates[id].reset();
            parametricStates[id].reset();
            graphicStates[id].reset();
        }
        if (slot.gainDb < slots[id].gainDb || slot.gainDb > slots[id].gainDb)
            gainStates[id].setGainDb(slot.gainDb);
        if (prepared && (slot.cutoffHz < slots[id].cutoffHz || slot.cutoffHz > slots[id].cutoffHz))
            dcStates[id].setCutoffHz(slot.cutoffHz);
        if (prepared && isFilter(slot.effect)
            && (slot.effect != slots[id].effect
                || slot.filterFrequencyHz != slots[id].filterFrequencyHz
                || slot.filterQ != slots[id].filterQ))
            filterStates[id].coefficients = filters::detail::design(
                filterType(slot.effect), rate, slot.filterFrequencyHz, slot.filterQ);
        if (prepared && slot.effect == Effect::parametricEQ)
            for (std::size_t b = 0; b < slot.eqBands.size(); ++b)
                parametricStates[id].setBand(b, slot.eqBands[b]);
        if (prepared && slot.effect == Effect::graphicEQ)
            for (std::size_t b = 0; b < slot.graphicGains.size(); ++b)
                graphicStates[id].setBand(b, graphicFrequencies[b], slot.graphicGains[b]);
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
            processSample(left[i], right[i]);
        }
        return true;
    }

private:
    static constexpr std::array<double, 5> graphicFrequencies {100, 250, 500, 1000, 2000};
    static bool isEQ(Effect effect) noexcept
    {
        return effect == Effect::parametricEQ || effect == Effect::graphicEQ;
    }

    static bool validBands(const Slot& slot, double rate) noexcept
    {
        return std::all_of(slot.eqBands.begin(), slot.eqBands.end(), [rate](const filters::EQBand& band)
        {
            return filters::detail::validFrequency(band.frequencyHz, rate)
                && filters::detail::validQ(band.q) && filters::detail::validGain(band.gainDb);
        });
    }

    static bool isFilter(Effect effect) noexcept
    {
        return effect == Effect::lowPass || effect == Effect::highPass
               || effect == Effect::bandPass || effect == Effect::notch;
    }

    static filters::detail::Type filterType(Effect effect) noexcept
    {
        switch (effect)
        {
            case Effect::highPass: return filters::detail::Type::highPass;
            case Effect::bandPass: return filters::detail::Type::bandPass;
            case Effect::notch: return filters::detail::Type::notch;
            default: return filters::detail::Type::lowPass;
        }
    }

    struct DelayState
    {
        std::vector<float> left, right;
        std::size_t position = 0;
        std::size_t valid = 0;
    };

    static float bounded(double value) noexcept
    {
        constexpr double limit = std::numeric_limits<float>::max();
        return static_cast<float>(std::clamp(value, -limit, limit));
    }

    void processSample(float& left, float& right) const noexcept
    {
        const double dryLeft = (std::isfinite(left) ? static_cast<double>(left) : 0.0)
                               * levels.inputGain;
        const double dryRight = (std::isfinite(right) ? static_cast<double>(right) : 0.0)
                                * levels.inputGain;
        double wetLeft = dryLeft, wetRight = dryRight;
        for (const auto id : order)
        {
            const auto& slot = slots[id];
            if (slot.enabled && slot.effect == Effect::wavefolder && slot.mix > 0.0f)
            {
                constexpr double scale = 0.63661977236758134308;
                const auto fold = [&](double input)
                {
                    const double driven = std::clamp(input * slot.drive + slot.bias, -1000000.0, 1000000.0);
                    const double folded = std::asin(std::sin(std::remainder(driven, 6.2831853071795864769))) * scale;
                    return input * (1.0 - slot.mix) + folded * slot.mix;
                };
                wetLeft = fold(wetLeft);
                wetRight = fold(wetRight);
            }
            else if (slot.enabled && slot.effect == Effect::saturator && slot.mix > 0.0f)
            {
                const double bias = slot.bias;
                const auto saturate = [&](double wet)
                {
                    const double effected = std::tanh(wet * slot.drive + bias) - std::tanh(bias);
                    return wet * (1.0 - slot.mix) + effected * slot.mix;
                };
                wetLeft = saturate(wetLeft);
                wetRight = saturate(wetRight);
            }
            else if (slot.effect == Effect::delay)
            {
                auto& state = delayStates[id];
                const auto length = state.left.size();
                const double delay = std::clamp(rate * slot.delayMs / 1000.0,
                                                1.0, static_cast<double>(length - 1));
                const auto whole = static_cast<std::size_t>(delay);
                const auto fraction = delay - static_cast<double>(whole);
                const auto read = [&](const std::vector<float>& buffer, std::size_t age)
                {
                    return age <= state.valid ? static_cast<double>(
                        buffer[(state.position + length - age) % length]) : 0.0;
                };
                const auto interpolated = [&](const std::vector<float>& buffer)
                {
                    const auto first = read(buffer, whole);
                    return first + (read(buffer, std::min(whole + 1, length - 1)) - first) * fraction;
                };
                const double delayedLeft = interpolated(state.left), delayedRight = interpolated(state.right);
                state.left[state.position] = bounded((slot.enabled ? wetLeft : 0.0)
                                                     + delayedLeft * slot.feedback);
                state.right[state.position] = bounded((slot.enabled ? wetRight : 0.0)
                                                      + delayedRight * slot.feedback);
                state.position = (state.position + 1) % length;
                state.valid = std::min(state.valid + 1, length - 1);
                if (slot.enabled)
                {
                    wetLeft = wetLeft * (1.0 - slot.mix) + delayedLeft * slot.mix;
                    wetRight = wetRight * (1.0 - slot.mix) + delayedRight * slot.mix;
                }
            }
            else if (slot.effect == Effect::gain && slot.enabled)
            {
                float l = bounded(wetLeft), r = bounded(wetRight);
                gainStates[id].processSample(l, r);
                wetLeft += (l - wetLeft) * slot.mix;
                wetRight += (r - wetRight) * slot.mix;
            }
            else if (slot.effect == Effect::dcRemover)
            {
                float l = slot.enabled ? bounded(wetLeft) : 0.0f;
                float r = slot.enabled ? bounded(wetRight) : 0.0f;
                dcStates[id].processSample(l, r);
                if (slot.enabled)
                {
                    wetLeft += (l - wetLeft) * slot.mix;
                    wetRight += (r - wetRight) * slot.mix;
                }
            }
            else if (isFilter(slot.effect))
            {
                auto& state = filterStates[id];
                const double l = state.process(slot.enabled ? bounded(wetLeft) : 0.0f, 0);
                const double r = state.process(slot.enabled ? bounded(wetRight) : 0.0f, 1);
                if (slot.enabled)
                {
                    wetLeft += (l - wetLeft) * slot.mix;
                    wetRight += (r - wetRight) * slot.mix;
                }
            }
            else if (isEQ(slot.effect))
            {
                float l = slot.enabled ? bounded(wetLeft) : 0.0f;
                float r = slot.enabled ? bounded(wetRight) : 0.0f;
                if (slot.effect == Effect::parametricEQ)
                    parametricStates[id].process(&l, &r, 1);
                else
                    graphicStates[id].process(&l, &r, 1);
                if (slot.enabled)
                {
                    wetLeft += (l - wetLeft) * slot.mix;
                    wetRight += (r - wetRight) * slot.mix;
                }
            }
        }
        left = bounded((dryLeft * (1.0 - levels.mix) + wetLeft * levels.mix) * levels.outputGain);
        right = bounded((dryRight * (1.0 - levels.mix) + wetRight * levels.mix) * levels.outputGain);
    }

    bool prepared = false;
    double rate = 0.0;
    mutable std::array<DelayState, slotCount> delayStates {};
    std::array<GainUtility, slotCount> gainStates {};
    mutable std::array<DcOffsetRemover, slotCount> dcStates {};
    mutable std::array<filters::detail::Section, slotCount> filterStates {};
    mutable std::array<filters::ParametricEQ, slotCount> parametricStates {};
    mutable std::array<filters::GraphicEQ, slotCount> graphicStates {};
    std::array<Slot, slotCount> slots {};
    Order order { 0, 1, 2, 3, 4, 5, 6, 7 };
    Levels levels {};
};
} // namespace coresynth::effects
