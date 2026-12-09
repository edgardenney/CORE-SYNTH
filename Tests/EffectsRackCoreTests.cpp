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

Rack::Slot delay(float milliseconds, float feedback, float mix = 1.0f)
{
    Rack::Slot slot;
    slot.effect = Rack::Effect::delay;
    slot.enabled = true;
    slot.mix = mix;
    slot.delayMs = milliseconds;
    slot.feedback = feedback;
    return slot;
}

void testStereoDelayAndTails()
{
    Rack rack;
    require(rack.prepare(1000.0) && rack.setSlot(0, delay(2.0f, 0.5f)),
            "Delay setup failed");
    std::array<float, 7> left { 1.0f }, right { -0.5f };
    require(rack.process(left.data(), right.data(), 1)
            && rack.process(left.data() + 1, right.data() + 1, 6), "Delay processing failed");
    const std::array<float, 7> expected { 0, 0, 1, 0, 0.5f, 0, 0.25f };
    for (std::size_t i = 0; i < left.size(); ++i)
        require(near(left[i], expected[i]) && near(right[i], -0.5 * expected[i]),
                "Stereo delay or feedback tail incorrect across blocks");

    require(rack.prepare(1000.0) && rack.setSlot(0, delay(2.0f, 0.0f, 0.25f)),
            "Delay mix setup failed");
    left = { 1.0f };
    right = {};
    rack.process(left.data(), right.data(), left.size());
    require(near(left[0], 0.75) && near(left[2], 0.25) && right[2] == 0.0f,
            "Delay wet/dry mix or channel independence incorrect");

    require(rack.prepare(1000.0) && rack.setSlot(0, delay(2.0f, 0.5f, 0.0f)),
            "Dry delay setup failed");
    float l = 1.0f, r = 0.0f;
    rack.process(&l, &r, 1);
    require(l == 1.0f, "Zero slot mix did not bypass");
    rack.setSlot(0, delay(2.0f, 0.5f));
    l = r = 0.0f;
    rack.process(&l, &r, 1);
    rack.process(&l, &r, 1);
    require(near(l, 1.0), "Zero slot mix failed to maintain delay state");

    require(rack.prepare(1000.0), "Delay reset failed");
    rack.setLevels({ 1, 1, 0 });
    l = 1.0f; r = 0.0f;
    rack.process(&l, &r, 1);
    require(l == 1.0f, "Zero rack mix did not bypass");
    rack.setLevels({ 1, 1, 1 });
    l = r = 0.0f;
    rack.process(&l, &r, 1);
    rack.process(&l, &r, 1);
    require(near(l, 1.0), "Zero rack mix failed to maintain delay state");
}

void testDelayConfigurationAndReset()
{
    Rack rack;
    require(rack.prepare(1000.0) && rack.setSlot(1, delay(2.0f, 0.5f)),
            "Delay configuration failed");
    for (float invalid : { std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity() })
    {
        require(!rack.setSlot(1, delay(invalid, 0.5f))
                && !rack.setSlot(1, delay(2.0f, invalid))
                && rack.getSlot(1)->delayMs == 2.0f && rack.getSlot(1)->feedback == 0.5f,
                "Invalid delay parameters accepted or changed slot");
    }
    require(rack.setSlot(1, delay(-5.0f, 2.0f))
            && rack.getSlot(1)->delayMs == 1.0f && near(rack.getSlot(1)->feedback, 0.95),
            "Delay lower time or feedback upper bound incorrect");
    require(rack.setSlot(1, delay(3000.0f, -2.0f))
            && rack.getSlot(1)->delayMs == 2000.0f && near(rack.getSlot(1)->feedback, -0.95),
            "Delay upper time or feedback lower bound incorrect");

    rack.setSlot(1, delay(2.0f, 0.5f));
    float l = 1, r = 0;
    rack.process(&l, &r, 1);
    require(rack.prepare(2000.0), "Sample-rate change rejected");
    std::array<float, 6> left { 1 }, right {};
    rack.process(left.data(), right.data(), left.size());
    require(left[2] == 0.0f && near(left[4], 1.0),
            "Sample-rate change failed to reset tail or update delay time");
    require(!rack.prepare(384001.0) && !rack.isPrepared()
            && !rack.process(left.data(), right.data(), left.size()),
            "Unsupported sample rate must disable processing");

    require(rack.prepare(1000.0), "Valid reprepare failed");
    l = 1; r = 0;
    rack.process(&l, &r, 1);
    rack.setSlot(1, saturator(1, 0));
    rack.setSlot(1, delay(2.0f, 0.5f));
    left = {}; right = {};
    rack.process(left.data(), right.data(), left.size());
    for (float sample : left)
        require(sample == 0.0f, "Changing effect type retained a stale tail");
}

