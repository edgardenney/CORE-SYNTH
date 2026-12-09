#include "../Source/Effects/Filters/FilterEffects.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace f = coresynth::effects::filters;

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance;
}

template <typename Effect>
double response(Effect& effect, double frequency)
{
    effect.reset();
    double inputEnergy = 0, outputEnergy = 0;
    for (int i = 0; i < 24000; ++i)
    {
        float left = static_cast<float>(std::sin(2 * f::detail::pi * frequency * i / 48000.0));
        float right = left;
        const double input = left;
        require(effect.process(&left, &right, 1), "response processing failed");
        require(left == right, "identical stereo inputs differ");
        if (i >= 12000)
        {
            inputEnergy += input * input;
            outputEnergy += left * left;
        }
    }
    return std::sqrt(outputEnergy / inputEnergy);
}

void testFilterResponses()
{
    f::LowPassFilter lp;
    f::HighPassFilter hp;
    f::BandPassFilter bp;
    f::NotchFilter notch;
    require(lp.prepare(48000) && hp.prepare(48000) && bp.prepare(48000)
            && notch.prepare(48000), "filter prepare failed");
    require(lp.setParameters({1000, 0.7071067811865476})
            && hp.setParameters({1000, 0.7071067811865476})
            && bp.setParameters({1000, 1}) && notch.setParameters({1000, 1}),
            "filter configuration failed");
    require(response(lp, 100) > 0.98 && response(lp, 10000) < 0.01
            && near(response(lp, 1000), std::sqrt(0.5), 0.002), "low pass response");
    require(response(hp, 100) < 0.011 && response(hp, 10000) > 0.99
            && near(response(hp, 1000), std::sqrt(0.5), 0.002), "high pass response");
    require(response(bp, 100) < 0.11 && response(bp, 10000) < 0.10
            && near(response(bp, 1000), 1, 0.002), "band pass response");
    require(response(notch, 100) > 0.99 && response(notch, 10000) > 0.99
            && response(notch, 1000) < 0.001, "notch response");
    require(lp.setParameters({4000, 0.7071067811865476})
            && response(lp, 1000) > 0.99, "cutoff change not applied");
    require(bp.setParameters({1000, 4}) && response(bp, 500) < 0.2,
            "Q change not applied");
}

template <typename EQ>
void checkNeutral(EQ& eq)
{
    require(eq.prepare(48000), "EQ prepare failed");
    std::array<float, 5> left { 0.1f, -0.5f, 0, 1, -1 };
    auto right = left;
    const auto original = left;
    require(eq.process(left.data(), right.data(), left.size()), "EQ process failed");
    require(left == original && right == original, "zero-gain EQ must be neutral");
}

void testEqualizers()
{
    f::ParametricEQ eq;
    f::GraphicEQ graphic;
    checkNeutral(eq);
    checkNeutral(graphic);
    require(eq.setBand(0, {500, 2, 12}) && eq.setBand(1, {4000, 2, -12}),
            "parametric configuration failed");
    require(near(response(eq, 500), std::pow(10.0, 12.0 / 20), 0.08)
            && near(response(eq, 4000), std::pow(10.0, -12.0 / 20), 0.025),
            "parametric independent band response");
    require(eq.setBand(0, {2000, 2, 12}) && response(eq, 2000) > 3.0
            && response(eq, 500) < 1.2, "parametric frequency change");
    require(eq.setBand(0, {2000, 0.2, 12}) && response(eq, 500) > 1.5,
            "parametric Q change");

    require(graphic.setBand(0, 400, 9) && graphic.setBand(4, 6000, -9),
            "graphic configuration failed");
    require(near(response(graphic, 400), std::pow(10.0, 9.0 / 20), 0.05)
            && near(response(graphic, 6000), std::pow(10.0, -9.0 / 20), 0.02),
            "graphic independent band response");
    require(graphic.setBand(0, 1600, 9) && response(graphic, 1600) > 2.5
            && response(graphic, 400) < 1.1, "graphic frequency change");
    require(graphic.setBand(0, 1600, -9) && response(graphic, 1600) < 0.4,
            "graphic gain change");
}

