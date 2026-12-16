#include "FactoryPresets.h"

namespace coresynth
{
namespace
{
constexpr const char* genres[] {
    "House", "Deep House", "Tech House", "Progressive House", "Melodic House",
    "Electro House", "Future House", "Minimal Techno", "Techno", "Melodic Techno",
    "Hard Techno", "Trance", "Progressive Trance", "Psytrance", "Dubstep",
    "Drum & Bass", "UK Garage", "Breakbeat", "Synthwave", "Ambient EDM"
};

constexpr const char* names[20][10] {
    { "Basement Bounce", "Low Tide Sub", "Velvet Pluck", "Sunrise Lead", "Sunday Haze",
      "Open Chord", "Club Stab", "Neon Air", "Four Floor Pulse", "Afterhours Bloom" },
    { "Deep Current", "Blue Room Sub", "Velour Keys", "Midnight Signal", "Smoked Glass",
      "Warm Current", "Dub Chord", "Soft Focus", "Slow Motion Pulse", "Waterline" },
    { "Warehouse Knock", "Toolroom Sub", "Concrete Pluck", "Jack Circuit", "Rubber Room",
      "Grinder Chord", "Filter Jab", "Steel Vapor", "Utility Pulse", "Closing Time" },
    { "Wide Horizon", "Long Drive Sub", "Prism Pluck", "Skyline Lead", "Cloud Atlas",
      "Panorama Chord", "Lifted Stab", "Golden Hour", "Orbit Sequence", "Endless Road" },
    { "Petal Bass", "Soft Focus Sub", "Bloom Pluck", "Amber Melody", "Velvet Dawn",
      "Heartline Chord", "Tender Stab", "Misted Light", "Garden Pulse", "Last Light" },
    { "Voltage Bass", "Circuit Sub", "Chrome Pluck", "Arcade Lead", "Laser Bloom",
      "Power Chord", "Shock Stab", "Pixel Haze", "Turbo Pulse", "Overdrive Rise" },
    { "Rubber Bass", "Bounce Sub", "Bubbler Pluck", "Flex Lead", "Future Foam",
      "Spring Chord", "Elastic Stab", "Bubble Glass", "Bouncy Sequence", "Sky Pop" },
    { "Grey Matter", "Minimal Sub", "Dry Click", "Mono Signal", "Negative Space",
      "Two Note Chord", "Short Circuit", "Sparse Room", "Tick Sequence", "Quiet Machine" },
    { "Iron Press", "Night Shift Sub", "Factory Pluck", "Terminal Lead", "Smoke Stack",
      "Foundry Chord", "Pressure Stab", "Cold Vapour", "Track Sequence", "Distant Siren" },
    { "Copper Bloom", "Velvet Drive Sub", "Glass Pluck", "Ember Lead", "Magnetic Sky",
      "Slow Burn Chord", "Aurora Stab", "Soft Voltage", "Heartbeat Sequence", "Blue Afterglow" },
    { "Redline Bass", "Impact Sub", "Rivet Pluck", "Razor Lead", "Blackout Pad",
      "Hammer Chord", "Steel Stab", "Warning Glow", "Rapid Pulse", "Impact Trail" },
    { "Starlight Bass", "Orbit Sub", "Crystal Pluck", "Comet Lead", "Solar Veil",
      "Nova Chord", "Sky Stab", "Nebula Wash", "Ascending Sequence", "Night Flight" },
    { "Parallax Bass", "Distance Sub", "Aurora Pluck", "Summit Lead", "Wide Screen",
      "Elevation Chord", "Horizon Stab", "Afterimage", "Long Arc Sequence", "Farther Out" },
    { "Vortex Bass", "Hypno Sub", "Liquid Pluck", "Acid Bloom Lead", "Mirage Pad",
      "Spiral Chord", "Laser Stab", "Neural Mist", "Twelve Step Pulse", "Psychedelic Trail" },
    { "Gravel Bass", "Sub Pressure", "Metal Pluck", "Rift Lead", "Black Ice",
      "Broken Chord", "Heavy Stab", "Dark Matter", "Lurch Sequence", "Falling Signal" },
    { "Sub Engine", "Low Orbit Sub", "Break Pluck", "Velocity Lead", "Night Canopy",
      "Rolling Chord", "Amen Stab", "Rain on Glass", "Rapid Fire Sequence", "Tunnel Lights" },
    { "Swing Bass", "Garage Sub", "Chopped Pluck", "Sidechain Lead", "Afterglow Pad",
      "Skippy Chord", "Offbeat Stab", "Rainy Window", "Shuffle Sequence", "Last Train" },
    { "Shatter Bass", "Break Sub", "Cut Glass Pluck", "Rewind Lead", "Fracture Pad",
      "Twisted Chord", "Impact Stab", "Tape Drift", "Rupture Sequence", "Flicker Tail" },
    { "Retro Pulse", "Analog Memory Sub", "VHS Pluck", "Night Drive Lead", "Cassette Sky",
      "Chrome Chord", "Outrun Stab", "Magenta Haze", "Arcade Sequence", "Distant Coast" },
    { "Soft Landing", "Cloud Sub", "Raindrop Pluck", "Quiet Beacon", "Weightless",
      "Slow Orbit Chord", "Distant Bell", "Blue Distance", "Drift Sequence", "Fading Signal" }
};

constexpr PresetRole roles[] {
    PresetRole::bass, PresetRole::subBass, PresetRole::pluck, PresetRole::lead,
    PresetRole::pad, PresetRole::chord, PresetRole::stab, PresetRole::texture,
    PresetRole::sequence, PresetRole::effect
};

constexpr const char* familyNames[] { "Analog", "Digital", "Hybrid" };
constexpr const char* roleNames[] {
    "Bass", "Sub Bass", "Pluck", "Lead", "Pad", "Chord", "Stab", "Texture",
    "Sequence", "Effect"
};

const std::array<FactoryPreset, factoryPresetCount> presets = []
{
    std::array<FactoryPreset, factoryPresetCount> result {};
    for (std::size_t genre = 0; genre < 20; ++genre)
    {
        for (std::size_t role = 0; role < 10; ++role)
        {
            const auto index = genre * 10 + role;
            result[index] = {
                names[genre][role],
                genres[genre],
                static_cast<SoundFamily>((genre + role) % 3),
                roles[role],
                static_cast<unsigned int>(index)
            };
        }
    }
    return result;
}();
}

const std::array<FactoryPreset, factoryPresetCount>& getFactoryPresets()
{
    return presets;
}

const char* getSoundFamilyName(SoundFamily family)
{
    return familyNames[static_cast<unsigned int>(family)];
}

const char* getPresetRoleName(PresetRole role)
{
    return roleNames[static_cast<unsigned int>(role)];
}
}