void testDelayBypassAndFeedbackBounds()
{
    Rack rack;
    rack.prepare(1000.0);
    auto slot = delay(1.0f, 0.5f);
    rack.setSlot(0, slot);
    float l = 1, r = 0;
    rack.process(&l, &r, 1);
    slot.enabled = false;
    rack.setSlot(0, slot);
    l = 0.25f; r = -0.25f;
    rack.process(&l, &r, 1);
    require(l == 0.25f && r == -0.25f, "Disabled delay did not bypass");
    slot.enabled = true;
    rack.setSlot(0, slot);
    l = r = 0;
    rack.process(&l, &r, 1);
    require(near(l, 0.5) && r == 0, "Disabled delay did not decay silently");

    rack.prepare(1000.0);
    rack.setSlot(0, delay(1.0f, 100.0f));
    l = std::numeric_limits<float>::max(); r = -l;
    rack.setLevels({ 4, 4, 1 });
    rack.process(&l, &r, 1);
    for (int i = 0; i < 200; ++i)
    {
        l = r = 0;
        rack.process(&l, &r, 1);
        require(std::isfinite(l) && std::isfinite(r), "Delay feedback overflowed");
    }
}

void testMultipleDelaysAndInvalidAudio()
{
    Rack rack;
    require(rack.prepare(1000.0), "Delay preparation failed");
    for (std::size_t id = 0; id < Rack::slotCount; ++id)
        require(rack.setSlot(id, delay(1.0f, 0.0f)), "Delay slot setup failed");
    require(rack.setOrder({ 7, 6, 5, 4, 3, 2, 1, 0 }), "Delay reorder failed");
    std::array<float, 10> left { 1 }, right { -0.5f };
    require(!rack.process(left.data(), nullptr, 1), "Invalid delay buffers accepted");
    rack.process(left.data(), right.data(), left.size());
    for (std::size_t i = 0; i < left.size(); ++i)
        require(near(left[i], i == 8 ? 1.0 : 0.0)
                && near(right[i], i == 8 ? -0.5 : 0.0),
                "Eight serial delay slots or failure handling incorrect");

    rack.prepare(1000.0);
    for (std::size_t id = 1; id < Rack::slotCount; ++id)
        rack.setSlot(id, {});
    rack.setSlot(0, delay(1.0f, -0.5f));
    left = { 1, std::numeric_limits<float>::quiet_NaN() };
    right = { std::numeric_limits<float>::infinity() };
    rack.process(left.data(), right.data(), left.size());
    require(near(left[1], 1.0) && near(left[2], -0.5) && near(left[3], 0.25),
            "Negative feedback or non-finite input handling incorrect");
    for (float sample : right)
        require(sample == 0.0f, "Non-finite input contaminated delay state");
}

