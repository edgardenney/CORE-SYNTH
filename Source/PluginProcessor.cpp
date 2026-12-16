#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "Engines/Analog/AnalogOscillator.h"
#include <chrono>
#include <cstring>

namespace
{
constexpr const char* wavetableIds[] { "osc1_wavetable", "osc2_wavetable", "osc3_wavetable" };
constexpr const char* positionIds[] { "osc1_wt_position", "osc2_wt_position", "osc3_wt_position" };
constexpr const char* sampleEnabledIds[] { "osc1_sample_enabled", "osc2_sample_enabled", "osc3_sample_enabled" };
constexpr const char* sampleLoopIds[] { "osc1_sample_loop", "osc2_sample_loop", "osc3_sample_loop" };
constexpr const char* samplePositionIds[] { "osc1_sample_position", "osc2_sample_position", "osc3_sample_position" };
constexpr const char* granularEnabledIds[] { "osc1_granular_enabled", "osc2_granular_enabled", "osc3_granular_enabled" };
constexpr const char* granularSizeIds[] { "osc1_grain_size", "osc2_grain_size", "osc3_grain_size" };
constexpr const char* granularDensityIds[] { "osc1_grain_density", "osc2_grain_density", "osc3_grain_density" };
constexpr const char* granularPositionIds[] { "osc1_grain_position", "osc2_grain_position", "osc3_grain_position" };
constexpr const char* granularPitchIds[] { "osc1_grain_pitch", "osc2_grain_pitch", "osc3_grain_pitch" };

float parameterValue(juce::AudioProcessorValueTreeState& p, const char* id)
{
    return p.getRawParameterValue(id)->load();
}

void restoreParameterState(juce::AudioProcessorValueTreeState& parameters, juce::ValueTree state)
{
    juce::StringArray missing;
    for (int i = 1; i <= 4; ++i)
    {
        const auto id = "osc" + juce::String(i) + "_pulse_width";
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
        for (const auto* suffix : { "_unison", "_unison_detune", "_unison_spread", "_fm_ratio", "_fm_index", "_fm_feedback" })
        {
            const auto unisonId = "osc" + juce::String(i) + suffix;
            if (!state.getChildWithProperty("id", unisonId).isValid())
                missing.add(unisonId);
        }
    }
    for (int i = 1; i <= 3; ++i)
        for (const auto* suffix : { "_wavetable", "_wt_position", "_sample_enabled",
                                    "_sample_loop", "_sample_position", "_granular_enabled",
                                    "_grain_size", "_grain_density", "_grain_position", "_grain_pitch" })
        {
            const auto id = "osc" + juce::String(i) + suffix;
            if (!state.getChildWithProperty("id", id).isValid())
                missing.add(id);
        }
    for (const auto* id : { "sub_level", "sub_wave", "sub_octave", "noise_level",
                            "sampler_root", "sampler_tune", "sampler_start", "sampler_loop", "sampler_pan" })
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto& ids : { coresynth::modulation::lfoShapeIds, coresynth::modulation::lfoSyncIds,
                             coresynth::modulation::lfoDivisionIds, coresynth::modulation::lfoRateIds })
        for (const auto* id : ids)
            if (!state.getChildWithProperty("id", id).isValid())
                missing.add(id);
    for (const auto& ids : { coresynth::modulation::modEnvelopeAttackIds, coresynth::modulation::modEnvelopeDecayIds,
                             coresynth::modulation::modEnvelopeSustainIds, coresynth::modulation::modEnvelopeReleaseIds })
        for (const auto* id : ids)
            if (!state.getChildWithProperty("id", id).isValid())
                missing.add(id);
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto* id : coresynth::modulation::extraSourceParameterIdsByRoute)
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto* id : coresynth::modulation::macroParameterIds)
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto* id : coresynth::modulation::macroSourceParameterIds)
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto* id : coresynth::modulation::sampleDestinationParameterIdsByRoute)
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto* id : { "rack_enabled", "rack_input", "rack_output", "rack_mix",
                            "spectral_freeze", "spectral_blur", "spectral_shift", "spectral_mix" })
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (const auto& id : coresynth::modulation::haloParameterIds())
        if (!state.getChildWithProperty("id", id).isValid())
            missing.add(id);
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
        for (const auto* suffix : { "type", "enabled", "mix", "drive", "bias", "time",
                                    "feedback", "position", "gain_db", "dc_cutoff",
                                    "filter_frequency", "filter_q" })
        {
            const auto id = coresynth::effects::slotParameterId(i, suffix);
            if (!state.getChildWithProperty("id", id).isValid())
                missing.add(id);
        }
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        for (int b = 0; b < 3; ++b)
            for (const auto* field : { "frequency", "q", "gain" })
            {
                const auto id = coresynth::effects::eqParameterId(i, b, field);
                if (!state.getChildWithProperty("id", id).isValid())
                    missing.add(id);
            }
        for (int b = 0; b < 5; ++b)
        {
            const auto id = coresynth::effects::eqParameterId(i, b, "gain", true);
            if (!state.getChildWithProperty("id", id).isValid())
                missing.add(id);
        }
    }
    for (int i = 1; i <= static_cast<int>(sampleSlotCount); ++i)
    {
        const auto prefix = "sample" + juce::String(i);
        state.removeProperty(prefix + "_data", nullptr);
        state.removeProperty(prefix + "_name", nullptr);
    }
    parameters.replaceState(state);
    for (const auto& id : missing)
        if (auto* parameter = parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
}

using SourceValues = std::array<float, static_cast<std::size_t>(coresynth::modulation::Source::count)>;

float routeSourceValue(int source, int macroSource, float macroValue, const SourceValues& values)
{
    if (macroSource != 0)
        return macroValue;
    return source > 0 && source < static_cast<int>(values.size())
        ? values[static_cast<std::size_t>(source)] : 0.0f;
}

struct LfoSettings
{
    std::array<float, coresynth::modulation::lfoCount> rates {};
    std::array<coresynth::modulation::LfoShape, coresynth::modulation::lfoCount> shapes {};
};

LfoSettings readLfoSettings(juce::AudioProcessorValueTreeState& parameters, double bpm)
{
    LfoSettings settings;
    for (std::size_t i = 0; i < coresynth::modulation::lfoCount; ++i)
    {
        settings.rates[i] = coresynth::modulation::lfoRateHz(
            parameterValue(parameters, coresynth::modulation::lfoRateIds[i]),
            parameterValue(parameters, coresynth::modulation::lfoSyncIds[i]) >= 0.5f,
            static_cast<int>(parameterValue(parameters, coresynth::modulation::lfoDivisionIds[i])),
            bpm);
        settings.shapes[i] = static_cast<coresynth::modulation::LfoShape>(juce::jlimit(
            0, static_cast<int>(coresynth::modulation::LfoShape::count) - 1,
            static_cast<int>(parameterValue(parameters, coresynth::modulation::lfoShapeIds[i]))));
    }
    return settings;
}

float selectedMacroValue(const coresynth::modulation::MacroSnapshot& macros, int source)
{
    return source > 0 && source <= coresynth::modulation::macroCount
        ? macros.values[static_cast<std::size_t>(source - 1)] : 0.0f;
}

void publishPeak(std::atomic<float>& destination, float peak)
{
    auto current = destination.load(std::memory_order_relaxed);
    while (peak > current
           && !destination.compare_exchange_weak(current, peak,
                                                  std::memory_order_relaxed,
                                                  std::memory_order_relaxed))
    {
    }
}

juce::dsp::StateVariableTPTFilterType filterType(int type)
{
    switch (type)
    {
        case 1: return juce::dsp::StateVariableTPTFilterType::bandpass;
        case 2: return juce::dsp::StateVariableTPTFilterType::highpass;
        default: return juce::dsp::StateVariableTPTFilterType::lowpass;
    }
}
}

