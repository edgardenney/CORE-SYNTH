#include "../Source/Effects/Rack/EffectsRackCore.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    coresynth::effects::EffectsRackCore rack;
    assert(rack.prepare(48000.0));
    coresynth::effects::EffectsRackCore::Slot slot;
    slot.effect = coresynth::effects::EffectsRackCore::Effect::wavefolder;
    slot.enabled = true;
    slot.mix = 1.0f;
    slot.drive = 5.0f;
    assert(rack.setSlot(0, slot));
    float left[256] {}, right[256] {};
    for (int n = 0; n < 256; ++n)
    {
        left[n] = right[n] = 0.7f * std::sin(6.28318530718f * n / 64.0f);
    }
    assert(rack.process(left, right, 256));
    bool changed = false;
    for (int n = 0; n < 256; ++n)
    {
        assert(std::isfinite(left[n]) && std::isfinite(right[n]));
        changed = changed || std::abs(left[n] - 0.7f * std::sin(6.28318530718f * n / 64.0f)) > 0.05f;
    }
    assert(changed);
    std::cout << "Wavefolder effect tests passed\n";
}