void testFractionalDelay()
{
    Rack rack;
    require(rack.prepare(1000.0) && rack.setSlot(0, delay(2.5f, 0.0f)),
            "Fractional delay setup failed");
    std::array<float, 5> left { 1 }, right { -1 };
    rack.process(left.data(), right.data(), left.size());
    require(near(left[2], 0.5) && near(left[3], 0.5)
            && near(right[2], -0.5) && near(right[3], -0.5),
            "Fractional delay must interpolate both channels");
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
void testUtilitySlots()
{
    Rack rack;
    require(rack.prepare(48000), "Utility preparation failed");
    Rack::Slot gain;
    gain.effect = Rack::Effect::gain;
    gain.enabled = true;
    gain.gainDb = 6.0f;
    gain.mix = 0.5f;
    require(rack.setSlot(0, gain), "Gain slot rejected");
    float l = 0.2f, r = -0.4f;
    rack.process(&l, &r, 1);
    const auto factor = (1.0 + std::pow(10.0, 0.3)) * 0.5;
    require(near(l, 0.2 * factor) && near(r, -0.4 * factor), "Gain mix or stereo wrong");
    gain.enabled = false;
    rack.setSlot(0, gain);
    l = 0.2f; r = -0.4f;
    rack.process(&l, &r, 1);
    require(near(l, 0.2) && near(r, -0.4), "Gain bypass failed");
    gain.enabled = true;
    gain.mix = 1;
    rack.setSlot(0, gain);
    rack.setSlot(1, saturator(4.0f, 0.2f));
    l = 0.2f; r = 0;
    rack.process(&l, &r, 1);
    const auto firstOrder = l;
    rack.setOrder({ 1, 0, 2, 3, 4, 5, 6, 7 });
    l = 0.2f; r = 0;
    rack.process(&l, &r, 1);
    require(std::abs(l - firstOrder) > 0.01f, "Gain must respect serial slot order");
    rack.setSlot(1, {});
    rack.setOrder({ 0, 1, 2, 3, 4, 5, 6, 7 });

    Rack::Slot dc;
    dc.effect = Rack::Effect::dcRemover;
    dc.enabled = true;
    dc.cutoffHz = 10;
    rack.setSlot(0, dc);
    for (int i = 0; i < 24000; ++i)
    {
        dc.cutoffHz = 10.0f + (i % 2);
        rack.setSlot(0, dc);
        l = 0.5f; r = -0.25f;
        rack.process(&l, &r, 1);
    }
    require(std::abs(l) < 1e-5f && std::abs(r) < 1e-5f,
            "Cutoff automation reset DC history or stereo removal failed");
    rack.setSlot(0, gain);
    rack.setSlot(0, dc);
    l = 0.5f; r = -0.25f;
    rack.process(&l, &r, 1);
    require(near(l, 0.5) && near(r, -0.25), "Type switch must reset DC history");
    for (int i = 0; i < 1000; ++i)
    {
        l = 0.5f; r = -0.25f;
        rack.process(&l, &r, 1);
    }
    require(rack.prepare(48000), "Utility reprepare failed");
    l = 0.5f; r = -0.25f;
    rack.process(&l, &r, 1);
    require(near(l, 0.5) && near(r, -0.25), "Reprepare must reset DC history");
    dc.mix = 0;
    rack.setSlot(0, dc);
    l = 0.25f; r = -0.5f;
    rack.process(&l, &r, 1);
    require(near(l, 0.25) && near(r, -0.5), "DC dry mix failed");
    dc.enabled = false;
    dc.mix = 1;
    rack.setSlot(0, dc);
    for (int i = 0; i < 48000; ++i)
    {
        l = 0.8f; r = -0.8f;
        rack.process(&l, &r, 1);
        require(near(l, 0.8) && near(r, -0.8), "DC bypass must pass dry input");
    }
    dc.enabled = true;
    rack.setSlot(0, dc);
    l = 0.8f; r = -0.8f;
    rack.process(&l, &r, 1);
    require(near(l, 0.8) && near(r, -0.8), "DC bypass must not feed new input");
}

Rack::Slot filterSlot(Rack::Effect type, float frequency = 1000, float q = 1)
{
    Rack::Slot slot;
    slot.effect = type;
    slot.enabled = true;
    slot.filterFrequencyHz = frequency;
    slot.filterQ = q;
    return slot;
}

double filterResponse(Rack::Effect type, double frequency, float cutoff = 1000, float q = 1)
{
    Rack rack;
    require(rack.prepare(48000) && rack.setSlot(0, filterSlot(type, cutoff, q)),
            "Filter response setup");
    double inputEnergy = 0, outputEnergy = 0;
    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i < 24000; ++i)
    {
        float l = static_cast<float>(std::sin(2 * pi * frequency * i / 48000));
        float r = -0.5f * l;
        const double input = l;
        require(rack.process(&l, &r, 1) && near(r, -0.5 * l, 1e-6),
                "Filter response processing or stereo incorrect");
        if (i >= 12000)
        {
            inputEnergy += input * input;
            outputEnergy += static_cast<double>(l) * l;
        }
    }
    return std::sqrt(outputEnergy / inputEnergy);
}