juce::AudioProcessorValueTreeState::ParameterLayout CORESynthAudioProcessor::createParameters()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> parameters;

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("master", "Master", 0.0f, 1.0f, 0.8f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("glide", "Glide", 0.0f, 1.0f, 0.02f));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("transpose", "Transpose", -24, 24, 0));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("bend_range", "Pitch Bend Range", 1, 24, 2));

    for (int i = 1; i <= 4; ++i)
    {
        juce::String prefix = "osc" + juce::String(i);
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_level",
            "OSC " + juce::String(i) + " Level", 0.0f, 1.0f, i == 1 ? 0.8f : 0.3f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_detune",
            "OSC " + juce::String(i) + " Detune", -24.0f, 24.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_pan",
            "OSC " + juce::String(i) + " Pan", -1.0f, 1.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_pulse_width",
            "OSC " + juce::String(i) + " Pulse Width", 0.05f, 0.95f, 0.5f));
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(prefix + "_type",
            "OSC " + juce::String(i) + " Type", 0, 3, 1));
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(prefix + "_engine",
            "OSC " + juce::String(i) + " Engine", 0, 3, i == 1 ? 0 : 1));
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(prefix + "_engine_ext",
            "OSC " + juce::String(i) + " Extended Engine", 0, 2, 0));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_pd_shape",
            "OSC " + juce::String(i) + " PD Shape", 0.05f, 0.95f, 0.5f));
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(prefix + "_unison",
            "OSC " + juce::String(i) + " Unison Voices", 1, 8, 1));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_unison_detune",
            "OSC " + juce::String(i) + " Unison Detune", 0.0f, 1.0f, 0.2f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_unison_spread",
            "OSC " + juce::String(i) + " Unison Spread", 0.0f, 1.0f, 0.5f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_fm_ratio",
            "OSC " + juce::String(i) + " FM Ratio", 0.25f, 16.0f, 2.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_fm_index",
            "OSC " + juce::String(i) + " FM Index", 0.0f, 12.0f, 2.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_fm_feedback",
            "OSC " + juce::String(i) + " FM Feedback", 0.0f, 0.95f, 0.0f));
    }

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "sub_level", "Sub Level", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        "sub_wave", "Sub Wave", juce::StringArray { "Sine", "Square" }, 0));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        "sub_octave", "Sub Octave", juce::StringArray { "-1 Octave", "-2 Octaves" }, 0));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "noise_level", "Sampler Level", 0.0f, 1.0f, 0.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("cutoff1", "Filter 1 Cutoff", 30.0f, 20000.0f, 1600.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("resonance1", "Filter 1 Resonance", 0.1f, 18.0f, 1.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("filter1_type", "Filter 1 Type", 0, 3, 0));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("cutoff2", "Filter 2 Cutoff", 30.0f, 20000.0f, 10000.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("resonance2", "Filter 2 Resonance", 0.1f, 18.0f, 0.7f));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("filter2_type", "Filter 2 Type", 0, 3, 0));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("attack", "Attack", 0.001f, 5.0f, 0.02f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("decay", "Decay", 0.001f, 5.0f, 0.2f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("sustain", "Sustain", 0.0f, 1.0f, 0.75f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("release", "Release", 0.001f, 10.0f, 0.5f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("lfo_rate", "LFO Rate", 0.05f, 20.0f, 2.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("lfo_depth", "LFO Depth", 0.0f, 1.0f, 0.25f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_lfo_cutoff", "LFO -> Cutoff", -1.0f, 1.0f, 0.2f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_lfo_pitch", "LFO -> Pitch", -1.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_lfo_pan", "LFO -> Pan", -1.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_env_cutoff", "Envelope -> Cutoff", -1.0f, 1.0f, 0.35f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_env_pitch", "Envelope -> Pitch", -1.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_vel_cutoff", "Velocity -> Cutoff", -1.0f, 1.0f, 0.15f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("mx_vel_level", "Velocity -> Level", -1.0f, 1.0f, 0.5f));

    for (int i = 1; i <= coresynth::modulation::routeCount; ++i)
    {
        const auto prefix = "mod_route" + juce::String(i);
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            prefix + "_source", "Mod Route " + juce::String(i) + " Source",
            coresynth::modulation::sourceNames(), 0));
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            prefix + "_destination", "Mod Route " + juce::String(i) + " Destination",
            coresynth::modulation::destinationNames(), 0));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_depth", "Mod Route " + juce::String(i) + " Depth", -1.0f, 1.0f, 0.0f));
    }

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_drive", "Drive", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_drive_mix", "Drive Mix", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_delay_time", "Delay Time", 20.0f, 1200.0f, 360.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_delay_feedback", "Delay Feedback", 0.0f, 0.9f, 0.25f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_delay_mix", "Delay Mix", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_reverb_room", "Reverb Room", 0.1f, 1.0f, 0.5f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_reverb_damping", "Reverb Damping", 0.0f, 1.0f, 0.5f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("fx_reverb_mix", "Reverb Mix", 0.0f, 1.0f, 0.0f));

    for (std::size_t i = 0; i < coresynth::modulation::auxiliaryDestinationParameterIdsByRoute.size(); ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::auxiliaryDestinationParameterIdsByRoute[i],
            "Mod Route " + juce::String(static_cast<int>(i + 1)) + " Additional Destination",
            coresynth::modulation::auxiliaryDestinationNames(), 0));
    for (std::size_t i = 0; i < coresynth::modulation::extraSourceParameterIdsByRoute.size(); ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::extraSourceParameterIdsByRoute[i],
            "Mod Route " + juce::String(static_cast<int>(i + 1)) + " Extra Source",
            coresynth::modulation::extraSourceNames(), 0));

    for (std::size_t i = 0; i < coresynth::modulation::macroParameterIds.size(); ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            coresynth::modulation::macroParameterIds[i], "Macro " + juce::String(static_cast<int>(i + 1)),
            0.0f, 1.0f, 0.0f));
    for (std::size_t i = 0; i < coresynth::modulation::macroSourceParameterIds.size(); ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::macroSourceParameterIds[i],
            "Mod Route " + juce::String(static_cast<int>(i + 1)) + " Macro Source",
            coresynth::modulation::macroSourceNames(), 0));

    for (int i = 1; i <= 3; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            prefix + "_wavetable", "OSC " + juce::String(i) + " Wavetable", false));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_wt_position", "OSC " + juce::String(i) + " Wavetable Position", 0.0f, 1.0f, 0.0f));
    }
    for (int i = 1; i <= 3; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            prefix + "_sample_enabled", "OSC " + juce::String(i) + " Sample", false));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            prefix + "_sample_loop", "OSC " + juce::String(i) + " Sample Loop", false));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_sample_position", "OSC " + juce::String(i) + " Sample Position", 0.0f, 1.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            prefix + "_granular_enabled", "OSC " + juce::String(i) + " Granular", false));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_grain_size", "OSC " + juce::String(i) + " Grain Size (ms)",
            2.0f, 500.0f, 100.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_grain_density", "OSC " + juce::String(i) + " Grain Density (Hz)",
            0.0f, 200.0f, 20.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_grain_position", "OSC " + juce::String(i) + " Grain Position",
            0.0f, 1.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            prefix + "_grain_pitch", "OSC " + juce::String(i) + " Grain Pitch",
            -48.0f, 48.0f, 0.0f));
    }
    for (std::size_t i = 0; i < coresynth::modulation::sampleDestinationParameterIdsByRoute.size(); ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::sampleDestinationParameterIdsByRoute[i],
            "Mod Route " + juce::String(static_cast<int>(i + 1)) + " Sample Destination",
            coresynth::modulation::sampleDestinationNames(), 0));

    parameters.push_back(std::make_unique<juce::AudioParameterBool>("rack_enabled", "Rack Enabled", false));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("rack_input", "Rack Input", 0.0f, 4.0f, 1.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("rack_output", "Rack Output", 0.0f, 4.0f, 1.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("rack_mix", "Rack Mix", 0.0f, 1.0f, 1.0f));
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto id = [i](const char* suffix) { return coresynth::effects::slotParameterId(i, suffix); };
        const auto name = "Rack Slot " + juce::String(static_cast<int>(i + 1)) + " ";
        // A fixed numeric range preserves normalized host automation as effects are added.
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(id("type"), name + "Type", 0, 127, 0));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(id("enabled"), name + "Enabled", false));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("mix"), name + "Mix", 0.0f, 1.0f, 1.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("drive"), name + "Drive", 0.0f, 20.0f, 1.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("bias"), name + "Bias", -1.0f, 1.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("time"), name + "Delay Time", 1.0f, 2000.0f, 250.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("feedback"), name + "Delay Feedback", -0.95f, 0.95f, 0.35f));
        parameters.push_back(std::make_unique<juce::AudioParameterInt>(id("position"), name + "Order", 0, 7, static_cast<int>(i)));
    }
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto id = [i](const char* suffix) { return coresynth::effects::slotParameterId(i, suffix); };
        const auto name = "Rack Slot " + juce::String(static_cast<int>(i + 1)) + " ";
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("gain_db"), name + "Gain dB", -60.0f, 24.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(id("dc_cutoff"), name + "DC Cutoff Hz", 1.0f, 30.0f, 10.0f));
    }

    // Hybrid bus controls are appended to preserve existing host parameter indices.
    for (int i = 1; i <= 5; ++i)
    {
        const auto prefix = "hybrid_layer" + juce::String(i);
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_gain",
            "Hybrid Layer " + juce::String(i) + " Gain", 0.0f, 2.0f, 1.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(prefix + "_pan",
            "Hybrid Layer " + juce::String(i) + " Pan", -1.0f, 1.0f, 0.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(prefix + "_enabled",
            "Hybrid Layer " + juce::String(i) + " Enabled", true));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(prefix + "_solo",
            "Hybrid Layer " + juce::String(i) + " Solo", false));
    }

    // Append new parameters so existing host parameter indices remain unchanged.
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto id = [i](const char* suffix) { return coresynth::effects::slotParameterId(i, suffix); };
        const auto name = "Rack Slot " + juce::String(static_cast<int>(i + 1)) + " ";
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            id("filter_frequency"), name + "Filter Frequency Hz",
            juce::NormalisableRange<float>(20.0f, 20000.0f, 0.0f, 0.3f), 1000.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            id("filter_q"), name + "Filter Q",
            juce::NormalisableRange<float>(0.1f, 10.0f), 0.70710678f));
    }

    // Keep all pre-existing host parameter indices and ranges unchanged.
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto name = "Rack Slot " + juce::String(static_cast<int>(i + 1)) + " ";
        constexpr std::array<float, 3> defaults {200, 1000, 3000};
        for (int b = 0; b < 3; ++b)
        {
            const auto band = name + "Parametric Band " + juce::String(b + 1) + " ";
            parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
                coresynth::effects::eqParameterId(i, b, "frequency"), band + "Frequency Hz",
                juce::NormalisableRange<float>(20.0f, 20000.0f, 0.0f, 0.3f), defaults[static_cast<std::size_t>(b)]));
            parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
                coresynth::effects::eqParameterId(i, b, "q"), band + "Q", 0.1f, 10.0f, 1.0f));
            parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
                coresynth::effects::eqParameterId(i, b, "gain"), band + "Gain dB", -24.0f, 24.0f, 0.0f));
        }
        for (int b = 0; b < 5; ++b)
            parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
                coresynth::effects::eqParameterId(i, b, "gain", true),
                name + "Graphic Band " + juce::String(b + 1) + " Gain dB", -24.0f, 24.0f, 0.0f));
    }

    // Appended so existing host parameter indices remain unchanged.
    for (int i = 0; i < coresynth::modulation::lfoCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const auto name = i == 0 ? juce::String("LFO ") : "LFO " + juce::String(i + 1) + " ";
        if (i > 0)
            parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
                coresynth::modulation::lfoRateIds[index], name + "Rate",
                juce::NormalisableRange<float>(0.05f, 20.0f, 0.0f, 0.5f), i == 1 ? 0.5f : 4.0f));
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::lfoShapeIds[index], name + "Shape",
            coresynth::modulation::lfoShapeNames(), i == 2 ? 5 : (i == 1 ? 1 : 0)));
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            coresynth::modulation::lfoSyncIds[index], name + "Tempo Sync", false));
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            coresynth::modulation::lfoDivisionIds[index], name + "Sync Division",
            coresynth::modulation::lfoSyncNames(), coresynth::modulation::defaultLfoSyncIndex));
    }
    for (int i = 0; i < coresynth::modulation::modEnvelopeCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const auto name = "Mod Env " + juce::String(i + 1) + " ";
        const auto time = [](float maximum) { return juce::NormalisableRange<float>(0.001f, maximum, 0.0f, 0.35f); };
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            coresynth::modulation::modEnvelopeAttackIds[index], name + "Attack", time(10.0f), i == 0 ? 0.005f : 0.8f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            coresynth::modulation::modEnvelopeDecayIds[index], name + "Decay", time(10.0f), i == 0 ? 0.35f : 1.5f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            coresynth::modulation::modEnvelopeSustainIds[index], name + "Sustain", 0.0f, 1.0f, i == 0 ? 0.0f : 0.6f));
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            coresynth::modulation::modEnvelopeReleaseIds[index], name + "Release", time(15.0f), i == 0 ? 0.3f : 2.0f));
    }
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("sampler_root", "Sampler Root Note", 0, 127, 60));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "sampler_tune", "Sampler Tune", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("sampler_start", "Sampler Start", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterBool>("sampler_loop", "Sampler Loop", false));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("sampler_pan", "Sampler Pan", -1.0f, 1.0f, 0.0f));

    using namespace coresynth::modulation;
    for (int i = 0; i < haloStageCount; ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            haloTimeId(i), "Halo Stage " + juce::String(i + 1) + " Time", 0.0f, 1.0f, 0.5f));
    for (int i = 0; i < haloStageCount; ++i)
        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            haloLevelId(i), "Halo Stage " + juce::String(i + 1) + " Level", 0.0f, 1.0f, haloDefaultLevel(i)));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>("halo_range", "Halo Time Range",
                                                                      haloRangeNames(), 3));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "halo_mult", "Halo Time Multiplier", juce::NormalisableRange<float>(0.25f, 4.0f, 0.0f, 0.5f), 1.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("halo_stages", "Halo Stages", 1, haloStageCount,
                                                                   haloStageCount));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>("halo_loop", "Halo Loop Stage", 1, haloStageCount, 1));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>("halo_mode", "Halo Mode", haloModeNames(), 0));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("halo_slew", "Halo Slew", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>("halo_quantise", "Halo Quantise",
                                                                      haloQuantiseNames(), 3));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("halo_pitch", "Halo -> Pitch", 0.0f, 24.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("halo_cutoff", "Halo -> Cutoff", -1.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>("halo_amp", "Halo -> VCA", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        "halo_direction", "HALO Direction", haloDirectionNames(), 0));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "halo_swing", "HALO Swing", 0.0f, 0.49f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterInt>(
        "halo_ratchet", "HALO Ratchet", 1, 8, 1));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "halo_probability", "HALO Probability", 0.0f, 1.0f, 1.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        "spectral_freeze", "Spectral Freeze", juce::StringArray { "Off", "On" }, 0));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "spectral_blur", "Spectral Blur", 0.0f, 1.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "spectral_shift", "Spectral Shift", -24.0f, 24.0f, 0.0f));
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        "spectral_mix", "Spectral Wet Mix", 0.0f, 1.0f, 0.0f));
    return { parameters.begin(), parameters.end() };
}