template <typename Effect>
void testStereoResetAndFinite(Effect& effect)
{
    require(!effect.process(nullptr, nullptr, 0) && effect.prepare(48000),
            "unprepared process or preparation");
    require(effect.process(nullptr, nullptr, 0) && !effect.process(nullptr, nullptr, 1),
            "invalid buffer handling");
    std::array<float, 512> left {}, right {};
    left[0] = 1;
    require(!effect.process(left.data(), left.data(), left.size())
            && effect.process(left.data(), right.data(), left.size()), "stereo processing");
    for (float sample : right)
        require(sample == 0, "stereo crosstalk");
    effect.reset();
    left.fill(0); right.fill(0);
    require(effect.process(left.data(), right.data(), left.size()), "reset processing");
    for (float sample : left)
        require(sample == 0, "reset retained state");
    left.fill(std::numeric_limits<float>::max());
    right.fill(-std::numeric_limits<float>::max());
    left[1] = std::numeric_limits<float>::infinity();
    right[1] = std::numeric_limits<float>::quiet_NaN();
    for (int n = 0; n < 20; ++n)
    {
        require(effect.process(left.data(), right.data(), left.size()), "finite processing");
        for (std::size_t i = 0; i < left.size(); ++i)
            require(std::isfinite(left[i]) && std::isfinite(right[i]), "non-finite output");
    }
}

void testInvalid()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    f::LowPassFilter filter;
    require(!filter.setParameters({1000, 1}) && !filter.prepare(nan)
            && !filter.prepare(7999) && !filter.prepare(384001)
            && !filter.isPrepared(), "invalid initial filter preparation");
    require(filter.prepare(48000) && filter.setParameters({2000, 1}), "filter setup");
    for (auto value : { f::FilterParameters{nan, 1}, {inf, 1}, {9, 1},
                        {24000, 1}, {1000, 0.09}, {1000, 11}, {1000, nan} })
        require(!filter.setParameters(value), "invalid filter parameters accepted");
    require(filter.getParameters().frequencyHz == 2000 && filter.getParameters().q == 1
            && !filter.prepare(inf) && filter.isPrepared(), "invalid call changed filter");
    require(filter.setParameters({20000, 1}) && !filter.prepare(8000)
            && filter.isPrepared() && response(filter, 2000) > 0.99,
            "incompatible sample-rate change not transactional");

    f::ParametricEQ eq;
    require(!eq.setBand(0, {100, 1, 0}) && eq.prepare(48000), "EQ setup");
    require(eq.setBand(0, {300, 2, 5}), "EQ band setup");
    for (auto band : { f::EQBand{nan, 1, 0}, {100, inf, 0}, {100, 1, nan},
                       {0, 1, 0}, {24000, 1, 0}, {100, 0, 0},
                       {100, 11, 0}, {100, 1, -25}, {100, 1, 25} })
        require(!eq.setBand(0, band), "invalid EQ band accepted");
    require(!eq.setBand(3, {100, 1, 0}) && eq.getBand(3) == nullptr
            && eq.getBand(0)->frequencyHz == 300 && eq.getBand(0)->gainDb == 5,
            "invalid EQ band changed configuration");
    f::GraphicEQ graphic;
    require(graphic.prepare(48000) && !graphic.setBand(5, 1000, 0)
            && !graphic.setBand(0, nan, 0) && !graphic.setBand(0, 1000, inf),
            "invalid graphic configuration accepted");
}