void testFilterResponses()
{
    using E = Rack::Effect;
    require(filterResponse(E::lowPass, 100) > 0.99
            && filterResponse(E::lowPass, 10000) < 0.011, "Rack low-pass response");
    require(filterResponse(E::highPass, 100) < 0.011
            && filterResponse(E::highPass, 10000) > 0.99, "Rack high-pass response");
    require(filterResponse(E::bandPass, 100) < 0.11
            && near(filterResponse(E::bandPass, 1000), 1.0, 0.002)
            && filterResponse(E::bandPass, 10000) < 0.1, "Rack band-pass response");
    require(filterResponse(E::notch, 100) > 0.99
            && filterResponse(E::notch, 1000) < 0.001
            && filterResponse(E::notch, 10000) > 0.99, "Rack notch response");
    require(filterResponse(E::lowPass, 1000, 4000, 0.707f) > 0.99
            && filterResponse(E::bandPass, 500, 1000, 4) < 0.2
            && filterResponse(E::bandPass, 500, 1000, 0.5f) > 0.75,
            "Rack filter frequency/Q not applied");
}

void testFilterMixAndBypass()
{
    Rack wet, mixed;
    require(wet.prepare(48000) && mixed.prepare(48000), "Filter mix preparation");
    auto slot = filterSlot(Rack::Effect::lowPass);
    require(wet.setSlot(0, slot), "Wet filter setup");
    slot.mix = 0.25f;
    require(mixed.setSlot(0, slot), "Mixed filter setup");
    for (int i = 0; i < 300; ++i)
    {
        float l = i == 0 ? 1.0f : 0.0f, r = -0.5f * l;
        const float dryL = l, dryR = r;
        float wetL = l, wetR = r;
        require(wet.process(&wetL, &wetR, 1) && mixed.process(&l, &r, 1)
                && near(l, 0.75 * dryL + 0.25 * wetL)
                && near(r, 0.75 * dryR + 0.25 * wetR), "Filter mix incorrect");
    }

    require(wet.prepare(48000) && mixed.prepare(48000), "Filter bypass preparation");
    slot.mix = 0;
    require(mixed.setSlot(0, slot), "Zero filter mix setup");
    float l = 1, r = -0.5f, refL = l, refR = r;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == 1 && r == -0.5f, "Zero slot mix not dry");
    slot.mix = 1;
    require(mixed.setSlot(0, slot), "Restore filter mix");
    l = r = refL = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == refL && r == refR && l != 0, "Zero mix failed to maintain filter state");

    require(wet.prepare(48000) && mixed.prepare(48000), "Filter bypass reprepare");
    slot.enabled = false;
    require(mixed.setSlot(0, slot), "Disable filter");
    l = 0.5f; r = -0.25f; refL = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == 0.5f && r == -0.25f, "Disabled filter not dry");
    slot.enabled = true;
    require(mixed.setSlot(0, slot), "Enable filter");
    l = r = refL = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == refL && r == refR && l == 0, "Disabled filter accepted input");

    require(wet.prepare(48000) && mixed.prepare(48000), "Filter tail preparation");
    l = refL = 1; r = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1), "Filter tail impulse");
    slot.enabled = false;
    require(mixed.setSlot(0, slot), "Filter tail bypass");
    for (int i = 0; i < 10; ++i)
    {
        l = 0.8f; r = -0.8f; refL = refR = 0;
        require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
                && near(l, 0.8) && near(r, -0.8), "Filter bypass dry path");
    }
    slot.enabled = true;
    require(mixed.setSlot(0, slot), "Filter tail restore");
    l = r = refL = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == refL && r == refR && l != 0,
            "Disabled filter did not advance tail with silence");

    require(wet.prepare(48000) && mixed.prepare(48000)
            && mixed.setLevels({1, 1, 0}), "Rack mix preparation");
    l = refL = 1; r = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == 1, "Zero rack mix not dry");
    mixed.setLevels({1, 1, 1});
    l = r = refL = refR = 0;
    require(mixed.process(&l, &r, 1) && wet.process(&refL, &refR, 1)
            && l == refL && l != 0, "Zero rack mix failed to maintain filter state");
}