CORESynthAudioProcessor::CORESynthAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      wavetableBank(std::make_unique<const core::wavetable::Bank>()),
      apvts(*this, nullptr, "PARAMETERS", createParameters()), effectsRack(apvts),
      spectralProcessor(std::make_unique<core::spectral::StreamingProcessor>())
{
    // State callbacks may run on a host's audio thread; keep slot allocation out of them.
    for (auto& slot : stateSlots)
        slot.bytes.reset(new char[maxStateBytes]);
    for (std::size_t i = 0; i < sampleBlock.size(); ++i)
    {
        publishedSamples[i].store(nullptr);
        sampleHazards[i].store(nullptr);
        sampleVersions[i].store(0);
        sampleRestorePending[i].store(false);
    }
    for (std::size_t i = 0; i < macroParameters.size(); ++i)
        macroParameters[i] = apvts.getRawParameterValue(coresynth::modulation::macroParameterIds[i]);
    for (std::size_t i = 0; i < macroSourceParameters.size(); ++i)
        macroSourceParameters[i] = apvts.getRawParameterValue(coresynth::modulation::macroSourceParameterIds[i]);
    for (int i = 0; i < 16; ++i)
    {
        auto* voice = new SynthVoice(*wavetableBank);
        voice->parameters = &apvts;
        voice->macros = &macroSnapshot;
        voice->sampleBlock = &sampleBlock;
        voice->sampleBlockGenerations = &sampleBlockGenerations;
        voice->hostBpm = &hostBpm;
        synthesiser.addVoice(voice);
    }
    synthesiser.addSound(new SynthSound());
    synthesiser.setCurrentPlaybackSampleRate(44100.0);
    sampleWorker = std::thread([this] { sampleWorkerLoop(); });
}

CORESynthAudioProcessor::~CORESynthAudioProcessor()
{
    stopSampleWorker.store(true);
    if (sampleWorker.joinable())
        sampleWorker.join();
}

void CORESynthAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    spectralProcessor->reset();
    setLatencySamples(static_cast<int>(core::spectral::StreamingProcessor::latencySamples));
    for (std::size_t l = 0; l < globalLfos.size(); ++l)
        globalLfos[l].reset(0xC0DE5u + static_cast<std::uint32_t>(l) * 7919u);
    synthesiser.setCurrentPlaybackSampleRate(sampleRate);
    masterGain.reset(sampleRate, 0.02);
    masterGain.setCurrentAndTargetValue(parameterValue(apvts, "master"));
    effectsRack.prepare(sampleRate);
    for (auto& channel : delayBuffer)
        channel.assign(static_cast<std::size_t>(std::ceil(sampleRate * 1.5)) + 1, 0.0f);
    delayWriteIndex = 0;
    reverb.prepare({ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2 });
    reverb.reset();
    juce::dsp::Reverb::Parameters reverbParameters;
    reverbParameters.roomSize = parameterValue(apvts, "fx_reverb_room");
    reverbParameters.damping = parameterValue(apvts, "fx_reverb_damping");
    reverbParameters.wetLevel = parameterValue(apvts, "fx_reverb_mix");
    reverbParameters.dryLevel = 1.0f;
    reverb.setParameters(reverbParameters);
    bool granularPrepared = true;
    for (int i = 0; i < synthesiser.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SynthVoice*>(synthesiser.getVoice(i)))
            granularPrepared = voice->prepareToPlay(sampleRate) && granularPrepared;
    granularPreparationError.store(!granularPrepared);
}

bool CORESynthAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

float CORESynthAudioProcessor::consumeOutputPeak(int channel)
{
    if (channel == 0)
        return outputPeakLeft.exchange(0.0f, std::memory_order_relaxed);
    if (channel == 1)
        return outputPeakRight.exchange(0.0f, std::memory_order_relaxed);
    return 0.0f;
}

void CORESynthAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    for (std::size_t i = 0; i < sampleBlock.size(); ++i)
    {
        const SampleAsset* asset;
        // Publishing the hazard before rechecking prevents reclamation during this block.
        do
        {
            asset = publishedSamples[i].load();
            sampleHazards[i].store(asset);
        }
        while (asset != publishedSamples[i].load());
        sampleBlock[i] = asset != nullptr && !sampleRestorePending[i].load() ? asset->sample.get() : nullptr;
        sampleBlockGenerations[i] = sampleBlock[i] != nullptr ? asset->generation : 0;
    }
    for (std::size_t i = 0; i < macroParameters.size(); ++i)
        macroSnapshot.values[i] = macroParameters[i]->load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < macroSourceParameters.size(); ++i)
        macroSnapshot.sources[i] = static_cast<int>(macroSourceParameters[i]->load(std::memory_order_relaxed));
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 1.0)
                hostBpm = *bpm;
    publishedBpm.store(hostBpm, std::memory_order_relaxed);
    synthesiser.renderNextBlock(buffer, midi, 0, buffer.getNumSamples());

    core::spectral::Processor::Parameters spectralSettings;
    spectralSettings.freeze = parameterValue(apvts, "spectral_freeze") >= 0.5f;
    spectralSettings.blur = parameterValue(apvts, "spectral_blur");
    spectralSettings.shiftSemitones = parameterValue(apvts, "spectral_shift");
    spectralSettings.mix = parameterValue(apvts, "spectral_mix");
    spectralProcessor->setParameters(spectralSettings);
    spectralProcessor->processBlock(buffer.getReadPointer(0), buffer.getReadPointer(1),
                                   buffer.getWritePointer(0), buffer.getWritePointer(1),
                                   static_cast<std::size_t>(buffer.getNumSamples()));

    for (auto& hazard : sampleHazards)
        hazard.store(nullptr);

    float globalEnvelope = 0.0f;
    float globalVelocity = 0.0f;
    std::array<float, coresynth::modulation::modEnvelopeCount> globalModEnvelopes {};
    int haloStage = -1;
    float haloValue = 0.0f;
    for (int i = 0; i < synthesiser.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<SynthVoice*>(synthesiser.getVoice(i)))
        {
            if (voice->getEnvelopeForModulation() > globalEnvelope)
            {
                globalEnvelope = voice->getEnvelopeForModulation();
                haloStage = voice->getHaloStage();
                haloValue = voice->getHaloValue();
                globalVelocity = voice->getVelocityForModulation();
                for (int e = 0; e < coresynth::modulation::modEnvelopeCount; ++e)
                    globalModEnvelopes[static_cast<std::size_t>(e)] = voice->getModEnvelopeForModulation(e);
            }
        }
    haloDisplayStage.store(haloStage, std::memory_order_relaxed);
    haloDisplayValue.store(haloValue, std::memory_order_relaxed);

    struct Route
    {
        int source, destination, auxiliaryDestination, macroSource;
        float depth, macroValue;
    };
    Route routes[coresynth::modulation::routeCount];
    for (std::size_t i = 0; i < coresynth::modulation::sourceParameterIds.size(); ++i)
    {
        routes[i] = {
            coresynth::modulation::effectiveSource(
                static_cast<int>(parameterValue(apvts, coresynth::modulation::sourceParameterIds[i])),
                static_cast<int>(parameterValue(apvts, coresynth::modulation::extraSourceParameterIdsByRoute[i]))),
            static_cast<int>(parameterValue(apvts, coresynth::modulation::destinationParameterIdsByRoute[i])),
            static_cast<int>(parameterValue(apvts, coresynth::modulation::auxiliaryDestinationParameterIdsByRoute[i])),
            macroSnapshot.sources[i],
            parameterValue(apvts, coresynth::modulation::depthParameterIds[i]),
            selectedMacroValue(macroSnapshot, macroSnapshot.sources[i])
        };
    }

    const auto lfoSettings = readLfoSettings(apvts, hostBpm);
    const auto modulationValues = [this, &routes, &lfoSettings, globalEnvelope, globalVelocity,
                                   &globalModEnvelopes]()
    {
        SourceValues sources {};
        using coresynth::modulation::Source;
        for (std::size_t l = 0; l < globalLfos.size(); ++l)
            sources[static_cast<std::size_t>(l == 0 ? Source::lfo : (l == 1 ? Source::lfo2 : Source::lfo3))]
                = globalLfos[l].value(lfoSettings.shapes[l]);
        sources[static_cast<std::size_t>(Source::envelope)] = globalEnvelope;
        sources[static_cast<std::size_t>(Source::velocity)] = globalVelocity;
        sources[static_cast<std::size_t>(Source::modEnvelope1)] = globalModEnvelopes[0];
        sources[static_cast<std::size_t>(Source::modEnvelope2)] = globalModEnvelopes[1];
        std::array<float, static_cast<int>(coresynth::modulation::Destination::count)> result {};
        for (const auto& route : routes)
        {
            if (route.destination <= static_cast<int>(coresynth::modulation::Destination::none)
                || route.destination >= static_cast<int>(coresynth::modulation::Destination::count))
                continue;

            const auto source = routeSourceValue(route.source, route.macroSource, route.macroValue, sources);
            result[static_cast<std::size_t>(route.destination)] += source * route.depth;
        }
        for (auto& value : result)
            value = juce::jlimit(-1.0f, 1.0f, value);
        return result;
    };

    const auto baseMaster = parameterValue(apvts, "master");
    const auto baseDrive = parameterValue(apvts, "fx_drive");
    const auto baseDriveMix = parameterValue(apvts, "fx_drive_mix");
    const auto baseDelayTime = parameterValue(apvts, "fx_delay_time");
    const auto baseDelayFeedback = parameterValue(apvts, "fx_delay_feedback");
    const auto baseDelayMix = parameterValue(apvts, "fx_delay_mix");
    const auto baseReverbRoom = parameterValue(apvts, "fx_reverb_room");
    const auto baseReverbDamping = parameterValue(apvts, "fx_reverb_damping");
    const auto baseReverbMix = parameterValue(apvts, "fx_reverb_mix");
    const auto initialModulation = modulationValues();
    const auto destination = [](coresynth::modulation::Destination id)
    {
        return static_cast<std::size_t>(id);
    };
    const auto modulated = [&initialModulation, &destination](coresynth::modulation::Destination id,
                                                               float base, float depth = 1.0f)
    {
        return base + initialModulation[destination(id)] * depth;
    };

    juce::dsp::Reverb::Parameters reverbParameters;
    reverbParameters.roomSize = juce::jlimit(0.1f, 1.0f,
        modulated(coresynth::modulation::Destination::reverbRoom,
                  baseReverbRoom, 0.45f));
    reverbParameters.damping = juce::jlimit(0.0f, 1.0f,
        modulated(coresynth::modulation::Destination::reverbDamping,
                  baseReverbDamping));
    reverbParameters.wetLevel = juce::jlimit(0.0f, 1.0f,
        modulated(coresynth::modulation::Destination::reverbMix,
                  baseReverbMix));
    reverbParameters.dryLevel = 1.0f;
    reverb.setParameters(reverbParameters);

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto modulation = modulationValues();
        const auto valueFor = [&modulation, &destination](coresynth::modulation::Destination id,
                                                           float base, float depth = 1.0f)
        {
            return base + modulation[destination(id)] * depth;
        };
        const auto drive = juce::jlimit(0.0f, 1.0f,
            valueFor(coresynth::modulation::Destination::drive, baseDrive));
        const auto driveMix = juce::jlimit(0.0f, 1.0f,
            valueFor(coresynth::modulation::Destination::driveMix, baseDriveMix));
        const auto delayTime = juce::jlimit(20.0f, 1200.0f,
            valueFor(coresynth::modulation::Destination::delayTime, baseDelayTime, 590.0f));
        const auto delayFeedback = juce::jlimit(0.0f, 0.9f,
            valueFor(coresynth::modulation::Destination::delayFeedback, baseDelayFeedback, 0.9f));
        const auto delayMix = juce::jlimit(0.0f, 1.0f,
            valueFor(coresynth::modulation::Destination::delayMix, baseDelayMix));
        const auto delayLength = juce::jlimit<std::size_t>(
            1, delayBuffer[0].size() - 1,
            static_cast<std::size_t>(std::round(delayTime * currentSampleRate / 1000.0)));
        float* channels[] { left, right };
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto dry = channels[channel][sample];
            const auto delayedIndex = (delayWriteIndex + delayBuffer[channel].size() - delayLength)
                                    % delayBuffer[channel].size();
            const auto delayed = delayBuffer[channel][delayedIndex];
            delayBuffer[channel][delayWriteIndex] = dry + delayed * delayFeedback;

            auto value = dry + delayed * delayMix;
            if (driveMix > 0.0f)
            {
                const auto driven = std::tanh(value * (1.0f + drive * 20.0f));
                value += (driven - value) * driveMix;
            }
            channels[channel][sample] = value;
        }
        delayWriteIndex = (delayWriteIndex + 1) % delayBuffer[0].size();
        for (std::size_t l = 0; l < globalLfos.size(); ++l)
            globalLfos[l].advance(lfoSettings.rates[l], currentSampleRate);
    }

    if (reverbParameters.wetLevel > 0.0f)
    {
        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> context(block);
        reverb.process(context);
    }

    effectsRack.process(left, right, buffer.getNumSamples());

    masterGain.setTargetValue(juce::jlimit(0.0f, 1.0f,
        modulated(coresynth::modulation::Destination::master, baseMaster)));
    float blockPeakLeft = 0.0f;
    float blockPeakRight = 0.0f;
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float gain = masterGain.getNextValue();
        const auto outputLeft = buffer.getWritePointer(0)[sample] * gain;
        const auto outputRight = buffer.getWritePointer(1)[sample] * gain;
        buffer.getWritePointer(0)[sample] = outputLeft;
        buffer.getWritePointer(1)[sample] = outputRight;
        blockPeakLeft = juce::jmax(blockPeakLeft, std::abs(outputLeft));
        blockPeakRight = juce::jmax(blockPeakRight, std::abs(outputRight));
    }
    publishPeak(outputPeakLeft, blockPeakLeft);
    publishPeak(outputPeakRight, blockPeakRight);
}

