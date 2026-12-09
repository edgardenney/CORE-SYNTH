#include "../Source/Effects/Rack/EffectsRackCore.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
using Rack = coresynth::effects::EffectsRackCore;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance = 1.0e-6)
{
    return std::abs(a - b) <= tolerance;
}

double saturate(double x, double drive, double bias)
{
    return std::tanh(x * drive + bias) - std::tanh(bias);
}

Rack::Slot saturator(float drive, float bias, float mix = 1.0f)
{
    return { Rack::Effect::saturator, true, mix, drive, bias };
}

void testPreparationAndBypass()
{
    Rack rack;
    float left = 0.4f, right = -0.2f;
    require(!rack.process(&left, &right, 1) && left == 0.4f && right == -0.2f,
            "Unprepared rack changed samples");
    require(!rack.prepare(0.0) && !rack.prepare(std::numeric_limits<double>::infinity()),
            "Invalid preparation accepted");
    require(rack.prepare(48000.0), "Valid preparation failed");
    require(rack.process(nullptr, nullptr, 0), "Empty block rejected");
    require(!rack.process(&left, nullptr, 1) && !rack.process(&left, &left, 1)
            && left == 0.4f && right == -0.2f, "Invalid buffers changed samples");
    require(rack.process(&left, &right, 1) && left == 0.4f && right == -0.2f,
            "Empty rack does not pass stereo input");

    rack.setSlot(0, saturator(5.0f, 0.2f));
    auto disabled = saturator(8.0f, -0.5f);
    disabled.enabled = false;
    rack.setSlot(0, disabled);
    rack.setLevels({ 0.5f, 2.0f, 0.4f });
    require(rack.process(&left, &right, 1) && near(left, 0.4) && near(right, -0.2),
            "Disabled slot must pass at configured gains");
    disabled.enabled = true;
    disabled.effect = Rack::Effect::none;
    rack.setSlot(0, disabled);
    require(rack.process(&left, &right, 1) && near(left, 0.4) && near(right, -0.2),
            "Empty effect must bypass");
    require(!rack.prepare(std::numeric_limits<double>::quiet_NaN())
            && !rack.process(&left, &right, 1), "Invalid reprepare must disable processing");
}

void testLevelsAndMix()
{
    Rack rack;
    rack.prepare(44100.0);
    rack.setSlot(3, saturator(3.0f, 0.25f, 0.25f));
    rack.setLevels({ 0.5f, 2.0f, 0.4f });
    float left = 0.8f, right = -0.6f;
    require(rack.process(&left, &right, 1), "Level test processing failed");
    const auto expected = [](double x)
    {
        const auto dry = x * 0.5;
        const auto slot = 0.75 * dry + 0.25 * saturate(dry, 3.0, 0.25);
        return 2.0 * (0.6 * dry + 0.4 * slot);
    };
    require(near(left, expected(0.8)) && near(right, expected(-0.6)),
            "Input, output or wet/dry mix is incorrect");
    rack.setLevels({ 0.5f, 2.0f, 0.0f });
    left = 0.8f;
    right = -0.6f;
    rack.process(&left, &right, 1);
    require(near(left, 0.8) && near(right, -0.6), "Rack dry path is incorrect");
    rack.setSlot(3, saturator(3.0f, 0.25f, 0.0f));
    rack.setLevels({ 1.0f, 1.0f, 1.0f });
    rack.process(&left, &right, 1);
    require(near(left, 0.8) && near(right, -0.6), "Slot dry path is incorrect");
}

void testOrderAndIdentities()
{
    Rack rack;
    rack.prepare(48000.0);
    rack.setSlot(1, saturator(4.0f, 0.7f));
    rack.setSlot(6, saturator(1.5f, -0.6f));
    float left = 0.23f, right = -0.31f;
    rack.process(&left, &right, 1);
    const auto firstLeft = left;
    require(near(left, saturate(saturate(0.23, 4.0, 0.7), 1.5, -0.6))
            && near(right, saturate(saturate(-0.31, 4.0, 0.7), 1.5, -0.6)),
            "Default serial order incorrect");

    const Rack::Order reverse { 7, 6, 5, 4, 3, 2, 1, 0 };
    require(rack.setOrder(reverse) && rack.getOrder() == reverse, "Valid order rejected");
    require(rack.getSlot(1)->drive == 4.0f && rack.getSlot(6)->drive == 1.5f,
            "Reorder changed slot identities");
    left = 0.23f;
    right = -0.31f;
    rack.process(&left, &right, 1);
    require(near(left, saturate(saturate(0.23, 1.5, -0.6), 4.0, 0.7))
            && near(right, saturate(saturate(-0.31, 1.5, -0.6), 4.0, 0.7))
            && std::abs(left - firstLeft) > 0.01f, "Reorder did not change serial DSP");
    require(!rack.setOrder({ 0, 1, 2, 3, 4, 5, 6, 6 }) && rack.getOrder() == reverse,
            "Duplicate order accepted or order changed");
    require(!rack.setOrder({ 0, 1, 2, 3, 4, 5, 6, 8 }) && rack.getOrder() == reverse,
            "Out-of-range order accepted or order changed");
    require(!rack.setSlot(8, saturator(1.0f, 0.0f)) && rack.getSlot(8) == nullptr,
            "Invalid slot identity accepted");
    auto invalid = saturator(1.0f, 0.0f);
    invalid.effect = static_cast<Rack::Effect>(99);
    require(!rack.setSlot(1, invalid) && rack.getSlot(1)->drive == 4.0f,
            "Invalid effect accepted or slot changed");
}