void testFilterStateAndSwitching()
{
    Rack rack, reference, first, second;
    require(rack.prepare(48000) && reference.prepare(48000)
            && first.prepare(48000) && second.prepare(48000), "Filter state setup");
    auto low = filterSlot(Rack::Effect::lowPass, 700, 2);
    auto high = filterSlot(Rack::Effect::highPass, 2000, 0.7f);
    require(rack.setSlot(0, low) && reference.setSlot(0, low)
            && rack.setSlot(5, high) && first.setSlot(0, low) && second.setSlot(0, high),
            "Filter state configuration");
    for (int i = 0; i < 256; ++i)
    {
        float l = i == 0 ? 1.0f : 0, r = -0.25f * l;
        float expectedL = l, expectedR = r;
        require(first.process(&expectedL, &expectedR, 1)
                && second.process(&expectedL, &expectedR, 1)
                && rack.process(&l, &r, 1) && near(l, expectedL, 1e-7)
                && near(r, expectedR, 1e-7), "Independent serial filter state incorrect");
    }
    rack.setSlot(5, {});
    rack.setSlot(0, {});
    rack.setSlot(0, low);
    float l = 1, r = 0, refL = l, refR = r;
    require(rack.process(&l, &r, 1) && reference.process(&refL, &refR, 1)
            && l == refL, "Type change did not reset history");
    for (int i = 0; i < 2000; ++i)
    {
        l = refL = static_cast<float>(std::sin(i * 0.05));
        r = refR = -0.5f * l;
        require(rack.setSlot(0, low) && rack.process(&l, &r, 1)
                && reference.process(&refL, &refR, 1) && l == refL && r == refR,
                "Repeated filter parameters erased history");
    }
    low.filterFrequencyHz = 1100;
    require(rack.setSlot(0, low), "Filter automation failed");
    l = r = 0;
    require(rack.process(&l, &r, 1) && l != 0, "Changed filter parameters erased history");
    require(rack.prepare(48000), "Filter reprepare failed");
    l = r = 0;
    require(rack.process(&l, &r, 1) && l == 0 && r == 0,
            "Filter reprepare retained history");
    for (auto type : { Rack::Effect::lowPass, Rack::Effect::highPass,
                       Rack::Effect::bandPass, Rack::Effect::notch })
    {
        auto value = filterSlot(type);
        require(rack.setSlot(0, value), "Filter type switch failed");
        l = 1; r = 0;
        require(rack.process(&l, &r, 1), "Filter impulse failed");
        require(rack.setSlot(0, {}) && rack.setSlot(0, value), "Filter type reset failed");
        l = r = 0;
        require(rack.process(&l, &r, 1) && l == 0 && r == 0,
                "Filter type switch retained stale history");
    }
}