void CORESynthAudioProcessor::loadFactoryPreset(int index)
{
    const auto& presets = coresynth::getFactoryPresets();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;

    const auto& preset = presets[static_cast<std::size_t>(index)];
    const auto role = preset.role;
    const auto family = preset.family;
    const auto variation = static_cast<float>(preset.variation);
    const auto set = [this](const juce::String& id, float value)
    {
        if (auto* parameter = apvts.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    for (const auto* id : { "rack_enabled", "rack_input", "rack_output", "rack_mix" })
        if (auto* parameter = apvts.getParameter(id))
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (const auto& id : coresynth::modulation::haloParameterIds())
        if (auto* parameter = apvts.getParameter(id))
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (const auto& ids : { coresynth::modulation::lfoShapeIds, coresynth::modulation::lfoSyncIds,
                             coresynth::modulation::lfoDivisionIds })
        for (const auto* id : ids)
            if (auto* parameter = apvts.getParameter(id))
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (const auto* id : { coresynth::modulation::lfoRateIds[1], coresynth::modulation::lfoRateIds[2] })
        if (auto* parameter = apvts.getParameter(id))
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (const auto& ids : { coresynth::modulation::modEnvelopeAttackIds, coresynth::modulation::modEnvelopeDecayIds,
                             coresynth::modulation::modEnvelopeSustainIds, coresynth::modulation::modEnvelopeReleaseIds })
        for (const auto* id : ids)
            if (auto* parameter = apvts.getParameter(id))
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
        for (const auto* suffix : { "type", "enabled", "mix", "drive", "bias", "time",
                                    "feedback", "position", "gain_db", "dc_cutoff",
                                    "filter_frequency", "filter_q" })
            if (auto* parameter = apvts.getParameter(coresynth::effects::slotParameterId(i, suffix)))
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        for (int b = 0; b < 3; ++b)
            for (const auto* field : { "frequency", "q", "gain" })
                if (auto* parameter = apvts.getParameter(coresynth::effects::eqParameterId(i, b, field)))
                    parameter->setValueNotifyingHost(parameter->getDefaultValue());
        for (int b = 0; b < 5; ++b)
            if (auto* parameter = apvts.getParameter(coresynth::effects::eqParameterId(i, b, "gain", true)))
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
    }

    const int wave = static_cast<int>(preset.variation % 4u);
    const float brightness = static_cast<float>((preset.variation * 7u) % 11u) / 10.0f;
    const bool bass = role == coresynth::PresetRole::bass || role == coresynth::PresetRole::subBass;
    const bool sustained = role == coresynth::PresetRole::pad || role == coresynth::PresetRole::texture;
    const float detune = sustained || role == coresynth::PresetRole::chord
                       ? 2.0f + brightness * 9.0f : brightness * 5.0f;
    const float attack = sustained ? 0.12f + brightness * 1.4f
                       : role == coresynth::PresetRole::effect ? 0.02f + brightness * 0.3f : 0.003f;
    const float release = sustained ? 1.2f + brightness * 5.0f
                        : role == coresynth::PresetRole::effect ? 0.8f + brightness * 3.0f
                        : 0.18f + brightness;
    const float cutoff = bass ? 180.0f + brightness * 950.0f
                        : sustained ? 900.0f + brightness * 6500.0f
                        : 700.0f + brightness * 8500.0f;
    const float effectAmount = sustained || role == coresynth::PresetRole::effect
                             ? 0.35f + brightness * 0.35f : brightness * 0.28f;

    for (int i = 0; i < 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i + 1);
        const auto variationIndex = preset.variation + static_cast<unsigned int>(i);
        const bool active = i == 0 || variationIndex % 3u != 0u;
        const int digitalEngine = 1 + static_cast<int>(variationIndex % 3u);
        const int engine = family == coresynth::SoundFamily::analog ? 0
                         : family == coresynth::SoundFamily::digital ? digitalEngine
                         : (i % 2 == 0 ? 0 : digitalEngine);
        const float levels[] { 0.82f, 0.42f, 0.27f, 0.20f };
        const float pans[] { -0.18f, 0.2f, -0.42f, 0.42f };
        set(prefix + "_engine", static_cast<float>(engine));
        set(prefix + "_engine_ext", 0.0f);
        set(prefix + "_type", static_cast<float>((wave + i) % 4));
        set(prefix + "_level", active ? levels[i] * (0.75f + brightness * 0.35f) : 0.0f);
        set(prefix + "_detune", (i == 0 ? 0.0f : (i % 2 == 0 ? detune : -detune))
                               + (variation - 4.5f) * 0.12f);
        set(prefix + "_pan", pans[i] * (0.4f + brightness * 0.5f));
        set(prefix + "_unison", 1.0f);
        set(prefix + "_unison_detune", 0.2f);
        set(prefix + "_unison_spread", 0.5f);
        if (i < 3)
        {
            set(prefix + "_wavetable", 0.0f);
            set(prefix + "_wt_position", 0.0f);
            set(prefix + "_sample_enabled", 0.0f);
            set(prefix + "_sample_loop", 0.0f);
            set(prefix + "_sample_position", 0.0f);
            set(prefix + "_granular_enabled", 0.0f);
            set(prefix + "_grain_size", 100.0f);
            set(prefix + "_grain_density", 20.0f);
            set(prefix + "_grain_position", 0.0f);
            set(prefix + "_grain_pitch", 0.0f);
        }
    }

    set("filter1_type", bass ? 0.0f : static_cast<float>(preset.variation % 3u));
    set("filter2_type", preset.variation % 4u == 0u ? 3.0f : 0.0f);
    set("cutoff1", cutoff);
    set("resonance1", 0.6f + brightness * 5.0f);
    set("cutoff2", 5000.0f + brightness * 12000.0f);
    set("resonance2", 0.5f + brightness * 2.0f);
    set("attack", attack);
    set("decay", sustained ? 0.8f + brightness * 2.0f : 0.1f + brightness * 0.8f);
    set("sustain", role == coresynth::PresetRole::pluck || role == coresynth::PresetRole::effect
                 ? 0.12f + brightness * 0.3f : 0.55f + brightness * 0.4f);
    set("release", release);
    set("lfo_rate", 0.15f + brightness * 7.0f);
    set("lfo_depth", role == coresynth::PresetRole::sequence || role == coresynth::PresetRole::effect
                   ? 0.25f + brightness * 0.45f : brightness * 0.35f);
    set("mx_lfo_cutoff", bass ? 0.1f + brightness * 0.35f : 0.15f + brightness * 0.6f);
    set("mx_lfo_pitch", role == coresynth::PresetRole::effect ? 0.15f + brightness * 0.25f : 0.0f);
    set("mx_lfo_pan", sustained ? 0.2f + brightness * 0.5f : 0.0f);
    set("mx_env_cutoff", bass ? 0.2f + brightness * 0.5f : 0.1f + brightness * 0.4f);
    set("mx_env_pitch", role == coresynth::PresetRole::effect ? 0.1f + brightness * 0.2f : 0.0f);
    set("mx_vel_cutoff", 0.1f + brightness * 0.5f);
    set("mx_vel_level", 0.25f + brightness * 0.5f);
    set("glide", role == coresynth::PresetRole::bass || role == coresynth::PresetRole::lead
               ? brightness * 0.18f : 0.0f);
    set("transpose", role == coresynth::PresetRole::subBass ? -12.0f : 0.0f);
    set("bend_range", role == coresynth::PresetRole::lead ? 12.0f : 2.0f);
    set("master", 0.72f);
    set("sub_level", 0.0f);
    set("sub_wave", 0.0f);
    set("sub_octave", 0.0f);
    set("noise_level", 0.0f);
    set("sampler_root", 60.0f);
    set("sampler_tune", 0.0f);
    set("sampler_start", 0.0f);
    set("sampler_loop", 0.0f);
    set("sampler_pan", 0.0f);
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        set(id, 0.0f);
    for (const auto* id : coresynth::modulation::extraSourceParameterIdsByRoute)
        set(id, 0.0f);
    for (const auto* id : coresynth::modulation::macroParameterIds)
        set(id, 0.0f);
    for (const auto* id : coresynth::modulation::macroSourceParameterIds)
        set(id, 0.0f);
    for (const auto* id : coresynth::modulation::sampleDestinationParameterIdsByRoute)
        set(id, 0.0f);
    set("fx_drive", bass ? 0.25f + brightness * 0.4f : brightness * 0.45f);
    set("fx_drive_mix", bass ? 0.2f + brightness * 0.35f : brightness * 0.2f);
    set("fx_delay_time", role == coresynth::PresetRole::sequence
                       ? 220.0f + brightness * 500.0f : 300.0f + brightness * 500.0f);
    set("fx_delay_feedback", 0.12f + brightness * 0.45f);
    set("fx_delay_mix", effectAmount * (bass ? 0.35f : 0.8f));
    set("fx_reverb_room", 0.25f + brightness * 0.65f);
    set("fx_reverb_damping", 0.25f + brightness * 0.6f);
    set("fx_reverb_mix", effectAmount * (bass ? 0.25f : 0.75f));
}

juce::AudioProcessorEditor* CORESynthAudioProcessor::createEditor()
{
    return new CORESynthAudioProcessorEditor(*this);
}

void CORESynthAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    const std::lock_guard<std::recursive_mutex> stateLock(stateRestoreMutex);
    auto state = apvts.copyState();
    const auto pending = acquireLatestState();
    juce::ValueTree pendingState;
    const StateSlot* slot = nullptr;
    if (pending >= 0 && stateSlots[static_cast<std::size_t>(pending)].sequence > processedStateSequence.load())
    {
        slot = &stateSlots[static_cast<std::size_t>(pending)];
        if (auto xml = getXmlFromBinary(slot->bytes.get(), static_cast<int>(slot->size)))
            pendingState = juce::ValueTree::fromXml(*xml);
    }
    {
        const std::lock_guard<std::mutex> sampleLock(sampleMutex);
        for (std::size_t i = 0; i < sampleAssets.size(); ++i)
        {
            const auto prefix = "sample" + juce::String(static_cast<int>(i + 1));
            const auto dataId = juce::Identifier(prefix + "_data");
            const auto nameId = juce::Identifier(prefix + "_name");
            if (slot != nullptr && pendingState.isValid() && sampleVersions[i].load() == slot->sampleVersions[i])
            {
                for (const auto& id : { dataId, nameId })
                    if (pendingState.hasProperty(id))
                        state.setProperty(id, pendingState.getProperty(id), nullptr);
                    else
                        state.removeProperty(id, nullptr);
            }
            else if (const auto* asset = sampleAssets[i].get())
            {
                state.setProperty(dataId, asset->encoded, nullptr);
                state.setProperty(nameId, asset->name, nullptr);
            }
            else
            {
                state.removeProperty(dataId, nullptr);
                state.removeProperty(nameId, nullptr);
            }
        }
    }
    if (pending >= 0)
        releaseState(pending);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destination);
}

void CORESynthAudioProcessor::setStateInformation(const void* data, int size)
{
    const std::lock_guard<std::recursive_mutex> stateLock(stateRestoreMutex);
    const auto reject = [](std::atomic<bool>& error)
    {
        error.store(true);
    };
    stateQueueError.store(false);
    if (data == nullptr || size <= 0 || static_cast<std::size_t>(size) > maxStateBytes)
    {
        reject(stateQueueError);
        return;
    }
    auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
    {
        reject(stateDecodeError);
        return;
    }
    auto parameterState = juce::ValueTree::fromXml(*xml);
    stateDecodeError.store(false);
    for (std::size_t i = 0; i < stateSlots.size(); ++i)
    {
        const auto current = latestState.load();
        if (current != 0 && static_cast<std::size_t>((current & 3u) - 1u) == i)
            continue;
        auto& slot = stateSlots[i];
        auto expected = slot.state.load();
        if (expected == 1 || !slot.state.compare_exchange_strong(expected, 1))
            continue;
        const auto afterClaim = latestState.load();
        if (slot.readers.load() != 0
            || (afterClaim != 0 && static_cast<std::size_t>((afterClaim & 3u) - 1u) == i))
        {
            slot.state.store(expected);
            continue;
        }
        std::memcpy(slot.bytes.get(), data, static_cast<std::size_t>(size));
        slot.size = static_cast<std::size_t>(size);
        for (std::size_t j = 0; j < slot.sampleVersions.size(); ++j)
            slot.sampleVersions[j] = sampleVersions[j].load();
        slot.sequence = nextStateSequence.fetch_add(1) + 1;
        // APVTS state callbacks retain JUCE's existing non-realtime limitation.
        restoreParameterState(apvts, std::move(parameterState));
        {
            const std::lock_guard<std::mutex> sampleLock(sampleMutex);
            for (std::size_t j = 0; j < slot.sampleVersions.size(); ++j)
                if (sampleVersions[j].load() == slot.sampleVersions[j])
                    sampleRestorePending[j].store(true);
        }
        const auto update = (slot.sequence << 2) | (i + 1);
        auto latest = latestState.load();
        while (latest < update && !latestState.compare_exchange_weak(latest, update)) {}
        slot.state.store(2);
        return;
    }
    reject(stateQueueError);
}

int CORESynthAudioProcessor::acquireLatestState()
{
    for (;;)
    {
        const auto latest = latestState.load();
        if (latest == 0)
            return -1;
        const auto index = static_cast<int>((latest & 3u) - 1u);
        auto& slot = stateSlots[static_cast<std::size_t>(index)];
        slot.readers.fetch_add(1);
        if (latest == latestState.load() && slot.state.load() == 2)
            return index;
        slot.readers.fetch_sub(1);
    }
}

void CORESynthAudioProcessor::releaseState(int slot)
{
    stateSlots[static_cast<std::size_t>(slot)].readers.fetch_sub(1);
}

void CORESynthAudioProcessor::sampleWorkerLoop()
{
    while (!stopSampleWorker.load())
    {
        const auto index = acquireLatestState();
        if (index >= 0)
        {
            auto& slot = stateSlots[static_cast<std::size_t>(index)];
            if (slot.sequence > processedStateSequence.load())
            {
                const auto valid = restoreSamples(slot.bytes.get(), static_cast<int>(slot.size),
                                                  slot.sequence, slot.sampleVersions);
                const std::lock_guard<std::recursive_mutex> stateLock(stateRestoreMutex);
                if ((latestState.load() >> 2) == slot.sequence)
                    stateDecodeError.store(!valid);
                processedStateSequence.store(slot.sequence);
            }
            releaseState(index);
        }
        {
            const std::lock_guard<std::mutex> lock(sampleMutex);
            collectRetiredSamples();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

bool CORESynthAudioProcessor::restoreSamples(const void* data, int size, std::uint64_t sequence,
                                            const std::array<std::uint64_t, sampleSlotCount>& versions)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml != nullptr && xml->hasTagName("PARAMETERS"))
    {
        auto state = juce::ValueTree::fromXml(*xml);
        std::array<std::unique_ptr<SampleAsset>, sampleSlotCount> restored;
        for (std::size_t i = 0; i < restored.size(); ++i)
        {
            const auto prefix = "sample" + juce::String(static_cast<int>(i + 1));
            const auto encoded = state.getProperty(prefix + "_data").toString();
            if (state.hasProperty(prefix + "_data"))
            {
                auto asset = std::make_unique<SampleAsset>();
                asset->name = state.getProperty(prefix + "_name").toString();
                asset->encoded = encoded;
                juce::MemoryBlock bytes;
                if (encoded.isEmpty() || encoded.length() > static_cast<int>(maxSampleBytes * 2)
                    || !bytes.fromBase64Encoding(encoded)
                    || bytes.getSize() > maxSampleBytes)
                    asset->error = "Invalid or oversized embedded sample";
                else
                {
                    const auto decoded = core::sample::decodeWav(bytes.getData(), bytes.getSize());
                    asset->sample = decoded.sample;
                    asset->error = juce::String(decoded.error);
                }
                restored[i] = std::move(asset);
            }
        }
        const std::lock_guard<std::recursive_mutex> stateLock(stateRestoreMutex);
        if ((latestState.load() >> 2) != sequence)
            return true;
        const std::lock_guard<std::mutex> lock(sampleMutex);
        for (std::size_t i = 0; i < restored.size(); ++i)
        {
            if (sampleVersions[i].load() == versions[i])
            {
                publishSample(i, std::move(restored[i]));
                sampleRestorePending[i].store(false);
            }
        }
        return true;
    }
    return false;
}

void CORESynthAudioProcessor::collectRetiredSamples()
{
    for (std::size_t i = 0; i < retiredSamples.size(); ++i)
        if (retiredSamples[i] != nullptr && sampleHazards[i].load() != retiredSamples[i].get())
            retiredSamples[i].reset();
}

void CORESynthAudioProcessor::publishSample(std::size_t index, std::unique_ptr<SampleAsset> asset)
{
    collectRetiredSamples();
    if (asset != nullptr)
        asset->generation = nextSampleGeneration.fetch_add(1, std::memory_order_relaxed);
    auto old = std::move(sampleAssets[index]);
    sampleAssets[index] = std::move(asset);
    publishedSamples[index].store(sampleAssets[index].get());
    if (old != nullptr && sampleHazards[index].load() == old.get())
    {
        retiredSamples[index].reset();
        retiredSamples[index] = std::move(old);
    }
}

juce::Result CORESynthAudioProcessor::loadSample(int oscillatorIndex, const juce::File& file)
{
    if (oscillatorIndex < 0 || oscillatorIndex >= static_cast<int>(sampleSlotCount))
        return juce::Result::fail("Invalid oscillator index");
    if (!file.existsAsFile())
        return juce::Result::fail("Sample file does not exist");
    if (file.getSize() <= 0 || file.getSize() > static_cast<juce::int64>(maxSampleBytes))
        return juce::Result::fail("Sample file must be between 1 byte and 3 MiB");
    auto asset = std::make_unique<SampleAsset>();
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.getSize() > maxSampleBytes)
        return juce::Result::fail("Could not read sample file");
    const auto decoded = core::sample::decodeWav(bytes.getData(), bytes.getSize());
    if (!decoded.sample)
        return juce::Result::fail(juce::String(decoded.error));
    asset->sample = decoded.sample;
    asset->encoded = bytes.toBase64Encoding();
    asset->name = file.getFileName();
    const auto index = static_cast<std::size_t>(oscillatorIndex);
    const std::lock_guard<std::mutex> lock(sampleMutex);
    sampleVersions[index].fetch_add(1);
    publishSample(index, std::move(asset));
    sampleRestorePending[index].store(false);
    return juce::Result::ok();
}

std::shared_ptr<const core::sample::SampleData>
CORESynthAudioProcessor::getSampleForDisplay(int oscillatorIndex) const
{
    if (oscillatorIndex < 0 || oscillatorIndex >= static_cast<int>(sampleSlotCount))
        return {};
    const std::lock_guard<std::mutex> lock(sampleMutex);
    if (sampleRestorePending[static_cast<std::size_t>(oscillatorIndex)].load())
        return {};
    const auto* asset = sampleAssets[static_cast<std::size_t>(oscillatorIndex)].get();
    return asset != nullptr ? asset->sample : nullptr;
}

juce::String CORESynthAudioProcessor::getStateError() const
{
    if (stateQueueError.load())
        return "State is too large or the restore queue is full";
    if (stateDecodeError.load())
        return "Invalid plug-in state";
    return {};
}

juce::String CORESynthAudioProcessor::getSampleError(int oscillatorIndex) const
{
    if (const auto error = getStateError(); error.isNotEmpty())
        return error;
    if (oscillatorIndex < 0 || oscillatorIndex >= static_cast<int>(sampleSlotCount))
        return "Invalid oscillator index";
    const std::lock_guard<std::mutex> lock(sampleMutex);
    if (sampleRestorePending[static_cast<std::size_t>(oscillatorIndex)].load())
        return {};
    const auto* asset = sampleAssets[static_cast<std::size_t>(oscillatorIndex)].get();
    return asset != nullptr ? asset->error : juce::String("No sample loaded");
}

SynthVoice::SynthVoice(const core::wavetable::Bank& bank) : wavetableBank(bank)
{
}