void testBlockLengthsAndChannels()
{
    Rack rack;
    rack.prepare(96000.0);
    rack.setSlot(0, saturator(2.0f, 0.3f));
    for (const std::size_t count : { std::size_t(0), std::size_t(1), std::size_t(7),
                                     std::size_t(256), std::size_t(1025) })
    {
        std::array<float, 1026> left {}, right {};
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = static_cast<float>(i % 31) / 31.0f;
            right[i] = -static_cast<float>(i % 17) / 17.0f;
        }
        const auto originalLeft = left;
        const auto originalRight = right;
        require(rack.process(left.data(), right.data(), count), "Block processing failed");
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            const auto expectedLeft = i < count ? saturate(originalLeft[i], 2.0, 0.3f) : originalLeft[i];
            const auto expectedRight = i < count ? saturate(originalRight[i], 2.0, 0.3f) : originalRight[i];
            require(near(left[i], expectedLeft) && near(right[i], expectedRight),
                    "Block length, channel independence or boundary incorrect");
        }
    }
}

void testAllEightSlots()
{
    Rack rack;
    rack.prepare(48000.0);
    for (std::size_t id = 0; id < Rack::slotCount; ++id)
        require(rack.setSlot(id, saturator(1.2f, 0.1f, 0.5f)), "Slot setup failed");
    float left = 0.45f, right = -0.3f;
    double expectedLeft = left, expectedRight = right;
    for (std::size_t id = 0; id < Rack::slotCount; ++id)
    {
        expectedLeft = 0.5 * (expectedLeft + saturate(expectedLeft, 1.2f, 0.1f));
        expectedRight = 0.5 * (expectedRight + saturate(expectedRight, 1.2f, 0.1f));
    }
    rack.process(&left, &right, 1);
    require(near(left, expectedLeft) && near(right, expectedRight),
            "Eight simultaneous slots were not processed");
}

void testFiniteAndBounds()
{
    Rack rack;
    rack.prepare(48000.0);
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto inf = std::numeric_limits<float>::infinity();
    require(rack.setLevels({ 0.5f, 2.0f, 0.25f }), "Valid levels rejected");
    for (const auto invalid : { nan, inf, -inf })
    {
        require(!rack.setLevels({ invalid, 3.0f, 0.75f })
                && !rack.setLevels({ 3.0f, invalid, 0.75f })
                && !rack.setLevels({ 3.0f, 3.0f, invalid }),
                "Non-finite levels accepted");
        const auto levels = rack.getLevels();
        require(levels.inputGain == 0.5f && levels.outputGain == 2.0f && levels.mix == 0.25f,
                "Rejected levels changed existing configuration");
    }
    require(rack.setLevels({ 99.0f, -1.0f, 2.0f }), "Finite levels rejected");
    auto levels = rack.getLevels();
    require(levels.inputGain == 4.0f && levels.outputGain == 0.0f && levels.mix == 1.0f,
            "Levels not clamped");
    require(rack.setSlot(0, saturator(2.0f, 0.5f, 0.25f)), "Valid slot rejected");
    for (const auto invalid : { nan, inf, -inf })
    {
        require(!rack.setSlot(0, saturator(invalid, -0.5f, 0.75f))
                && !rack.setSlot(0, saturator(3.0f, invalid, 0.75f))
                && !rack.setSlot(0, saturator(3.0f, -0.5f, invalid)),
                "Non-finite slot parameters accepted");
        const auto* previous = rack.getSlot(0);
        require(previous->effect == Rack::Effect::saturator && previous->enabled
                && previous->drive == 2.0f && previous->bias == 0.5f && previous->mix == 0.25f,
                "Rejected slot changed existing configuration");
    }
    auto slot = rack.getSlot(0);
    require(rack.setSlot(0, saturator(99.0f, -99.0f, -99.0f)), "Finite slot rejected");
    slot = rack.getSlot(0);
    require(slot->drive == 20.0f && slot->bias == -1.0f && slot->mix == 0.0f,
            "Slot parameters not clamped");
    rack.setLevels({ 4.0f, 4.0f, 1.0f });
    rack.setSlot(0, saturator(20.0f, 1.0f));
    std::array<float, 5> left { nan, inf, -inf, std::numeric_limits<float>::max(), -1.0f };
    std::array<float, 5> right { -inf, nan, inf, -std::numeric_limits<float>::max(), 1.0f };
    rack.process(left.data(), right.data(), left.size());
    for (std::size_t i = 0; i < left.size(); ++i)
        require(std::isfinite(left[i]) && std::isfinite(right[i]), "Non-finite output");
    require(left[0] == 0.0f && right[0] == 0.0f, "Invalid samples must become silence");
    require(near(left[3], 4.0 * (1.0 - std::tanh(1.0))), "Huge input did not saturate");
    rack.setSlot(0, {});
    left[0] = std::numeric_limits<float>::max();
    right[0] = -std::numeric_limits<float>::max();
    rack.process(left.data(), right.data(), 1);
    require(left[0] == std::numeric_limits<float>::max()
            && right[0] == -std::numeric_limits<float>::max(), "Overflow was not bounded");
}
} // namespace

int main()
{
    try
    {
        testPreparationAndBypass();
        testLevelsAndMix();
        testOrderAndIdentities();
        testBlockLengthsAndChannels();
        testAllEightSlots();
        testFiniteAndBounds();
        std::cout << "EffectsRackCore tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "EffectsRackCore test failed: " << error.what() << '\n';
        return 1;
    }
}
