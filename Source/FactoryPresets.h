#pragma once

#include <array>
#include <cstddef>

namespace coresynth
{
enum class SoundFamily
{
    analog,
    digital,
    hybrid
};

enum class PresetRole
{
    bass,
    subBass,
    pluck,
    lead,
    pad,
    chord,
    stab,
    texture,
    sequence,
    effect
};

struct FactoryPreset
{
    const char* name;
    const char* genre;
    SoundFamily family;
    PresetRole role;
    unsigned int variation;
};

inline constexpr std::size_t factoryPresetCount = 200;

const std::array<FactoryPreset, factoryPresetCount>& getFactoryPresets();
const char* getSoundFamilyName(SoundFamily);
const char* getPresetRoleName(PresetRole);
}