float SynthVoice::oscValue(int index, int unisonVoice, float frequency, const OscillatorSettings& settings)
{
    if (settings.engine == core::engine::Kind::fm)
        return fmOperators[static_cast<std::size_t>(index)][static_cast<std::size_t>(unisonVoice)].nextSample(
            frequency, sampleRate, { settings.fmRatio, settings.fmIndex, settings.fmFeedback });
    if (settings.engine == core::engine::Kind::phaseDistortion)
    {
        const double phase = oscPhase[index][unisonVoice];
        const double increment = juce::jlimit(0.0f, 0.499f, frequency / static_cast<float>(sampleRate));
        const auto output = core::pd::Oscillator::nextSample(phase, increment, settings.pdShape);
        oscPhase[index][unisonVoice] = static_cast<float>(phase + increment - std::floor(phase + increment));
        return output;
    }

    const float phaseIncrement = juce::jlimit(0.0f, 0.5f, frequency / static_cast<float>(sampleRate));
    float& phase = oscPhase[index][unisonVoice];
    phase += phaseIncrement;
    if (phase >= 1.0f)
        phase -= 1.0f;

    if (settings.wavetable)
        return wavetableBank.sample(phase, settings.position, phaseIncrement);

    const float analogValue = coresynth::analog::renderWaveform(
        settings.type, phase, phaseIncrement, settings.pulseWidth);

    const float theta = juce::MathConstants<float>::twoPi * phase;
    switch (settings.engine)
    {
        case 1:
            return 0.55f * std::sin(theta)
                 + (phaseIncrement * 2.0f < 0.5f ? 0.28f * std::sin(2.0f * theta) : 0.0f)
                 + (phaseIncrement * 3.0f < 0.5f ? 0.17f * std::sin(3.0f * theta) : 0.0f);
        case 2:
            return 0.7f * analogValue + 0.3f * std::sin(theta * 5.0f + phase * 17.0f);
        case 3:
        {
            const float grain = std::sin(theta) * (1.0f - std::exp(-12.0f * phase));
            return grain * (phase < 0.5f ? 1.0f : -0.35f);
        }
        default:
            return analogValue;
    }
}

bool SynthVoice::prepareToPlay(double newSampleRate)
{
    sampleRate = newSampleRate;
    if (!layerMixer.prepare(newSampleRate, 10.0))
        return false;
    for (std::size_t layer = 0; layer < coresynth::hybrid::LayerMixer::layerCount; ++layer)
        if (!layerMixer.setLayer(layer, { 1.0f, 0.0f, true, false }))
            return false;
    layerMixer.reset();
    for (auto& position : wavetablePositions)
        position.reset(newSampleRate, 0.02);
    for (auto& controls : granularControls)
        for (auto& control : controls)
            control.reset(newSampleRate, 0.02);
    bool granularPrepared = true;
    for (auto& player : granularPlayers)
        granularPrepared = player.prepare(newSampleRate) && granularPrepared;
    juce::dsp::ProcessSpec spec { newSampleRate, 2, 1 };
    filter1.prepare(spec);
    filter2.prepare(spec);
    return granularPrepared;
}

bool SynthVoice::canPlaySound(juce::SynthesiserSound* sound)
{
    return dynamic_cast<SynthSound*>(sound) != nullptr;
}

void SynthVoice::startNote(int midiNoteNumber, float velocity,
                           juce::SynthesiserSound*, int pitchWheel)
{
    noteGate = true;
    for (int i = 0; i < 4; ++i)
        for (int v = 0; v < maxUnison; ++v)
        {
            oscPhase[i][v] = v == 0 ? 0.0f : std::fmod(static_cast<float>(v) * 0.618034f, 1.0f);
            fmOperators[static_cast<std::size_t>(i)][static_cast<std::size_t>(v)].reset(
                oscPhase[i][v], oscPhase[i][v] * 0.731);
        }
    for (std::size_t i = 0; i < samplePlayers.size(); ++i)
    {
        samplePlayers[i].reset();
        granularPlayers[i].reset();
        granularSampleGenerations[i] = 0;
        granularNoteStarted[i] = false;
        previousGranularEnabled[i] = false;
        if (parameters != nullptr)
        {
            const char* ids[] { granularSizeIds[i], granularDensityIds[i],
                                granularPositionIds[i], granularPitchIds[i] };
            const float defaults[] { 100.0f, 20.0f, 0.0f, 0.0f };
            for (std::size_t control = 0; control < granularControls[i].size(); ++control)
            {
                const auto* raw = parameters->getRawParameterValue(ids[control]);
                const auto value = raw != nullptr ? raw->load(std::memory_order_relaxed) : defaults[control];
                granularControls[i][control].setCurrentAndTargetValue(value);
            }
        }
    }
    if (parameters != nullptr)
        for (int i = 0; i < 3; ++i)
            wavetablePositions[static_cast<std::size_t>(i)].setCurrentAndTargetValue(
                parameterValue(*parameters, positionIds[i]));
    subPhase = 0.0f;
    samplerPlayer.reset(parameters != nullptr ? parameterValue(*parameters, "sampler_start") : 0.0f);
    envelope = 0.0f;
    haloRatchetEnvelope = 0.0f;
    noteVelocity = velocity;
    lfoSeed = lfoSeed * 1664525u + 1013904223u;
    for (std::size_t l = 0; l < lfos.size(); ++l)
        lfos[l].reset(lfoSeed + static_cast<std::uint32_t>(l) * 2654435761u);
    for (auto& modEnvelope : modEnvelopes)
    {
        modEnvelope.reset();
        modEnvelope.noteOn();
    }
    if (parameters != nullptr)
    {
        const auto haloSettings = readHaloSettings();
        halo.noteOn(haloSettings);
        if (haloSettings.ratchet > 1 && halo.stagePulse())
            haloRatchetEnvelope = 1.0f;
    }
    envelopeStage = EnvelopeStage::attack;
    const auto transpose = parameters != nullptr ? parameterValue(*parameters, "transpose") : 0.0f;
    const auto targetFrequency = static_cast<float>(
        juce::MidiMessage::getMidiNoteInHertz(midiNoteNumber + static_cast<int>(transpose)));
    if (currentFrequency <= 0.0f || parameters == nullptr
        || parameterValue(*parameters, "glide") <= 0.0f)
        currentFrequency = targetFrequency;
    filter1.reset();
    filter2.reset();
    pitchWheelMoved(pitchWheel);

}

void SynthVoice::stopNote(float, bool allowTailOff)
{
    noteGate = false;
    for (auto& player : granularPlayers)
        player.noteOff();
    for (auto& modEnvelope : modEnvelopes)
        modEnvelope.noteOff();
    halo.noteOff();
    if (allowTailOff && envelope > 0.0f)
    {
        releaseLevel = envelope;
        envelopeStage = EnvelopeStage::release;
    }
    else
    {
        for (auto& player : granularPlayers)
            player.reset();
        granularNoteStarted.fill(false);
        granularSampleGenerations.fill(0);
        clearCurrentNote();
        envelope = 0.0f;
        envelopeStage = EnvelopeStage::idle;
        for (auto& modEnvelope : modEnvelopes)
            modEnvelope.reset();
        halo.reset();
    }
}

coresynth::modulation::HaloSequencer::Settings SynthVoice::readHaloSettings() const
{
    using namespace coresynth::modulation;
    HaloSequencer::Settings settings;
    for (int i = 0; i < haloStageCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        settings.times[index] = parameterValue(*parameters, haloTimeId(i).toRawUTF8());
        settings.levels[index] = parameterValue(*parameters, haloLevelId(i).toRawUTF8());
    }
    settings.range = static_cast<int>(parameterValue(*parameters, "halo_range"));
    settings.multiplier = parameterValue(*parameters, "halo_mult");
    settings.stages = static_cast<int>(parameterValue(*parameters, "halo_stages"));
    settings.loopStage = static_cast<int>(parameterValue(*parameters, "halo_loop"));
    settings.mode = static_cast<int>(parameterValue(*parameters, "halo_mode"));
    settings.slew = parameterValue(*parameters, "halo_slew");
    settings.direction = static_cast<int>(parameterValue(*parameters, "halo_direction"));
    settings.swing = parameterValue(*parameters, "halo_swing");
    settings.ratchet = static_cast<int>(parameterValue(*parameters, "halo_ratchet"));
    settings.probability = parameterValue(*parameters, "halo_probability");
    settings.bpm = hostBpm != nullptr ? *hostBpm : 120.0;
    return settings;
}

void SynthVoice::pitchWheelMoved(int newPitchWheelValue)
{
    const auto range = parameters != nullptr ? parameterValue(*parameters, "bend_range") : 2.0f;
    pitchWheelSemitones = range * static_cast<float>(newPitchWheelValue - 8192) / 8192.0f;
}