void testStateAndBoundaries()
{
    f::BandPassFilter reference, tested;
    require(reference.prepare(48000) && tested.prepare(48000)
            && reference.setParameters({1000, 3}) && tested.setParameters({1000, 3}),
            "state setup");
    float l = 1, r = -0.5f, refL = l, refR = r;
    require(reference.process(&refL, &refR, 1) && tested.process(&l, &r, 1),
            "state impulse processing");
    require(!tested.setParameters({0, 1}) && !tested.prepare(1), "invalid state change accepted");
    for (int i = 0; i < 128; ++i)
    {
        l = r = refL = refR = 0;
        require(reference.process(&refL, &refR, 1) && tested.process(&l, &r, 1)
                && l == refL && r == refR && near(r, -0.5 * l, 1e-7),
                "rejected configuration changed state or stereo response");
    }
    tested.reset();
    l = 1; r = 0;
    require(tested.process(&l, &r, 1) && tested.setParameters({2000, 1}),
            "valid state change rejected");
    l = r = 0;
    require(tested.process(&l, &r, 1) && l != 0 && r == 0,
            "parameter change erased section history");
    require(tested.prepare(48000), "reprepare failed");
    l = r = 0;
    require(tested.process(&l, &r, 1) && l == 0 && r == 0,
            "reprepare did not clear history");

    f::ParametricEQ eq;
    for (double rate : {8000.0, 384000.0})
    {
        require(eq.prepare(rate), "boundary rate rejected");
        require(eq.setBand(0, {10, 10, 24})
                && eq.setBand(1, {rate * 0.49, 0.1, -24})
                && eq.setBand(2, {rate * 0.25, 10, 24}),
                "boundary EQ parameters rejected");
        std::array<float, 4096> left {}, right {};
        left[0] = 1; right[0] = -1;
        for (int block = 0; block < 16; ++block)
        {
            require(eq.process(left.data(), right.data(), left.size()), "boundary processing");
            for (std::size_t i = 0; i < left.size(); ++i)
                require(std::isfinite(left[i]) && std::isfinite(right[i]), "boundary output");
            left.fill(0); right.fill(0);
        }
        // Restore a configuration compatible with either rate before reprepare.
        require(eq.setBand(0, {100, 1, 0}) && eq.setBand(1, {500, 1, 0})
                && eq.setBand(2, {1000, 1, 0}), "boundary restore");
    }
}

template <typename Effect, typename Configure, typename Automate>
void testAutomation(Configure configure, Automate automate)
{
    Effect reference, automated;
    require(reference.prepare(48000) && automated.prepare(48000)
            && configure(reference) && configure(automated), "automation setup");
    for (int i = 0; i < 4096; ++i)
    {
        float left = static_cast<float>(std::sin(2 * f::detail::pi * 537 * i / 48000.0));
        float right = -0.5f * left;
        float refLeft = left, refRight = right;
        require(configure(automated) && reference.process(&refLeft, &refRight, 1)
                && automated.process(&left, &right, 1)
                && left == refLeft && right == refRight,
                "reapplying unchanged settings changed continuous audio");
    }
    for (int i = 0; i < 16000; ++i)
    {
        float left = static_cast<float>(std::sin(2 * f::detail::pi * 537 * i / 48000.0));
        float right = -0.5f * left;
        require(automate(automated, i) && automated.process(&left, &right, 1)
                && std::isfinite(left) && std::isfinite(right),
                "automated parameters produced non-finite output");
    }
}

