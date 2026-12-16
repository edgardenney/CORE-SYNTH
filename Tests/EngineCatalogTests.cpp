#include "../Source/Engines/EngineCatalog.h"

#include <iostream>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}
}

int main()
{
    using core::engine::Kind;
    using core::engine::decodeOscillatorKind;

    require(decodeOscillatorKind(0, 0, false) == Kind::analog, "Legacy analog mapping changed");
    require(decodeOscillatorKind(1, 0, false) == Kind::harmonic, "Legacy harmonic mapping changed");
    require(decodeOscillatorKind(2, 0, false) == Kind::texture, "Legacy texture mapping changed");
    require(decodeOscillatorKind(3, 0, false) == Kind::additive, "Legacy additive mapping changed");
    require(decodeOscillatorKind(0, 1, false) == Kind::fm, "FM extension mapping failed");
    require(decodeOscillatorKind(3, 2, false) == Kind::phaseDistortion, "PD extension mapping failed");
    require(decodeOscillatorKind(2, 0, true) == Kind::wavetable, "Wavetable selection failed");
    require(decodeOscillatorKind(3, 1, true) == Kind::fm, "Extension must retain precedence over wavetable");
    require(decodeOscillatorKind(-1, 0, false) == Kind::analog, "Invalid legacy value must fail safely");
    require(decodeOscillatorKind(99, 99, false) == Kind::analog, "Unknown selection must fail safely");

    require(core::engine::isOscillatorKind(Kind::wavetable), "Wavetable must be an oscillator engine");
    require(!core::engine::isOscillatorKind(Kind::sample), "Sample is a separate source engine");
    require(!core::engine::isOscillatorKind(Kind::granular), "Granular is a separate source engine");

    std::cout << "CORE//SYNTH engine catalog tests passed\n";
    return 0;
}
