#pragma once

// Stable engine identities shared by the synthesis architecture.
// Values 0-3 intentionally match the original host automation contract.
namespace core::engine
{
enum class Kind : int
{
    analog = 0,
    harmonic = 1,
    texture = 2,
    additive = 3,
    fm = 4,
    phaseDistortion = 5,
    wavetable = 6,
    sample = 7,
    granular = 8,
    spectral = 9,
    resonator = 10
};

static_assert(static_cast<int>(Kind::analog) == 0);
static_assert(static_cast<int>(Kind::additive) == 3);
static_assert(static_cast<int>(Kind::fm) == 4);
static_assert(static_cast<int>(Kind::phaseDistortion) == 5);

// Decode the existing host parameter pair without changing its automation IDs.
// Extension values 1 and 2 select FM and Phase Distortion. The extension takes
// precedence over the wavetable toggle, matching the current render path.
constexpr Kind decodeOscillatorKind(int legacyValue,
                                    int extensionValue,
                                    bool wavetableEnabled) noexcept
{
    if (extensionValue == 1)
        return Kind::fm;
    if (extensionValue == 2)
        return Kind::phaseDistortion;
    if (wavetableEnabled)
        return Kind::wavetable;

    switch (legacyValue)
    {
        case 1: return Kind::harmonic;
        case 2: return Kind::texture;
        case 3: return Kind::additive;
        default: return Kind::analog;
    }
}

constexpr bool isOscillatorKind(Kind kind) noexcept
{
    return kind == Kind::analog || kind == Kind::harmonic
        || kind == Kind::texture || kind == Kind::additive
        || kind == Kind::fm || kind == Kind::phaseDistortion
        || kind == Kind::wavetable;
}
}