void testParameterAutomation()
{
    const auto fixedFilter = [](auto& effect) { return effect.setParameters({1000, 2}); };
    const auto movingFilter = [](auto& effect, int i)
    {
        return effect.setParameters({i % 2 ? 10.0 : 23520.0, i % 2 ? 0.1 : 10.0});
    };
    testAutomation<f::LowPassFilter>(fixedFilter, movingFilter);
    testAutomation<f::HighPassFilter>(fixedFilter, movingFilter);
    testAutomation<f::BandPassFilter>(fixedFilter, movingFilter);
    testAutomation<f::NotchFilter>(fixedFilter, movingFilter);
    testAutomation<f::ParametricEQ>(
        [](auto& eq) { return eq.setBand(0, {1200, 2, 9}) && eq.setBand(1, {3000, 1, -6}); },
        [](auto& eq, int i)
        {
            return eq.setBand(0, {i % 2 ? 10.0 : 23520.0,
                                  i % 2 ? 0.1 : 10.0, i % 2 ? -24.0 : 24.0})
                   && eq.setBand(1, {i % 2 ? 6000.0 : 200.0, 1, i % 2 ? 12.0 : -12.0});
        });
    testAutomation<f::GraphicEQ>(
        [](auto& eq) { return eq.setBand(0, 1200, 9) && eq.setBand(1, 3000, -6); },
        [](auto& eq, int i)
        {
            return eq.setBand(0, i % 2 ? 10.0 : 23520.0, i % 2 ? -24.0 : 24.0)
                   && eq.setBand(1, i % 2 ? 6000.0 : 200.0, i % 2 ? 12.0 : -12.0);
        });

    f::ParametricEQ parametric;
    f::GraphicEQ graphic;
    require(parametric.prepare(48000) && graphic.prepare(48000)
            && parametric.setBand(0, {1000, 2, 9}) && graphic.setBand(0, 1000, 9),
            "EQ history setup");
    float left = 1, right = 0;
    require(parametric.process(&left, &right, 1)
            && parametric.setBand(0, {2000, 1, -6}), "parametric history change");
    left = right = 0;
    require(parametric.process(&left, &right, 1) && left != 0 && right == 0,
            "parametric change erased band history");
    left = 1; right = 0;
    require(graphic.process(&left, &right, 1) && graphic.setBand(0, 2000, -6),
            "graphic history change");
    left = right = 0;
    require(graphic.process(&left, &right, 1) && left != 0 && right == 0,
            "graphic change erased band history");
}
void testEQCoefficientCache()
{
    f::ParametricEQ eq;
    for (double rate : {48000.0, 96000.0})
    {
        require(eq.prepare(rate), "EQ cache prepare");
        f::detail::Section reference;
        for (int i = 0; i < 4000; ++i)
        {
            const f::EQBand band {i % 7 == 0 ? 2400.0 : 1000.0,
                                  0.5 + (i % 10) * 0.2,
                                  i % 13 == 0 ? 0.0 : (i % 2 == 0 ? -8.0 : 9.0)};
            require(eq.setBand(0, band), "EQ cache automation");
            reference.coefficients = f::detail::design(f::detail::Type::peak, rate,
                                                        band.frequencyHz, band.q, band.gainDb);
            float left = static_cast<float>(std::sin(i * 0.07) * 0.1);
            float right = left * -0.5f;
            const auto expectedLeft = static_cast<float>(reference.process(left, 0));
            const auto expectedRight = static_cast<float>(reference.process(right, 1));
            require(eq.process(&left, &right, 1) && near(left, expectedLeft, 1e-7)
                    && near(right, expectedRight, 1e-7), "EQ cached coefficients differ from direct design");
        }
    }
}
} // namespace

int main()
{
    try
    {
        testFilterResponses();
        testEqualizers();
        testInvalid();
        testStateAndBoundaries();
        testParameterAutomation();
        testEQCoefficientCache();
        f::LowPassFilter lp;
        f::HighPassFilter hp;
        f::BandPassFilter bp;
        f::NotchFilter notch;
        f::ParametricEQ eq;
        f::GraphicEQ graphic;
        testStereoResetAndFinite(lp);
        testStereoResetAndFinite(hp);
        testStereoResetAndFinite(bp);
        testStereoResetAndFinite(notch);
        testStereoResetAndFinite(eq);
        testStereoResetAndFinite(graphic);
        std::cout << "FilterEffectsTests passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "FilterEffectsTests failed: " << e.what() << '\n';
        return 1;
    }
}