void SynthVoice::renderNextBlock(juce::AudioBuffer<float>& outputBuffer,
                                 int startSample, int numSamples)
{
    if (parameters == nullptr)
        return;

    if (!isVoiceActive())
        return;

    const auto transpose = parameterValue(*parameters, "transpose");
    const float targetFrequency = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(
        getCurrentlyPlayingNote() + static_cast<int>(transpose)));
    const float lfoDepth = parameterValue(*parameters, "lfo_depth");
    const auto lfoSettings = readLfoSettings(*parameters, hostBpm != nullptr ? *hostBpm : 120.0);
    std::array<coresynth::modulation::ModEnvelope::Settings, coresynth::modulation::modEnvelopeCount> modEnvelopeSettings {};
    for (std::size_t e = 0; e < modEnvelopeSettings.size(); ++e)
        modEnvelopeSettings[e] = {
            parameterValue(*parameters, coresynth::modulation::modEnvelopeAttackIds[e]),
            parameterValue(*parameters, coresynth::modulation::modEnvelopeDecayIds[e]),
            parameterValue(*parameters, coresynth::modulation::modEnvelopeSustainIds[e]),
            parameterValue(*parameters, coresynth::modulation::modEnvelopeReleaseIds[e])
        };
    const float attack = parameterValue(*parameters, "attack");
    const float decay = parameterValue(*parameters, "decay");
    const float sustain = parameterValue(*parameters, "sustain");
    const float release = parameterValue(*parameters, "release");
    const float velLevel = parameterValue(*parameters, "mx_vel_level");
    const float velocityLevel = velLevel >= 0.0f ? 1.0f - velLevel * (1.0f - noteVelocity)
                                                  : 1.0f + velLevel * noteVelocity;
    const float velCutoff = parameterValue(*parameters, "mx_vel_cutoff");
    const float lfoCutoff = parameterValue(*parameters, "mx_lfo_cutoff");
    const float lfoPitch = parameterValue(*parameters, "mx_lfo_pitch");
    const float lfoPan = parameterValue(*parameters, "mx_lfo_pan");
    const float envCutoff = parameterValue(*parameters, "mx_env_cutoff");
    const float envPitch = parameterValue(*parameters, "mx_env_pitch");
    const auto haloSettings = readHaloSettings();
    const float haloPitch = parameterValue(*parameters, "halo_pitch");
    const float haloCutoff = parameterValue(*parameters, "halo_cutoff");
    const float haloAmp = parameterValue(*parameters, "halo_amp");
    const int haloQuantise = static_cast<int>(parameterValue(*parameters, "halo_quantise"));
    const float baseCutoff1 = parameterValue(*parameters, "cutoff1");
    const float cutoff2 = juce::jlimit(1.0f, static_cast<float>(sampleRate * 0.49),
                                       parameterValue(*parameters, "cutoff2"));
    const float baseResonance1 = parameterValue(*parameters, "resonance1");
    const float baseResonance2 = parameterValue(*parameters, "resonance2");
    const int type1 = static_cast<int>(parameterValue(*parameters, "filter1_type"));
    const int type2 = static_cast<int>(parameterValue(*parameters, "filter2_type"));
    const float baseSubLevel = parameterValue(*parameters, "sub_level");
    const int subWave = static_cast<int>(parameterValue(*parameters, "sub_wave"));
    const int subOctave = static_cast<int>(parameterValue(*parameters, "sub_octave"));
    const float baseNoiseLevel = parameterValue(*parameters, "noise_level");
    const auto samplerRootHz = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(
        juce::roundToInt(parameterValue(*parameters, "sampler_root"))));
    const auto samplerTune = std::pow(2.0f, parameterValue(*parameters, "sampler_tune") / 12.0f);
    const auto samplerLoop = parameterValue(*parameters, "sampler_loop") >= 0.5f;
    const auto samplerPan = parameterValue(*parameters, "sampler_pan");
    const auto samplerLeftGain = std::sqrt(0.5f * (1.0f - samplerPan));
    const auto samplerRightGain = std::sqrt(0.5f * (1.0f + samplerPan));
    const auto* samplerData = sampleBlock != nullptr
        ? (*sampleBlock)[static_cast<std::size_t>(samplerSlot)] : nullptr;
    filter1.setType(filterType(type1));
    filter2.setType(filterType(type2));
    filter1.setResonance(baseResonance1);
    filter2.setResonance(baseResonance2);
    filter2.setCutoffFrequency(cutoff2);
    static constexpr const char* levelIds[] { "osc1_level", "osc2_level", "osc3_level", "osc4_level" };
    static constexpr const char* detuneIds[] { "osc1_detune", "osc2_detune", "osc3_detune", "osc4_detune" };
    static constexpr const char* panIds[] { "osc1_pan", "osc2_pan", "osc3_pan", "osc4_pan" };
    static constexpr const char* typeIds[] { "osc1_type", "osc2_type", "osc3_type", "osc4_type" };
    static constexpr const char* engineIds[] { "osc1_engine", "osc2_engine", "osc3_engine", "osc4_engine" };
    static constexpr const char* engineExtIds[] { "osc1_engine_ext", "osc2_engine_ext", "osc3_engine_ext", "osc4_engine_ext" };
    static constexpr const char* pulseWidthIds[] {
        "osc1_pulse_width", "osc2_pulse_width", "osc3_pulse_width", "osc4_pulse_width"
    };
    static constexpr const char* unisonIds[] { "osc1_unison", "osc2_unison", "osc3_unison", "osc4_unison" };
    static constexpr const char* unisonDetuneIds[] {
        "osc1_unison_detune", "osc2_unison_detune", "osc3_unison_detune", "osc4_unison_detune"
    };
    static constexpr const char* unisonSpreadIds[] {
        "osc1_unison_spread", "osc2_unison_spread", "osc3_unison_spread", "osc4_unison_spread"
    };
    static constexpr const char* fmRatioIds[] { "osc1_fm_ratio", "osc2_fm_ratio", "osc3_fm_ratio", "osc4_fm_ratio" };
    static constexpr const char* fmIndexIds[] { "osc1_fm_index", "osc2_fm_index", "osc3_fm_index", "osc4_fm_index" };
    static constexpr const char* fmFeedbackIds[] { "osc1_fm_feedback", "osc2_fm_feedback", "osc3_fm_feedback", "osc4_fm_feedback" };
    static constexpr const char* pdShapeIds[] { "osc1_pd_shape", "osc2_pd_shape", "osc3_pd_shape", "osc4_pd_shape" };
    std::array<std::array<float, maxUnison>, 4> unisonOffsets {};
    std::array<std::array<float, maxUnison>, 4> unisonRatios {};
    ModulationRoute routes[coresynth::modulation::routeCount];
    for (std::size_t i = 0; i < coresynth::modulation::sourceParameterIds.size(); ++i)
    {
        routes[i] = {
            coresynth::modulation::effectiveSource(
                static_cast<int>(parameterValue(*parameters, coresynth::modulation::sourceParameterIds[i])),
                static_cast<int>(parameterValue(*parameters, coresynth::modulation::extraSourceParameterIdsByRoute[i]))),
            static_cast<int>(parameterValue(*parameters, coresynth::modulation::destinationParameterIdsByRoute[i])),
            static_cast<int>(parameterValue(*parameters, coresynth::modulation::auxiliaryDestinationParameterIdsByRoute[i])),
            static_cast<int>(parameterValue(*parameters, coresynth::modulation::sampleDestinationParameterIdsByRoute[i])),
            macros != nullptr ? macros->sources[i] : 0,
            parameterValue(*parameters, coresynth::modulation::depthParameterIds[i]),
            macros != nullptr ? selectedMacroValue(*macros, macros->sources[i]) : 0.0f
        };
    }
    OscillatorSettings oscillators[4];
    bool sampleEnabled[3] {};
    bool sampleLoop[3] {};
    bool granularEnabled[3] {};
    float samplePosition[3] {};
    // Static IDs avoid constructing juce::String objects in the audio callback.
    static constexpr const char* hybridGainIds[] {
        "hybrid_layer1_gain", "hybrid_layer2_gain", "hybrid_layer3_gain",
        "hybrid_layer4_gain", "hybrid_layer5_gain"
    };
    static constexpr const char* hybridPanIds[] {
        "hybrid_layer1_pan", "hybrid_layer2_pan", "hybrid_layer3_pan",
        "hybrid_layer4_pan", "hybrid_layer5_pan"
    };
    static constexpr const char* hybridEnabledIds[] {
        "hybrid_layer1_enabled", "hybrid_layer2_enabled", "hybrid_layer3_enabled",
        "hybrid_layer4_enabled", "hybrid_layer5_enabled"
    };
    static constexpr const char* hybridSoloIds[] {
        "hybrid_layer1_solo", "hybrid_layer2_solo", "hybrid_layer3_solo",
        "hybrid_layer4_solo", "hybrid_layer5_solo"
    };
    for (std::size_t layer = 0; layer < coresynth::hybrid::LayerMixer::layerCount; ++layer)
    {
        layerMixer.setLayer(layer, {
            parameterValue(*parameters, hybridGainIds[layer]),
            parameterValue(*parameters, hybridPanIds[layer]),
            parameterValue(*parameters, hybridEnabledIds[layer]) >= 0.5f,
            parameterValue(*parameters, hybridSoloIds[layer]) >= 0.5f
        });
    }

    for (int i = 0; i < 4; ++i)
    {
        oscillators[i] = {
            parameterValue(*parameters, levelIds[i]),
            parameterValue(*parameters, detuneIds[i]),
            parameterValue(*parameters, panIds[i]),
            parameterValue(*parameters, pulseWidthIds[i]),
            static_cast<int>(parameterValue(*parameters, typeIds[i])),
            core::engine::decodeOscillatorKind(
                static_cast<int>(parameterValue(*parameters, engineIds[i])),
                static_cast<int>(parameterValue(*parameters, engineExtIds[i])),
                i < 3 && parameterValue(*parameters, wavetableIds[i]) >= 0.5f),
            i < 3 && parameterValue(*parameters, wavetableIds[i]) >= 0.5f,
            0.0f,
            juce::jlimit(1, maxUnison, static_cast<int>(parameterValue(*parameters, unisonIds[i]))),
            parameterValue(*parameters, unisonDetuneIds[i]),
            parameterValue(*parameters, unisonSpreadIds[i]),
            parameterValue(*parameters, fmRatioIds[i]),
            parameterValue(*parameters, fmIndexIds[i]),
            parameterValue(*parameters, fmFeedbackIds[i]),
            parameterValue(*parameters, pdShapeIds[i])
        };
        {
            const auto voices = oscillators[i].unison;
            for (int v = 0; v < maxUnison; ++v)
            {
                const auto offset = voices <= 1 ? 0.0f
                                  : 2.0f * static_cast<float>(v) / static_cast<float>(voices - 1) - 1.0f;
                unisonOffsets[static_cast<std::size_t>(i)][static_cast<std::size_t>(v)] = offset;
                unisonRatios[static_cast<std::size_t>(i)][static_cast<std::size_t>(v)] =
                    std::pow(2.0f, offset * oscillators[i].unisonDetune * 0.5f / 12.0f);
            }
        }
        if (i < 3)
        {
            wavetablePositions[static_cast<std::size_t>(i)].setTargetValue(
                parameterValue(*parameters, positionIds[i]));
            sampleEnabled[i] = parameterValue(*parameters, sampleEnabledIds[i]) >= 0.5f;
            sampleLoop[i] = parameterValue(*parameters, sampleLoopIds[i]) >= 0.5f;
            samplePosition[i] = parameterValue(*parameters, samplePositionIds[i]);
            granularEnabled[i] = parameterValue(*parameters, granularEnabledIds[i]) >= 0.5f;
            const char* ids[] { granularSizeIds[i], granularDensityIds[i],
                                granularPositionIds[i], granularPitchIds[i] };
            for (std::size_t control = 0; control < granularControls[static_cast<std::size_t>(i)].size(); ++control)
                granularControls[static_cast<std::size_t>(i)][control].setTargetValue(
                    parameterValue(*parameters, ids[control]));
        }
    }

    for (int sample = 0; sample < numSamples; ++sample)
    {
        switch (envelopeStage)
        {
            case EnvelopeStage::attack:
                envelope += 1.0f / (attack * static_cast<float>(sampleRate));
                if (envelope >= 1.0f)
                {
                    envelope = 1.0f;
                    envelopeStage = EnvelopeStage::decay;
                }
                break;
            case EnvelopeStage::decay:
                envelope -= (1.0f - sustain) / (decay * static_cast<float>(sampleRate));
                if (envelope <= sustain)
                {
                    envelope = sustain;
                    envelopeStage = EnvelopeStage::sustain;
                }
                break;
            case EnvelopeStage::sustain:
                envelope = sustain;
                break;
            case EnvelopeStage::release:
                envelope -= releaseLevel / (release * static_cast<float>(sampleRate));
                if (envelope <= 0.0f)
                {
                    envelope = 0.0f;
                    envelopeStage = EnvelopeStage::idle;
                    clearCurrentNote();
                }
                break;
            case EnvelopeStage::idle:
                break;
        }
        if (envelopeStage == EnvelopeStage::idle)
            break;

        for (std::size_t l = 0; l < lfos.size(); ++l)
            lfos[l].advance(lfoSettings.rates[l], sampleRate);
        for (std::size_t e = 0; e < modEnvelopes.size(); ++e)
            modEnvelopes[e].process(modEnvelopeSettings[e], sampleRate);
        const float haloValue = halo.process(haloSettings, sampleRate);
        float haloRatchetGain = 1.0f;
        if (haloSettings.ratchet > 1)
        {
            if (halo.stagePulse())
                haloRatchetEnvelope = 1.0f;
            const auto ratchetCount = juce::jlimit(1, 8, haloSettings.ratchet);
            const auto pulseSeconds = coresynth::modulation::HaloSequencer::stageDurationSeconds(
                haloSettings, halo.getStage()) / static_cast<float>(ratchetCount);
            const auto decaySeconds = juce::jmax(0.001f, pulseSeconds * 0.65f);
            haloRatchetEnvelope *= std::exp(-1.0f / (static_cast<float>(sampleRate) * decaySeconds));
            haloRatchetGain = haloRatchetEnvelope;
        }
        const float lfo = lfos[0].value(lfoSettings.shapes[0]);
        SourceValues sourceValues {};
        {
            using coresynth::modulation::Source;
            sourceValues[static_cast<std::size_t>(Source::lfo)] = lfo;
            sourceValues[static_cast<std::size_t>(Source::lfo2)] = lfos[1].value(lfoSettings.shapes[1]);
            sourceValues[static_cast<std::size_t>(Source::lfo3)] = lfos[2].value(lfoSettings.shapes[2]);
            sourceValues[static_cast<std::size_t>(Source::envelope)] = envelope;
            sourceValues[static_cast<std::size_t>(Source::velocity)] = noteVelocity;
            sourceValues[static_cast<std::size_t>(Source::modEnvelope1)] = modEnvelopes[0].getValue();
            sourceValues[static_cast<std::size_t>(Source::modEnvelope2)] = modEnvelopes[1].getValue();
        }

        float routeModulation[static_cast<int>(coresynth::modulation::Destination::count)] {};
        float subLevelModulation = 0.0f;
        float noiseLevelModulation = 0.0f;
        float sampleModulation[3] {};
        for (const auto& route : routes)
        {
            const auto source = routeSourceValue(route.source, route.macroSource, route.macroValue,
                                                 sourceValues);
            if (route.destination > static_cast<int>(coresynth::modulation::Destination::none)
                && route.destination < static_cast<int>(coresynth::modulation::Destination::count))
                routeModulation[route.destination] += source * route.depth;
            if (route.auxiliaryDestination == 1)
                subLevelModulation += source * route.depth;
            else if (route.auxiliaryDestination == 2)
                noiseLevelModulation += source * route.depth;
            if (route.sampleDestination >= 1 && route.sampleDestination <= 3)
                sampleModulation[route.sampleDestination - 1] += source * route.depth;
        }

        const float pitchMod = pitchWheelSemitones + lfo * lfoDepth * lfoPitch
                             + envelope * envPitch
                             + coresynth::modulation::haloQuantise(haloValue * haloPitch, haloQuantise);
        const auto glide = parameterValue(*parameters, "glide");
        if (glide <= 0.0001f)
            currentFrequency = targetFrequency;
        else
            currentFrequency += (targetFrequency - currentFrequency)
                              * (1.0f - std::exp(-1.0f / (glide * static_cast<float>(sampleRate))));
        const float frequency = currentFrequency * std::pow(2.0f, pitchMod / 12.0f);

        std::array<coresynth::hybrid::LayerMixer::Frame, coresynth::hybrid::LayerMixer::layerCount> layerInputs {};
        float mixedLeft = 0.0f;
        float mixedRight = 0.0f;
        float granularNotePitch = 0.0f;
        bool haveGranularNotePitch = false;
        for (int i = 0; i < 4; ++i)
        {
            auto oscillator = oscillators[i];
            if (i < 3)
                oscillator.position = wavetablePositions[static_cast<std::size_t>(i)].getNextValue();
            const auto firstDestination = 1 + i * 4;
            oscillator.level = juce::jlimit(0.0f, 1.0f,
                oscillator.level + routeModulation[firstDestination]);
            oscillator.detune += routeModulation[firstDestination + 1] * 24.0f;
            oscillator.pan += routeModulation[firstDestination + 2];
            oscillator.pulseWidth = juce::jlimit(0.05f, 0.95f,
                oscillator.pulseWidth + routeModulation[firstDestination + 3] * 0.45f);
            const auto pan = juce::jlimit(-1.0f, 1.0f,
                oscillator.pan + lfo * lfoDepth * lfoPan);
            const auto leftGain = std::sqrt(0.5f * (1.0f - pan));
            const auto rightGain = std::sqrt(0.5f * (1.0f + pan));
            if (i < 3 && granularEnabled[i] != previousGranularEnabled[static_cast<std::size_t>(i)])
            {
                auto& granular = granularPlayers[static_cast<std::size_t>(i)];
                granular.reset();
                granularNoteStarted[static_cast<std::size_t>(i)] = false;
                granularSampleGenerations[static_cast<std::size_t>(i)] = 0;
                samplePlayers[static_cast<std::size_t>(i)].reset();
                previousGranularEnabled[static_cast<std::size_t>(i)] = granularEnabled[i];
            }
            if (i < 3 && sampleEnabled[i])
            {
                if (sampleBlock != nullptr && (*sampleBlock)[static_cast<std::size_t>(i)] != nullptr)
                {
                    core::sample::StereoSample value {};
                    const auto slot = static_cast<std::size_t>(i);
                    if (granularEnabled[i])
                    {
                        auto& player = granularPlayers[slot];
                        const auto generation = sampleBlockGenerations != nullptr
                            ? (*sampleBlockGenerations)[slot] : 0;
                        if (granularSampleGenerations[slot] != generation)
                        {
                            player.reset();
                            granularSampleGenerations[slot] = generation;
                            granularNoteStarted[slot] = false;
                        }
                        core::granular::Player::Parameters grainParameters;
                        grainParameters.grainSizeMs = granularControls[slot][0].getNextValue();
                        grainParameters.densityHz = granularControls[slot][1].getNextValue();
                        grainParameters.position = juce::jlimit(
                            0.0, 1.0, static_cast<double>(granularControls[slot][2].getNextValue()
                                                       + sampleModulation[i]));
                        if (!haveGranularNotePitch)
                        {
                            granularNotePitch = 12.0f * std::log2(frequency / 261.6255653005986f);
                            haveGranularNotePitch = true;
                        }
                        const auto notePitch = granularNotePitch + oscillator.detune;
                        grainParameters.pitchSemitones = granularControls[slot][3].getNextValue() + notePitch;
                        grainParameters.loop = sampleLoop[i];
                        if (noteGate && !granularNoteStarted[slot])
                        {
                            granularNoteStarted[slot] = player.noteOn(
                                grainParameters, static_cast<std::uint32_t>(getCurrentlyPlayingNote() + 1));
                        }
                        value = player.process(*(*sampleBlock)[slot], grainParameters);
                    }
                    else
                    {
                        const auto ratio = frequency * std::pow(2.0f, oscillator.detune / 12.0f) / 261.6255653005986;
                        const auto scan = juce::jlimit(0.0f, 1.0f, samplePosition[i] + sampleModulation[i]);
                        value = samplePlayers[slot].render(
                            *(*sampleBlock)[slot], sampleRate, ratio, sampleLoop[i], scan);
                    }
                    layerInputs[static_cast<std::size_t>(i)].left += (value.left * oscillator.level) * leftGain;
                    layerInputs[static_cast<std::size_t>(i)].right += (value.right * oscillator.level) * rightGain;
                }
            }
            else
            {
                const auto detunedFrequency = frequency * std::pow(2.0f, oscillator.detune / 12.0f);
                const auto voices = oscillator.unison;
                if (voices <= 1)
                {
                    const auto value = oscValue(i, 0, detunedFrequency, oscillator) * oscillator.level;
                    layerInputs[static_cast<std::size_t>(i)].left += value * leftGain;
                    layerInputs[static_cast<std::size_t>(i)].right += value * rightGain;
                }
                else
                {
                    const auto gain = oscillator.level / std::sqrt(static_cast<float>(voices));
                    for (int v = 0; v < voices; ++v)
                    {
                        const auto offset = unisonOffsets[static_cast<std::size_t>(i)][static_cast<std::size_t>(v)];
                        const auto value = oscValue(i, v, detunedFrequency
                                                    * unisonRatios[static_cast<std::size_t>(i)][static_cast<std::size_t>(v)],
                                                    oscillator) * gain;
                        const auto voicePan = juce::jlimit(-1.0f, 1.0f, pan + offset * oscillator.unisonSpread);
                        layerInputs[static_cast<std::size_t>(i)].left += value * std::sqrt(0.5f * (1.0f - voicePan));
                        layerInputs[static_cast<std::size_t>(i)].right += value * std::sqrt(0.5f * (1.0f + voicePan));
                    }
                }
            }
        }
        const auto subLevel = juce::jlimit(0.0f, 1.0f,
            baseSubLevel + subLevelModulation);
        if (subLevel > 0.0f)
        {
            const float subFrequency = frequency * (subOctave == 0 ? 0.5f : 0.25f);
            const float phaseIncrement = juce::jlimit(
                0.0f, 0.5f, subFrequency / static_cast<float>(sampleRate));
            subPhase += phaseIncrement;
            if (subPhase >= 1.0f)
                subPhase -= 1.0f;
            float sub = std::sin(juce::MathConstants<float>::twoPi * subPhase);
            if (subWave == 1)
                sub = coresynth::analog::renderWaveform(2, subPhase, phaseIncrement, 0.5f);
            const auto centeredSub = sub * subLevel * std::sqrt(0.5f);
            layerInputs[4].left += centeredSub;
            layerInputs[4].right += centeredSub;
        }

        const auto samplerLevel = juce::jlimit(0.0f, 1.0f,
            baseNoiseLevel + noiseLevelModulation);
        if (samplerData != nullptr)
        {
            // Render even when silent so the playhead stays in time with the note.
            const auto value = samplerPlayer.render(*samplerData, sampleRate,
                                                    frequency * samplerTune / samplerRootHz, samplerLoop);
            layerInputs[4].left += value.left * samplerLevel * samplerLeftGain;
            layerInputs[4].right += value.right * samplerLevel * samplerRightGain;
        }
        const auto hybridOutput = layerMixer.processFrame(layerInputs);
        mixedLeft = hybridOutput.left;
        mixedRight = hybridOutput.right;
        const auto voiceGain = envelope * velocityLevel * 0.25f
                             * (1.0f - haloAmp * (1.0f - haloValue)) * haloRatchetGain;
        mixedLeft *= voiceGain;
        mixedRight *= voiceGain;

        const float cutoffMod = lfo * lfoDepth * lfoCutoff
                              + envelope * envCutoff + (noteVelocity - 0.5f) * velCutoff
                              + haloValue * haloCutoff;
        const float cutoff1 = juce::jlimit(1.0f, static_cast<float>(sampleRate * 0.49),
            baseCutoff1 * std::pow(2.0f, cutoffMod * 4.0f));

        const auto routeCutoff1 = routeModulation[static_cast<int>(coresynth::modulation::Destination::cutoff1)];
        const auto routeResonance1 = routeModulation[static_cast<int>(coresynth::modulation::Destination::resonance1)];
        const auto routeCutoff2 = routeModulation[static_cast<int>(coresynth::modulation::Destination::cutoff2)];
        const auto routeResonance2 = routeModulation[static_cast<int>(coresynth::modulation::Destination::resonance2)];
        filter1.setCutoffFrequency(juce::jlimit(1.0f, static_cast<float>(sampleRate * 0.49),
            cutoff1 * std::pow(2.0f, routeCutoff1 * 4.0f)));
        filter1.setResonance(juce::jlimit(0.1f, 18.0f,
            baseResonance1 + routeResonance1 * 17.9f));
        filter2.setCutoffFrequency(juce::jlimit(1.0f, static_cast<float>(sampleRate * 0.49),
            cutoff2 * std::pow(2.0f, routeCutoff2 * 4.0f)));
        filter2.setResonance(juce::jlimit(0.1f, 18.0f,
            baseResonance2 + routeResonance2 * 17.9f));
        const float filteredLeft1 = filter1.processSample(0, mixedLeft);
        const float filteredRight1 = filter1.processSample(1, mixedRight);
        const float filteredLeft2 = filter2.processSample(0, type1 == 3 ? mixedLeft : filteredLeft1);
        const float filteredRight2 = filter2.processSample(1, type1 == 3 ? mixedRight : filteredRight1);
        const float outputLeft = type2 == 3 ? (type1 == 3 ? mixedLeft : filteredLeft1) : filteredLeft2;
        const float outputRight = type2 == 3 ? (type1 == 3 ? mixedRight : filteredRight1) : filteredRight2;

        if (outputBuffer.getNumChannels() >= 2)
        {
            outputBuffer.addSample(0, startSample + sample, outputLeft);
            outputBuffer.addSample(1, startSample + sample, outputRight);
        }
        else
        {
            outputBuffer.addSample(0, startSample + sample, 0.5f * (outputLeft + outputRight));
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CORESynthAudioProcessor();
}
