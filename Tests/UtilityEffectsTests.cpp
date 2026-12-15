#include "../Source/Effects/Utility/UtilityEffects.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void testGain()
{
    coresynth::effects::GainUtility gain;
    float left = 0.25f, right = -0.5f;
    gain.processSample(left, right);
    require(left == 0.25f && right == -0.5f, "Unity gain changed signal");
    require(gain.setGainDb(6.0f), "Valid gain rejected");
    left = 0.25f; right = -0.5f;
    gain.processSample(left, right);
    require(std::abs(left - 0.25 * std::pow(10.0, 0.3)) < 1.0e-6
            && std::abs(right + 0.5 * std::pow(10.0, 0.3)) < 1.0e-6,
            "Stereo gain incorrect");
    require(!gain.setGainDb(std::numeric_limits<float>::quiet_NaN())
            && !gain.setGainDb(25.0f), "Invalid gain accepted");
    left = 0.25f; right = 0.0f;
    gain.processSample(left, right);
    require(left > 0.49f, "Invalid setting changed gain");
}

void testDcRemoval()
{
    coresynth::effects::DcOffsetRemover filter;
    float left = 1.0f, right = 0.0f;
    require(!filter.processSample(left, right) && left == 1.0f, "Unprepared filter changed signal");
    require(!filter.prepare(0.0, 10.0) && !filter.prepare(48000.0, 0.0),
            "Invalid filter configuration accepted");
    require(filter.prepare(48000.0, 10.0), "Valid filter configuration rejected");
    for (int i = 0; i < 48000; ++i)
    {
        left = 0.5f; right = 0.0f;
        require(filter.processSample(left, right), "Filter processing failed");
    }
    require(std::abs(left) < 1.0e-5f && right == 0.0f, "DC or stereo isolation failed");
    require(filter.setCutoffHz(25.0) && !filter.setCutoffHz(31.0), "Cutoff validation failed");
    left = 0.5f; right = 0.0f;
    filter.processSample(left, right);
    require(std::abs(left) < 1.0e-5f, "Changing cutoff reset DC history");
    filter.reset();
    left = 0.5f; right = 0.0f;
    filter.processSample(left, right);
    require(std::abs(left - 0.5f) < 1.0e-6f, "Reset did not clear history");
    require(!filter.prepare(48000.0, 31.0), "Invalid cutoff accepted");
    for (int i = 0; i < 48000; ++i)
    {
        left = 0.5f; right = 0.0f;
        filter.processSample(left, right);
    }
    require(std::abs(left) < 1.0e-5f, "Invalid prepare changed configuration");
    filter.reset();
    double inputEnergy = 0.0, outputEnergy = 0.0;
    for (int i = 0; i < 4800; ++i)
    {
        left = static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / 48000.0));
        right = 0.0f;
        inputEnergy += left * left;
        filter.processSample(left, right);
        outputEnergy += left * left;
    }
    require(outputEnergy / inputEnergy > 0.99 && outputEnergy / inputEnergy < 1.01,
            "DC filter excessively altered a 1 kHz signal");
}
}

int main()
{
    try
    {
        testGain();
        testDcRemoval();
        std::cout << "Utility effects tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