void testFilterInvalidAndAutomation()
{
    Rack rack;
    auto slot = filterSlot(Rack::Effect::lowPass);
    require(rack.setSlot(0, slot) && !rack.prepare(7999) && !rack.isPrepared()
            && rack.prepare(48000), "Filter rate validation");
    for (auto invalid : { std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(), -1.0f, 9.0f, 24000.0f })
    {
        auto bad = slot;
        bad.filterFrequencyHz = invalid;
        require(!rack.setSlot(0, bad) && rack.getSlot(0)->filterFrequencyHz == 1000,
                "Invalid filter frequency accepted");
    }

    for (auto invalid : { std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(), 0.0f, 11.0f })
    {
        auto bad = slot;
        bad.filterQ = invalid;
        require(!rack.setSlot(0, bad) && rack.getSlot(0)->filterQ == 1,
                "Invalid filter Q accepted");
    }
    slot.filterFrequencyHz = 20000;
    require(rack.setSlot(0, slot) && !rack.prepare(8000) && !rack.isPrepared()
            && rack.prepare(48000), "Filter incompatible reprepare");
    auto noFilter = Rack::Slot {};
    require(rack.setSlot(0, noFilter) && rack.prepare(1000)
            && !rack.setSlot(0, filterSlot(Rack::Effect::lowPass)),
            "Low-rate legacy rack/filter compatibility");
    require(rack.prepare(48000), "Filter automation prepare");
    for (int i = 0; i < 8000; ++i)
    {
        slot = filterSlot(static_cast<Rack::Effect>(
                              static_cast<int>(Rack::Effect::lowPass) + (i / 1000) % 4),
                          i % 2 ? 10.0f : 23520.0f, i % 2 ? 0.1f : 10.0f);
        float l = i % 2 ? std::numeric_limits<float>::max() : 0.5f;
        float r = i % 3 ? -0.5f : std::numeric_limits<float>::infinity();
        require(rack.setSlot(0, slot) && rack.process(&l, &r, 1)
                && std::isfinite(l) && std::isfinite(r), "Filter automation non-finite");
    }
}
void testEQSlots()
{
    for (auto type : { Rack::Effect::parametricEQ, Rack::Effect::graphicEQ })
    {
        Rack rack;
        Rack::Slot slot;
        slot.effect = type;
        slot.enabled = true;
        if (type == Rack::Effect::parametricEQ)
            slot.eqBands[1].gainDb = 12;
        else
            slot.graphicGains[3] = 12;
        require(rack.prepare(48000) && rack.setSlot(3, slot), "EQ setup");
        double inputEnergy = 0, outputEnergy = 0;
        for (int i = 0; i < 16000; ++i)
        {
            float l = static_cast<float>(std::sin(2 * 3.141592653589793 * 1000 * i / 48000));
            float r = -l * 0.5f;
            const auto input = l;
            require(rack.process(&l, &r, 1) && std::abs(r + 0.5f * l) < 1e-5,
                    "EQ stereo processing");
            if (i >= 8000) { inputEnergy += input * input; outputEnergy += l * l; }
        }
        require(std::sqrt(outputEnergy / inputEnergy) > 3.9, "EQ boost response");
        slot.mix = 0;
        require(rack.setSlot(3, slot), "EQ dry mix setup");
        float dryL = 0.3f, dryR = -0.2f;
        rack.process(&dryL, &dryR, 1);
        require(near(dryL, 0.3f) && near(dryR, -0.2f), "EQ zero mix must pass dry signal");
        slot.enabled = false;
        slot.mix = 1;
        require(rack.setSlot(3, slot), "EQ bypass setup");
        dryL = 0.3f; dryR = -0.2f;
        rack.process(&dryL, &dryR, 1);
        require(near(dryL, 0.3f) && near(dryR, -0.2f), "EQ bypass must pass dry signal");
        slot.enabled = true;
        auto invalid = slot;
        invalid.eqBands[0].q = 0;
        require(!rack.setSlot(3, invalid), "Invalid EQ must be rejected");
        invalid = slot;
        invalid.graphicGains[0] = std::numeric_limits<float>::quiet_NaN();
        require(!rack.setSlot(3, invalid), "Nonfinite graphic gain must be rejected");
        require(rack.setSlot(3, {}) && rack.setSlot(3, slot), "EQ switch");
        float l = 0, r = 0;
        rack.process(&l, &r, 1);
        require(l == 0 && r == 0, "EQ switch must reset history");
        require(!rack.prepare(7999) && rack.prepare(48000), "EQ sample-rate validation");
    }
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
        testStereoDelayAndTails();
        testDelayConfigurationAndReset();
        testDelayBypassAndFeedbackBounds();
        testMultipleDelaysAndInvalidAudio();
        testFractionalDelay();
        testUtilitySlots();
        testFilterResponses();
        testFilterMixAndBypass();
        testFilterStateAndSwitching();
        testFilterInvalidAndAutomation();
        testEQSlots();
        std::cout << "EffectsRackCore tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "EffectsRackCore test failed: " << error.what() << '\n';
        return 1;
    }
}
