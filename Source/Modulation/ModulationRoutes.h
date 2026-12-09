#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace coresynth::modulation
{
inline constexpr int routeCount = 8;
inline constexpr int macroCount = 8;
inline constexpr std::array<const char*, macroCount> macroParameterIds {
    "macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"
};
inline constexpr std::array<const char*, routeCount> macroSourceParameterIds {
    "mod_route1_macro_source", "mod_route2_macro_source", "mod_route3_macro_source", "mod_route4_macro_source",
    "mod_route5_macro_source", "mod_route6_macro_source", "mod_route7_macro_source", "mod_route8_macro_source"
};

struct MacroSnapshot
{
    std::array<float, macroCount> values {};
    std::array<int, routeCount> sources {};
};
inline constexpr std::array<const char*, routeCount> sourceParameterIds {
    "mod_route1_source", "mod_route2_source", "mod_route3_source", "mod_route4_source",
    "mod_route5_source", "mod_route6_source", "mod_route7_source", "mod_route8_source"
};
inline constexpr std::array<const char*, routeCount> destinationParameterIdsByRoute {
    "mod_route1_destination", "mod_route2_destination", "mod_route3_destination", "mod_route4_destination",
    "mod_route5_destination", "mod_route6_destination", "mod_route7_destination", "mod_route8_destination"
};
inline constexpr std::array<const char*, routeCount> auxiliaryDestinationParameterIdsByRoute {
    "mod_route1_aux_destination", "mod_route2_aux_destination",
    "mod_route3_aux_destination", "mod_route4_aux_destination",
    "mod_route5_aux_destination", "mod_route6_aux_destination",
    "mod_route7_aux_destination", "mod_route8_aux_destination"
};
inline constexpr std::array<const char*, routeCount> sampleDestinationParameterIdsByRoute {
    "mod_route1_sample_destination", "mod_route2_sample_destination",
    "mod_route3_sample_destination", "mod_route4_sample_destination",
    "mod_route5_sample_destination", "mod_route6_sample_destination",
    "mod_route7_sample_destination", "mod_route8_sample_destination"
};
inline constexpr std::array<const char*, routeCount> depthParameterIds {
    "mod_route1_depth", "mod_route2_depth", "mod_route3_depth", "mod_route4_depth",
    "mod_route5_depth", "mod_route6_depth", "mod_route7_depth", "mod_route8_depth"
};

enum class Source
{
    none,
    lfo,
    envelope,
    velocity,
    // Appended so saved route choices keep their meaning.
    lfo2,
    lfo3,
    modEnvelope1,
    modEnvelope2,
    count
};

enum class Destination
{
    none,
    osc1Level, osc1Detune, osc1Pan, osc1PulseWidth,
    osc2Level, osc2Detune, osc2Pan, osc2PulseWidth,
    osc3Level, osc3Detune, osc3Pan, osc3PulseWidth,
    osc4Level, osc4Detune, osc4Pan, osc4PulseWidth,
    cutoff1, resonance1, cutoff2, resonance2,
    master, drive, driveMix, delayTime, delayFeedback, delayMix,
    reverbRoom, reverbDamping, reverbMix,
    count
};

inline constexpr std::array<const char*, static_cast<int>(Destination::count)> destinationParameterIds {
    "", "osc1_level", "osc1_detune", "osc1_pan", "osc1_pulse_width",
    "osc2_level", "osc2_detune", "osc2_pan", "osc2_pulse_width",
    "osc3_level", "osc3_detune", "osc3_pan", "osc3_pulse_width",
    "osc4_level", "osc4_detune", "osc4_pan", "osc4_pulse_width",
    "cutoff1", "resonance1", "cutoff2", "resonance2",
    "master", "fx_drive", "fx_drive_mix", "fx_delay_time", "fx_delay_feedback", "fx_delay_mix",
    "fx_reverb_room", "fx_reverb_damping", "fx_reverb_mix"
};

inline juce::StringArray sourceNames()
{
    return { "Off", "LFO", "Envelope", "Velocity" };
}

// Sources added after the first release live in a separate parameter so automation
// recorded against the original four-choice source keeps its meaning.
inline constexpr int legacySourceCount = 4;
inline constexpr std::array<const char*, routeCount> extraSourceParameterIdsByRoute {
    "mod_route1_extra_source", "mod_route2_extra_source", "mod_route3_extra_source", "mod_route4_extra_source",
    "mod_route5_extra_source", "mod_route6_extra_source", "mod_route7_extra_source", "mod_route8_extra_source"
};

inline juce::StringArray extraSourceNames()
{
    return { "None", "LFO 2", "LFO 3", "Mod Env 1", "Mod Env 2" };
}

inline juce::StringArray allSourceNames()
{
    return { "Off", "LFO", "Envelope", "Velocity", "LFO 2", "LFO 3", "Mod Env 1", "Mod Env 2" };
}

inline int effectiveSource(int legacySource, int extraSource)
{
    return extraSource > 0 ? legacySourceCount - 1 + extraSource : legacySource;
}

inline juce::StringArray macroSourceNames()
{
    return { "None", "Macro 1", "Macro 2", "Macro 3", "Macro 4",
             "Macro 5", "Macro 6", "Macro 7", "Macro 8" };
}

inline juce::StringArray destinationNames()
{
    return {
        "None",
        "OSC 1 Level", "OSC 1 Tune", "OSC 1 Pan", "OSC 1 Pulse Width",
        "OSC 2 Level", "OSC 2 Tune", "OSC 2 Pan", "OSC 2 Pulse Width",
        "OSC 3 Level", "OSC 3 Tune", "OSC 3 Pan", "OSC 3 Pulse Width",
        "OSC 4 Level", "OSC 4 Tune", "OSC 4 Pan", "OSC 4 Pulse Width",
        "Filter 1 Cutoff", "Filter 1 Resonance", "Filter 2 Cutoff", "Filter 2 Resonance",
        "Master", "Drive", "Drive Mix", "Delay Time", "Delay Feedback", "Delay Mix",
        "Reverb Room", "Reverb Damping", "Reverb Mix"
    };
}

inline juce::StringArray auxiliaryDestinationNames()
{
    return { "None", "Sub Level", "Sampler Level" };
}

inline juce::StringArray sampleDestinationNames()
{
    return { "None", "OSC 1", "OSC 2", "OSC 3" };
}
}
