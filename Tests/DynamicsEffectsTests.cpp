#include "../Source/Effects/Dynamics/DynamicsEffects.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace coresynth::effects::dynamics;
namespace
{
void require(bool condition, const char* message)
{ if (!condition) throw std::runtime_error(message); }
bool near(double a, double b, double tolerance = 1e-5)
{ return std::abs(a - b) <= tolerance; }

template <typename Effect> void commonTests()
{
    Effect effect;
    float l = 0.5f, r = -0.25f;
    require(!effect.process(&l, &r, 1) && l == 0.5f, "Unprepared process");
    require(!effect.prepare(0) && !effect.prepare(std::numeric_limits<double>::quiet_NaN())
            && !effect.prepare(384001) && effect.prepare(48000), "Rate validation");
    require(effect.process(nullptr, nullptr, 0) && !effect.process(nullptr, &r, 1)
            && !effect.process(&l, &l, 1) && l == 0.5f, "Buffer validation");
    l = std::numeric_limits<float>::infinity(); r = std::numeric_limits<float>::quiet_NaN();
    require(effect.process(&l, &r, 1) && std::isfinite(l) && std::isfinite(r), "Non-finite input");
    l = std::numeric_limits<float>::max(); r = -std::numeric_limits<float>::max();
    require(effect.process(&l, &r, 1) && std::isfinite(l) && std::isfinite(r)
            && std::abs(l) <= 1000000 && std::abs(r) <= 1000000, "Bounded output");
    require(!effect.prepare(-1) && !effect.process(&l, &r, 1), "Invalid prepare must disable");
}
void compressorTests()
{
    Compressor c;
    require(c.prepare(48000), "Compressor prepare");
    float l = 0.5f, r = -0.2f;
    require(c.process(&l, &r, 1) && near(l, 0.5) && near(r, -0.2), "Compressor neutral");
    CompressorParameters p; p.thresholdDb = -20; p.ratio = 4; p.attackMs = 0; p.releaseMs = 0;
    require(c.setParameters(p), "Compressor configure");
    l = 1; r = 0.25f; c.process(&l, &r, 1);
    require(near(l, std::pow(10.0, -15.0 / 20.0)) && near(r, l * 0.25), "Compressor ratio/link");
    auto bad = p; bad.ratio = 0;
    require(!c.setParameters(bad) && c.getParameters().ratio == 4, "Compressor invalid");
    bad = p; bad.thresholdDb = std::numeric_limits<float>::quiet_NaN();
    require(!c.setParameters(bad), "Compressor NaN");
    p.attackMs = 100; p.releaseMs = 100; c.setParameters(p); c.reset();
    l = r = 1; c.process(&l, &r, 1); const float first = l;
    for (int i = 0; i < 1000; ++i) { l = r = 1; c.process(&l, &r, 1); }
    require(l < first, "Compressor attack");
    c.reset(); l = r = 1; c.process(&l, &r, 1);
    require(near(l, first), "Compressor reset");
}
void limiterTests()
{
    Limiter e; require(e.prepare(48000), "Limiter prepare");
    require(e.setParameters({ -6, 100 }), "Limiter config");
    float l = 2, r = 0.5f; e.process(&l, &r, 1);
    require(near(l, std::pow(10.0, -6.0 / 20)) && near(r, l * 0.25), "Limiter ceiling/link");
    l = r = 0.1f; e.process(&l, &r, 1); require(l < 0.1f, "Limiter release");
    e.reset(); l = r = 0.1f; e.process(&l, &r, 1); require(near(l, 0.1), "Limiter reset");
    require(!e.setParameters({ 1, 100 }) && near(e.getParameters().ceilingDb, -6), "Limiter invalid");
}
void gateTests()
{
    Gate e; require(e.prepare(48000), "Gate prepare");
    float l = 0.001f, r = 0; e.process(&l, &r, 1); require(near(l, 0.001), "Gate neutral");
    require(e.setParameters({ -20, 40, 0, 0 }), "Gate config");
    l = 0.05f; r = 0.02f; e.process(&l, &r, 1); require(near(l, 0.0005), "Gate closed");
    l = 0.5f; r = 0.05f; e.process(&l, &r, 1); require(near(l, 0.5) && near(r, 0.05), "Gate link/open");
    require(e.setParameters({ -20, 40, 0, 100 }), "Gate release config");
    l = r = 0.01f; e.process(&l, &r, 1); require(l > 0.009, "Gate release");
    for (int i = 0; i < 48000; ++i) { l = r = 0.01f; e.process(&l, &r, 1); }
    require(l < 0.001f, "Gate closes over time");
    e.reset(); l = r = 0.01f; e.process(&l, &r, 1); require(l > 0.009, "Gate reset");
    require(!e.setParameters({ -20, -1, 0, 0 }) && e.getParameters().rangeDb == 40, "Gate invalid");
}
void transientTests()
{
    TransientShaper e; require(e.prepare(48000), "Transient prepare");
    float l = 0.5f, r = 0.25f; e.process(&l, &r, 1); require(near(l, 0.5) && near(r, 0.25), "Transient neutral");
    require(e.setParameters({ 12, 0, 2, 80 }), "Transient config"); e.reset();
    l = 0.5f; r = 0.25f; e.process(&l, &r, 1); const float first = l;
    require(l > 1 && near(r, l / 2), "Transient attack/link");
    for (int i = 0; i < 48000; ++i) { l = 0.5f; r = 0.25f; e.process(&l, &r, 1); }
    require(near(l, 0.5, 0.001), "Transient steady state");
    e.reset(); l = 0.5f; r = 0.25f; e.process(&l, &r, 1); require(near(l, first), "Transient reset");
    require(!e.setParameters({ 0, 0, 20, 10 }) && e.getParameters().attackDb == 12, "Transient invalid");
}
void clipperTests()
{
    Clipper e; require(e.prepare(48000), "Clipper prepare");
    float l = 0.5f, r = -0.25f; e.process(&l, &r, 1); require(near(l, 0.5) && near(r, -0.25), "Clipper neutral");
    require(e.setParameters({ 0.5f, 2 }), "Clipper config");
    l = 0.8f; r = -0.2f; e.process(&l, &r, 1); require(near(l, 0.5) && near(r, -0.4), "Clipper transfer");
    require(!e.setParameters({ 0, 2 }) && near(e.getParameters().ceiling, 0.5), "Clipper invalid");
}
void multibandTests()
{
    MultibandCompressor e; require(e.prepare(48000), "Multiband prepare");
    std::array<float, 500> l {}, r {}, original {};
    for (std::size_t i = 0; i < l.size(); ++i)
    { original[i] = l[i] = static_cast<float>(0.6 * std::sin(i * 0.13) + 0.2 * std::cos(i * 1.7)); r[i] = -l[i] * 0.5f; }
    e.process(l.data(), r.data(), l.size());
    for (std::size_t i = 0; i < l.size(); ++i)
        require(near(l[i], original[i]) && near(r[i], -original[i] * 0.5), "Multiband unity reconstruction");
    MultibandParameters p; p.lowCrossoverHz = 200; p.highCrossoverHz = 2000;
    p.bands[0].thresholdDb = -30; p.bands[0].ratio = 20; p.bands[0].attackMs = 0; p.bands[0].releaseMs = 0;
    require(e.setParameters(p), "Multiband config");
    auto response = [&](double frequency)
    {
        e.reset(); double sum = 0;
        for (int i = 0; i < 12000; ++i)
        {
            float a = static_cast<float>(0.7 * std::sin(6.283185307179586 * frequency * i / 48000));
            float b = a * 0.5f; e.process(&a, &b, 1);
            require(near(b, a * 0.5, 1e-5), "Multiband stereo link");
            if (i >= 6000) sum += a * a;
        }
        return std::sqrt(sum / 6000);
    };
    const auto low = response(50), high = response(8000);
    require(low < 0.2 && high > 0.4, "Multiband frequency-selective dynamics");
    p.bands[1] = p.bands[0]; p.bands[0] = {};
    require(e.setParameters(p), "Mid-band config");
    require(response(800) < 0.3 && response(50) > 0.35, "Mid-band independent dynamics");
    p.bands[2] = p.bands[1]; p.bands[1] = {};
    require(e.setParameters(p), "High-band config");
    require(response(8000) < 0.3 && response(50) > 0.45, "High-band independent dynamics");
    p.bands[0] = p.bands[2]; p.bands[2] = {};
    p.lowCrossoverHz = 6000; p.highCrossoverHz = 10000; require(e.setParameters(p), "Crossover change");
    require(response(1000) < 0.25, "Crossover frequency affects split");
    auto bad = p; bad.lowCrossoverHz = bad.highCrossoverHz;
    require(!e.setParameters(bad) && e.getParameters().lowCrossoverHz == 6000, "Crossover ordering");
    bad = p; bad.highCrossoverHz = 24000; require(!e.setParameters(bad), "Crossover Nyquist");
    bad = p; bad.bands[1].ratio = std::numeric_limits<float>::infinity(); require(!e.setParameters(bad), "Band config validation");
    require(!e.prepare(16000) && !e.process(l.data(), r.data(), 1), "Reprepare checks crossover");
    require(e.prepare(48000), "Multiband reprepare");
    float a = 1, b = 0.5f; e.process(&a, &b, 1); const float first = a;
    for (int i = 0; i < 100; ++i) { a = 1; b = 0.5f; e.process(&a, &b, 1); }
    e.reset(); a = 1; b = 0.5f; e.process(&a, &b, 1); require(near(a, first), "Multiband reset");
}
}
int main()
{
    try
    {
        commonTests<Compressor>(); commonTests<Limiter>(); commonTests<Gate>();
        commonTests<TransientShaper>(); commonTests<Clipper>(); commonTests<MultibandCompressor>();
        compressorTests(); limiterTests(); gateTests(); transientTests(); clipperTests(); multibandTests();
        std::cout << "Dynamics tests passed\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
