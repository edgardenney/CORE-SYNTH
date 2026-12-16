#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "Engines/Analog/AnalogOscillator.h"
#include "Modulation/ModulationRoutes.h"
#include "Modulation/ModulationSources.h"

namespace
{
// The palette is mutable so the editor can switch skins at runtime:
// 0 = E (brushed aluminium), 1 = C (Nordic white), 2 = classic dark.
constexpr int skinCount = 3;
constexpr int paletteSize = 10;
using Palette = std::array<juce::Colour, paletteSize>;
const std::array<Palette, skinCount> skinPalettes {{
    {{ juce::Colour::fromRGB(176, 181, 188), juce::Colour::fromRGB(224, 227, 231), juce::Colour::fromRGB(148, 154, 162),
       juce::Colour::fromRGB(84, 91, 102), juce::Colour::fromRGB(28, 32, 38), juce::Colour::fromRGB(84, 146, 114),
       juce::Colour::fromRGB(52, 124, 204), juce::Colour::fromRGB(114, 92, 194), juce::Colour::fromRGB(206, 150, 40),
       juce::Colour::fromRGB(226, 104, 78) }},
    {{ juce::Colour::fromRGB(226, 228, 230), juce::Colour::fromRGB(247, 247, 245), juce::Colour::fromRGB(208, 211, 214),
       juce::Colour::fromRGB(104, 110, 120), juce::Colour::fromRGB(34, 38, 46), juce::Colour::fromRGB(106, 156, 120),
       juce::Colour::fromRGB(64, 138, 212), juce::Colour::fromRGB(128, 108, 200), juce::Colour::fromRGB(222, 166, 46),
       juce::Colour::fromRGB(234, 102, 76) }},
    {{ juce::Colour::fromRGB(8, 10, 16), juce::Colour::fromRGB(21, 25, 35), juce::Colour::fromRGB(46, 54, 70),
       juce::Colour::fromRGB(146, 158, 178), juce::Colour::fromRGB(234, 240, 248), juce::Colour::fromRGB(58, 232, 204),
       juce::Colour::fromRGB(86, 166, 255), juce::Colour::fromRGB(168, 126, 255), juce::Colour::fromRGB(255, 172, 82),
       juce::Colour::fromRGB(240, 92, 196) }}
}};
int uiSkin = 2;
juce::Colour background = skinPalettes[2][0];
juce::Colour panel = skinPalettes[2][1];
juce::Colour border = skinPalettes[2][2];
juce::Colour muted = skinPalettes[2][3];
juce::Colour foreground = skinPalettes[2][4];
juce::Colour mint = skinPalettes[2][5];
juce::Colour blue = skinPalettes[2][6];
juce::Colour violet = skinPalettes[2][7];
juce::Colour amber = skinPalettes[2][8];
juce::Colour magenta = skinPalettes[2][9];

bool lightSkin() { return uiSkin != 2; }

void setPalette(int skin)
{
    uiSkin = juce::jlimit(0, skinCount - 1, skin);
    const auto& p = skinPalettes[static_cast<std::size_t>(uiSkin)];
    background = p[0]; panel = p[1]; border = p[2]; muted = p[3]; foreground = p[4];
    mint = p[5]; blue = p[6]; violet = p[7]; amber = p[8]; magenta = p[9];
}

// Instrument screens: E uses dark-green LCDs, C light grey glass, classic a black scope.
juce::Colour screenBackground()
{
    return uiSkin == 0 ? juce::Colour::fromRGB(16, 40, 32)
         : uiSkin == 1 ? juce::Colour::fromRGB(226, 229, 232) : juce::Colour::fromRGB(4, 8, 12);
}

juce::Colour screenInk(juce::Colour accent)
{
    return uiSkin == 0 ? juce::Colour::fromRGB(156, 236, 196)
         : uiSkin == 1 ? juce::Colour::fromRGB(44, 50, 60) : accent;
}

void glowStroke(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width)
{
    const auto style = [](float w)
    {
        return juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    };
    g.setColour(colour.withMultipliedAlpha(0.07f));
    g.strokePath(path, style(width * 4.5f));
    g.setColour(colour.withMultipliedAlpha(0.16f));
    g.strokePath(path, style(width * 2.4f));
    g.setColour(colour);
    g.strokePath(path, style(width));
}

// A fixed reference pitch makes the waveform model reproducible; this is not a scope.
constexpr float previewIncrement = 440.0f / 44100.0f;

float previewSample(int engine, int type, float phase, float pulseWidth)
{
    const auto theta = juce::MathConstants<float>::twoPi * phase;
    const auto analog = coresynth::analog::renderWaveform(type, phase, previewIncrement, pulseWidth);
    switch (engine)
    {
        case 1: return 0.55f * std::sin(theta) + 0.28f * std::sin(2.0f * theta)
                     + 0.17f * std::sin(3.0f * theta);
        case 2: return 0.7f * analog + 0.3f * std::sin(theta * 5.0f + phase * 17.0f);
        case 3: return std::sin(theta) * (1.0f - std::exp(-12.0f * phase))
                     * (phase < 0.5f ? 1.0f : -0.35f);
        case 4: return std::sin(theta + 2.0f * std::sin(2.0f * theta));
        case 5: return std::sin(juce::MathConstants<float>::twoPi
                                * (phase < 0.2f ? 0.5f * phase / 0.2f
                                                : 0.5f + 0.5f * (phase - 0.2f) / 0.8f));
        default: return analog;
    }
}

void drawScrew(juce::Graphics& g, float cx, float cy);

void drawLightPanel(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title,
                    const juce::String& detail, juce::Colour accent, float titleWidth)
{
    const bool aluminium = uiSkin == 0;
    const float corner = aluminium ? 4.0f : 10.0f;
    juce::Path shape;
    shape.addRoundedRectangle(area, corner);
    juce::DropShadow(juce::Colours::black.withAlpha(aluminium ? 0.35f : 0.12f), aluminium ? 8 : 14, { 0, 3 })
        .drawForPath(g, shape);
    if (aluminium)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(234, 236, 239), area.getX(), area.getY(),
                                               juce::Colour::fromRGB(198, 203, 209), area.getRight(), area.getBottom(),
                                               false));
        g.fillPath(shape);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(shape);
        juce::Random random(static_cast<juce::int64>(area.getX() * 31.0f + area.getY()));
        for (auto y = area.getY(); y < area.getBottom(); y += 1.0f)
        {
            g.setColour((random.nextBool() ? juce::Colours::white : juce::Colours::black)
                            .withAlpha(0.02f + random.nextFloat() * 0.03f));
            g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());
        }
    }
    else
    {
        g.setColour(panel);
        g.fillPath(shape);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(shape);
        const auto header = area.withHeight(30.0f);
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.13f), header.getX(), header.getY(),
                                               accent.withAlpha(0.03f), header.getRight(), header.getY(), false));
        g.fillRect(header);
        g.setColour(border.withAlpha(0.7f));
        g.fillRect(header.getX(), header.getBottom(), header.getWidth(), 1.0f);
    }
    g.setColour(aluminium ? juce::Colours::black.withAlpha(0.32f) : border);
    g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
    if (aluminium)
    {
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        g.drawHorizontalLine(static_cast<int>(area.getY()) + 1, area.getX() + corner, area.getRight() - corner);
        drawScrew(g, area.getX() + 9.0f, area.getY() + 9.0f);
        drawScrew(g, area.getRight() - 9.0f, area.getY() + 9.0f);
        drawScrew(g, area.getX() + 9.0f, area.getBottom() - 9.0f);
        drawScrew(g, area.getRight() - 9.0f, area.getBottom() - 9.0f);
    }

    const auto dot = juce::Rectangle<float>(area.getX() + (aluminium ? 22.0f : 14.0f), area.getY() + 13.0f, 10.0f, 10.0f);
    g.setColour(accent);
    g.fillEllipse(dot);
    g.setColour(juce::Colours::black.withAlpha(0.25f));
    g.drawEllipse(dot, 0.8f);
    g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)).withExtraKerningFactor(0.06f));
    g.setColour(foreground);
    g.drawText(title, dot.getRight() + 9.0f, area.getY() + 7.0f,
               titleWidth > 0.0f ? titleWidth + 30.0f : area.getWidth() - 60.0f,
               22.0f, juce::Justification::centredLeft);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.08f));
    g.setColour(muted);
    g.drawText(detail, area.getX() + 18.0f, area.getY() + 35.0f,
               area.getWidth() - 36.0f, 16.0f, juce::Justification::centredLeft);
}

void drawPanel(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title,
               const juce::String& detail, juce::Colour accent, float titleWidth = -1.0f)
{
    if (lightSkin())
    {
        drawLightPanel(g, area, title, detail, accent, titleWidth);
        return;
    }
    constexpr float corner = 7.0f;
    juce::Path shape;
    shape.addRoundedRectangle(area, corner);
    juce::DropShadow(juce::Colours::black.withAlpha(0.55f), 18, { 0, 6 }).drawForPath(g, shape);

    g.setGradientFill(juce::ColourGradient(panel.brighter(0.08f), area.getX(), area.getY(),
                                            panel.darker(0.35f), area.getX(), area.getBottom(), false));
    g.fillPath(shape);

    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(shape);
        const auto header = area.withHeight(30.0f);
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.20f), header.getX(), header.getY(),
                                                accent.withAlpha(0.0f), header.getRight() * 0.75f
                                                    + header.getX() * 0.25f, header.getY(), false));
        g.fillRect(header);
        g.setColour(juce::Colours::black.withAlpha(0.25f));
        g.fillRect(header.getX(), header.getBottom(), header.getWidth(), 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.035f));
        g.fillRect(header.getX(), header.getBottom() + 1.0f, header.getWidth(), 1.0f);

        juce::ColourGradient edge(accent, area.getX(), area.getY(),
                                  accent.withAlpha(0.0f), area.getRight(), area.getY(), false);
        edge.addColour(0.45, accent.withAlpha(0.55f));
        g.setGradientFill(edge);
        g.fillRect(area.getX(), area.getY(), area.getWidth(), 2.0f);
    }

    g.setColour(juce::Colours::white.withAlpha(0.07f));
    g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);

    const auto dot = juce::Rectangle<float>(area.getX() + 13.0f, area.getY() + 16.0f, 6.0f, 6.0f);
    g.setColour(accent.withAlpha(0.22f));
    g.fillEllipse(dot.expanded(3.5f));
    g.setColour(accent);
    g.fillEllipse(dot);

    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold))
                  .withExtraKerningFactor(titleWidth > 0.0f ? 0.02f : 0.08f));
    g.setColour(foreground);
    g.drawText(title, area.getX() + 26.0f, area.getY() + 9.0f,
               titleWidth > 0.0f ? titleWidth : area.getWidth() - 48.0f,
               20.0f, juce::Justification::centredLeft);
    g.setFont(juce::Font(juce::FontOptions(10.0f)).withExtraKerningFactor(0.06f));
    g.setColour(muted.withAlpha(0.85f));
    g.drawText(detail, area.getX() + 18.0f, area.getY() + 35.0f,
               area.getWidth() - 36.0f, 16.0f, juce::Justification::centredLeft);
}

void caption(juce::Graphics& g, const juce::String& s, int x, int y, int width)
{
    g.setColour(muted);
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)).withExtraKerningFactor(0.06f));
    g.drawText(s, x, y, width, 15, juce::Justification::centredLeft);
}

// HALO-16 ring geometry on the MODULAR page: stage 1 sits at twelve o'clock and
// the stages run clockwise. LEVEL knobs form the outer ring, TIME knobs the inner.
constexpr float haloCentreX = 352.0f;
constexpr float haloCentreY = 404.0f;
constexpr float haloPlateRadius = 256.0f;
constexpr float haloLevelRadius = 210.0f;
constexpr float haloTimeRadius = 140.0f;
constexpr float haloLedRadius = 176.0f;
constexpr int haloLevelKnobSize = 46;
constexpr int haloTimeKnobSize = 36;
const auto haloInk = juce::Colour::fromRGB(26, 40, 78);

juce::Point<float> haloPoint(int stage, float radius)
{
    const auto angle = juce::MathConstants<float>::twoPi * static_cast<float>(stage) / 16.0f;
    return { haloCentreX + std::sin(angle) * radius, haloCentreY - std::cos(angle) * radius };
}

juce::Rectangle<int> haloKnobBounds(int stage, bool level)
{
    const auto size = level ? haloLevelKnobSize : haloTimeKnobSize;
    const auto centre = haloPoint(stage, level ? haloLevelRadius : haloTimeRadius);
    return juce::Rectangle<int>(size, size).withCentre(centre.roundToInt());
}

void drawHaloLed(juce::Graphics& g, int stage, bool lit)
{
    const auto p = haloPoint(stage, haloLedRadius);
    if (lit)
    {
        g.setColour(juce::Colour::fromRGB(255, 120, 30).withAlpha(0.35f));
        g.fillEllipse(p.x - 8.0f, p.y - 8.0f, 16.0f, 16.0f);
    }
    g.setColour(juce::Colour::fromRGB(40, 30, 28));
    g.fillEllipse(p.x - 4.5f, p.y - 4.5f, 9.0f, 9.0f);
    g.setColour(lit ? juce::Colour::fromRGB(255, 150, 60) : juce::Colour::fromRGB(90, 40, 30));
    g.fillEllipse(p.x - 3.2f, p.y - 3.2f, 6.4f, 6.4f);
}

// Brushed light-aluminium faceplate for the MODULAR page modules.
void drawAluminiumPlate(juce::Graphics& g, juce::Rectangle<float> area, float corner)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(222, 226, 230), area.getX(), area.getY(),
                                           juce::Colour::fromRGB(176, 182, 190), area.getRight(), area.getBottom(),
                                           false));
    g.fillRoundedRectangle(area, corner);
    juce::Graphics::ScopedSaveState state(g);
    juce::Path clip;
    clip.addRoundedRectangle(area, corner);
    g.reduceClipRegion(clip);
    juce::Random random(1976);
    for (auto y = area.getY(); y < area.getBottom(); y += 1.0f)
    {
        g.setColour((random.nextBool() ? juce::Colours::white : juce::Colours::black)
                        .withAlpha(0.025f + random.nextFloat() * 0.03f));
        g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());
    }
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
}

// Each oscillator is styled like a different hardware module: 1 = skirted knob with an
// aluminium cap, 2 = matte knob with a wide white pointer, 3 = scalloped knob with a dot.
void drawHardwareKnob(juce::Graphics& g, float cx, float cy, float radius, float angle,
                      float startAngle, float endAngle, bool bipolar, juce::Colour accent,
                      float alpha, int style)
{
    const auto onCircle = [cx, cy](float a, float r)
    {
        return juce::Point<float>(cx + std::sin(a) * r, cy - std::cos(a) * r);
    };

    const bool compact = radius < 22.0f;
    if (style == 13)
    {
        // Cobalt cap on a brushed light plate: dark navy ticks, amber value arc.
        const auto ink = juce::Colour::fromRGB(28, 44, 86);
        g.setColour(ink.withAlpha(0.75f * alpha));
        for (int tick = 0; tick <= 10; ++tick)
        {
            const auto a = startAngle + (endAngle - startAngle) * static_cast<float>(tick) / 10.0f;
            const bool major = tick == 0 || tick == 5 || tick == 10;
            g.drawLine(juce::Line<float>(onCircle(a, radius - (major ? 3.5f : 2.0f)), onCircle(a, radius)),
                       major ? 1.3f : 0.8f);
        }
        const auto capRadius = radius - 5.0f;
        if (capRadius < 4.0f)
            return;
        const auto arcStart = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        if (std::abs(angle - arcStart) > 0.001f)
        {
            juce::Path value;
            value.addCentredArc(cx, cy, radius - 2.2f, radius - 2.2f, 0.0f,
                                juce::jmin(arcStart, angle), juce::jmax(arcStart, angle), true);
            g.setColour(juce::Colour::fromRGB(255, 132, 36).withMultipliedAlpha(alpha));
            g.strokePath(value, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }
        const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre({ cx, cy });
        g.setColour(juce::Colours::black.withAlpha(0.35f * alpha));
        g.fillEllipse(cap.translated(1.5f, 3.0f));
        g.setColour(juce::Colour::fromRGB(14, 18, 30).withMultipliedAlpha(alpha));
        g.fillEllipse(cap);
        const auto top = cap.reduced(capRadius * 0.16f);
        juce::ColourGradient cobalt(juce::Colour::fromRGB(92, 150, 232).withMultipliedAlpha(alpha),
                                    top.getX() + top.getWidth() * 0.3f, top.getY(),
                                    juce::Colour::fromRGB(18, 56, 140).withMultipliedAlpha(alpha),
                                    top.getRight(), top.getBottom(), true);
        g.setGradientFill(cobalt);
        g.fillEllipse(top);
        g.setColour(juce::Colours::white.withAlpha(0.28f * alpha));
        g.fillEllipse(top.getX() + top.getWidth() * 0.2f, top.getY() + top.getHeight() * 0.1f,
                      top.getWidth() * 0.4f, top.getHeight() * 0.22f);
        g.setColour(juce::Colour::fromRGB(240, 244, 250).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, capRadius * 0.2f), onCircle(angle, capRadius * 0.92f)),
                   compact ? 2.0f : 2.6f);
        return;
    }
    g.setColour(juce::Colours::white.withAlpha(0.34f * alpha));
    for (int tick = 0; tick <= 10; ++tick)
    {
        const auto a = startAngle + (endAngle - startAngle) * static_cast<float>(tick) / 10.0f;
        const bool major = tick == 0 || tick == 5 || tick == 10;
        const auto tickLength = compact ? (major ? 2.5f : 1.5f) : (major ? 4.5f : 3.0f);
        g.drawLine(juce::Line<float>(onCircle(a, radius - tickLength), onCircle(a, radius)),
                   major ? 1.4f : 0.9f);
    }

    const auto arcRadius = radius - (compact ? 3.8f : 6.5f);
    const auto arcStart = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - arcStart) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc(cx, cy, arcRadius, arcRadius, 0.0f,
                            juce::jmin(arcStart, angle), juce::jmax(arcStart, angle), true);
        glowStroke(g, value, accent, compact ? 1.3f : 1.6f);
    }

    const auto body = radius - (compact ? 5.5f : 9.0f);
    if (body < 4.0f)
        return;
    const auto bodyRect = juce::Rectangle<float>(body * 2.0f, body * 2.0f).withCentre({ cx, cy });
    g.setColour(juce::Colours::black.withAlpha(0.6f * alpha));
    g.fillEllipse(bodyRect.translated(0.0f, 3.0f).expanded(1.0f));

    if (style == 12)
    {
        juce::Path scale;
        scale.addCentredArc(cx, cy, body + 4.5f, body + 4.5f, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colours::white.withAlpha(0.85f * alpha));
        g.strokePath(scale, juce::PathStrokeType(1.6f));
        g.setColour(juce::Colours::black.withAlpha(0.5f * alpha));
        g.fillEllipse(bodyRect.translated(0.0f, 3.0f));
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(70, 72, 78).withMultipliedAlpha(alpha),
                                               cx - body * 0.4f, cy - body * 0.8f,
                                               juce::Colour::fromRGB(4, 4, 5).withMultipliedAlpha(alpha),
                                               cx + body * 0.5f, cy + body, false));
        g.fillEllipse(bodyRect);
        g.setColour(juce::Colours::white.withAlpha(0.18f * alpha));
        g.drawEllipse(bodyRect.reduced(body * 0.18f), 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f * alpha));
        g.fillEllipse(cx - body * 0.45f, cy - body * 0.75f, body * 0.6f, body * 0.3f);
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.35f), onCircle(angle, body * 0.95f)), 2.6f);
        return;
    }

    if (style == 11)
    {
        g.setColour(juce::Colours::black.withAlpha(0.45f * alpha));
        g.fillEllipse(bodyRect.translated(0.0f, 3.0f));
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(52, 54, 58).withMultipliedAlpha(alpha),
                                               cx, cy - body, juce::Colour::fromRGB(10, 10, 12).withMultipliedAlpha(alpha),
                                               cx, cy + body, false));
        g.fillEllipse(bodyRect);
        const auto cap = bodyRect.reduced(body * 0.24f);
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(40, 41, 45).withMultipliedAlpha(alpha),
                                               cx, cap.getY(), juce::Colour::fromRGB(18, 18, 20).withMultipliedAlpha(alpha),
                                               cx, cap.getBottom(), false));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.08f * alpha));
        g.drawEllipse(cap, 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.92f * alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.08f), onCircle(angle, body * 0.96f)), 1.8f);
        return;
    }

    if (style == 10)
    {
        g.setColour(juce::Colours::black.withAlpha(0.35f * alpha));
        g.fillEllipse(bodyRect.translated(0.0f, 3.0f));
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(168, 170, 174).withMultipliedAlpha(alpha),
                                               cx, cy - body, juce::Colour::fromRGB(92, 94, 98).withMultipliedAlpha(alpha),
                                               cx, cy + body, false));
        g.fillEllipse(bodyRect);
        g.setColour(juce::Colours::black.withAlpha(0.3f * alpha));
        for (int ridge = 0; ridge < 40; ++ridge)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(ridge) / 40.0f;
            g.drawLine(juce::Line<float>(onCircle(a, body * 0.8f), onCircle(a, body)), 0.9f);
        }
        const auto dome = bodyRect.reduced(body * 0.22f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withMultipliedAlpha(alpha),
                                               cx - body * 0.3f, cy - body * 0.4f,
                                               juce::Colour::fromRGB(200, 202, 206).withMultipliedAlpha(alpha),
                                               cx + body * 0.5f, cy + body * 0.7f, true));
        g.fillEllipse(dome);
        g.setColour(juce::Colour::fromRGB(110, 112, 118).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.4f), onCircle(angle, body * 0.76f)), 2.4f);
        return;
    }

    if (style >= 7 && style <= 9)
    {
        g.setColour(juce::Colours::black.withAlpha(0.25f * alpha));
        g.fillEllipse(bodyRect.translated(0.0f, 2.0f));
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(246, 246, 244).withMultipliedAlpha(alpha),
                                               cx, cy - body, juce::Colour::fromRGB(196, 198, 200).withMultipliedAlpha(alpha),
                                               cx, cy + body, false));
        g.fillEllipse(bodyRect);
        g.setColour(juce::Colours::black.withAlpha(0.18f * alpha));
        for (int ridge = 0; ridge < 32; ++ridge)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(ridge) / 32.0f;
            g.drawLine(juce::Line<float>(onCircle(a, body * 0.86f), onCircle(a, body)), 0.8f);
        }
        const auto cap = bodyRect.reduced(body * 0.2f);
        const auto capColour = style == 7 ? juce::Colour::fromRGB(52, 196, 188)
                             : style == 8 ? juce::Colour::fromRGB(226, 58, 92)
                                          : juce::Colour::fromRGB(226, 228, 230);
        g.setGradientFill(juce::ColourGradient(capColour.brighter(0.25f).withMultipliedAlpha(alpha), cx, cap.getY(),
                                               capColour.darker(0.2f).withMultipliedAlpha(alpha), cx, cap.getBottom(), false));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.35f * alpha));
        g.drawEllipse(cap.reduced(0.8f), 0.8f);
        g.setColour(juce::Colour::fromRGB(40, 42, 46).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.55f), onCircle(angle, body * 0.97f)), 2.2f);
        return;
    }

    if (style == 6)
    {
        g.setColour(juce::Colours::white.withAlpha(0.55f * alpha));
        juce::Path silkArc;
        silkArc.addCentredArc(cx, cy, body + 3.0f, body + 3.0f, 0.0f, startAngle, endAngle, true);
        g.strokePath(silkArc, juce::PathStrokeType(1.2f));
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(250, 250, 246).withMultipliedAlpha(alpha),
                                               cx - body * 0.4f, cy - body * 0.6f,
                                               juce::Colour::fromRGB(176, 178, 176).withMultipliedAlpha(alpha),
                                               cx + body * 0.6f, cy + body, true));
        g.fillEllipse(bodyRect);
        g.setColour(juce::Colours::black.withAlpha(0.35f * alpha));
        g.drawEllipse(bodyRect, 1.0f);
        g.setColour(juce::Colour::fromRGB(14, 14, 16).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.2f), onCircle(angle, body * 0.92f)), 2.4f);
        return;
    }

    if (style == 5)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(40, 42, 48).withMultipliedAlpha(alpha),
                                               cx, cy - body, juce::Colour::fromRGB(6, 6, 8).withMultipliedAlpha(alpha),
                                               cx, cy + body, false));
        g.fillEllipse(bodyRect);
        g.setColour(juce::Colours::black.withAlpha(0.6f * alpha));
        for (int ridge = 0; ridge < 24; ++ridge)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(ridge) / 24.0f;
            g.drawLine(juce::Line<float>(onCircle(a, body * 0.78f), onCircle(a, body)), 1.2f);
        }
        const auto cap = bodyRect.reduced(body * 0.26f);
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(120, 176, 236).withMultipliedAlpha(alpha),
                                               cap.getX(), cap.getY(),
                                               juce::Colour::fromRGB(34, 88, 168).withMultipliedAlpha(alpha),
                                               cap.getRight(), cap.getBottom(), false));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.3f * alpha));
        g.drawEllipse(cap.reduced(1.0f), 0.8f);
        g.setColour(juce::Colour::fromRGB(236, 240, 246).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.12f), onCircle(angle, body * 0.72f)), 2.2f);
        return;
    }

    if (style == 4)
    {
        juce::Path knurl;
        constexpr int teeth = 30;
        for (int n = 0; n <= teeth * 2; ++n)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(n) / (teeth * 2.0f);
            const auto point = onCircle(a, body * (n % 2 == 0 ? 1.0f : 0.94f));
            if (n == 0)
                knurl.startNewSubPath(point);
            else
                knurl.lineTo(point);
        }
        knurl.closeSubPath();
        g.setColour(juce::Colour::fromRGB(14, 14, 16).withMultipliedAlpha(alpha));
        g.fillPath(knurl);
        g.setColour(juce::Colours::white.withAlpha(0.10f * alpha));
        g.strokePath(knurl, juce::PathStrokeType(0.6f));
        const auto top = bodyRect.reduced(body * 0.16f);
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(52, 53, 58).withMultipliedAlpha(alpha),
                                               cx, top.getY(), juce::Colour::fromRGB(20, 20, 23).withMultipliedAlpha(alpha),
                                               cx, top.getBottom(), false));
        g.fillEllipse(top);
        g.setColour(juce::Colours::black.withAlpha(0.7f * alpha));
        g.drawEllipse(top, 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.96f * alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.3f), onCircle(angle, body * 0.8f)), 2.6f);
        return;
    }

    if (style == 3)
    {
        juce::Path scallop;
        constexpr int notches = 14;
        for (int n = 0; n <= notches * 4; ++n)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(n) / (notches * 4.0f);
            const auto r = body * (1.0f - 0.07f * (0.5f + 0.5f * std::cos(a * notches)));
            const auto point = juce::Point<float>(cx + std::sin(a) * r, cy - std::cos(a) * r);
            if (n == 0)
                scallop.startNewSubPath(point);
            else
                scallop.lineTo(point);
        }
        scallop.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(58, 60, 66).withMultipliedAlpha(alpha),
                                               cx, cy - body, juce::Colour::fromRGB(10, 10, 12).withMultipliedAlpha(alpha),
                                               cx, cy + body, false));
        g.fillPath(scallop);
        const auto cap = bodyRect.reduced(body * 0.24f);
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(44, 46, 52).withMultipliedAlpha(alpha),
                                               cx, cap.getY(), juce::Colour::fromRGB(16, 16, 19).withMultipliedAlpha(alpha),
                                               cx, cap.getBottom(), false));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.12f * alpha));
        g.drawEllipse(cap, 1.0f);
        const auto dotSize = juce::jmax(3.0f, body * 0.16f);
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.fillEllipse(juce::Rectangle<float>(dotSize, dotSize).withCentre(onCircle(angle, body * 0.6f)));
        return;
    }

    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(46, 48, 54).withMultipliedAlpha(alpha),
                                           cx, cy - body, juce::Colour::fromRGB(8, 8, 10).withMultipliedAlpha(alpha),
                                           cx, cy + body, false));
    g.fillEllipse(bodyRect);

    if (style == 1)
    {
        g.setColour(juce::Colours::black.withAlpha(0.55f * alpha));
        for (int ridge = 0; ridge < 36; ++ridge)
        {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(ridge) / 36.0f;
            g.drawLine(juce::Line<float>(onCircle(a, body * 0.8f), onCircle(a, body)), 1.0f);
        }
        const auto cap = bodyRect.reduced(body * 0.36f);
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(226, 228, 232).withMultipliedAlpha(alpha),
                                               cap.getX(), cap.getY(),
                                               juce::Colour::fromRGB(118, 122, 130).withMultipliedAlpha(alpha),
                                               cap.getRight(), cap.getBottom(), false));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.25f * alpha));
        for (float r = cap.getWidth() * 0.12f; r < cap.getWidth() * 0.5f; r += 2.0f)
            g.drawEllipse(juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre({ cx, cy }), 0.4f);
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.66f), onCircle(angle, body * 0.97f)), 2.2f);
        g.setColour(juce::Colour::fromRGB(30, 32, 36).withMultipliedAlpha(alpha));
        g.drawLine(juce::Line<float>(onCircle(angle, body * 0.12f), onCircle(angle, body * 0.6f)), 1.4f);
        return;
    }

    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.18f * alpha), cx, bodyRect.getY(),
                                           juce::Colours::white.withAlpha(0.0f), cx, cy, false));
    g.drawEllipse(bodyRect.reduced(1.0f), 1.0f);
    const auto side = angle + juce::MathConstants<float>::halfPi;
    juce::Path wedge;
    wedge.startNewSubPath(onCircle(angle, body * 0.96f));
    wedge.lineTo(cx + std::sin(side) * body * 0.13f, cy - std::cos(side) * body * 0.13f);
    wedge.lineTo(onCircle(angle + juce::MathConstants<float>::pi, body * 0.1f));
    wedge.lineTo(cx - std::sin(side) * body * 0.13f, cy + std::cos(side) * body * 0.13f);
    wedge.closeSubPath();
    g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
    g.fillPath(wedge);
}

void drawScrew(juce::Graphics& g, float cx, float cy)
{
    const auto head = juce::Rectangle<float>(9.0f, 9.0f).withCentre({ cx, cy });
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(170, 174, 182), head.getX(), head.getY(),
                                           juce::Colour::fromRGB(70, 74, 82), head.getRight(), head.getBottom(), false));
    g.fillEllipse(head);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawEllipse(head, 0.8f);
    g.drawLine(cx - 3.0f, cy - 1.5f, cx + 3.0f, cy + 1.5f, 1.2f);
}

void drawModuleFaceplate(juce::Graphics& g, juce::Rectangle<float> area, int style, juce::Colour accent)
{
    if (lightSkin())
        return;
    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path shape;
        shape.addRoundedRectangle(area.withTrimmedTop(36.0f), 9.0f);
        g.reduceClipRegion(shape);
        if (style == 1)
        {
            for (float y = area.getY() + 36.0f; y < area.getBottom(); y += 2.0f)
            {
                const auto shade = 0.012f + 0.02f * (0.5f + 0.5f * std::sin(y * 1.7f + std::sin(y * 0.23f) * 4.0f));
                g.setColour(juce::Colours::white.withAlpha(shade));
                g.fillRect(area.getX(), y, area.getWidth(), 1.0f);
            }
        }
        else if (style == 2)
        {
            g.setColour(accent.withAlpha(0.18f));
            const auto mid = area.getCentreX();
            g.drawLine(mid, area.getY() + 100.0f, mid, area.getY() + 165.0f, 1.0f);
            g.drawRoundedRectangle(area.getX() + 10.0f, area.getY() + 162.0f, area.getWidth() - 20.0f, 92.0f, 6.0f, 1.0f);
            g.drawLine(area.getX() + 10.0f, area.getY() + 208.0f, area.getX() + 20.0f, area.getY() + 208.0f, 1.0f);
            g.drawLine(area.getRight() - 20.0f, area.getY() + 208.0f, area.getRight() - 10.0f, area.getY() + 208.0f, 1.0f);
        }
        else
        {
            g.setColour(juce::Colours::white.withAlpha(0.022f));
            for (float d = -area.getHeight(); d < area.getWidth(); d += 9.0f)
                g.drawLine(area.getX() + d, area.getBottom(), area.getX() + d + area.getHeight(), area.getY(), 3.0f);
        }
    }
    drawScrew(g, area.getRight() - 11.0f, area.getY() + 17.0f);
    drawScrew(g, area.getX() + 9.0f, area.getBottom() - 9.0f);
    drawScrew(g, area.getRight() - 9.0f, area.getBottom() - 9.0f);
}

// Four-character segment-style readout with dim "ghost" segments behind the text.
void drawAlphanumericReadout(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text)
{
    const auto lit = juce::Colour::fromRGB(190, 255, 70);
    g.setColour(juce::Colour::fromRGB(6, 9, 4));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawRoundedRectangle(area, 4.0f, 1.0f);
    const auto cellWidth = (area.getWidth() - 16.0f) / 4.0f;
    const auto font = juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),
                                                   area.getHeight() * 0.78f, juce::Font::bold));
    g.setFont(font);
    for (int cell = 0; cell < 4; ++cell)
    {
        const auto box = juce::Rectangle<float>(area.getX() + 8.0f + cellWidth * static_cast<float>(cell),
                                                area.getY(), cellWidth, area.getHeight());
        g.setColour(lit.withAlpha(0.07f));
        g.drawText("8", box, juce::Justification::centred);
        const auto character = text.substring(cell, cell + 1);
        g.setColour(lit.withAlpha(0.25f));
        g.drawText(character, box.translated(0.0f, 0.5f).expanded(1.0f), juce::Justification::centred);
        g.setColour(lit);
        g.drawText(character, box, juce::Justification::centred);
    }
}

// Beads-style abstract ornaments painted on the faceplate around a knob.
void drawKnobOrnament(juce::Graphics& g, juce::Point<float> centre, float radius, int variant, juce::Colour colour)
{
    const auto onCircle = [centre](float a, float r)
    {
        return centre + juce::Point<float>(std::sin(a) * r, -std::cos(a) * r);
    };
    const auto twoPi = juce::MathConstants<float>::twoPi;
    switch (variant)
    {
        case 0:
        {
            // Lace rosette: a ring of small overlapping circles.
            g.setColour(colour.withAlpha(0.32f));
            const auto ring = radius + 2.0f;
            constexpr int petals = 28;
            for (int i = 0; i < petals; ++i)
            {
                const auto p = onCircle(twoPi * static_cast<float>(i) / petals, ring);
                g.drawEllipse(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f, 0.7f);
            }
            g.setColour(colour.withAlpha(0.2f));
            g.drawEllipse(centre.x - ring - 5.0f, centre.y - ring - 5.0f, (ring + 5.0f) * 2.0f, (ring + 5.0f) * 2.0f, 0.6f);
            break;
        }
        case 1:
        {
            // Thick open arc with tick ladders at both ends.
            const auto r = radius + 3.0f;
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, r, r, 0.0f, -twoPi * 0.36f, twoPi * 0.36f, true);
            g.setColour(colour.withAlpha(0.55f));
            g.strokePath(arc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            for (int side = -1; side <= 1; side += 2)
                for (int i = 0; i < 4; ++i)
                {
                    const auto a = static_cast<float>(side) * (twoPi * 0.38f + static_cast<float>(i) * 0.09f);
                    g.drawLine(juce::Line<float>(onCircle(a, r - 3.0f), onCircle(a, r + 3.0f + static_cast<float>(i))), 1.2f);
                }
            break;
        }
        case 2:
        {
            // Concentric dotted rings.
            for (int ringIndex = 0; ringIndex < 2; ++ringIndex)
            {
                const auto r = radius + 1.0f + static_cast<float>(ringIndex) * 5.0f;
                const int dots = 36 + ringIndex * 12;
                g.setColour(colour.withAlpha(0.45f - static_cast<float>(ringIndex) * 0.15f));
                for (int i = 0; i < dots; ++i)
                {
                    const auto p = onCircle(twoPi * static_cast<float>(i) / static_cast<float>(dots), r);
                    g.fillEllipse(p.x - 0.9f, p.y - 0.9f, 1.8f, 1.8f);
                }
            }
            break;
        }
        default:
        {
            // Dotted leader line with an endpoint ring, like a patch guide.
            const auto start = onCircle(twoPi * 0.62f, radius + 2.0f);
            const auto end = start + juce::Point<float>(-16.0f, 14.0f);
            g.setColour(colour.withAlpha(0.5f));
            for (int i = 0; i <= 6; ++i)
            {
                const auto p = start + (end - start) * (static_cast<float>(i) / 6.0f);
                g.fillEllipse(p.x - 1.0f, p.y - 1.0f, 2.0f, 2.0f);
            }
            g.drawEllipse(end.x - 3.5f, end.y - 3.5f, 7.0f, 7.0f, 1.0f);
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, radius + 2.0f, radius + 2.0f, 0.0f, twoPi * 0.08f, twoPi * 0.42f, true);
            g.strokePath(arc, juce::PathStrokeType(1.0f));
            break;
        }
    }
}

// 4ms Quad Pingable LFO-style strip: black plate, white swoosh bands, jacks and a coloured LED.
void drawQuadLfoStrip(juce::Graphics& g, juce::Rectangle<float> strip, juce::Colour led)
{
    juce::Graphics::ScopedSaveState state(g);
    juce::Path shape;
    shape.addRoundedRectangle(strip, 7.0f);
    g.setColour(juce::Colour::fromRGB(6, 6, 7).withAlpha(0.94f));
    g.fillPath(shape);
    g.reduceClipRegion(shape);

    const auto x0 = strip.getX();
    const auto y0 = strip.getY();
    const auto h = strip.getHeight();
    const auto white = juce::Colour::fromRGB(236, 236, 232);
    juce::Path upper;
    upper.startNewSubPath(x0 - 4.0f, y0 + 12.0f);
    upper.lineTo(x0 + 96.0f, y0 + 12.0f);
    upper.cubicTo(x0 + 128.0f, y0 + 12.0f, x0 + 118.0f, y0 + h, x0 + 152.0f, y0 + h + 8.0f);
    juce::Path lower;
    lower.startNewSubPath(x0 - 4.0f, y0 + h - 13.0f);
    lower.lineTo(x0 + 74.0f, y0 + h - 13.0f);
    lower.cubicTo(x0 + 94.0f, y0 + h - 13.0f, x0 + 98.0f, y0 + h - 26.0f, x0 + 104.0f, y0 + h - 40.0f);
    g.setColour(white);
    g.strokePath(upper, juce::PathStrokeType(11.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.strokePath(lower, juce::PathStrokeType(8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto midY = y0 + h * 0.5f - 2.0f;
    for (const auto jackX : { x0 + 28.0f, x0 + 128.0f })
    {
        const auto jackY = jackX < x0 + 100.0f ? midY : y0 + h - 22.0f;
        g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(210, 212, 214), jackX, jackY - 10.0f,
                                               juce::Colour::fromRGB(110, 112, 116), jackX, jackY + 10.0f, false));
        g.fillEllipse(jackX - 10.0f, jackY - 10.0f, 20.0f, 20.0f);
        g.setColour(juce::Colour::fromRGB(60, 62, 66));
        g.drawEllipse(jackX - 7.0f, jackY - 7.0f, 14.0f, 14.0f, 1.2f);
        g.setColour(juce::Colours::black);
        g.fillEllipse(jackX - 4.0f, jackY - 4.0f, 8.0f, 8.0f);
    }

    const juce::Point<float> ledCentre { x0 + 66.0f, midY };
    g.setGradientFill(juce::ColourGradient(led.withAlpha(0.55f), ledCentre.x, ledCentre.y,
                                           led.withAlpha(0.0f), ledCentre.x + 16.0f, ledCentre.y, true));
    g.fillEllipse(ledCentre.x - 16.0f, ledCentre.y - 16.0f, 32.0f, 32.0f);
    g.setColour(led);
    g.fillEllipse(ledCentre.x - 5.5f, ledCentre.y - 5.5f, 11.0f, 11.0f);
    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.fillEllipse(ledCentre.x - 2.5f, ledCentre.y - 3.5f, 3.5f, 3.0f);
}

// Tiny scope showing the sub oscillator shape; fewer cycles for the lower octave.
void drawSubScreen(juce::Graphics& g, juce::Rectangle<float> area, bool square, bool twoOctaves, juce::Colour colour)
{
    colour = screenInk(colour);
    g.setColour(uiSkin == 2 ? juce::Colour::fromRGB(3, 9, 9) : screenBackground());
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(colour.withAlpha(0.12f));
    for (int i = 1; i < 4; ++i)
    {
        const auto x = area.getX() + area.getWidth() * static_cast<float>(i) / 4.0f;
        g.drawVerticalLine(juce::roundToInt(x), area.getY() + 12.0f, area.getBottom() - 2.0f);
    }
    g.setColour(colour.withAlpha(0.8f));
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.drawText(twoOctaves ? "OCT -2" : "OCT -1", area.withHeight(13.0f), juce::Justification::centred);

    const auto wave = area.withTrimmedTop(14.0f).reduced(4.0f, 4.0f);
    const auto cycles = twoOctaves ? 1.0f : 2.0f;
    juce::Path path;
    constexpr int points = 64;
    for (int i = 0; i <= points; ++i)
    {
        const auto t = static_cast<float>(i) / points;
        const auto phase = juce::MathConstants<float>::twoPi * cycles * t;
        const auto value = square ? (std::sin(phase) >= 0.0f ? 1.0f : -1.0f) : std::sin(phase);
        const juce::Point<float> p { wave.getX() + wave.getWidth() * t, wave.getCentreY() - value * wave.getHeight() * 0.42f };
        if (i == 0)
            path.startNewSubPath(p);
        else
            path.lineTo(p);
    }
    g.setColour(colour.withAlpha(0.25f));
    g.strokePath(path, juce::PathStrokeType(3.5f));
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(1.4f));
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);
}

// Black panel with gold signal-flow traces and white silkscreen accents.
void drawTraceFaceplate(juce::Graphics& g, juce::Rectangle<float> area)
{
    if (lightSkin())
        return;
    const auto gold = juce::Colour::fromRGB(196, 160, 92);
    juce::Graphics::ScopedSaveState state(g);
    juce::Path shape;
    shape.addRoundedRectangle(area.withTrimmedTop(36.0f), 9.0f);
    g.reduceClipRegion(shape);
    g.setColour(juce::Colour::fromRGB(8, 8, 9).withAlpha(0.7f));
    g.fillRect(area.withTrimmedTop(36.0f));

    const auto left = area.getX() + 8.0f;
    const auto right = area.getRight() - 8.0f;
    const auto top = area.getY() + 40.0f;
    const auto bottom = area.getBottom() - 8.0f;
    juce::Path traces;
    traces.startNewSubPath(left, top + 10.0f);
    traces.lineTo(left, bottom);
    traces.lineTo(area.getCentreX() - 20.0f, bottom);
    traces.startNewSubPath(right, top + 4.0f);
    traces.lineTo(right, area.getCentreY());
    traces.lineTo(right - 14.0f, area.getCentreY() + 14.0f);
    traces.lineTo(right - 14.0f, bottom);
    traces.startNewSubPath(area.getCentreX() + 20.0f, bottom);
    traces.lineTo(right - 30.0f, bottom);
    g.setColour(gold.withAlpha(0.45f));
    g.strokePath(traces, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered));
    g.setColour(gold.withAlpha(0.8f));
    for (const auto& dot : { juce::Point<float>(left, top + 10.0f), juce::Point<float>(right, top + 4.0f),
                             juce::Point<float>(area.getCentreX() - 20.0f, bottom),
                             juce::Point<float>(area.getCentreX() + 20.0f, bottom) })
        g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(dot));
}

// Function-generator faceplate: blue silkscreen rings and spokes with small orange LEDs.
void drawFunctionGeneratorFaceplate(juce::Graphics& g, juce::Rectangle<float> area)
{
    if (lightSkin())
        return;
    const auto silk = juce::Colour::fromRGB(86, 140, 220);
    const auto body = area.withTrimmedTop(40.0f).reduced(10.0f, 6.0f);
    const auto centre = body.getCentre();
    juce::Graphics::ScopedSaveState state(g);
    juce::Path shape;
    shape.addRoundedRectangle(area.withTrimmedTop(36.0f), 9.0f);
    g.reduceClipRegion(shape);
    g.setColour(silk.withAlpha(0.20f));
    g.drawEllipse(body, 1.0f);
    const auto inner = body.reduced(body.getWidth() * 0.27f, body.getHeight() * 0.27f);
    g.drawEllipse(inner, 1.0f);
    constexpr int spokes = 12;
    for (int spoke = 0; spoke < spokes; ++spoke)
    {
        const auto a = juce::MathConstants<float>::twoPi * (static_cast<float>(spoke) + 0.5f) / spokes;
        const auto direction = juce::Point<float>(std::sin(a), -std::cos(a));
        const auto from = centre + juce::Point<float>(direction.x * inner.getWidth() * 0.5f,
                                                      direction.y * inner.getHeight() * 0.5f);
        const auto to = centre + juce::Point<float>(direction.x * body.getWidth() * 0.5f,
                                                    direction.y * body.getHeight() * 0.5f);
        g.setColour(silk.withAlpha(0.14f));
        g.drawLine(juce::Line<float>(from, to), 1.0f);
        const auto ledPoint = centre + juce::Point<float>(direction.x * inner.getWidth() * 0.5f,
                                                          direction.y * inner.getHeight() * 0.5f);
        g.setColour(amber.withAlpha(0.22f));
        g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(ledPoint));
        g.setColour(amber.withAlpha(0.75f));
        g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(ledPoint));
    }
}

void fillLightScreen(juce::Graphics& g, juce::Rectangle<float> area, float corner)
{
    g.setColour(screenBackground());
    g.fillRoundedRectangle(area, corner);
    g.setColour(uiSkin == 1 ? border : juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(area.reduced(0.5f), corner, uiSkin == 0 ? 1.6f : 1.0f);
}

// Instrument screen with a faint grid; returns the inner plotting area.
juce::Rectangle<float> drawScreen(juce::Graphics& g, juce::Rectangle<float> screen, juce::Colour accent)
{
    const auto ink = screenInk(accent);
    g.setColour(screenBackground());
    g.fillRoundedRectangle(screen, 4.0f);
    if (uiSkin == 0)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.07f), screen.getX(), screen.getY(),
                                               juce::Colours::white.withAlpha(0.0f), screen.getX(),
                                               screen.getCentreY(), false));
        g.fillRoundedRectangle(screen, 4.0f);
    }
    g.setColour(ink.withAlpha(uiSkin == 1 ? 0.08f : 0.10f));
    for (int line = 1; line < 8; ++line)
    {
        const auto x = screen.getX() + screen.getWidth() * static_cast<float>(line) / 8.0f;
        g.drawVerticalLine(static_cast<int>(x), screen.getY() + 2.0f, screen.getBottom() - 2.0f);
    }
    for (int line = 1; line < 4; ++line)
    {
        const auto y = screen.getY() + screen.getHeight() * static_cast<float>(line) / 4.0f;
        g.drawHorizontalLine(static_cast<int>(y), screen.getX() + 2.0f, screen.getRight() - 2.0f);
    }
    g.setColour(uiSkin == 1 ? border : juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(screen.reduced(0.5f), 4.0f, uiSkin == 0 ? 1.6f : 1.0f);
    return screen.reduced(6.0f, 5.0f);
}

void strokeScreenPath(juce::Graphics& g, const juce::Path& path, juce::Colour accent, float width)
{
    g.setColour(screenInk(accent).withAlpha(uiSkin == 1 ? 1.0f : 0.25f));
    if (uiSkin != 1)
        g.strokePath(path, juce::PathStrokeType(width * 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(screenInk(accent));
    g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// Live response curve of a 12 dB state-variable filter with cutoff marker and resonance peak.
void drawFilterScreen(juce::Graphics& g, juce::Rectangle<float> screen, int type, float cutoff, float resonance,
                      juce::Colour accent)
{
    const auto plot = drawScreen(g, screen, accent);
    const auto ink = screenInk(accent);
    const bool active = type != 3;
    const auto q = juce::jmax(0.1f, resonance);
    const auto dbToY = [&plot](float db) { return juce::jmap(db, 24.0f, -36.0f, plot.getY(), plot.getBottom()); };
    juce::Path curve;
    float peakDb = -100.0f;
    juce::Point<float> peak;
    for (int step = 0; step <= 160; ++step)
    {
        const auto t = static_cast<float>(step) / 160.0f;
        const auto frequency = 20.0f * std::pow(1000.0f, t);
        const auto w = frequency / juce::jmax(1.0f, cutoff);
        const auto denominator = std::sqrt((1.0f - w * w) * (1.0f - w * w) + (w / q) * (w / q));
        float magnitude = 1.0f;
        if (type == 0)
            magnitude = 1.0f / denominator;
        else if (type == 1)
            magnitude = (w / q) / denominator;
        else if (type == 2)
            magnitude = w * w / denominator;
        const auto db = juce::jlimit(-36.0f, 24.0f, 20.0f * std::log10(juce::jmax(1.0e-4f, magnitude)));
        const juce::Point<float> p { plot.getX() + t * plot.getWidth(), dbToY(db) };
        if (db > peakDb)
        {
            peakDb = db;
            peak = p;
        }
        if (step == 0)
            curve.startNewSubPath(p);
        else
            curve.lineTo(p);
    }
    g.setColour(ink.withAlpha(0.22f));
    const float dashes[] { 3.0f, 3.0f };
    g.drawDashedLine({ plot.getX(), dbToY(0.0f), plot.getRight(), dbToY(0.0f) }, dashes, 2, 1.0f);
    auto fill = curve;
    fill.lineTo(plot.getRight(), plot.getBottom());
    fill.lineTo(plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(ink.withAlpha(active ? 0.22f : 0.06f), plot.getX(), plot.getY(),
                                           ink.withAlpha(0.0f), plot.getX(), plot.getBottom(), false));
    g.fillPath(fill);
    strokeScreenPath(g, curve, active ? accent : muted, 1.7f);
    if (active)
    {
        const auto cutoffT = std::log(juce::jlimit(20.0f, 20000.0f, cutoff) / 20.0f) / std::log(1000.0f);
        const auto cutoffX = plot.getX() + cutoffT * plot.getWidth();
        g.setColour(ink.withAlpha(0.35f));
        g.drawVerticalLine(juce::roundToInt(cutoffX), plot.getY(), plot.getBottom());
        if (peakDb > 1.0f)
        {
            g.setColour(ink);
            g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(peak));
        }
    }
    static const juce::StringArray names { "LP 12", "BP 12", "HP 12", "BYPASS" };
    g.setColour(ink.withAlpha(0.8f));
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.drawText(names[juce::jlimit(0, 3, type)], plot.withHeight(12.0f), juce::Justification::topRight);
    const auto hz = cutoff >= 1000.0f ? juce::String(cutoff / 1000.0f, 2) + " kHz"
                                      : juce::String(juce::roundToInt(cutoff)) + " Hz";
    g.drawText(hz + "  Q " + juce::String(resonance, 2), plot.withTrimmedTop(plot.getHeight() - 12.0f),
               juce::Justification::bottomLeft);
}

// ADSR outline drawn on an instrument screen; times are shown proportionally.
void drawEnvelopeScreen(juce::Graphics& g, juce::Rectangle<float> screen, float attack, float decay,
                        float sustain, float release, juce::Colour accent)
{
    const auto plot = drawScreen(g, screen, accent);
    const auto shape = [](float seconds) { return 0.08f + std::sqrt(juce::jlimit(0.0f, 10.0f, seconds) / 10.0f); };
    const auto a = shape(attack), d = shape(decay), r = shape(release);
    const auto hold = 0.45f;
    const auto total = a + d + hold + r;
    const auto x = [&plot, total](float units) { return plot.getX() + plot.getWidth() * units / total; };
    const auto top = plot.getY() + 2.0f, bottom = plot.getBottom();
    const auto sustainY = juce::jmap(juce::jlimit(0.0f, 1.0f, sustain), bottom, top);
    juce::Path path;
    path.startNewSubPath(plot.getX(), bottom);
    path.quadraticTo(x(a * 0.35f), top + (bottom - top) * 0.15f, x(a), top);
    path.quadraticTo(x(a + d * 0.25f), sustainY, x(a + d), sustainY);
    path.lineTo(x(a + d + hold), sustainY);
    path.quadraticTo(x(a + d + hold + r * 0.2f), bottom, x(total), bottom);
    auto fill = path;
    fill.closeSubPath();
    g.setColour(screenInk(accent).withAlpha(0.14f));
    g.fillPath(fill);
    strokeScreenPath(g, path, accent, 1.7f);
    g.setColour(screenInk(accent));
    const juce::Point<float> points[] { { x(a), top }, { x(a + d), sustainY }, { x(a + d + hold), sustainY } };
    for (const auto& point : points)
        g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(point));
}

// A few cycles of the main LFO scaled by depth.
void drawLfoScreen(juce::Graphics& g, juce::Rectangle<float> screen, float rate, float depth, juce::Colour accent)
{
    const auto plot = drawScreen(g, screen, accent);
    const auto cycles = juce::jlimit(1.0f, 6.0f, 1.0f + std::log2(1.0f + juce::jmax(0.0f, rate)));
    const auto amplitude = 0.12f + 0.85f * juce::jlimit(0.0f, 1.0f, depth);
    juce::Path path;
    for (int i = 0; i <= 120; ++i)
    {
        const auto t = static_cast<float>(i) / 120.0f;
        const auto value = std::sin(juce::MathConstants<float>::twoPi * cycles * t) * amplitude;
        const juce::Point<float> p { plot.getX() + t * plot.getWidth(),
                                     plot.getCentreY() - value * plot.getHeight() * 0.46f };
        if (i == 0)
            path.startNewSubPath(p);
        else
            path.lineTo(p);
    }
    strokeScreenPath(g, path, accent, 1.7f);
    g.setColour(screenInk(accent).withAlpha(0.8f));
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.drawText(juce::String(rate, 2) + " Hz", plot.withHeight(12.0f), juce::Justification::topRight);
}
}

namespace
{
// Light-skin knob: E = white satin cap with a coloured arc, C = solid coloured cap with a white pointer.
void drawLightKnob(juce::Graphics& g, float cx, float cy, float radius, float angle, float startAngle,
                   float endAngle, bool bipolar, juce::Colour accent, float alpha)
{
    const auto trackRadius = radius - 2.5f;
    const auto trackWidth = juce::jlimit(2.0f, 4.0f, radius * 0.10f);
    juce::Path track;
    track.addCentredArc(cx, cy, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour((uiSkin == 0 ? juce::Colour::fromRGB(168, 173, 178) : juce::Colour::fromRGB(214, 217, 221))
                    .withMultipliedAlpha(alpha));
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const auto arcStart = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - arcStart) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc(cx, cy, trackRadius, trackRadius, 0.0f,
                            juce::jmin(arcStart, angle), juce::jmax(arcStart, angle), true);
        g.setColour(accent);
        g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    const auto capRadius = juce::jmax(1.0f, trackRadius - trackWidth - 3.5f);
    const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre({ cx, cy });
    g.setColour(juce::Colours::black.withAlpha(0.20f * alpha));
    g.fillEllipse(cap.translated(0.0f, capRadius * 0.10f + 1.0f).expanded(1.0f));
    const auto top = uiSkin == 0 ? juce::Colour::fromRGB(252, 252, 251) : accent.brighter(0.25f);
    const auto bottom = uiSkin == 0 ? juce::Colour::fromRGB(204, 207, 211) : accent.darker(0.25f);
    g.setGradientFill(juce::ColourGradient(top.withMultipliedAlpha(alpha), cx - capRadius * 0.4f,
                                           cy - capRadius * 0.7f, bottom.withMultipliedAlpha(alpha),
                                           cx + capRadius * 0.5f, cy + capRadius, true));
    g.fillEllipse(cap);
    g.setColour((uiSkin == 0 ? juce::Colour::fromRGB(150, 154, 160) : accent.darker(0.5f)).withMultipliedAlpha(alpha));
    g.drawEllipse(cap, 0.9f);
    if (uiSkin == 0)
    {
        g.setColour(juce::Colour::fromRGB(150, 154, 160).withAlpha(0.35f * alpha));
        g.drawEllipse(cap.reduced(capRadius * 0.22f), 0.8f);
    }
    const auto inner = capRadius * (uiSkin == 0 ? 0.30f : 0.15f);
    const auto outer = capRadius * 0.84f;
    juce::Path pointer;
    pointer.startNewSubPath(cx + std::sin(angle) * inner, cy - std::cos(angle) * inner);
    pointer.lineTo(cx + std::sin(angle) * outer, cy - std::cos(angle) * outer);
    g.setColour((uiSkin == 0 ? juce::Colour::fromRGB(44, 48, 54) : juce::Colours::white).withMultipliedAlpha(alpha));
    g.strokePath(pointer, juce::PathStrokeType(juce::jlimit(1.6f, 2.8f, capRadius * 0.10f),
                                               juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

CORESynthAudioProcessorEditor::SynthLookAndFeel::SynthLookAndFeel()
{
    refreshColours();
}

void CORESynthAudioProcessorEditor::SynthLookAndFeel::refreshColours()
{
    const auto menu = lightSkin() ? juce::Colour::fromRGB(250, 250, 249) : juce::Colour::fromRGB(16, 20, 29);
    const auto field = lightSkin() ? juce::Colours::white : juce::Colour::fromRGB(10, 13, 20);
    setColour(juce::PopupMenu::backgroundColourId, menu);
    setColour(juce::PopupMenu::textColourId, foreground);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, (lightSkin() ? blue : mint).withAlpha(0.22f));
    setColour(juce::PopupMenu::highlightedTextColourId, lightSkin() ? foreground : juce::Colours::white);
    setColour(juce::TooltipWindow::backgroundColourId, menu);
    setColour(juce::TooltipWindow::textColourId, foreground);
    setColour(juce::TooltipWindow::outlineColourId, lightSkin() ? border : mint.withAlpha(0.4f));
    setColour(juce::TextEditor::backgroundColourId, field);
    setColour(juce::TextEditor::textColourId, foreground);
    setColour(juce::TextEditor::outlineColourId, border);
    setColour(juce::TextEditor::focusedOutlineColourId, lightSkin() ? blue : mint);
    setColour(juce::ListBox::backgroundColourId, field);
    setColour(juce::ScrollBar::thumbColourId, (lightSkin() ? muted : mint).withAlpha(0.45f));
    setColour(juce::AlertWindow::backgroundColourId, menu);
    setColour(juce::AlertWindow::textColourId, foreground);
    setColour(juce::AlertWindow::outlineColourId, lightSkin() ? border : mint.withAlpha(0.4f));
}

void CORESynthAudioProcessorEditor::SynthLookAndFeel::drawRotarySlider(
    juce::Graphics& g, int x, int y, int width, int height, float position,
    float startAngle, float endAngle, juce::Slider& slider)
{
    const auto size = juce::jmax(0.0f, juce::jmin(static_cast<float>(width), static_cast<float>(height)) - 4.0f);
    const auto cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
    const auto cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    const auto radius = size * 0.5f;
    if (radius < 5.0f)
        return;
    const auto alpha = slider.isEnabled() ? 1.0f : 0.35f;
    const bool active = slider.isMouseOverOrDragging() && slider.isEnabled();
    auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId).withMultipliedAlpha(alpha);
    if (active)
        accent = accent.brighter(0.25f);
    const auto angle = startAngle + position * (endAngle - startAngle);

    if (lightSkin())
    {
        drawLightKnob(g, cx, cy, radius, angle, startAngle, endAngle,
                      slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0, accent, alpha);
        if (slider.hasKeyboardFocus(true))
        {
            g.setColour(foreground.withAlpha(0.6f));
            g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre({ cx, cy }), 1.0f);
        }
        return;
    }

    if (const int hardwareStyle = static_cast<int>(slider.getProperties().getWithDefault("knobStyle", 0));
        hardwareStyle > 0)
    {
        drawHardwareKnob(g, cx, cy, radius, angle, startAngle, endAngle,
                         slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0, accent, alpha, hardwareStyle);
        if (slider.hasKeyboardFocus(true))
        {
            g.setColour(foreground.withAlpha(0.8f));
            g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre({ cx, cy }), 1.0f);
        }
        return;
    }

    const auto trackRadius = radius - 3.0f;
    const auto trackWidth = juce::jlimit(2.0f, 4.0f, radius * 0.11f);
    juce::Path track;
    track.addCentredArc(cx, cy, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(juce::Colour::fromRGB(5, 7, 11).withMultipliedAlpha(alpha));
    g.strokePath(track, juce::PathStrokeType(trackWidth + 2.0f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
    g.setColour(juce::Colour::fromRGB(36, 42, 56).withMultipliedAlpha(alpha));
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto arcStart = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - arcStart) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc(cx, cy, trackRadius, trackRadius, 0.0f,
                            juce::jmin(arcStart, angle), juce::jmax(arcStart, angle), true);
        glowStroke(g, value, accent, trackWidth);
    }

    const auto capRadius = juce::jmax(1.0f, trackRadius - trackWidth - 4.0f);
    const auto cap = juce::Rectangle<float>(cx - capRadius, cy - capRadius, capRadius * 2.0f, capRadius * 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.55f * alpha));
    g.fillEllipse(cap.translated(0.0f, 2.0f).expanded(1.5f));
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(84, 92, 110).withMultipliedAlpha(alpha),
                                            cx - capRadius * 0.35f, cy - capRadius * 0.55f,
                                            juce::Colour::fromRGB(18, 21, 29).withMultipliedAlpha(alpha),
                                            cx + capRadius * 0.7f, cy + capRadius * 0.95f, true));
    g.fillEllipse(cap);
    g.setColour(juce::Colours::black.withAlpha(0.7f * alpha));
    g.drawEllipse(cap, 1.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.22f * alpha), cx, cap.getY(),
                                            juce::Colours::white.withAlpha(0.0f), cx, cap.getCentreY(), false));
    g.drawEllipse(cap.reduced(1.2f), 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.25f * alpha));
    g.drawEllipse(cap.reduced(capRadius * 0.28f), 1.0f);

    const auto inner = capRadius * 0.22f;
    const auto outer = capRadius * 0.86f;
    juce::Path pointer;
    pointer.startNewSubPath(cx + std::sin(angle) * inner, cy - std::cos(angle) * inner);
    pointer.lineTo(cx + std::sin(angle) * outer, cy - std::cos(angle) * outer);
    glowStroke(g, pointer, accent.interpolatedWith(juce::Colours::white, 0.35f),
               juce::jlimit(1.6f, 2.6f, capRadius * 0.09f));

    const auto tip = juce::Point<float>(cx + std::sin(angle) * trackRadius, cy - std::cos(angle) * trackRadius);
    g.setColour(accent.withMultipliedAlpha(0.25f));
    g.fillEllipse(juce::Rectangle<float>(trackWidth * 3.2f, trackWidth * 3.2f).withCentre(tip));
    g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
    g.fillEllipse(juce::Rectangle<float>(trackWidth * 1.3f, trackWidth * 1.3f).withCentre(tip));

    if (slider.hasKeyboardFocus(true))
    {
        g.setColour(foreground.withAlpha(0.8f));
        g.drawEllipse(cap.expanded(2.5f), 1.0f);
    }
}

void CORESynthAudioProcessorEditor::SynthLookAndFeel::drawButtonBackground(
    juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
    bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const auto alpha = button.isEnabled() ? 1.0f : 0.45f;
    const auto radius = juce::jmin(7.0f, bounds.getHeight() * 0.5f);
    const bool on = button.getToggleState();
    const auto accent = button.findColour(juce::TextButton::textColourOnId).withMultipliedAlpha(alpha);

    if (on)
    {
        g.setColour(accent.withAlpha(0.10f * alpha));
        g.fillRoundedRectangle(bounds.expanded(1.0f), radius + 1.0f);
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.34f * alpha), bounds.getX(), bounds.getY(),
                                               accent.withAlpha(0.10f * alpha), bounds.getX(), bounds.getBottom(), false));
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(accent.withAlpha(0.75f * alpha));
        g.drawRoundedRectangle(bounds, radius, 1.0f);
        juce::Path line;
        line.startNewSubPath(bounds.getX() + radius, bounds.getBottom() - 1.0f);
        line.lineTo(bounds.getRight() - radius, bounds.getBottom() - 1.0f);
        glowStroke(g, line, accent, 1.5f);
    }
    else if (lightSkin())
    {
        auto base = uiSkin == 0 ? juce::Colour::fromRGB(236, 238, 240) : juce::Colours::white;
        if (highlighted && button.isEnabled())
            base = base.darker(0.04f);
        if (down)
            base = base.darker(0.10f);
        g.setGradientFill(juce::ColourGradient(base.withMultipliedAlpha(alpha), bounds.getX(), bounds.getY(),
                                               base.darker(uiSkin == 0 ? 0.10f : 0.03f).withMultipliedAlpha(alpha),
                                               bounds.getX(), bounds.getBottom(), false));
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(border.withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(bounds, radius, 1.0f);
    }
    else
    {
        auto base = juce::Colour::fromRGB(30, 35, 47).withMultipliedAlpha(alpha);
        if (backgroundColour.getAlpha() > 0 && backgroundColour != panel)
            base = base.interpolatedWith(backgroundColour, 0.35f);
        if (highlighted && button.isEnabled())
            base = base.brighter(0.18f);
        g.setGradientFill(juce::ColourGradient(down ? base.darker(0.3f) : base.brighter(0.08f),
                                               bounds.getX(), bounds.getY(),
                                               down ? base.darker(0.1f) : base.darker(0.35f),
                                               bounds.getX(), bounds.getBottom(), false));
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(juce::Colours::white.withAlpha((highlighted ? 0.16f : 0.08f) * alpha));
        g.drawRoundedRectangle(bounds, radius, 1.0f);
    }
    if (button.hasKeyboardFocus(true))
    {
        g.setColour(foreground.withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.expanded(0.5f), radius, 1.2f);
    }
}

juce::Font CORESynthAudioProcessorEditor::SynthLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return juce::Font(juce::FontOptions(juce::jmin(13.0f, static_cast<float>(buttonHeight) * 0.5f),
                                        juce::Font::bold)).withExtraKerningFactor(0.07f);
}

void CORESynthAudioProcessorEditor::SynthLookAndFeel::drawComboBox(
    juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f,
                                              static_cast<float>(height) - 1.0f);
    const bool enabled = box.isEnabled();
    const bool hot = enabled && (box.isMouseOver(true) || box.isPopupActive());
    if (lightSkin())
    {
        const auto top = uiSkin == 0 ? juce::Colour::fromRGB(250, 250, 250) : juce::Colours::white;
        g.setGradientFill(juce::ColourGradient(top, 0.0f, area.getY(), top.darker(uiSkin == 0 ? 0.07f : 0.02f), 0.0f,
                                               area.getBottom(), false));
        g.fillRoundedRectangle(area, 5.0f);
        g.setColour(enabled && (hot || box.hasKeyboardFocus(true)) ? blue : border);
        g.drawRoundedRectangle(area, 5.0f, 1.0f);
        juce::Path arrow;
        arrow.startNewSubPath(static_cast<float>(width - 18), static_cast<float>(height) * 0.42f);
        arrow.lineTo(static_cast<float>(width - 14), static_cast<float>(height) * 0.58f);
        arrow.lineTo(static_cast<float>(width - 10), static_cast<float>(height) * 0.42f);
        g.setColour(enabled ? foreground : muted.withAlpha(0.5f));
        g.strokePath(arrow, juce::PathStrokeType(1.5f));
        return;
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(9, 12, 18), 0.0f, area.getY(),
                                            juce::Colour::fromRGB(19, 23, 32), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(enabled ? (hot || box.hasKeyboardFocus(true) ? mint.withAlpha(0.6f)
                                                             : juce::Colours::white.withAlpha(0.10f))
                        : border.withAlpha(0.45f));
    g.drawRoundedRectangle(area, 6.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.drawVerticalLine(width - 28, area.getY() + 5.0f, area.getBottom() - 5.0f);
    juce::Path arrow;
    arrow.startNewSubPath(static_cast<float>(width - 18), static_cast<float>(height) * 0.42f);
    arrow.lineTo(static_cast<float>(width - 14), static_cast<float>(height) * 0.58f);
    arrow.lineTo(static_cast<float>(width - 10), static_cast<float>(height) * 0.42f);
    if (enabled)
        glowStroke(g, arrow, mint, 1.5f);
    else
    {
        g.setColour(muted.withAlpha(0.35f));
        g.strokePath(arrow, juce::PathStrokeType(1.5f));
    }
}

juce::Font CORESynthAudioProcessorEditor::SynthLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return juce::Font(juce::FontOptions(13.0f));
}

CORESynthAudioProcessorEditor::LogoButton::LogoButton()
    : juce::Button("CORE//SYNTH")
{
    setComponentID("about");
    setTooltip("Par CORE//SYNTH");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void CORESynthAudioProcessorEditor::LogoButton::paintButton(juce::Graphics& g,
                                                            bool isMouseOver, bool isButtonDown)
{
    const bool hot = isMouseOver || isButtonDown;
    const auto font = juce::Font(juce::FontOptions(26.0f, juce::Font::bold)).withExtraKerningFactor(0.04f);
    juce::AttributedString text;
    text.append("CORE", font, hot ? juce::Colours::white : foreground);
    text.append("//", font, hot ? mint.brighter(0.3f) : mint);
    text.append("SYNTH", font, hot ? juce::Colours::white : foreground);
    text.setJustification(juce::Justification::centredLeft);
    juce::TextLayout layout;
    layout.createLayout(text, static_cast<float>(getWidth()));
    const auto bounds = getLocalBounds().toFloat();
    if (hot)
    {
        g.setColour(mint.withAlpha(0.08f));
        g.fillRoundedRectangle(bounds.withWidth(juce::jmin(bounds.getWidth(), layout.getWidth() + 14.0f))
                                     .translated(-7.0f, 0.0f), 8.0f);
    }
    layout.draw(g, bounds);
}

CORESynthAudioProcessorEditor::MasterMeter::MasterMeter(CORESynthAudioProcessor& p)
    : processor(p)
{
    setComponentID("master_output_meter");
    setName("Master output level");
    startTimerHz(30);
}

void CORESynthAudioProcessorEditor::MasterMeter::timerCallback()
{
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto incomingPeak = processor.consumeOutputPeak(channel);
        peaks[channel] = juce::jmax(incomingPeak, peaks[channel] * 0.84f);
    }
    const auto error = processor.getStateError();
    if (error != lastStateError)
    {
        lastStateError = error;
        if (auto* parent = getParentComponent())
            parent->repaint();
    }
    repaint();
}

void CORESynthAudioProcessorEditor::MasterMeter::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour::fromRGB(5, 7, 11));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    constexpr int segmentCount = 12;
    constexpr float segmentGap = 1.5f;
    const float columnWidth = (bounds.getWidth() - 7.0f) * 0.5f;
    const float segmentHeight = (bounds.getHeight() - 6.0f
                                 - segmentGap * static_cast<float>(segmentCount - 1))
                                / static_cast<float>(segmentCount);
    const auto hot = juce::Colour::fromRGB(255, 76, 96);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto decibels = juce::Decibels::gainToDecibels(peaks[channel], -60.0f);
        const auto activeSegments = juce::jlimit(0, segmentCount,
            juce::roundToInt((decibels + 60.0f) / 60.0f * static_cast<float>(segmentCount)));
        const auto x = bounds.getX() + 2.0f + static_cast<float>(channel) * (columnWidth + 3.0f);
        for (int segment = 0; segment < segmentCount; ++segment)
        {
            const auto y = bounds.getBottom() - 3.0f
                         - static_cast<float>(segment + 1) * segmentHeight
                         - static_cast<float>(segment) * segmentGap;
            const auto area = juce::Rectangle<float>(x, y, columnWidth, segmentHeight);
            const auto level = static_cast<float>(segment) / static_cast<float>(segmentCount - 1);
            const auto colour = segment >= 10 ? hot
                              : segment >= 8 ? amber
                              : mint.interpolatedWith(blue, 1.0f - level * 1.25f);
            if (segment >= activeSegments)
            {
                g.setColour(colour.withAlpha(0.10f));
                g.fillRoundedRectangle(area, 1.0f);
                continue;
            }
            g.setColour(colour.withAlpha(0.25f));
            g.fillRoundedRectangle(area.expanded(1.0f), 1.5f);
            g.setColour(colour);
            g.fillRoundedRectangle(area, 1.0f);
        }
    }
}

CORESynthAudioProcessorEditor::WaveDisplay::WaveDisplay(juce::ComboBox& engineChoice,
                                                        juce::ComboBox& waveChoice,
                                                        juce::Slider& pulseWidthControl,
                                                        juce::Button* wavetableControl,
                                                        juce::Slider* positionControl,
                                                        const core::wavetable::Bank& wavetableBank,
                                                        CORESynthAudioProcessor& p, int index,
                                                        juce::Button* sampleControl,
                                                        juce::Slider* samplePositionControl,
                                                        juce::Button* granularControl,
                                                        juce::Slider* grainPositionControl)
    : engine(engineChoice), waveform(waveChoice), pulseWidth(pulseWidthControl),
      wavetable(wavetableControl), position(positionControl), bank(wavetableBank),
      processor(p), oscillatorIndex(index), sample(sampleControl), samplePosition(samplePositionControl),
      granular(granularControl), grainPosition(grainPositionControl)
{
    engine.addListener(this);
    waveform.addListener(this);
    pulseWidth.addListener(this);
    if (wavetable != nullptr)
        wavetable->addListener(this);
    if (position != nullptr)
        position->addListener(this);
    if (sample != nullptr)
        sample->addListener(this);
    if (granular != nullptr)
        granular->addListener(this);
    if (grainPosition != nullptr)
        grainPosition->addListener(this);
    if (samplePosition != nullptr)
        samplePosition->addListener(this);
    setInterceptsMouseClicks(sample != nullptr, false);
    setName("Oscillator waveform model, 440 Hz at 44.1 kHz");
    if (sample != nullptr)
        startTimerHz(5);
}

CORESynthAudioProcessorEditor::WaveDisplay::~WaveDisplay()
{
    engine.removeListener(this);
    waveform.removeListener(this);
    pulseWidth.removeListener(this);
    if (wavetable != nullptr)
        wavetable->removeListener(this);
    if (position != nullptr)
        position->removeListener(this);
    if (sample != nullptr)
        sample->removeListener(this);
    if (granular != nullptr)
        granular->removeListener(this);
    if (grainPosition != nullptr)
        grainPosition->removeListener(this);
    if (samplePosition != nullptr)
        samplePosition->removeListener(this);
}

void CORESynthAudioProcessorEditor::WaveDisplay::comboBoxChanged(juce::ComboBox*)
{
    repaint();
}

void CORESynthAudioProcessorEditor::WaveDisplay::sliderValueChanged(juce::Slider*)
{
    repaint();
}

void CORESynthAudioProcessorEditor::WaveDisplay::buttonClicked(juce::Button*)
{
    repaint();
}

void CORESynthAudioProcessorEditor::WaveDisplay::timerCallback()
{
    if (isShowing() && sample != nullptr && sample->getToggleState())
    {
        refreshSamplePreview();
        repaint();
    }
}

void CORESynthAudioProcessorEditor::WaveDisplay::refreshSamplePreview()
{
    restoringSample = processor.isStateRestorePending();
    previewError = processor.getSampleError(oscillatorIndex);
    if (previewError == "No sample loaded" || previewError == processor.getStateError())
        previewError.clear();
    auto current = processor.getSampleForDisplay(oscillatorIndex);
    if (current == previewSample)
        return;
    previewSample = std::move(current);
    previewPeaks.clear();
    if (previewSample == nullptr)
        return;
    constexpr std::size_t bins = 240;
    previewPeaks.reserve(bins);
    const auto frames = previewSample->numFrames();
    for (std::size_t bin = 0; bin < bins; ++bin)
    {
        const auto first = bin * frames / bins;
        const auto last = juce::jmax(first + 1, (bin + 1) * frames / bins);
        float low = 0.0f, high = 0.0f;
        for (auto frame = first; frame < juce::jmin(last, frames); ++frame)
            for (int channel = 0; channel < previewSample->numChannels(); ++channel)
            {
                const auto value = previewSample->channelData(channel)[frame];
                low = juce::jmin(low, value);
                high = juce::jmax(high, value);
            }
        previewPeaks.emplace_back(low, high);
    }
}

bool CORESynthAudioProcessorEditor::WaveDisplay::isInterestedInFileDrag(const juce::StringArray& files)
{
    return sample != nullptr && files.size() == 1
        && juce::File(files[0]).hasFileExtension("wav");
}

void CORESynthAudioProcessorEditor::WaveDisplay::filesDropped(const juce::StringArray& files, int, int)
{
    if (isInterestedInFileDrag(files))
        loadFile(juce::File(files[0]));
}

void CORESynthAudioProcessorEditor::WaveDisplay::mouseUp(const juce::MouseEvent&)
{
    if (sample == nullptr)
        return;
    fileChooser = std::make_unique<juce::FileChooser>("Choose a WAV sample", juce::File(), "*.wav");
    juce::Component::SafePointer<WaveDisplay> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult() != juce::File())
            safeThis->loadFile(chooser.getResult());
    });
}

void CORESynthAudioProcessorEditor::WaveDisplay::loadFile(const juce::File& file)
{
    const auto result = processor.loadSample(oscillatorIndex, file);
    if (result.failed())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                               "Sample loading failed", result.getErrorMessage(), "OK", this);
        return;
    }
    if (sample != nullptr)
        sample->setToggleState(true, juce::sendNotificationSync);
    refreshSamplePreview();
    repaint();
}

void CORESynthAudioProcessorEditor::WaveDisplay::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto ink = lightSkin() ? screenInk(mint) : mint;
    if (lightSkin())
        fillLightScreen(g, area, 6.0f);
    else
    {
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(4, 8, 13), 0.0f, area.getY(),
                                            juce::Colour::fromRGB(10, 18, 26), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 6.0f);
    g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.07f), area.getCentreX(), area.getCentreY(),
                                            ink.withAlpha(0.0f), area.getX(), area.getY(), true));
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(area.reduced(0.5f), 6.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawRoundedRectangle(area.reduced(1.5f), 5.0f, 1.0f);
    }

    const int engineIndex = juce::jlimit(0, 5, engine.getSelectedId() - 1);
    const int typeIndex = juce::jlimit(0, 3, waveform.getSelectedId() - 1);
    const juce::StringArray waveNames { "SINE", "SAW", "SQUARE", "TRIANGLE" };
    juce::String title;
    const bool showSample = sample != nullptr && sample->getToggleState();
    const bool showWavetable = !showSample && wavetable != nullptr && wavetable->getToggleState();
    const bool showGranular = showSample && granular != nullptr && granular->getToggleState();
    const bool granularError = showGranular && processor.hasGranularPreparationError();
    if (showSample)
        title = granularError ? "GRANULAR ERROR"
              : restoringSample ? "RESTORING SAMPLE..."
              : previewError.isNotEmpty() ? "SAMPLE ERROR"
              : previewSample != nullptr ? (showGranular ? "GRANULAR / WAV" : "SAMPLE / WAV")
                                         : (showGranular ? "GRANULAR / NO SAMPLE" : "DROP WAV OR CLICK TO LOAD");
    else if (showWavetable)
        title = "WAVETABLE / SINE - SAW";
    else switch (engineIndex)
    {
        case 1: title = "HARMONIC / 3 PARTIALS"; break;
        case 2: title = "EXPERIMENTAL / TEXTURE A / " + waveNames[typeIndex]; break;
        case 3: title = "EXPERIMENTAL / TEXTURE B"; break;
        default: title = "ANALOG / " + waveNames[typeIndex]; break;
    }
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.08f));
    g.setColour(ink.withAlpha(0.9f));
    g.drawText(title, 9, 3, getWidth() - 18, 15, juce::Justification::centredLeft);

    const auto plot = area.withTrimmedTop(21.0f).reduced(8.0f, 4.0f);
    g.setColour(ink.withAlpha(0.07f));
    for (int i = 0; i <= 8; ++i)
    {
        const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i) / 8.0f;
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
    }
    for (int i = 0; i <= 4; ++i)
    {
        const auto y = plot.getY() + plot.getHeight() * static_cast<float>(i) / 4.0f;
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
    }
    g.setColour(ink.withAlpha(0.16f));
    g.drawHorizontalLine(juce::roundToInt(plot.getCentreY()), plot.getX(), plot.getRight());

    if (showSample)
    {
        if (granularError)
        {
            g.setColour(amber);
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.drawFittedText("Unsupported output sample rate (8–384 kHz) or not prepared",
                             plot.toNearestInt(), juce::Justification::centred, 2);
            return;
        }
        if (previewError.isNotEmpty() && !restoringSample)
        {
            g.setColour(amber);
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.drawFittedText(previewError, plot.toNearestInt(), juce::Justification::centred, 2);
            return;
        }
        if (!previewPeaks.empty())
        {
            g.setColour(ink);
            for (std::size_t i = 0; i < previewPeaks.size(); ++i)
            {
                const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i)
                               / static_cast<float>(previewPeaks.size() - 1);
                const auto peak = previewPeaks[i];
                const auto top = plot.getCentreY() - juce::jlimit(-1.0f, 1.0f, peak.second) * plot.getHeight() * 0.46f;
                const auto bottom = plot.getCentreY() - juce::jlimit(-1.0f, 1.0f, peak.first) * plot.getHeight() * 0.46f;
                g.drawVerticalLine(juce::roundToInt(x), top, juce::jmax(top + 1.0f, bottom));
            }
            auto* startPosition = showGranular ? grainPosition : samplePosition;
            if (startPosition != nullptr)
            {
                const auto x = plot.getX() + plot.getWidth() * static_cast<float>(startPosition->getValue());
                g.setColour(amber);
                g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
            }
        }
        return;
    }

    if (showWavetable && position != nullptr)
    {
        const auto drawFrame = [this, &g, &plot](float tablePosition, float offset, juce::Colour colour)
        {
            juce::Path frame;
            constexpr int points = 160;
            for (int i = 0; i <= points; ++i)
            {
                const auto t = static_cast<float>(i) / static_cast<float>(points);
                const auto x = plot.getX() + 10.0f + t * (plot.getWidth() - 20.0f) + offset;
                const auto y = plot.getCentreY() - offset * 0.35f
                    - bank.sample(t, tablePosition, previewIncrement) * plot.getHeight() * 0.36f;
                if (i == 0) frame.startNewSubPath(x, y);
                else frame.lineTo(x, y);
            }
            g.setColour(colour);
            g.strokePath(frame, juce::PathStrokeType(1.0f));
        };
        for (int i = 0; i < 5; ++i)
            drawFrame(static_cast<float>(i) / 4.0f, static_cast<float>(i - 2) * 3.0f,
                      violet.interpolatedWith(ink, static_cast<float>(i) / 4.0f).withAlpha(0.28f));
        drawFrame(static_cast<float>(position->getValue()), 0.0f, ink.withAlpha(0.25f));
        drawFrame(static_cast<float>(position->getValue()), 0.0f, ink);
        return;
    }

    juce::Path wave;
    constexpr int points = 256;
    for (int i = 0; i <= points; ++i)
    {
        const auto t = static_cast<float>(i) / static_cast<float>(points);
        const auto phase = juce::jmin(t, 0.999999f);
        const auto x = plot.getX() + t * plot.getWidth();
        const auto y = plot.getCentreY() - ::previewSample(
            engineIndex, typeIndex, phase, static_cast<float>(pulseWidth.getValue()))
                                            * plot.getHeight() * 0.46f;
        if (i == 0) wave.startNewSubPath(x, y);
        else wave.lineTo(x, y);
    }
    juce::Path fill(wave);
    fill.lineTo(plot.getRight(), plot.getCentreY());
    fill.lineTo(plot.getX(), plot.getCentreY());
    fill.closeSubPath();
    juce::ColourGradient fillGradient(ink.withAlpha(0.32f), 0.0f, plot.getY(),
                                      violet.withAlpha(0.28f), 0.0f, plot.getBottom(), false);
    fillGradient.addColour(0.5, ink.withAlpha(0.02f));
    g.setGradientFill(fillGradient);
    g.fillPath(fill);
    glowStroke(g, wave, ink, 1.5f);
}

CORESynthAudioProcessorEditor::HaloDisplay::HaloDisplay(CORESynthAudioProcessor& p) : processor(p)
{
    setComponentID("halo_display");
    setInterceptsMouseClicks(false, false);
}

float CORESynthAudioProcessorEditor::HaloDisplay::parameter(const juce::String& id) const
{
    const auto* value = processor.getAPVTS().getRawParameterValue(id);
    return value != nullptr ? value->load(std::memory_order_relaxed) : 0.0f;
}

void CORESynthAudioProcessorEditor::HaloDisplay::visibilityChanged()
{
    if (isShowing())
        startTimerHz(30);
    else
        stopTimer();
}

void CORESynthAudioProcessorEditor::HaloDisplay::timerCallback()
{
    using namespace coresynth::modulation;
    const auto stage = processor.getHaloDisplayStage();
    const auto value = processor.getHaloDisplayValue();
    float hash = 0.0f;
    for (const auto& id : haloParameterIds())
        hash = hash * 1.3f + parameter(id);
    if (stage != lastStage && onStageChanged)
        onStageChanged(lastStage, stage);
    if (stage != lastStage || std::abs(value - lastValue) > 0.002f || hash != lastParameterHash)
    {
        lastStage = stage;
        lastValue = value;
        lastParameterHash = hash;
        repaint();
    }
}

void CORESynthAudioProcessorEditor::HaloDisplay::paint(juce::Graphics& g)
{
    using namespace coresynth::modulation;
    const auto bounds = getLocalBounds().toFloat();
    const auto ink = lightSkin() ? screenInk(mint) : mint;
    g.setColour(juce::Colour::fromRGB(150, 156, 166));
    g.fillRoundedRectangle(bounds, 9.0f);
    const auto glass = bounds.reduced(3.0f);
    if (lightSkin())
        fillLightScreen(g, glass, 7.0f);
    else
    {
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(10, 26, 30), glass.getX(), glass.getY(),
                                           juce::Colour::fromRGB(3, 8, 11), glass.getX(), glass.getBottom(), false));
    g.fillRoundedRectangle(glass, 7.0f);
    }

    const auto stages = juce::jlimit(1, haloStageCount, juce::roundToInt(parameter("halo_stages")));
    const auto loopStage = juce::jlimit(1, stages, juce::roundToInt(parameter("halo_loop"))) - 1;
    const auto slew = parameter("halo_slew");
    const auto mode = juce::jlimit(0, 2, juce::roundToInt(parameter("halo_mode")));
    const auto range = juce::jlimit(0, 3, juce::roundToInt(parameter("halo_range")));
    const auto activeStage = processor.getHaloDisplayStage();

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.12f));
    g.setColour(ink.withAlpha(0.9f));
    g.drawText("HALO-16", glass.reduced(8.0f, 4.0f).withHeight(14.0f), juce::Justification::centredLeft);
    g.setColour(muted);
    g.drawText(haloModeNames()[mode].toUpperCase() + "  " + haloRangeNames()[range].toUpperCase(),
               glass.reduced(8.0f, 4.0f).withHeight(14.0f), juce::Justification::centredRight);

    const auto plot = glass.reduced(9.0f).withTrimmedTop(14.0f).withTrimmedBottom(14.0f);
    g.setColour(ink.withAlpha(0.07f));
    for (int i = 1; i < 4; ++i)
        g.drawHorizontalLine(juce::roundToInt(plot.getY() + plot.getHeight() * static_cast<float>(i) / 4.0f),
                             plot.getX(), plot.getRight());

    std::array<float, haloStageCount + 1> edges {};
    float total = 0.0f;
    for (int i = 0; i < stages; ++i)
    {
        edges[static_cast<std::size_t>(i)] = total;
        total += 0.2f + parameter(haloTimeId(i));
    }
    edges[static_cast<std::size_t>(stages)] = total;
    const auto xAt = [&](float t) { return plot.getX() + plot.getWidth() * t / total; };
    const auto yAt = [&](float level) { return plot.getBottom() - plot.getHeight() * juce::jlimit(0.0f, 1.0f, level); };

    if (activeStage >= 0 && activeStage < stages)
    {
        const auto x0 = xAt(edges[static_cast<std::size_t>(activeStage)]);
        const auto x1 = xAt(edges[static_cast<std::size_t>(activeStage + 1)]);
        g.setColour(amber.withAlpha(0.16f));
        g.fillRect(juce::Rectangle<float>(x0, plot.getY(), x1 - x0, plot.getHeight()));
    }

    juce::Path curve;
    auto previous = parameter(haloLevelId(stages - 1));
    curve.startNewSubPath(plot.getX(), yAt(previous));
    for (int i = 0; i < stages; ++i)
    {
        const auto x0 = xAt(edges[static_cast<std::size_t>(i)]);
        const auto x1 = xAt(edges[static_cast<std::size_t>(i + 1)]);
        const auto level = parameter(haloLevelId(i));
        const auto rampEnd = x0 + (x1 - x0) * juce::jmax(0.02f, slew);
        constexpr int segments = 8;
        for (int s = 1; s <= segments; ++s)
        {
            const auto t = static_cast<float>(s) / segments;
            const auto eased = t * t * (3.0f - 2.0f * t);
            curve.lineTo(x0 + (rampEnd - x0) * t, yAt(previous + (level - previous) * eased));
        }
        curve.lineTo(x1, yAt(level));
        previous = level;
    }
    auto fill = curve;
    fill.lineTo(plot.getRight(), plot.getBottom());
    fill.lineTo(plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.28f), plot.getX(), plot.getY(),
                                           ink.withAlpha(0.0f), plot.getX(), plot.getBottom(), false));
    g.fillPath(fill);
    glowStroke(g, curve, ink, 1.4f);

    const auto loopX = xAt(edges[static_cast<std::size_t>(loopStage)]);
    g.setColour(violet.withAlpha(0.85f));
    for (auto y = plot.getY(); y < plot.getBottom(); y += 6.0f)
        g.drawLine(loopX, y, loopX, juce::jmin(plot.getBottom(), y + 3.0f), 1.0f);

    if (activeStage >= 0)
    {
        const auto value = processor.getHaloDisplayValue();
        const auto stageIndex = static_cast<std::size_t>(juce::jmin(activeStage, stages - 1));
        const auto dotX = (xAt(edges[stageIndex]) + xAt(edges[stageIndex + 1])) * 0.5f;
        g.setColour(amber.withAlpha(0.3f));
        g.fillEllipse(dotX - 6.0f, yAt(value) - 6.0f, 12.0f, 12.0f);
        g.setColour(amber);
        g.fillEllipse(dotX - 3.0f, yAt(value) - 3.0f, 6.0f, 6.0f);
    }

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.08f));
    const auto footer = glass.reduced(8.0f, 3.0f).removeFromBottom(14.0f);
    g.setColour(activeStage >= 0 ? amber : muted);
    g.drawText(activeStage >= 0 ? "STG " + juce::String(activeStage + 1).paddedLeft('0', 2)
                                      + "/" + juce::String(stages)
                                : "IDLE  /  " + juce::String(stages) + " STG",
               footer, juce::Justification::centredLeft);
    g.setColour(violet);
    g.drawText("LOOP " + juce::String(loopStage + 1), footer, juce::Justification::centredRight);
}

CORESynthAudioProcessorEditor::ModulationDisplay::ModulationDisplay(CORESynthAudioProcessor& p, int displayIndex,
                                                                   juce::Colour displayAccent)
    : processor(p), index(displayIndex), accent(displayAccent)
{
    setComponentID(displayIndex < coresynth::modulation::lfoCount
                       ? "lfo" + juce::String(displayIndex + 1) + "_display"
                       : "menv" + juce::String(displayIndex - coresynth::modulation::lfoCount + 1) + "_display");
    setInterceptsMouseClicks(false, false);
}

float CORESynthAudioProcessorEditor::ModulationDisplay::parameter(const char* id) const
{
    const auto* value = processor.getAPVTS().getRawParameterValue(id);
    return value != nullptr ? value->load(std::memory_order_relaxed) : 0.0f;
}

void CORESynthAudioProcessorEditor::ModulationDisplay::visibilityChanged()
{
    if (isShowing())
        startTimerHz(30);
    else
        stopTimer();
}

void CORESynthAudioProcessorEditor::ModulationDisplay::timerCallback()
{
    if (index < coresynth::modulation::lfoCount)
    {
        const auto i = static_cast<std::size_t>(index);
        const auto rate = coresynth::modulation::lfoRateHz(
            parameter(coresynth::modulation::lfoRateIds[i]),
            parameter(coresynth::modulation::lfoSyncIds[i]) >= 0.5f,
            static_cast<int>(parameter(coresynth::modulation::lfoDivisionIds[i])),
            processor.getHostBpm());
        phase += rate / 30.0f;
        phase -= std::floor(phase);
    }
    repaint();
}

void CORESynthAudioProcessorEditor::ModulationDisplay::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto ink = lightSkin() ? screenInk(accent) : accent;
    if (lightSkin())
        fillLightScreen(g, area, 6.0f);
    else
    {
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(4, 8, 13), 0.0f, area.getY(),
                                            juce::Colour::fromRGB(10, 18, 26), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 6.0f);
    g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.08f), area.getCentreX(), area.getCentreY(),
                                            ink.withAlpha(0.0f), area.getX(), area.getY(), true));
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(area.reduced(0.5f), 6.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawRoundedRectangle(area.reduced(1.5f), 5.0f, 1.0f);
    }

    const auto plot = area.reduced(10.0f, 10.0f);
    g.setColour(ink.withAlpha(0.07f));
    for (int i = 0; i <= 8; ++i)
        g.drawVerticalLine(juce::roundToInt(plot.getX() + plot.getWidth() * static_cast<float>(i) / 8.0f),
                           plot.getY(), plot.getBottom());
    for (int i = 0; i <= 4; ++i)
        g.drawHorizontalLine(juce::roundToInt(plot.getY() + plot.getHeight() * static_cast<float>(i) / 4.0f),
                             plot.getX(), plot.getRight());

    juce::Path curve;
    juce::Point<float> marker;
    float baseline = plot.getBottom();
    if (index < coresynth::modulation::lfoCount)
    {
        const auto i = static_cast<std::size_t>(index);
        const auto shape = static_cast<coresynth::modulation::LfoShape>(juce::jlimit(
            0, static_cast<int>(coresynth::modulation::LfoShape::count) - 1,
            static_cast<int>(parameter(coresynth::modulation::lfoShapeIds[i]))));
        baseline = plot.getCentreY();
        g.setColour(ink.withAlpha(0.18f));
        g.drawHorizontalLine(juce::roundToInt(baseline), plot.getX(), plot.getRight());
        constexpr int cycles = 2;
        const int points = juce::jmax(2, juce::roundToInt(plot.getWidth()));
        coresynth::modulation::Lfo preview;
        preview.reset(0xC0DE5u + static_cast<std::uint32_t>(index) * 7919u);
        const double previewRate = static_cast<double>(points) / cycles;
        for (int x = 0; x < points; ++x)
        {
            const auto value = preview.value(shape);
            const auto px = plot.getX() + static_cast<float>(x);
            const auto py = baseline - value * plot.getHeight() * 0.46f;
            if (x == 0)
                curve.startNewSubPath(px, py);
            else
                curve.lineTo(px, py);
            preview.advance(1.0f, previewRate);
        }
        coresynth::modulation::Lfo markerLfo;
        markerLfo.reset(0xC0DE5u + static_cast<std::uint32_t>(index) * 7919u);
        const auto markerSteps = juce::roundToInt(phase * static_cast<float>(points) / cycles);
        for (int s = 0; s < markerSteps; ++s)
            markerLfo.advance(1.0f, previewRate);
        marker = { plot.getX() + phase * plot.getWidth() / cycles,
                   baseline - markerLfo.value(shape) * plot.getHeight() * 0.46f };
    }
    else
    {
        const auto e = static_cast<std::size_t>(index - coresynth::modulation::lfoCount);
        const auto timeWidth = [](float seconds) { return std::sqrt(juce::jmax(0.001f, seconds)); };
        const auto attack = timeWidth(parameter(coresynth::modulation::modEnvelopeAttackIds[e]));
        const auto decay = timeWidth(parameter(coresynth::modulation::modEnvelopeDecayIds[e]));
        const auto release = timeWidth(parameter(coresynth::modulation::modEnvelopeReleaseIds[e]));
        const auto sustain = parameter(coresynth::modulation::modEnvelopeSustainIds[e]);
        const auto hold = (attack + decay + release) * 0.35f + 0.1f;
        const auto scale = plot.getWidth() / (attack + decay + hold + release);
        const auto top = plot.getY() + 4.0f;
        const auto height = plot.getBottom() - top;
        const auto sustainY = plot.getBottom() - sustain * height;
        auto x = plot.getX();
        curve.startNewSubPath(x, plot.getBottom());
        x += attack * scale;
        curve.lineTo(x, top);
        x += decay * scale;
        curve.lineTo(x, sustainY);
        x += hold * scale;
        curve.lineTo(x, sustainY);
        marker = { x, sustainY };
        x += release * scale;
        curve.lineTo(x, plot.getBottom());
    }

    juce::Path fill(curve);
    fill.lineTo(plot.getRight(), baseline);
    fill.lineTo(plot.getX(), baseline);
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.28f), 0.0f, plot.getY(),
                                            ink.withAlpha(0.02f), 0.0f, plot.getBottom(), false));
    g.fillPath(fill);
    glowStroke(g, curve, ink, 1.7f);
    g.setColour(ink.withAlpha(0.25f));
    g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(marker));
    g.setColour(juce::Colours::white);
    g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(marker));
}

CORESynthAudioProcessorEditor::SamplerDisplay::SamplerDisplay(CORESynthAudioProcessor& p) : processor(p)
{
    setComponentID("sampler_display");
    setName("Sampler sample display. Drop a WAV file or click to load");
    setTooltip("Drop a WAV file here or click to load the sampler sample");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    refresh();
    startTimerHz(5);
}

void CORESynthAudioProcessorEditor::SamplerDisplay::timerCallback()
{
    if (isShowing())
        refresh();
}

void CORESynthAudioProcessorEditor::SamplerDisplay::refresh()
{
    auto newError = processor.getSampleError(samplerSlot);
    if (newError == "No sample loaded" || newError == processor.getStateError())
        newError.clear();
    auto current = processor.getSampleForDisplay(samplerSlot);
    if (current == previewSample && newError == error)
        return;
    error = newError;
    previewSample = std::move(current);
    previewPeaks.clear();
    if (previewSample != nullptr)
    {
        constexpr std::size_t bins = 200;
        const auto frames = previewSample->numFrames();
        previewPeaks.reserve(bins);
        for (std::size_t bin = 0; bin < bins; ++bin)
        {
            const auto first = bin * frames / bins;
            const auto last = juce::jmin(frames, juce::jmax(first + 1, (bin + 1) * frames / bins));
            float low = 0.0f, high = 0.0f;
            for (auto frame = first; frame < last; ++frame)
                for (int channel = 0; channel < previewSample->numChannels(); ++channel)
                {
                    const auto value = previewSample->channelData(channel)[frame];
                    low = juce::jmin(low, value);
                    high = juce::jmax(high, value);
                }
            previewPeaks.emplace_back(low, high);
        }
    }
    repaint();
}

bool CORESynthAudioProcessorEditor::SamplerDisplay::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1 && juce::File(files[0]).hasFileExtension("wav");
}

void CORESynthAudioProcessorEditor::SamplerDisplay::filesDropped(const juce::StringArray& files, int, int)
{
    if (isInterestedInFileDrag(files))
        loadFile(juce::File(files[0]));
}

void CORESynthAudioProcessorEditor::SamplerDisplay::mouseUp(const juce::MouseEvent&)
{
    fileChooser = std::make_unique<juce::FileChooser>("Choose a WAV sample for the sampler", juce::File(), "*.wav");
    juce::Component::SafePointer<SamplerDisplay> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult() != juce::File())
            safeThis->loadFile(chooser.getResult());
    });
}

void CORESynthAudioProcessorEditor::SamplerDisplay::loadFile(const juce::File& file)
{
    const auto result = processor.loadSample(samplerSlot, file);
    if (result.failed())
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                               "Sample loading failed", result.getErrorMessage(), "OK", this);
    refresh();
}

void CORESynthAudioProcessorEditor::SamplerDisplay::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto sampleInk = lightSkin() ? screenInk(amber) : amber;
    if (lightSkin())
        fillLightScreen(g, area, 5.0f);
    else
    {
    g.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(4, 8, 13), 0.0f, area.getY(),
                                            juce::Colour::fromRGB(10, 18, 26), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 5.0f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(area.reduced(0.5f), 5.0f, 1.0f);
    }

    const auto wave = area.reduced(6.0f, 4.0f);
    g.setColour(sampleInk.withAlpha(0.07f));
    for (int i = 1; i < 8; ++i)
        g.drawVerticalLine(juce::roundToInt(wave.getX() + wave.getWidth() * static_cast<float>(i) / 8.0f),
                           area.getY() + 2.0f, area.getBottom() - 2.0f);
    g.setColour(sampleInk.withAlpha(0.16f));
    g.drawHorizontalLine(juce::roundToInt(wave.getCentreY()), wave.getX(), wave.getRight());
    if (!previewPeaks.empty())
    {
        const auto centre = wave.getCentreY();
        const auto halfHeight = wave.getHeight() * 0.5f;
        const auto step = wave.getWidth() / static_cast<float>(previewPeaks.size());
        const auto start = processor.getAPVTS().getRawParameterValue("sampler_start")->load();
        const auto startX = wave.getX() + wave.getWidth() * start;
        for (std::size_t i = 0; i < previewPeaks.size(); ++i)
        {
            const auto x = wave.getX() + step * static_cast<float>(i);
            g.setColour(x < startX ? muted.withAlpha(0.45f) : sampleInk.withAlpha(0.9f));
            const auto top = centre - juce::jlimit(0.0f, 1.0f, previewPeaks[i].second) * halfHeight;
            const auto bottom = centre - juce::jlimit(-1.0f, 0.0f, previewPeaks[i].first) * halfHeight;
            g.fillRect(x, top, juce::jmax(1.0f, step - 0.4f), juce::jmax(1.0f, bottom - top));
        }
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(area.getX() + 1.0f, area.getY() + 1.0f, startX - area.getX() - 1.0f, area.getHeight() - 2.0f);
        g.setColour(foreground.withAlpha(0.9f));
        g.fillRect(startX, area.getY() + 2.0f, 1.5f, area.getHeight() - 4.0f);
        juce::Path flag;
        flag.addTriangle(startX, area.getY() + 2.0f, startX + 6.0f, area.getY() + 2.0f, startX, area.getY() + 8.0f);
        g.fillPath(flag);
    }
    g.setColour(sampleInk.withAlpha(0.7f));
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.drawText("SAMPLE", area.reduced(6.0f, 3.0f), juce::Justification::topRight);
    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    if (error.isNotEmpty())
    {
        g.setColour(juce::Colour::fromRGB(255, 110, 110));
        g.drawFittedText(error, getLocalBounds().reduced(8, 2), juce::Justification::centred, 2);
    }
    else if (previewPeaks.empty())
    {
        g.setColour(muted);
        g.drawFittedText("DROP WAV OR CLICK TO LOAD", getLocalBounds(), juce::Justification::centred, 1);
    }
}

void CORESynthAudioProcessorEditor::addKnob(const juce::String& id, const juce::String& name,
                                             juce::Rectangle<int> bounds, juce::Colour colour)
{
    auto* knob = knobs.add(new juce::Slider());
    knob->setComponentID(id);
    knob->setName(name);
    knob->setTooltip(name);
    knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob->setTextBoxStyle(id == "master" ? juce::Slider::NoTextBox : juce::Slider::TextBoxBelow,
                          false, bounds.getWidth(), 18);
    knob->setColour(juce::Slider::rotarySliderFillColourId, colour);
    knob->setColour(juce::Slider::textBoxTextColourId, foreground);
    knob->setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    knob->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    if (id == "master")
        knob->setPopupDisplayEnabled(true, true, this);
    if (id.endsWith("_pulse_width"))
    {
        knob->textFromValueFunction = [](double value)
        {
            return juce::String(juce::roundToInt(value * 100.0)) + "%";
        };
        knob->valueFromTextFunction = [](const juce::String& text)
        {
            return text.getFloatValue() / 100.0;
        };
    }
    knob->setBounds(bounds);
    addAndMakeVisible(knob);

    auto* label = labels.add(new juce::Label());
    label->setComponentID(id + "_label");
    label->setText(name, juce::dontSendNotification);
    label->setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    label->setColour(juce::Label::textColourId, muted);
    label->setJustificationType(juce::Justification::centred);
    // Keep value readouts inside the slider and place captions below with a
    // clear gap. Narrow labels stop adjacent FM/filter captions from colliding.
    label->setBounds(bounds.getX() - 8, bounds.getBottom() + 6,
                     bounds.getWidth() + 16, 16);
    label->setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    addAndMakeVisible(label);
    attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), id, *knob));
}

void CORESynthAudioProcessorEditor::addChoice(const juce::String& id, const juce::String& name,
                                               const juce::StringArray& options,
                                               juce::Rectangle<int> bounds)
{
    auto* choice = choices.add(new juce::ComboBox());
    choice->setComponentID(id);
    choice->setName(name);
    choice->setTooltip(name);
    choice->addItemList(options, 1);
    choice->setColour(juce::ComboBox::textColourId, foreground);
    choice->setBounds(bounds);
    addAndMakeVisible(choice);
    choiceAttachments.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(
        processor.getAPVTS(), id, *choice));
}

// One combo drives the legacy four-choice source plus the extra-source parameter.
void CORESynthAudioProcessorEditor::bindRouteSource(juce::ComboBox& combo, int route)
{
    choiceAttachments.removeLast();
    auto& state = processor.getAPVTS();
    const auto index = static_cast<std::size_t>(route);
    auto* legacy = state.getParameter(coresynth::modulation::sourceParameterIds[index]);
    auto* extra = state.getParameter(coresynth::modulation::extraSourceParameterIdsByRoute[index]);
    auto* legacyValue = state.getRawParameterValue(coresynth::modulation::sourceParameterIds[index]);
    auto* extraValue = state.getRawParameterValue(coresynth::modulation::extraSourceParameterIdsByRoute[index]);
    auto refresh = [&combo, legacyValue, extraValue](float)
    {
        combo.setSelectedItemIndex(coresynth::modulation::effectiveSource(
                                       juce::roundToInt(legacyValue->load()), juce::roundToInt(extraValue->load())),
                                   juce::dontSendNotification);
    };
    auto* legacyAttachment = routeSourceAttachments.add(new juce::ParameterAttachment(*legacy, refresh));
    auto* extraAttachment = routeSourceAttachments.add(new juce::ParameterAttachment(*extra, refresh));
    combo.onChange = [&combo, legacyAttachment, extraAttachment]
    {
        const auto selected = juce::jmax(0, combo.getSelectedItemIndex());
        const auto legacyCount = coresynth::modulation::legacySourceCount;
        legacyAttachment->setValueAsCompleteGesture(static_cast<float>(selected < legacyCount ? selected : 0));
        extraAttachment->setValueAsCompleteGesture(static_cast<float>(selected < legacyCount ? 0 : selected - legacyCount + 1));
    };
    legacyAttachment->sendInitialUpdate();
}

CORESynthAudioProcessorEditor::CORESynthAudioProcessorEditor(CORESynthAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), masterMeter(p)
{
    setLookAndFeel(&lookAndFeel);
    setSize(1160, 720);

    addAndMakeVisible(logo);
    addAndMakeVisible(masterMeter);
    rackStatus.setComponentID("rack_preparation_error");
    rackStatus.setText("FX RACK ERROR: bypassed (rate / setup)", juce::dontSendNotification);
    rackStatus.setTooltip("Rack preparation failed, or a filter or EQ is selected below 8 kHz. The rack is bypassed.");
    rackStatus.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    rackStatus.setColour(juce::Label::textColourId, amber);
    rackStatus.setJustificationType(juce::Justification::centredRight);
    addChildComponent(rackStatus);
    updateRackStatus();
    logo.setBounds(24, 12, 230, 38);
    logo.onClick = [this]
    {
        juce::AlertWindow::showMessageBoxAsync(
            juce::MessageBoxIconType::InfoIcon, "Par CORE//SYNTH",
            juce::String::fromUTF8(
                "CORE//SYNTH ir 16 balsu hibrīdsintezators ar trim galvenajiem "
                "oscilatoriem, SUB ģeneratoru, SAMPLER sadaļu, diviem filtriem, modulāciju "
                "un iebūvētiem efektiem. Iepriekšējo projektu ceturtais oscilators "
                "ir pieejams MIX sadaļā. Rūpnīcas "
                "bibliotēkā ir 200 analogas, digitālas un hibrīdas skaņas.\n\n"
                "Harmonic ir aditīvs dzinējs. Texture A un B ir eksperimentālas "
                "viļņformas, nevis sample vai granular dzinēji.\n\n"
                "Idejas autors un veidotājs: EDGARS DZENIS"),
            juce::String::fromUTF8("Aizvērt"), this);
    };

    const auto& factoryPresets = coresynth::getFactoryPresets();
    for (std::size_t i = 0; i < factoryPresets.size(); ++i)
        presetChoice.addItem(factoryPresets[i].name, static_cast<int>(i + 1));
    presetChoice.setComponentID("factory_preset");
    presetChoice.setTooltip("Factory preset");
    presetChoice.setColour(juce::ComboBox::textColourId, foreground);
    presetChoice.onChange = [this]
    {
        const auto id = presetChoice.getSelectedId();
        if (id > 0)
            selectPreset(id - 1);
    };
    addAndMakeVisible(presetChoice);
    presetChoice.setBounds(286, 15, 390, 30);

    const juce::StringArray tabNames { "OSC", "MOD", "MIX", "FX", "MATRIX", "GLOBAL", "PRESETS", "RACK", "MODULAR", "PERFORM", "SPECTRAL" };
    tabPages = { Page::oscillator, Page::modulation, Page::mix, Page::effects,
                 Page::matrix, Page::global, Page::presets, Page::rack, Page::modular,
                 Page::performance, Page::spectral };
    for (int i = 0; i < tabNames.size(); ++i)
    {
        auto* tab = tabs.add(new juce::TextButton(tabNames[i]));
        tab->setComponentID("tab_" + tabNames[i].toLowerCase());
        tab->setColour(juce::TextButton::buttonColourId, panel);
        tab->setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(37, 76, 78));
        tab->setColour(juce::TextButton::textColourOffId, muted);
        tab->setColour(juce::TextButton::textColourOnId, mint);
        tab->onClick = [this, i] { showPage(tabPages[static_cast<std::size_t>(i)]); };
        addAndMakeVisible(tab);
    }

    presetFamilyFilter.setComponentID("preset_family_filter");
    presetFamilyFilter.addItem("All families", 1);
    presetFamilyFilter.addItem("Analog", 2);
    presetFamilyFilter.addItem("Digital", 3);
    presetFamilyFilter.addItem("Hybrid", 4);
    presetFamilyFilter.setSelectedId(1, juce::dontSendNotification);
    presetFamilyFilter.setColour(juce::ComboBox::textColourId, foreground);
    presetFamilyFilter.onChange = [this] { refreshPresetList(); };
    addAndMakeVisible(presetFamilyFilter);

    presetGenreFilter.setComponentID("preset_genre_filter");
    presetGenreFilter.addItem("All genres", 1);
    juce::StringArray genres;
    for (const auto& preset : factoryPresets)
        if (!genres.contains(preset.genre))
            genres.add(preset.genre);
    for (int i = 0; i < genres.size(); ++i)
        presetGenreFilter.addItem(genres[i], i + 2);
    presetGenreFilter.setSelectedId(1, juce::dontSendNotification);
    presetGenreFilter.setColour(juce::ComboBox::textColourId, foreground);
    presetGenreFilter.onChange = [this] { refreshPresetList(); };
    addAndMakeVisible(presetGenreFilter);

    presetSearch.setComponentID("preset_search");
    presetSearch.setTextToShowWhenEmpty("Search 200 factory sounds...", muted);
    presetSearch.setColour(juce::TextEditor::backgroundColourId, panel.darker(0.35f));
    presetSearch.setColour(juce::TextEditor::textColourId, foreground);
    presetSearch.setColour(juce::TextEditor::outlineColourId, border);
    presetSearch.onTextChange = [this] { refreshPresetList(); };
    addAndMakeVisible(presetSearch);

    presetBrowser.setComponentID("preset_browser");
    presetBrowser.setTooltip("Choose a factory sound");
    presetBrowser.setColour(juce::ComboBox::textColourId, foreground);
    presetBrowser.onChange = [this]
    {
        const auto id = presetBrowser.getSelectedId();
        if (id > 0)
            selectPreset(id - 1);
    };
    addAndMakeVisible(presetBrowser);

    presetDescription.setComponentID("preset_description");
    presetDescription.setColour(juce::Label::textColourId, foreground);
    presetDescription.setFont(juce::Font(juce::FontOptions(16.0f)));
    presetDescription.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(presetDescription);

    for (int i = 0; i < 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i + 1);
        const int x = 20 + i * 282;
        auto* engine = choices.add(new juce::ComboBox());
        engine->setComponentID(prefix + "_engine");
        engine->setName("Oscillator " + juce::String(i + 1) + " engine");
        engine->setTooltip("Select the oscillator synthesis engine");
        engine->addItemList({ "Analog", "Harmonic", "Texture A (exp)", "Texture B (exp)",
                              "FM (2-op)", "Phase Distortion" }, 1);
        engine->setColour(juce::ComboBox::textColourId, foreground);
        engine->setBounds(x + 18, 200, 145, 27);
        addAndMakeVisible(engine);
        const auto legacyEngineId = prefix + "_engine";
        const auto extendedEngineId = prefix + "_engine_ext";
        engine->onChange = [this, engine, legacyEngineId, extendedEngineId]
        {
            const int selected = juce::jlimit(0, 5, engine->getSelectedId() - 1);
            auto& state = processor.getAPVTS();
            auto* legacy = state.getParameter(legacyEngineId);
            auto* extended = state.getParameter(extendedEngineId);
            if (legacy == nullptr || extended == nullptr)
                return;
            const int legacyValue = selected < 4 ? selected : 0;
            const int extendedValue = selected < 4 ? 0 : selected - 3;
            legacy->setValueNotifyingHost(legacy->convertTo0to1(static_cast<float>(legacyValue)));
            extended->setValueNotifyingHost(extended->convertTo0to1(static_cast<float>(extendedValue)));
        };
        addChoice(prefix + "_type", "Analog and Texture A waveform",
                  { "Sine", "Saw", "Square", "Triangle" }, { x + 18, 254, 145, 27 });
        auto* waveform = choices.getLast();
        addKnob(prefix + "_pulse_width", "PW", { x + 18, 300, 64, 58 }, amber);
        auto* pulseWidth = knobs.getLast();
        auto* pulseLabel = labels.getLast();
        juce::TextButton* wavetableButton = nullptr;
        juce::TextButton* sampleButton = nullptr;
        juce::TextButton* loopButton = nullptr;
        juce::TextButton* granularButton = nullptr;
        juce::Slider* position = nullptr;
        juce::Label* positionLabel = nullptr;
        juce::Slider* samplePosition = nullptr;
        juce::Label* samplePositionLabel = nullptr;
        std::array<juce::Slider*, 4> grainControls {};
        std::array<juce::Label*, 4> grainLabels {};
        std::array<juce::Slider*, 3> fmControls {};
        std::array<juce::Label*, 3> fmLabels {};
        juce::Slider* pdShape = nullptr;
        juce::Label* pdShapeLabel = nullptr;
        if (i < 3)
        {
            addKnob(prefix + "_wt_position", "POSITION", { x + 184, 280, 72, 72 }, violet);
            position = knobs.getLast();
            positionLabel = labels.getLast();
            wavetableButton = wavetableButtons.add(new juce::TextButton("WT"));
            wavetableButton->setComponentID(prefix + "_wavetable");
            wavetableButton->setTooltip("Enable wavetable synthesis");
            wavetableButton->setClickingTogglesState(true);
            wavetableButton->setColour(juce::TextButton::buttonColourId, panel);
            wavetableButton->setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(37, 76, 78));
            wavetableButton->setColour(juce::TextButton::textColourOffId, muted);
            wavetableButton->setColour(juce::TextButton::textColourOnId, mint);
            addAndMakeVisible(wavetableButton);
            wavetableAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
                processor.getAPVTS(), prefix + "_wavetable", *wavetableButton));
            addKnob(prefix + "_sample_position", "SCAN", { x + 184, 280, 72, 72 }, violet);
            samplePosition = knobs.getLast();
            samplePositionLabel = labels.getLast();
            sampleButton = sampleButtons.add(new juce::TextButton("SAMPLE"));
            sampleButton->setComponentID(prefix + "_sample_enabled");
            sampleButton->setTooltip("Use an audio sample in this oscillator");
            sampleButton->setClickingTogglesState(true);
            sampleButton->setColour(juce::TextButton::buttonColourId, panel);
            sampleButton->setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(37, 76, 78));
            sampleButton->setColour(juce::TextButton::textColourOffId, muted);
            sampleButton->setColour(juce::TextButton::textColourOnId, mint);
            addAndMakeVisible(sampleButton);
            sampleAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
                processor.getAPVTS(), prefix + "_sample_enabled", *sampleButton));
            loopButton = sampleLoopButtons.add(new juce::TextButton("LOOP"));
            loopButton->setComponentID(prefix + "_sample_loop");
            loopButton->setTooltip("Loop sample; turn off for one-shot");
            loopButton->setClickingTogglesState(true);
            loopButton->setColour(juce::TextButton::buttonColourId, panel);
            loopButton->setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(37, 76, 78));
            loopButton->setColour(juce::TextButton::textColourOffId, muted);
            loopButton->setColour(juce::TextButton::textColourOnId, mint);
            addAndMakeVisible(loopButton);
            sampleAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
                processor.getAPVTS(), prefix + "_sample_loop", *loopButton));
            loopButton->onStateChange = [loopButton]
            {
                loopButton->setButtonText(loopButton->getToggleState() ? "LOOP" : "ONE SHOT");
            };
            loopButton->onStateChange();
            granularButton = granularButtons.add(new juce::TextButton("GRAIN"));
            granularButton->setComponentID(prefix + "_granular_enabled");
            granularButton->setTooltip("Use granular synthesis for the loaded sample");
            granularButton->setClickingTogglesState(true);
            granularButton->setColour(juce::TextButton::buttonColourId, panel);
            granularButton->setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(63, 54, 91));
            granularButton->setColour(juce::TextButton::textColourOffId, muted);
            granularButton->setColour(juce::TextButton::textColourOnId, violet);
            addAndMakeVisible(granularButton);
            sampleAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
                processor.getAPVTS(), prefix + "_granular_enabled", *granularButton));
            const juce::StringArray grainIds {
                prefix + "_grain_size", prefix + "_grain_density",
                prefix + "_grain_position", prefix + "_grain_pitch"
            };
            const juce::StringArray grainNames { "DUR ms", "RATE Hz", "START %", "PITCH st" };
            for (int control = 0; control < grainIds.size(); ++control)
            {
                addKnob(grainIds[control], grainNames[control], {}, violet);
                grainControls[static_cast<std::size_t>(control)] = knobs.getLast();
                grainLabels[static_cast<std::size_t>(control)] = labels.getLast();
                grainControls[static_cast<std::size_t>(control)]->setSliderStyle(juce::Slider::LinearBar);
                grainControls[static_cast<std::size_t>(control)]->setTextBoxStyle(
                    juce::Slider::TextBoxBelow, false, 70, 20);
                grainControls[static_cast<std::size_t>(control)]->setColour(
                    juce::Slider::backgroundColourId, juce::Colour::fromRGB(31, 42, 54));
                grainControls[static_cast<std::size_t>(control)]->setColour(
                    juce::Slider::thumbColourId, violet.withAlpha(0.3f));
                grainControls[static_cast<std::size_t>(control)]->setColour(
                    juce::Slider::textBoxBackgroundColourId, juce::Colour::fromRGB(20, 29, 38));
                grainLabels[static_cast<std::size_t>(control)]->setFont(
                    juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
                grainLabels[static_cast<std::size_t>(control)]->setJustificationType(
                    juce::Justification::centredLeft);
                grainControls[static_cast<std::size_t>(control)]->setTooltip(grainNames[control]);
            }
            grainControls[0]->textFromValueFunction = [](double value)
            {
                return juce::String(juce::roundToInt(value));
            };
            grainControls[1]->textFromValueFunction = [](double value)
            {
                return juce::String(juce::roundToInt(value));
            };
            grainControls[2]->textFromValueFunction = [](double value)
            {
                return juce::String(juce::roundToInt(value * 100.0)) + "%";
            };
            grainControls[2]->valueFromTextFunction = [](const juce::String& text)
            {
                return text.getFloatValue() / 100.0;
            };
            grainControls[3]->textFromValueFunction = [](double value)
            {
                return juce::String(value, 1);
            };
            grainControls[0]->setTooltip("Duration of each new grain in milliseconds");
            grainControls[1]->setTooltip("New grain launch rate in grains per second");
            grainControls[2]->setTooltip("Normalized source start position for each new grain");
            grainControls[3]->setTooltip("Read-rate pitch offset in semitones; follows MIDI note pitch");
        }
        auto* display = waveDisplays.add(new WaveDisplay(*engine, *waveform, *pulseWidth,
                                                           wavetableButton, position, processor.getWavetableBank(),
                                                           processor, i, sampleButton, samplePosition, granularButton,
                                                           grainControls[2]));
        display->setComponentID(prefix + "_display");
        display->setBounds(x + 18, 110, 238, 68);
        addAndMakeVisible(display);
        addKnob(prefix + "_level", "LEVEL", { x + 184, 184, 64, 49 }, mint);
        addKnob(prefix + "_pan", "PAN", { x + 184, 244, 64, 45 }, blue);
        addKnob(prefix + "_detune", "TUNE", { x + 184, 244, 64, 45 }, mint);
        addKnob(prefix + "_unison", "VOICES", { x + 16, 406, 64, 64 }, violet);
        addKnob(prefix + "_unison_detune", "DETUNE", { x + 104, 406, 64, 64 }, violet);
        addKnob(prefix + "_unison_spread", "SPREAD", { x + 192, 406, 64, 64 }, violet);
        addKnob(prefix + "_fm_ratio", "FM RATIO", { x + 16, 486, 72, 64 }, amber);
        fmControls[0] = knobs.getLast(); fmLabels[0] = labels.getLast();
        addKnob(prefix + "_fm_index", "FM INDEX", { x + 104, 486, 72, 64 }, amber);
        fmControls[1] = knobs.getLast(); fmLabels[1] = labels.getLast();
        addKnob(prefix + "_fm_feedback", "FM FEEDBACK", { x + 192, 486, 72, 64 }, amber);
        fmControls[2] = knobs.getLast(); fmLabels[2] = labels.getLast();
        addKnob(prefix + "_pd_shape", "PD SHAPE", { x + 16, 558, 80, 68 }, violet);
        pdShape = knobs.getLast(); pdShapeLabel = labels.getLast();

        const auto updateOscillator = [this, i, engine, waveform, pulseWidth, pulseLabel,
                                       wavetableButton, position, positionLabel, sampleButton, fmControls, fmLabels, pdShape, pdShapeLabel,
                                       samplePosition, samplePositionLabel, loopButton,
                                       granularButton, grainControls, grainLabels]
        {
            const bool sampleOn = sampleButton != nullptr && sampleButton->getToggleState();
            const auto& engineState = processor.getAPVTS();
            const auto legacyValue = engineState.getRawParameterValue("osc" + juce::String(i + 1) + "_engine")->load();
            const auto extendedValue = engineState.getRawParameterValue("osc" + juce::String(i + 1) + "_engine_ext")->load();
            const int engineValue = extendedValue >= 0.5f ? juce::roundToInt(extendedValue) + 3
                                                          : juce::roundToInt(legacyValue);
            if (engine->getSelectedId() != engineValue + 1)
                engine->setSelectedId(engineValue + 1, juce::dontSendNotification);
            const bool granularOn = granularButton != nullptr && granularButton->getToggleState();
            const bool wavetableOn = wavetableButton != nullptr && wavetableButton->getToggleState();
            const bool supportsWaveform = engine->getSelectedId() == 1 || engine->getSelectedId() == 3;
            const bool fmOn = engine->getSelectedId() == 5;
            const bool pdOn = engine->getSelectedId() == 6;
            const bool controlsOnPage = (currentPage == Page::oscillator && i < 3)
                                     || (currentPage == Page::mix && i == 3);
            if (pdShape != nullptr)
            {
                pdShape->setVisible(controlsOnPage && pdOn && !sampleOn && !wavetableOn);
                pdShapeLabel->setVisible(pdShape->isVisible());
            }
            engine->setVisible(controlsOnPage && !sampleOn && !wavetableOn);
            waveform->setVisible(controlsOnPage && !sampleOn && !wavetableOn && supportsWaveform);
            engine->setEnabled(!sampleOn && !wavetableOn);
            waveform->setEnabled(!sampleOn && !wavetableOn && supportsWaveform);
            pulseWidth->setEnabled(!sampleOn && !wavetableOn && supportsWaveform && waveform->getSelectedId() == 3);
            pulseWidth->setVisible(controlsOnPage && !sampleOn && !wavetableOn
                                   && supportsWaveform && waveform->getSelectedId() == 3);
            pulseLabel->setVisible(pulseWidth->isVisible());
            if (position != nullptr && positionLabel != nullptr)
            {
                position->setVisible(controlsOnPage && !sampleOn && wavetableOn);
                positionLabel->setVisible(controlsOnPage && !sampleOn && wavetableOn);
            }
            if (samplePosition != nullptr && samplePositionLabel != nullptr)
            {
                samplePosition->setVisible(controlsOnPage && sampleOn && !granularOn);
                samplePositionLabel->setVisible(controlsOnPage && sampleOn && !granularOn);
            }
            if (loopButton != nullptr)
                loopButton->setVisible(controlsOnPage && sampleOn);
            if (granularButton != nullptr)
                granularButton->setVisible(controlsOnPage && sampleOn);
            for (std::size_t control = 0; control < fmControls.size(); ++control)
            {
                if (fmControls[control] != nullptr)
                {
                    fmControls[control]->setVisible(controlsOnPage && fmOn && !sampleOn && !wavetableOn);
                    fmLabels[control]->setVisible(fmControls[control]->isVisible());
                }
            }
            for (std::size_t control = 0; control < grainControls.size(); ++control)
            {
                if (grainControls[control] != nullptr)
                {
                    grainControls[control]->setVisible(controlsOnPage && sampleOn && granularOn);
                    grainLabels[control]->setVisible(controlsOnPage && sampleOn && granularOn);
                }
            }
            if (wavetableButton != nullptr)
                wavetableButton->setVisible(controlsOnPage && !sampleOn);
            repaint();
        };
        engine->onChange = updateOscillator;
        waveform->onChange = updateOscillator;
        if (static_cast<std::size_t>(i) < oscillatorModeUpdates.size())
            oscillatorModeUpdates[static_cast<std::size_t>(i)] = updateOscillator;
        if (wavetableButton != nullptr)
            wavetableButton->onClick = updateOscillator;
        if (sampleButton != nullptr)
            sampleButton->onClick = updateOscillator;
        if (granularButton != nullptr)
            granularButton->onClick = updateOscillator;
        updateOscillator();
    }

    addChoice("sub_wave", "Sub waveform", { "Sine", "Square" }, { 882, 156, 100, 24 });
    addChoice("sub_octave", "Sub octave", { "-1 octave", "-2 octaves" }, { 882, 186, 100, 24 });
    addKnob("sub_level", "SUB LEVEL", { 1052, 142, 72, 66 }, mint);

    samplerDisplay = std::make_unique<SamplerDisplay>(processor);
    samplerDisplay->setBounds(880, 278, 246, 58);
    addAndMakeVisible(*samplerDisplay);
    samplerLoopButton.setComponentID("sampler_loop");
    samplerLoopButton.setTooltip("Loop the sampler sample while the note is held");
    samplerLoopButton.setClickingTogglesState(true);
    samplerLoopButton.setColour(juce::TextButton::buttonOnColourId, amber.withAlpha(0.55f));
    samplerLoopButton.setBounds(1070, 241, 56, 22);
    addAndMakeVisible(samplerLoopButton);
    samplerLoopAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), "sampler_loop", samplerLoopButton);
    addKnob("noise_level", "LEVEL", { 878, 348, 50, 72 }, amber);
    addKnob("sampler_root", "ROOT", { 928, 348, 50, 72 }, amber);
    knobs.getLast()->textFromValueFunction = [](double value)
    {
        return juce::MidiMessage::getMidiNoteName(juce::roundToInt(value), true, true, 3);
    };
    knobs.getLast()->updateText();
    addKnob("sampler_tune", "TUNE", { 978, 348, 50, 72 }, amber);
    knobs.getLast()->textFromValueFunction = [](double value)
    {
        return (value > 0.0 ? "+" : "") + juce::String(value, 1) + " st";
    };
    knobs.getLast()->updateText();
    addKnob("sampler_start", "START", { 1028, 348, 50, 72 }, amber);
    knobs.getLast()->textFromValueFunction = [](double value)
    {
        return juce::String(juce::roundToInt(value * 100.0)) + "%";
    };
    knobs.getLast()->valueFromTextFunction = [](const juce::String& text)
    {
        return text.getDoubleValue() / 100.0;
    };
    knobs.getLast()->updateText();
    addKnob("sampler_pan", "PAN", { 1078, 348, 50, 72 }, blue);

    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String(i + 1);
        const int x = 38 + i * 187;
        addChoice("filter" + n + "_type", "Filter " + n + " type",
                  { "Low-pass", "Band-pass", "High-pass", "Bypass" },
                  { x, 376, 166, 26 });
        addKnob("cutoff" + n, "CUTOFF " + n, { x + 4, 410, 66, 68 }, blue);
        knobs.getLast()->getProperties().set("knobStyle", 4);
        addKnob("resonance" + n, "RES " + n, { x + 96, 410, 66, 68 }, blue);
        knobs.getLast()->getProperties().set("knobStyle", 4);
    }

    const juce::StringArray envIds { "attack", "decay", "sustain", "release" };
    const juce::StringArray envNames { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
    for (int i = 0; i < envIds.size(); ++i)
        addKnob(envIds[i], envNames[i], { 439 + i * 78, 410, 64, 68 }, violet);

    addKnob("lfo_rate", "LFO RATE", { 795, 410, 68, 68 }, amber);
    addKnob("lfo_depth", "LFO DEPTH", { 898, 410, 68, 68 }, amber);
    for (int i = 1; i <= 8; ++i)
        addKnob("macro" + juce::String(i), "MACRO " + juce::String(i),
                { 285 + (i - 1) * 100, 190, 72, 72 }, mint);
    // Hybrid bus: dedicated post-source level and pan controls for the five layers.
    for (int i = 1; i <= 5; ++i)
    {
        const auto prefix = "hybrid_layer" + juce::String(i);
        const int x = 12 + (i - 1) * 224;
        addKnob(prefix + "_gain", "L" + juce::String(i) + " GAIN", { x, 610, 66, 54 }, mint);
        addKnob(prefix + "_pan", "L" + juce::String(i) + " PAN", { x + 78, 610, 66, 54 }, blue);
    }
    addKnob("master", "MASTER", { 1030, 410, 68, 68 }, mint);
    addKnob("glide", "GLIDE", { 1030, 500, 68, 68 }, mint);
    addKnob("transpose", "TRANSPOSE", { 850, 500, 68, 68 }, mint);
    addKnob("bend_range", "BEND RANGE", { 940, 500, 68, 68 }, mint);

    addKnob("fx_drive", "DRIVE", { 60, 410, 72, 68 }, amber);
    addKnob("fx_drive_mix", "DRIVE MIX", { 160, 410, 72, 68 }, amber);
    addKnob("fx_delay_time", "TIME", { 400, 410, 72, 68 }, blue);
    addKnob("fx_delay_feedback", "FEEDBACK", { 500, 410, 72, 68 }, blue);
    addKnob("fx_delay_mix", "DELAY MIX", { 600, 410, 72, 68 }, blue);
    addKnob("fx_reverb_room", "ROOM", { 780, 410, 72, 68 }, violet);
    addKnob("fx_reverb_damping", "DAMPING", { 880, 410, 72, 68 }, violet);
    addKnob("fx_reverb_mix", "REVERB MIX", { 980, 410, 72, 68 }, violet);

    const auto addRackButton = [this](const juce::String& id, const juce::String& text)
    {
        auto* button = rackButtons.add(new juce::TextButton(text));
        button->setComponentID(id);
        button->setClickingTogglesState(true);
        button->setTooltip(id == "rack_enabled" ? "Enable the rack" : "Enable this rack slot");
        addAndMakeVisible(button);
        rackButtonAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
            processor.getAPVTS(), id, *button));
        button->onStateChange = [button, isRack = id == "rack_enabled"]
        {
            button->setButtonText(isRack ? (button->getToggleState() ? "RACK ON" : "RACK OFF")
                                         : (button->getToggleState() ? "ON" : "OFF"));
        };
        button->onStateChange();
    };
    addRackButton("rack_enabled", "RACK ON");
    addKnob("rack_input", "INPUT", {}, mint);
    addKnob("rack_output", "OUTPUT", {}, mint);
    addKnob("rack_mix", "RACK MIX", {}, blue);
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto id = [i](const char* suffix) { return coresynth::effects::slotParameterId(i, suffix); };
        auto* choice = choices.add(new juce::ComboBox());
        choice->setComponentID(id("type"));
        choice->setName("Rack slot " + juce::String(static_cast<int>(i + 1)) + " effect");
        choice->setTooltip("Select an implemented effect");
        choice->addItem("Empty", 1);
        choice->addItem("Saturator", 2);
        choice->addItem("Stereo delay", 3);
        choice->addItem("Gain utility", 4);
        choice->addItem("DC remover", 5);
        choice->addItem("Low pass", 6);
        choice->addItem("High pass", 7);
        choice->addItem("Band pass", 8);
        choice->addItem("Notch", 9);
        choice->addItem("Parametric EQ", 10);
        choice->addItem("Graphic EQ", 11);
        choice->addItem("Wavefolder", 12);
        addAndMakeVisible(choice);
        auto attachment = std::make_unique<juce::ParameterAttachment>(
            *processor.getAPVTS().getParameter(id("type")),
            [this, choice, i](float value)
            {
                const auto type = juce::roundToInt(value);
                choice->setSelectedId(type >= 0 && type <= 10 ? type + 1 : 0, juce::dontSendNotification);
                if (type > 10)
                    choice->setText("Unavailable " + juce::String(type), juce::dontSendNotification);
                updateRackSlotVisibility(i);
                repaint();
            });
        auto* attachmentPtr = attachment.get();
        choice->onChange = [this, choice, attachmentPtr, i]
        {
            if (choice->getSelectedId() > 0)
                attachmentPtr->setValueAsCompleteGesture(static_cast<float>(choice->getSelectedId() - 1));
            updateRackSlotVisibility(i);
            repaint();
        };
        attachment->sendInitialUpdate();
        rackTypeAttachments.push_back(std::move(attachment));
        addRackButton(id("enabled"), "ON");
        auto* editEq = rackEqEditButtons.add(new juce::TextButton("EDIT EQ"));
        editEq->setComponentID(id("eq_edit"));
        editEq->setName("Edit rack slot " + juce::String(static_cast<int>(i + 1)) + " parametric EQ");
        editEq->setTooltip("Show this slot's three parametric EQ bands");
        editEq->onClick = [this, i]
        {
            selectedRackEqSlot = static_cast<int>(i);
            updateRackEqSelection();
            repaint();
        };
        addChildComponent(editEq);
        for (const int direction : { -1, 1 })
        {
            auto* move = rackMoveButtons.add(new juce::TextButton(direction < 0 ? "UP" : "DOWN"));
            move->setComponentID(id(direction < 0 ? "up" : "down"));
            move->setTooltip(direction < 0 ? "Move slot earlier" : "Move slot later");
            move->onClick = [this, i, direction]
            {
                std::array<std::size_t, coresynth::effects::EffectsRackCore::slotCount> order {};
                std::array<int, coresynth::effects::EffectsRackCore::slotCount> ranks {};
                for (std::size_t j = 0; j < order.size(); ++j)
                {
                    order[j] = j;
                    const auto value = processor.getAPVTS().getRawParameterValue(
                        coresynth::effects::slotParameterId(j, "position"))->load();
                    ranks[j] = std::isfinite(value) ? static_cast<int>(juce::jlimit(0.0f, 7.0f, value))
                                                    : static_cast<int>(j);
                }
                std::sort(order.begin(), order.end(), [&ranks](std::size_t a, std::size_t b)
                {
                    return ranks[a] != ranks[b] ? ranks[a] < ranks[b] : a < b;
                });
                const auto found = std::find(order.begin(), order.end(), i);
                const auto position = static_cast<int>(found - order.begin());
                const auto next = position + direction;
                if (next < 0 || next >= static_cast<int>(order.size()))
                    return;
                std::swap(order[static_cast<std::size_t>(position)], order[static_cast<std::size_t>(next)]);
                for (std::size_t j = 0; j < order.size(); ++j)
                {
                    auto* parameter = processor.getAPVTS().getParameter(
                        coresynth::effects::slotParameterId(order[j], "position"));
                    parameter->beginChangeGesture();
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(j)));
                    parameter->endChangeGesture();
                }
            };
            addAndMakeVisible(move);
        }
        for (const auto* suffix : { "position", "mix", "drive", "bias", "time", "feedback",
                                    "gain_db", "dc_cutoff", "filter_frequency", "filter_q" })
        {
            addKnob(id(suffix), suffix, {}, mint);
            auto* slider = knobs.getLast();
            slider->setSliderStyle(juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 47, 20);
            if (juce::String(suffix) == "filter_frequency")
            {
                slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 20);
                slider->setNumDecimalPlacesToDisplay(0);
                slider->setTextValueSuffix(" Hz");
                slider->textFromValueFunction = [](double value) { return juce::String(value, 0); };
                slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
                slider->setTooltip("Filter frequency in Hz (limited below Nyquist at low sample rates)");
                slider->updateText();
            }
            else if (juce::String(suffix) == "filter_q")
            {
                slider->setNumDecimalPlacesToDisplay(2);
                slider->textFromValueFunction = [](double value) { return juce::String(value, 2); };
                slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
                slider->setTooltip("Filter Q (resonance / bandwidth)");
                slider->updateText();
            }
            if (juce::String(suffix) == "position")
            {
                slider->textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value) + 1); };
                slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() - 1.0; };
                slider->setTooltip("Order rank (ties use slot number)");
                slider->updateText();
            }
        }
        for (int b = 0; b < 3; ++b)
            for (const auto* field : { "frequency", "q", "gain" })
            {
                const auto paramId = coresynth::effects::eqParameterId(i, b, field);
                const auto description = "Parametric band " + juce::String(b + 1) + " "
                    + (juce::String(field) == "frequency" ? "frequency (Hz)"
                       : juce::String(field) == "q" ? "Q" : "gain (dB)");
                addKnob(paramId, description, {}, mint);
                auto* slider = knobs.getLast();
                slider->setSliderStyle(juce::Slider::LinearHorizontal);
                slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 20);
                slider->setName(description);
                slider->setTooltip(description + " (frequency is limited below Nyquist)");
                const int decimals = juce::String(field) == "frequency" ? 0
                                   : juce::String(field) == "q" ? 2 : 1;
                slider->setNumDecimalPlacesToDisplay(decimals);
                slider->textFromValueFunction = [decimals](double value) { return juce::String(value, decimals); };
                slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
                slider->updateText();
            }
        constexpr std::array<int, 5> frequencies {100, 250, 500, 1000, 2000};
        for (int b = 0; b < 5; ++b)
        {
            const auto paramId = coresynth::effects::eqParameterId(i, b, "gain", true);
            const auto description = "Graphic EQ " + juce::String(frequencies[static_cast<std::size_t>(b)]) + " Hz gain (dB)";
            addKnob(paramId, description, {}, mint);
            auto* slider = knobs.getLast();
            slider->setSliderStyle(juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, 20);
            slider->setName(description);
            slider->setTooltip(description);
            slider->setNumDecimalPlacesToDisplay(1);
            slider->textFromValueFunction = [](double value) { return juce::String(value, 1); };
            slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
            slider->updateText();
        }
    }

    for (int i = 1; i <= coresynth::modulation::routeCount; ++i)
    {
        const auto prefix = "mod_route" + juce::String(i);
        addChoice(prefix + "_source", "Route " + juce::String(i) + " source",
                  coresynth::modulation::allSourceNames(), {});
        auto* routeSource = choices.getLast();
        bindRouteSource(*routeSource, i - 1);
        addChoice(prefix + "_destination", "Route " + juce::String(i) + " destination",
                  coresynth::modulation::destinationNames(), {});
        addChoice(prefix + "_aux_destination", "Route " + juce::String(i) + " additional target",
                  { "None", "Sub", "Sampler" }, {});
        addChoice(prefix + "_sample_destination", "Route " + juce::String(i) + " sample scan target",
                  { "None", "OSC 1", "OSC 2", "OSC 3" }, {});
        addChoice(prefix + "_macro_source", "Route " + juce::String(i) + " macro source overrides source",
                  { "None", "Macro 1", "Macro 2", "Macro 3", "Macro 4",
                    "Macro 5", "Macro 6", "Macro 7", "Macro 8" }, {});
        auto* macroSource = choices.getLast();
        macroSource->onChange = [routeSource, macroSource]
        {
            routeSource->setEnabled(macroSource->getSelectedItemIndex() == 0);
        };
        macroSource->onChange();
        addKnob(prefix + "_depth", "DEPTH", { 0, 0, 68, 55 }, violet);
    }

    const std::array<juce::Colour, coresynth::modulation::lfoCount> lfoColours { amber, mint, magenta };
    for (int i = 0; i < coresynth::modulation::lfoCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const auto number = juce::String(i + 1);
        addAndMakeVisible(modulationDisplays.add(new ModulationDisplay(processor, i, lfoColours[index])));
        addChoice(coresynth::modulation::lfoShapeIds[index], "LFO " + number + " shape",
                  coresynth::modulation::lfoShapeNames(), {});
        addChoice(coresynth::modulation::lfoDivisionIds[index], "LFO " + number + " sync division",
                  coresynth::modulation::lfoSyncNames(), {});
        auto* sync = lfoSyncButtons.add(new juce::TextButton("SYNC"));
        sync->setComponentID(coresynth::modulation::lfoSyncIds[index]);
        sync->setClickingTogglesState(true);
        sync->setTooltip("Sync LFO " + number + " to host tempo");
        sync->setColour(juce::TextButton::buttonOnColourId, lfoColours[index].withAlpha(0.45f));
        sync->setColour(juce::TextButton::textColourOnId, foreground);
        addAndMakeVisible(sync);
        lfoSyncAttachments.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(
            processor.getAPVTS(), coresynth::modulation::lfoSyncIds[index], *sync));
        if (i > 0)
            addKnob(coresynth::modulation::lfoRateIds[index], "RATE", {}, lfoColours[index]);
    }
    const std::array<juce::Colour, coresynth::modulation::modEnvelopeCount> envelopeColours { blue, violet };
    for (int i = 0; i < coresynth::modulation::modEnvelopeCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        addAndMakeVisible(modulationDisplays.add(new ModulationDisplay(
            processor, coresynth::modulation::lfoCount + i, envelopeColours[index])));
        addKnob(coresynth::modulation::modEnvelopeAttackIds[index], "ATTACK", {}, envelopeColours[index]);
        addKnob(coresynth::modulation::modEnvelopeDecayIds[index], "DECAY", {}, envelopeColours[index]);
        addKnob(coresynth::modulation::modEnvelopeSustainIds[index], "SUSTAIN", {}, envelopeColours[index]);
        addKnob(coresynth::modulation::modEnvelopeReleaseIds[index], "RELEASE", {}, envelopeColours[index]);
    }

    {
        using namespace coresynth::modulation;
        const auto haloStyle = [](juce::Slider* knob)
        {
            knob->getProperties().set("knobStyle", 13);
            knob->setColour(juce::Slider::textBoxTextColourId, haloInk);
        };
        for (int i = 0; i < haloStageCount; ++i)
        {
            const auto number = juce::String(i + 1);
            for (const bool level : { true, false })
            {
                addKnob(level ? haloLevelId(i) : haloTimeId(i), (level ? "LEVEL " : "TIME ") + number,
                        haloKnobBounds(i, level), level ? amber : blue);
                auto* knob = knobs.getLast();
                knob->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                knob->setPopupDisplayEnabled(true, true, this);
                haloStyle(knob);
                labels.getLast()->setVisible(false);
            }
        }
        addKnob("halo_mult", "MULT", { 860, 172, 64, 82 }, amber);
        addKnob("halo_slew", "SLEW", { 990, 172, 64, 82 }, amber);
        addKnob("halo_stages", "STAGES", { 860, 322, 64, 82 }, amber);
        addKnob("halo_loop", "LOOP TO", { 990, 322, 64, 82 }, amber);
        addKnob("halo_pitch", "PITCH", { 664, 472, 64, 82 }, amber);
        addKnob("halo_cutoff", "CUTOFF", { 920, 472, 64, 82 }, amber);
        addKnob("halo_amp", "VCA", { 1030, 472, 64, 82 }, amber);
        for (auto* knob : knobs)
            if (knob->getComponentID().startsWith("halo_") && !knob->getComponentID().startsWith("halo_t")
                && !knob->getComponentID().startsWith("halo_v"))
            {
                haloStyle(knob);
                for (auto* label : labels)
                    if (label->getComponentID() == knob->getComponentID() + "_label")
                        label->setColour(juce::Label::textColourId, haloInk);
            }
        addChoice("halo_range", "HALO-16 time range", haloRangeNames(), { 660, 196, 150, 28 });
        addChoice("halo_mode", "HALO-16 cycle mode", haloModeNames(), { 660, 346, 150, 28 });
        addChoice("halo_quantise", "HALO-16 pitch quantiser", haloQuantiseNames(), { 760, 496, 136, 28 });

        haloDisplay = std::make_unique<HaloDisplay>(processor);
        haloDisplay->setBounds(juce::Rectangle<int>(184, 118).withCentre(
            juce::Point<float>(haloCentreX, haloCentreY).roundToInt()));
        haloDisplay->onStageChanged = [this](int previous, int stage)
        {
            for (const auto s : { previous, stage })
                if (s >= 0)
                    repaint(juce::Rectangle<int>(20, 20).withCentre(haloPoint(s, haloLedRadius).roundToInt()));
        };
        addChildComponent(*haloDisplay);
    }

    addKnob("spectral_blur", "BLUR", { 230, 270, 92, 82 }, violet);
    addKnob("spectral_shift", "SHIFT", { 500, 270, 92, 82 }, violet);
    addKnob("spectral_mix", "WET", { 770, 270, 92, 82 }, mint);
    addChoice("spectral_freeze", "SPECTRAL FREEZE",
              { "OFF", "ON" }, { 230, 430, 170, 30 });

    addKnob("halo_swing", "SWING", { 690, 250, 92, 82 }, blue);
    addKnob("halo_ratchet", "RATCHET", { 850, 250, 92, 82 }, amber);
    addKnob("halo_probability", "CHANCE", { 1010, 250, 92, 82 }, violet);
    addChoice("halo_direction", "HALO DIRECTION",
              coresynth::modulation::haloDirectionNames(), { 690, 430, 210, 30 });

    resized();
    refreshPresetList();
    startTimerHz(5);
}

CORESynthAudioProcessorEditor::~CORESynthAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void CORESynthAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (backgroundCache.getWidth() != getWidth() || backgroundCache.getHeight() != getHeight())
    {
        backgroundCache = juce::Image(juce::Image::RGB, juce::jmax(1, getWidth()), juce::jmax(1, getHeight()), false);
        juce::Graphics bg(backgroundCache);
        const auto w = static_cast<float>(getWidth());
        const auto h = static_cast<float>(getHeight());
        bg.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(15, 18, 28), 0.0f, 0.0f,
                                                 background, 0.0f, h, false));
        bg.fillAll();
        bg.setGradientFill(juce::ColourGradient(mint.withAlpha(0.10f), w * 0.18f, h * 0.12f,
                                                 mint.withAlpha(0.0f), w * 0.70f, h * 0.55f, true));
        bg.fillAll();
        bg.setGradientFill(juce::ColourGradient(violet.withAlpha(0.11f), w * 0.86f, h * 0.92f,
                                                 violet.withAlpha(0.0f), w * 0.30f, h * 0.30f, true));
        bg.fillAll();
        bg.setGradientFill(juce::ColourGradient(magenta.withAlpha(0.05f), w * 0.55f, h * 0.50f,
                                                 magenta.withAlpha(0.0f), w * 0.95f, h * 0.10f, true));
        bg.fillAll();
        bg.setColour(juce::Colours::white.withAlpha(0.022f));
        for (int y = 116; y < getHeight(); y += 18)
            for (int x = 10; x < getWidth(); x += 18)
                bg.fillRect(x, y, 1, 1);

        bg.setGradientFill(juce::ColourGradient(juce::Colour::fromRGB(18, 22, 33), 0.0f, 0.0f,
                                                 juce::Colour::fromRGB(9, 11, 17), 0.0f, 58.0f, false));
        bg.fillRect(0.0f, 0.0f, w, 58.0f);
        juce::ColourGradient headerLine(mint.withAlpha(0.0f), 0.0f, 58.0f, violet.withAlpha(0.0f), w, 58.0f, false);
        headerLine.addColour(0.15, mint.withAlpha(0.85f));
        headerLine.addColour(0.55, violet.withAlpha(0.6f));
        headerLine.addColour(0.85, magenta.withAlpha(0.35f));
        bg.setGradientFill(headerLine);
        bg.fillRect(0.0f, 57.0f, w, 1.0f);
        headerLine.multiplyOpacity(0.18f);
        bg.setGradientFill(headerLine);
        bg.fillRect(0.0f, 58.0f, w, 6.0f);

        bg.setColour(juce::Colours::black.withAlpha(0.35f));
        bg.fillRoundedRectangle(14.0f, 62.0f, w - 28.0f, 38.0f, 9.0f);
        bg.setColour(juce::Colours::white.withAlpha(0.05f));
        bg.drawRoundedRectangle(14.5f, 62.5f, w - 29.0f, 37.0f, 9.0f, 1.0f);

        bg.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.0f), w * 0.5f, h * 0.45f,
                                                 juce::Colours::black.withAlpha(0.45f), 0.0f, 0.0f, true));
        bg.fillAll();
    }
    g.drawImageAt(backgroundCache, 0, 0);

    g.setColour(muted.withAlpha(0.8f));
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)).withExtraKerningFactor(0.14f));
    if (!rackStatus.isVisible())
        g.drawText("POLYPHONIC INSTRUMENT", 700, 20, 312, 18, juce::Justification::centredRight);

    if (const auto error = processor.getStateError(); error.isNotEmpty())
    {
        g.setColour(amber);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawFittedText("STATE ERROR: " + error, 20, 688, 1120, 20,
                         juce::Justification::centredLeft, 1);
    }

    switch (currentPage)
    {
        case Page::oscillator:
            for (int i = 0; i < 3; ++i)
            {
                const int x = 20 + i * 282;
                static const juce::StringArray moduleNames { "HELIX", "DUAL", "BLAST" };
                const juce::Rectangle<float> moduleArea { static_cast<float>(x), 112.0f, 272.0f, 262.0f };
                drawPanel(g, moduleArea, "OSC 0" + juce::String(i + 1) + "  /  " + moduleNames[i], {}, mint, 120.0f);
                drawModuleFaceplate(g, moduleArea, i + 1, mint);
                const auto prefix = "osc" + juce::String(i + 1);
                const bool sampleOn = processor.getAPVTS().getRawParameterValue(prefix + "_sample_enabled")->load() >= 0.5f;
                const bool wavetableOn = processor.getAPVTS().getRawParameterValue(prefix + "_wavetable")->load() >= 0.5f;
                const bool granularOn = processor.getAPVTS().getRawParameterValue(prefix + "_granular_enabled")->load() >= 0.5f;
                if (sampleOn && granularOn)
                {
                    g.setColour(juce::Colour::fromRGB(13, 22, 30).withAlpha(0.7f));
                    g.fillRoundedRectangle(static_cast<float>(x + 12), 231.0f, 248.0f, 47.0f, 4.0f);
                    g.setColour(violet.withAlpha(0.18f));
                    g.drawRoundedRectangle(static_cast<float>(x + 12), 231.0f, 248.0f, 47.0f, 4.0f, 1.0f);
                }
                else if (!sampleOn && wavetableOn)
                {
                    caption(g, "WAVETABLE MODE", x + 16, 212, 170);
                    caption(g, "TURN WT OFF FOR ENGINE SELECT", x + 16, 234, 240);
                }
                else if (!sampleOn)
                {
                    caption(g, "ENGINE", x + 16, 212, 116);
                    const auto engineType = static_cast<int>(
                        processor.getAPVTS().getRawParameterValue(prefix + "_engine")->load());
                    if (engineType == 0 || engineType == 2)
                        caption(g, "WAVEFORM", x + 140, 212, 116);
                    else
                        caption(g, "FIXED WAVE", x + 140, 234, 116);
                }
            }
            drawPanel(g, { 866.0f, 112.0f, 274.0f, 116.0f }, "SUB", {}, mint);
            drawTraceFaceplate(g, { 866.0f, 112.0f, 274.0f, 116.0f });
            drawSubScreen(g, { 990.0f, 156.0f, 54.0f, 54.0f },
                          processor.getAPVTS().getRawParameterValue("sub_wave")->load() >= 0.5f,
                          processor.getAPVTS().getRawParameterValue("sub_octave")->load() >= 0.5f, mint);
            drawPanel(g, { 866.0f, 234.0f, 274.0f, 218.0f }, "SAMPLER", {}, amber);
            drawTraceFaceplate(g, { 866.0f, 234.0f, 274.0f, 218.0f });
            for (int f = 0; f < 2; ++f)
            {
                const auto n = juce::String(f + 1);
                const juce::Rectangle<float> filterArea { 20.0f + static_cast<float>(f) * 282.0f, 388.0f, 272.0f, 262.0f };
                drawPanel(g, filterArea, "FILTER 0" + n, "SERIAL FILTER STAGE", blue);
                auto& state = processor.getAPVTS();
                drawFilterScreen(g, { filterArea.getX() + 16.0f, 480.0f, 240.0f, 54.0f },
                                 static_cast<int>(state.getRawParameterValue("filter" + n + "_type")->load()),
                                 state.getRawParameterValue("cutoff" + n)->load(),
                                 state.getRawParameterValue("resonance" + n)->load(), blue);
            }
            drawPanel(g, { 584.0f, 388.0f, 272.0f, 262.0f }, "AMPLITUDE ENVELOPE", "ADSR  /  PER VOICE", violet);
            drawFunctionGeneratorFaceplate(g, { 584.0f, 388.0f, 272.0f, 262.0f });
            drawPanel(g, { 866.0f, 458.0f, 274.0f, 192.0f }, "LFO", "RATE  /  DEPTH", amber);
            drawFunctionGeneratorFaceplate(g, { 866.0f, 458.0f, 274.0f, 192.0f });
            break;
        case Page::mix:
            for (int i = 0; i < 4; ++i)
            {
                drawPanel(g, { 20.0f + i * 282.0f, 142.0f, 272.0f, 470.0f },
                          i == 3 ? "OSC 04  /  LEGACY" : "CHANNEL  /  0" + juce::String(i + 1),
                          i == 3 ? "PRESERVED OSCILLATOR" : "LEVEL  +  STEREO POSITION", mint);
                drawAlphanumericReadout(g, { 36.0f + i * 282.0f, 566.0f, 240.0f, 40.0f }, oscillatorModelName(i));
                g.setColour(violet.withAlpha(0.35f));
                g.drawHorizontalLine(409, 100.0f + i * 282.0f, 276.0f + i * 282.0f);
                caption(g, "UNISON", 36 + i * 282, 401, 60);
            }
            break;
        case Page::effects:
            drawPanel(g, { 40.0f, 150.0f, 330.0f, 470.0f }, "SATURATION", "SOFT-CLIP DRIVE", amber);
            drawTraceFaceplate(g, { 40.0f, 150.0f, 330.0f, 470.0f });
            drawPanel(g, { 415.0f, 150.0f, 330.0f, 470.0f }, "STEREO DELAY", "TIME  /  FEEDBACK  /  MIX", blue);
            drawTraceFaceplate(g, { 415.0f, 150.0f, 330.0f, 470.0f });
            drawPanel(g, { 790.0f, 150.0f, 330.0f, 470.0f }, "REVERB", "ROOM  /  DAMPING  /  MIX", violet);
            drawTraceFaceplate(g, { 790.0f, 150.0f, 330.0f, 470.0f });
            break;
        case Page::rack:
        {
            drawPanel(g, { 20.0f, 115.0f, 1120.0f, 550.0f }, "SERIAL FX RACK",
                      "AFTER LEGACY FX  /  SLOT IDENTITIES ARE FIXED", mint);
            if (selectedRackEqSlot >= 0)
            {
                g.setColour(background.withAlpha(0.55f));
                g.fillRoundedRectangle(640.0f, 123.0f, 480.0f, 105.0f, 5.0f);
                g.setColour(border);
                g.drawRoundedRectangle(640.5f, 123.5f, 479.0f, 104.0f, 5.0f, 1.0f);
                caption(g, "PARAMETRIC EQ  /  SLOT " + juce::String(selectedRackEqSlot + 1),
                        650, 126, 400);
                for (int band = 0; band < 3; ++band)
                {
                    const int x = 650 + band * 155;
                    caption(g, "BAND " + juce::String(band + 1), x, 143, 125);
                    caption(g, "FREQ Hz", x, 160, 52);
                    caption(g, "Q", x, 180, 52);
                    caption(g, "GAIN dB", x, 200, 52);
                }
            }
            caption(g, "SLOT", 36, 233, 48);
            caption(g, "EFFECT", 92, 233, 130);
            caption(g, "ON", 238, 233, 45);
            caption(g, "ORDER", 293, 233, 70);
            bool saturatorVisible = false, delayVisible = false, utilityVisible = false, filterVisible = false;
            for (auto* choice : choices)
                if (choice->getComponentID().startsWith("rack")
                    && choice->getComponentID().endsWith("_type"))
                {
                    saturatorVisible = saturatorVisible || choice->getSelectedId() == 2;
                    delayVisible = delayVisible || choice->getSelectedId() == 3;
                    utilityVisible = utilityVisible || choice->getSelectedId() == 4 || choice->getSelectedId() == 5;
                    filterVisible = filterVisible || (choice->getSelectedId() >= 6 && choice->getSelectedId() <= 11);
                }
            if (saturatorVisible || delayVisible || utilityVisible || filterVisible)
                caption(g, "MIX", 375, 233, 100);
            if (saturatorVisible)
            {
                caption(g, "DRIVE", 490, 233, 100);
                caption(g, "BIAS", 600, 233, 100);
            }
            if (delayVisible)
            {
                caption(g, "TIME MS", 710, 233, 120);
                caption(g, "FEEDBACK", 850, 233, 120);
            }
            caption(g, "MOVE", 1000, 233, 100);
            for (int i = 0; i < 8; ++i)
            {
                caption(g, juce::String(i + 1), 46, 258 + i * 48, 30);
                for (auto* choice : choices)
                    if (choice->getComponentID() == coresynth::effects::slotParameterId(static_cast<std::size_t>(i), "type"))
                    {
                        if (choice->getSelectedId() == 4)
                            caption(g, "GAIN dB", 620, 258 + i * 48, 75);
                        else if (choice->getSelectedId() == 5)
                            caption(g, "CUTOFF Hz", 620, 258 + i * 48, 90);
                        else if (choice->getSelectedId() >= 6 && choice->getSelectedId() <= 9)
                        {
                            caption(g, "FREQ Hz", 620, 258 + i * 48, 90);
                            caption(g, "Q", 850, 258 + i * 48, 35);
                        }
                        else if (choice->getSelectedId() == 11)
                        {
                            g.setColour(juce::Colours::lightgrey);
                            g.setFont(juce::Font(juce::FontOptions(9.0f)));
                            const std::array<const char*, 5> names {"100 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz"};
                            for (int b = 0; b < 5; ++b)
                                g.drawText(juce::String(names[static_cast<std::size_t>(b)]) + " dB", 490 + b * 95, 246 + i * 48,
                                           90, 12, juce::Justification::centred);
                        }
                    }
            }
            break;
        }
        case Page::modulation:
        {
            const std::array<juce::Colour, 3> lfoColours { amber, mint, magenta };
            for (int i = 0; i < coresynth::modulation::lfoCount; ++i)
            {
                const auto x = static_cast<float>(20 + i * 375);
                const auto index = static_cast<std::size_t>(i);
                const bool synced = processor.getAPVTS().getRawParameterValue(
                    coresynth::modulation::lfoSyncIds[index])->load() >= 0.5f;
                drawPanel(g, { x, 112.0f, 370.0f, 298.0f }, "LFO  /  0" + juce::String(i + 1),
                          synced ? "TEMPO SYNC" : "FREE RUN", lfoColours[index]);
                drawQuadLfoStrip(g, { x + 8.0f, 318.0f, 354.0f, 86.0f }, lfoColours[index]);
                if (i == 0)
                {
                    caption(g, "SHAPE  /  SYNC  /  DIVISION", 36, 274, 300);
                }
            }
            const std::array<juce::Colour, 2> envelopeColours { blue, violet };
            for (int i = 0; i < coresynth::modulation::modEnvelopeCount; ++i)
            {
                const juce::Rectangle<float> envelopeArea { static_cast<float>(20 + i * 570), 424.0f, 550.0f, 262.0f };
                drawPanel(g, envelopeArea,
                          "MOD ENVELOPE  /  0" + juce::String(i + 1), "ADSR  /  PER VOICE",
                          envelopeColours[static_cast<std::size_t>(i)]);
                drawFunctionGeneratorFaceplate(g, envelopeArea);
            }
            break;
        }
        case Page::matrix:
            drawPanel(g, { 20.0f, 130.0f, 1120.0f, 180.0f }, "MODULATION SOURCES",
                      "LFO  /  MACRO SELECTION OVERRIDES ROUTE SOURCE", amber);
            drawPanel(g, { 20.0f, 330.0f, 1120.0f, 350.0f }, "MODULATION MATRIX", {}, mint);
            caption(g, "SOURCE", 44, 365, 90);
            caption(g, "DESTINATION", 140, 365, 145);
            caption(g, "EXTRA", 291, 365, 80);
            caption(g, "MACRO", 377, 365, 78);
            caption(g, "DEPTH", 460, 365, 68);
            caption(g, "SOURCE", 590, 365, 90);
            caption(g, "DESTINATION", 686, 365, 145);
            caption(g, "EXTRA", 837, 365, 80);
            caption(g, "MACRO", 923, 365, 78);
            caption(g, "DEPTH", 1006, 365, 68);
            for (int i = 0; i < coresynth::modulation::routeCount; ++i)
                caption(g, "SCAN TARGET", (i < 4 ? 44 : 590) + 145,
                        382 + (i % 4) * 76 + 37, 100);
            for (int column = 0; column < 2; ++column)
            {
                // ATOM-style patch bus: a thick black rail with S-links joining each depth knob.
                const auto knobX = static_cast<float>((column == 0 ? 44 : 590) + 414 + 36);
                const auto railX = knobX + 44.0f;
                const auto firstY = 382.0f + 14.0f;
                const auto lastY = firstY + 3.0f * 76.0f;
                g.setColour(juce::Colour::fromRGB(6, 6, 7));
                g.drawLine(railX, firstY - 14.0f, railX, lastY + 14.0f, 5.0f);
                for (int row = 0; row < 4; ++row)
                {
                    const auto y = firstY + static_cast<float>(row) * 76.0f;
                    juce::Path link;
                    link.startNewSubPath(knobX + 18.0f, y);
                    link.cubicTo(knobX + 32.0f, y, railX - 14.0f, y + (row % 2 == 0 ? 10.0f : -10.0f), railX, y);
                    g.strokePath(link, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                                                            juce::PathStrokeType::rounded));
                    g.setColour(juce::Colour::fromRGB(150, 152, 156));
                    g.drawEllipse(railX - 4.0f, y - 4.0f, 8.0f, 8.0f, 1.4f);
                    g.setColour(juce::Colour::fromRGB(6, 6, 7));
                }
            }
            break;
        case Page::global:
            drawPanel(g, { 20.0f, 130.0f, 1120.0f, 230.0f }, "AMPLITUDE ENVELOPE", "ADSR", violet);
            drawPanel(g, { 20.0f, 380.0f, 1120.0f, 280.0f }, "VOICE  /  TUNING",
                      "16-VOICE POLYPHONY", mint);
            break;
        case Page::presets:
            drawPanel(g, { 40.0f, 130.0f, 1080.0f, 530.0f }, "FACTORY LIBRARY",
                      "200 ORIGINAL SOUNDS  /  FILTER BY FAMILY AND GENRE", mint);
            caption(g, "SOUND FAMILY", 82, 195, 220);
            caption(g, "GENRE", 368, 195, 220);
            caption(g, "SEARCH", 654, 195, 370);
            caption(g, "PRESET", 82, 286, 1000);
            break;
        case Page::performance:
            drawPanel(g, { 20.0f, 115.0f, 1120.0f, 550.0f }, "HALO PERFORMANCE",
                      "DIRECTION  /  SWING  /  RATCHET  /  PROBABILITY", amber);
            caption(g, "16-STAGE PERFORMANCE MODULATOR", 690, 200, 390);
            caption(g, "CHANCE CONTROLS HOW OFTEN EACH STEP FIRES", 690, 510, 390);
            break;
        case Page::spectral:
            drawPanel(g, { 20.0f, 115.0f, 1120.0f, 550.0f }, "SPECTRAL ENGINE",
                      "STFT  /  FREEZE  /  BLUR  /  PITCH SHIFT  /  STEREO", violet);
            caption(g, "FFT 1024  /  HOP 256", 230, 200, 300);
            caption(g, "FIXED LATENCY 1024 SAMPLES  /  21.3 ms AT 48 kHz", 230, 510, 650);
            break;
        case Page::modular:
        {
            using namespace coresynth::modulation;
            const juce::Rectangle<float> plate { 20.0f, 112.0f, 1120.0f, 556.0f };
            juce::DropShadow(juce::Colours::black.withAlpha(0.6f), 18, { 0, 6 })
                .drawForRectangle(g, plate.toNearestInt());
            drawAluminiumPlate(g, plate, 8.0f);
            for (const auto& screw : { juce::Point<float>(34.0f, 126.0f), juce::Point<float>(1126.0f, 126.0f),
                                       juce::Point<float>(34.0f, 654.0f), juce::Point<float>(1126.0f, 654.0f) })
            {
                g.setColour(juce::Colour::fromRGB(120, 126, 134));
                g.fillEllipse(screw.x - 5.0f, screw.y - 5.0f, 10.0f, 10.0f);
                g.setColour(juce::Colour::fromRGB(70, 74, 80));
                g.drawLine(screw.x - 3.5f, screw.y, screw.x + 3.5f, screw.y, 1.4f);
            }

            g.setColour(haloInk);
            g.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)).withExtraKerningFactor(0.18f));
            g.drawText(juce::String::fromUTF8("\xe2\x80\xa2 HALO-16 \xe2\x80\xa2"), 48, 124, 260, 22,
                       juce::Justification::centredLeft);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.12f));
            g.drawText("CIRCULAR 16-STAGE", 48, 146, 210, 13, juce::Justification::centredLeft);
            g.drawText("FUNCTION GENERATOR", 48, 159, 210, 13, juce::Justification::centredLeft);
            g.drawText("OUTER RING  LEVEL", 48, 624, 200, 13, juce::Justification::centredLeft);
            g.drawText("INNER RING  TIME", 48, 638, 200, 13, juce::Justification::centredLeft);

            const juce::Point<float> centre { haloCentreX, haloCentreY };
            g.setColour(haloInk.withAlpha(0.85f));
            g.drawEllipse(juce::Rectangle<float>(haloPlateRadius * 2.0f, haloPlateRadius * 2.0f).withCentre(centre), 1.6f);
            g.drawEllipse(juce::Rectangle<float>(haloLedRadius * 2.0f, haloLedRadius * 2.0f).withCentre(centre), 1.0f);
            g.setColour(haloInk.withAlpha(0.35f));
            g.drawEllipse(juce::Rectangle<float>(112.0f * 2.0f, 112.0f * 2.0f).withCentre(centre), 1.0f);
            const auto stages = juce::jlimit(1, haloStageCount,
                                             juce::roundToInt(processor.getAPVTS().getRawParameterValue("halo_stages")->load()));
            const auto loopStage = juce::jlimit(1, stages,
                                                juce::roundToInt(processor.getAPVTS().getRawParameterValue("halo_loop")->load())) - 1;
            const auto activeStage = processor.getHaloDisplayStage();
            for (int i = 0; i < haloStageCount; ++i)
            {
                const auto divider = juce::MathConstants<float>::twoPi * (static_cast<float>(i) + 0.5f) / 16.0f;
                const auto inner = juce::Point<float>(haloCentreX + std::sin(divider) * 114.0f,
                                                      haloCentreY - std::cos(divider) * 114.0f);
                const auto outer = juce::Point<float>(haloCentreX + std::sin(divider) * haloPlateRadius,
                                                      haloCentreY - std::cos(divider) * haloPlateRadius);
                g.setColour(haloInk.withAlpha(0.4f));
                g.drawLine({ inner, outer }, 0.9f);
                const bool used = i < stages;
                const auto label = haloPoint(i, 243.0f);
                g.setColour(used ? (i == loopStage ? violet.darker(0.4f) : haloInk) : haloInk.withAlpha(0.3f));
                g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
                g.drawText(juce::String(i + 1), juce::Rectangle<float>(22.0f, 14.0f).withCentre(label),
                           juce::Justification::centred);
                drawHaloLed(g, i, i == activeStage);
            }
            const juce::Rectangle<float> controls { 640.0f, 150.0f, 476.0f, 500.0f };
            g.setColour(haloInk.withAlpha(0.6f));
            g.drawRoundedRectangle(controls, 6.0f, 1.2f);
            const auto section = [&g](const juce::String& title, float y)
            {
                g.setColour(haloInk);
                g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)).withExtraKerningFactor(0.16f));
                g.drawText(title, 656, static_cast<int>(y), 200, 14, juce::Justification::centredLeft);
                g.setColour(haloInk.withAlpha(0.35f));
                g.drawHorizontalLine(static_cast<int>(y + 16.0f), 656.0f, 1100.0f);
            };
            section("TIME BASE", 154.0f);
            section("SEQUENCE", 304.0f);
            section("CV OUTPUTS  /  PER VOICE", 454.0f);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)).withExtraKerningFactor(0.1f));
            g.setColour(haloInk);
            g.drawText("RANGE", 660, 180, 150, 14, juce::Justification::centredLeft);
            g.drawText("MODE", 660, 330, 150, 14, juce::Justification::centredLeft);
            g.drawText("SCALE", 760, 480, 136, 14, juce::Justification::centredLeft);
            g.setColour(haloInk.withAlpha(0.7f));
            g.drawFittedText("Each voice runs its own ring from stage 1 on note-on. "
                             "PITCH is quantised to SCALE, CUTOFF sweeps +/- 4 octaves, VCA gates the level.",
                             656, 594, 444, 40, juce::Justification::centredLeft, 2);
            break;
        }
    }

    for (auto* knob : knobs)
    {
        if (!knob->isVisible() || static_cast<int>(knob->getProperties().getWithDefault("knobStyle", 0)) <= 0
            || static_cast<int>(knob->getProperties().getWithDefault("knobStyle", 0)) >= 11)
            continue;
        const auto bounds = knob->getBounds().toFloat();
        const auto rotaryHeight = bounds.getHeight() - 18.0f;
        const auto radius = (juce::jmin(bounds.getWidth(), rotaryHeight) - 4.0f) * 0.5f;
        if (radius < 12.0f)
            continue;
        const auto variant = static_cast<int>(static_cast<juce::uint32>(knob->getComponentID().hashCode()) % 4u);
        drawKnobOrnament(g, { bounds.getCentreX(), bounds.getY() + rotaryHeight * 0.5f }, radius, variant,
                         knob->findColour(juce::Slider::rotarySliderFillColourId));
    }
}

void CORESynthAudioProcessorEditor::resized()
{
    const auto setKnob = [this](const juce::String& id, juce::Rectangle<int> bounds)
    {
        for (auto* knob : knobs)
            if (knob->getComponentID() == id)
                knob->setBounds(bounds);
        const bool oscillatorControl = id.startsWith("osc");
        for (auto* label : labels)
            if (label->getComponentID() == id + "_label")
            {
                if (id == "master")
                    label->setBounds(1023, 43, 62, 12);
                else
                    label->setBounds(bounds.getX() - (oscillatorControl ? 0 : 27), bounds.getBottom(),
                                     bounds.getWidth() + (oscillatorControl ? 0 : 54), 17);
            }
    };
    const auto setChoice = [this](const juce::String& id, juce::Rectangle<int> bounds)
    {
        for (auto* choice : choices)
            if (choice->getComponentID() == id)
                choice->setBounds(bounds);
    };

    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setBounds(20 + i * 100, 66, 94, 30);
    presetChoice.setBounds(286, 15, 390, 30);
    rackStatus.setBounds(700, 20, 312, 18);
    masterMeter.setBounds(1093, 5, 23, 48);
    for (int i = 0; i < 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i + 1);
        const int x = 20 + i * 282;
        setChoice(prefix + "_engine", { x + 16, 229, 116, 27 });
        setChoice(prefix + "_type", { x + 140, 229, 116, 27 });
        setKnob(prefix + "_detune", { x + 16, 280, 72, 72 });
        setKnob(prefix + "_level", { x + 100, 280, 72, 72 });
        setKnob(prefix + "_pulse_width", { x + 184, 280, 72, 72 });
        setKnob(prefix + "_wt_position", { x + 184, 280, 72, 72 });
        setKnob(prefix + "_sample_position", { x + 184, 280, 72, 72 });
        setKnob(prefix + "_pan", { x + 152, 260, 90, 90 });
        if (i < wavetableButtons.size())
        {
            wavetableButtons[i]->setBounds(x + 146, 117, 44, 25);
            sampleButtons[i]->setBounds(x + 194, 117, 62, 25);
            sampleLoopButtons[i]->setBounds(x + 16, 208, 94, 22);
            granularButtons[i]->setBounds(x + 118, 208, 72, 22);
        }
        for (auto* display : waveDisplays)
            if (display->getComponentID() == prefix + "_display")
                display->setBounds(x + 16, 146, 240, 60);
    }
    for (int i = 0; i < coresynth::modulation::routeCount; ++i)
    {
        const auto prefix = "mod_route" + juce::String(i + 1);
        const int columnX = i < 4 ? 44 : 590;
        const int rowY = 382 + (i % 4) * 76;
        setChoice(prefix + "_source", { columnX, rowY, 90, 28 });
        setChoice(prefix + "_destination", { columnX + 96, rowY, 145, 28 });
        setChoice(prefix + "_aux_destination", { columnX + 247, rowY, 80, 28 });
        setChoice(prefix + "_sample_destination", { columnX + 247, rowY + 31, 80, 28 });
        setChoice(prefix + "_macro_source", { columnX + 333, rowY, 78, 28 });
        setKnob(prefix + "_depth", { columnX + 414, rowY - 7, 72, 60 });
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto suffix = juce::String(i + 1);
        const int x = 20 + i * 282;
        setChoice("filter" + suffix + "_type", { x + 16, 446, 240, 28 });
        setKnob("cutoff" + suffix, { x + 22, 540, 80, 80 });
        setKnob("resonance" + suffix, { x + 178, 550, 64, 64 });
    }

    const juce::StringArray envIds { "attack", "decay", "sustain", "release" };
    for (int i = 0; i < envIds.size(); ++i)
        setKnob(envIds[i], { 125 + i * 235, 220, 90, 90 });
    setKnob("lfo_rate", { 438, 190, 90, 90 });
    setKnob("lfo_depth", { 623, 190, 90, 90 });
    setKnob("master", { 1026, 3, 48, 39 });
    setKnob("glide", { 180, 490, 90, 90 });
    setKnob("transpose", { 420, 490, 90, 90 });
    setKnob("bend_range", { 660, 490, 90, 90 });
    setKnob("fx_drive", { 95, 310, 90, 90 });
    setKnob("fx_drive_mix", { 225, 310, 90, 90 });
    setKnob("fx_delay_time", { 445, 280, 90, 90 });
    setKnob("fx_delay_feedback", { 545, 410, 90, 90 });
    setKnob("fx_delay_mix", { 645, 280, 90, 90 });
    setKnob("fx_reverb_room", { 820, 280, 90, 90 });
    setKnob("fx_reverb_damping", { 920, 410, 90, 90 });
    setKnob("fx_reverb_mix", { 1020, 280, 90, 90 });
    setKnob("rack_input", { 310, 144, 60, 55 });
    setKnob("rack_output", { 425, 144, 60, 55 });
    setKnob("rack_mix", { 540, 144, 60, 55 });
    if (!rackButtons.isEmpty())
        rackButtons[0]->setBounds(120, 160, 125, 30);
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
    {
        const auto id = [i](const char* suffix) { return coresynth::effects::slotParameterId(i, suffix); };
        const int y = 252 + static_cast<int>(i) * 48;
        setChoice(id("type"), { 92, y, 132, 28 });
        if (rackButtons.size() > static_cast<int>(i + 1))
            rackButtons[static_cast<int>(i + 1)]->setBounds(238, y, 45, 28);
        if (rackMoveButtons.size() > static_cast<int>(i * 2 + 1))
        {
            rackMoveButtons[static_cast<int>(i * 2)]->setBounds(985, y, 50, 28);
            rackMoveButtons[static_cast<int>(i * 2 + 1)]->setBounds(1040, y, 65, 28);
        }
        setKnob(id("position"), { 293, y, 70, 28 });
        setKnob(id("mix"), { 375, y, 100, 28 });
        setKnob(id("drive"), { 490, y, 100, 28 });
        setKnob(id("bias"), { 600, y, 100, 28 });
        setKnob(id("time"), { 710, y, 120, 28 });
        setKnob(id("feedback"), { 850, y, 120, 28 });
        setKnob(id("gain_db"), { 490, y, 120, 28 });
        setKnob(id("dc_cutoff"), { 490, y, 120, 28 });
        setKnob(id("filter_frequency"), { 490, y, 120, 28 });
        setKnob(id("filter_q"), { 720, y, 120, 28 });
        if (rackEqEditButtons.size() > static_cast<int>(i))
            rackEqEditButtons[static_cast<int>(i)]->setBounds(490, y, 105, 28);
        for (int b = 0; b < 3; ++b)
        {
            const std::array<const char*, 3> fields {"frequency", "q", "gain"};
            for (int field = 0; field < 3; ++field)
                setKnob(coresynth::effects::eqParameterId(i, b, fields[static_cast<std::size_t>(field)]),
                        { 700 + b * 155, 158 + field * 20, 100, 20 });
        }
        for (int b = 0; b < 5; ++b)
            setKnob(coresynth::effects::eqParameterId(i, b, "gain", true),
                    { 490 + b * 95, y + 7, 90, 25 });
    }
    const juce::StringArray matrixIds {
        "mx_lfo_cutoff", "mx_lfo_pitch", "mx_lfo_pan",
        "mx_env_cutoff", "mx_env_pitch", "mx_vel_cutoff", "mx_vel_level"
    };
    for (int i = 0; i < matrixIds.size(); ++i)
        setKnob(matrixIds[i], { 52 + i * 155, 465, 82, 82 });

    for (int i = 0; i < coresynth::modulation::lfoCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const int x = 20 + i * 375;
        if (i < modulationDisplays.size())
            modulationDisplays[i]->setBounds(x + 16, 154, 338, 118);
        setChoice(coresynth::modulation::lfoShapeIds[index], { x + 16, 286, 150, 26 });
        if (i < lfoSyncButtons.size())
            lfoSyncButtons[i]->setBounds(x + 172, 286, 60, 26);
        setChoice(coresynth::modulation::lfoDivisionIds[index], { x + 238, 286, 116, 26 });
        if (i > 0)
            setKnob(coresynth::modulation::lfoRateIds[index], { x + 176, 322, 64, 64 });
    }
    for (int i = 0; i < coresynth::modulation::modEnvelopeCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const int x = 20 + i * 570;
        if (coresynth::modulation::lfoCount + i < modulationDisplays.size())
            modulationDisplays[coresynth::modulation::lfoCount + i]->setBounds(x + 16, 466, 518, 104);
        setKnob(coresynth::modulation::modEnvelopeAttackIds[index], { x + 50, 586, 64, 64 });
        setKnob(coresynth::modulation::modEnvelopeDecayIds[index], { x + 175, 586, 64, 64 });
        setKnob(coresynth::modulation::modEnvelopeSustainIds[index], { x + 300, 586, 64, 64 });
        setKnob(coresynth::modulation::modEnvelopeReleaseIds[index], { x + 425, 586, 64, 64 });
    }

    setKnob("spectral_blur", { 230, 270, 92, 82 });
    setKnob("spectral_shift", { 500, 270, 92, 82 });
    setKnob("spectral_mix", { 770, 270, 92, 82 });
    setChoice("spectral_freeze", { 230, 430, 170, 30 });
    setKnob("halo_swing", { 690, 250, 92, 82 });
    setKnob("halo_ratchet", { 850, 250, 92, 82 });
    setKnob("halo_probability", { 1010, 250, 92, 82 });
    setChoice("halo_direction", { 690, 430, 210, 30 });

    presetFamilyFilter.setBounds(82, 215, 250, 32);
    presetGenreFilter.setBounds(368, 215, 250, 32);
    presetSearch.setBounds(654, 215, 425, 32);
    presetBrowser.setBounds(82, 310, 997, 44);
    presetDescription.setBounds(105, 385, 950, 100);
    showPage(currentPage);
}

bool CORESynthAudioProcessorEditor::isVisibleOnPage(const juce::String& id, Page page) const
{
    switch (page)
    {
        case Page::oscillator:
            return (id.startsWith("osc") && !id.startsWith("osc4_") && !id.endsWith("_pan")
                    && !id.contains("_unison"))
                || id.startsWith("sub_") || id.startsWith("noise_") || id.startsWith("sampler_")
                || id == "attack" || id == "decay" || id == "sustain" || id == "release"
                || id == "lfo_rate" || id == "lfo_depth"
                || id.startsWith("filter") || id.startsWith("cutoff") || id.startsWith("resonance");
        case Page::mix:
            return (id.startsWith("osc") && (id.endsWith("_level") || id.endsWith("_pan")
                                             || id.contains("_unison")))
                || id.startsWith("osc4_");
        case Page::effects:
            return id.startsWith("fx_");
        case Page::matrix:
            return id.startsWith("mx_") || id == "lfo_rate" || id == "lfo_depth"
                || id.startsWith("macro") || id.startsWith("mod_route");
        case Page::modulation:
            return id.startsWith("lfo") || id.startsWith("menv");
        case Page::global:
            return id == "attack" || id == "decay" || id == "sustain" || id == "release"
                || id == "glide" || id == "transpose" || id == "bend_range" || id == "master";
        case Page::presets:
            return id.startsWith("preset_");
        case Page::rack:
            return id.startsWith("rack");
        case Page::modular:
            return id.startsWith("halo_") && !id.startsWith("halo_swing")
                && !id.startsWith("halo_ratchet") && !id.startsWith("halo_probability")
                && !id.startsWith("halo_direction");
        case Page::performance:
            return id == "halo_swing" || id == "halo_ratchet"
                || id == "halo_probability" || id == "halo_direction";
        case Page::spectral:
            return id.startsWith("spectral_");
    }
    return false;
}

void CORESynthAudioProcessorEditor::updateRackSlotVisibility(std::size_t slot)
{
    const auto id = [slot](const char* suffix) { return coresynth::effects::slotParameterId(slot, suffix); };
    int selected = 0;
    for (auto* choice : choices)
        if (choice->getComponentID() == id("type"))
            selected = choice->getSelectedId();
    for (auto* knob : knobs)
    {
        const auto& name = knob->getComponentID();
        if (name == id("mix"))
            knob->setVisible(currentPage == Page::rack && selected >= 2 && selected <= 11);
        else if (name == id("drive") || name == id("bias"))
            knob->setVisible(currentPage == Page::rack && selected == 2);
        else if (name == id("time") || name == id("feedback"))
            knob->setVisible(currentPage == Page::rack && selected == 3);
        else if (name == id("gain_db"))
            knob->setVisible(currentPage == Page::rack && selected == 4);
        else if (name == id("dc_cutoff"))
            knob->setVisible(currentPage == Page::rack && selected == 5);
        else if (name == id("filter_frequency") || name == id("filter_q"))
            knob->setVisible(currentPage == Page::rack && selected >= 6 && selected <= 9);
        else if (name.startsWith(id("graphic")))
            knob->setVisible(currentPage == Page::rack && selected == 11);
    }
    updateRackEqSelection();
}

void CORESynthAudioProcessorEditor::updateRackEqSelection()
{
    std::array<bool, coresynth::effects::EffectsRackCore::slotCount> available {};
    for (std::size_t slot = 0; slot < available.size(); ++slot)
        for (auto* choice : choices)
            if (choice->getComponentID() == coresynth::effects::slotParameterId(slot, "type"))
                available[slot] = choice->getSelectedId() == 10;

    if (selectedRackEqSlot < 0 || !available[static_cast<std::size_t>(selectedRackEqSlot)])
    {
        selectedRackEqSlot = -1;
        for (std::size_t slot = 0; slot < available.size(); ++slot)
            if (available[slot])
            {
                selectedRackEqSlot = static_cast<int>(slot);
                break;
            }
    }

    for (std::size_t slot = 0; slot < available.size(); ++slot)
    {
        const auto selected = selectedRackEqSlot == static_cast<int>(slot);
        if (slot < static_cast<std::size_t>(rackEqEditButtons.size()))
        {
            auto* button = rackEqEditButtons[static_cast<int>(slot)];
            button->setVisible(currentPage == Page::rack && available[slot]);
            button->setToggleState(selected, juce::dontSendNotification);
            button->setButtonText(selected ? "EDITING" : "EDIT EQ");
        }
        const auto prefix = coresynth::effects::slotParameterId(slot, "eq");
        for (auto* knob : knobs)
            if (knob->getComponentID().startsWith(prefix))
                knob->setVisible(currentPage == Page::rack && selected);
    }
}

void CORESynthAudioProcessorEditor::updateRackStatus()
{
    const auto failed = processor.hasRackPreparationError();
    if (rackStatus.isVisible() != failed)
    {
        rackStatus.setVisible(failed);
        repaint();
    }
}

juce::String CORESynthAudioProcessorEditor::oscillatorModelName(int index) const
{
    auto& state = processor.getAPVTS();
    const auto prefix = "osc" + juce::String(index + 1);
    const auto value = [&state, &prefix](const char* suffix)
    {
        const auto* parameter = state.getRawParameterValue(prefix + suffix);
        return parameter != nullptr ? parameter->load() : 0.0f;
    };
    if (value("_sample_enabled") >= 0.5f)
        return value("_granular_enabled") >= 0.5f ? "GRAN" : "SMPL";
    if (value("_wavetable") >= 0.5f)
        return "WTBL";
    switch (static_cast<int>(value("_engine")))
    {
        case 1: return "HARM";
        case 2: return "TEXA";
        case 3: return "TEXB";
        default: break;
    }
    static const juce::StringArray waveNames { "SINE", "CSAW", "SQR ", "TRI " };
    return waveNames[juce::jlimit(0, 3, static_cast<int>(value("_type")))];
}

void CORESynthAudioProcessorEditor::timerCallback()
{
    updateRackStatus();
    if (currentPage == Page::mix)
    {
        juce::String names;
        for (int i = 0; i < 4; ++i)
            names << oscillatorModelName(i);
        if (names != lastModelNames)
        {
            lastModelNames = names;
            repaint(20, 550, 1120, 56);
        }
    }
    for (auto& update : oscillatorModeUpdates)
        if (update)
            update();
    if (currentPage == Page::oscillator)
    {
        auto& state = processor.getAPVTS();
        const std::array<float, 6> filterState {
            state.getRawParameterValue("filter1_type")->load(), state.getRawParameterValue("cutoff1")->load(),
            state.getRawParameterValue("resonance1")->load(), state.getRawParameterValue("filter2_type")->load(),
            state.getRawParameterValue("cutoff2")->load(), state.getRawParameterValue("resonance2")->load()
        };
        if (filterState != lastFilterState)
        {
            lastFilterState = filterState;
            repaint(20, 388, 554, 262);
        }
        const auto subState = (state.getRawParameterValue("sub_wave")->load() >= 0.5f ? 1 : 0)
                            + (state.getRawParameterValue("sub_octave")->load() >= 0.5f ? 2 : 0);
        if (subState != lastSubState)
        {
            lastSubState = subState;
            repaint(990, 156, 54, 54);
        }
    }
}

void CORESynthAudioProcessorEditor::showPage(Page page)
{
    currentPage = page;
    const auto moveKnob = [this](const juce::String& id, juce::Rectangle<int> bounds)
    {
        for (auto* knob : knobs)
            if (knob->getComponentID() == id)
                knob->setBounds(bounds);
        for (auto* label : labels)
            if (label->getComponentID() == id + "_label")
            {
                label->setBounds(bounds.getX() - 12, bounds.getBottom() + 5,
                                 bounds.getWidth() + 24, 16);
            }
    };
    for (auto* knob : knobs)
        knob->setVisible(knob->getComponentID() == "master"
                         || isVisibleOnPage(knob->getComponentID(), page));
    for (auto* knob : knobs)
    {
        const auto id = knob->getComponentID();
        if (page == Page::modulation && id.startsWith("lfo"))
            knob->getProperties().set("knobStyle", 12);
        else if (id == "attack" || id == "decay" || id == "sustain" || id == "release"
            || id == "lfo_depth" || id.startsWith("menv") || (id.startsWith("lfo") && id.endsWith("_rate")))
            knob->getProperties().set("knobStyle", 5);
        else if (id == "sub_level" || id == "noise_level" || id.startsWith("sampler_")
                 || (id.startsWith("fx_") && !id.startsWith("fx_rack")))
            knob->getProperties().set("knobStyle", 6);
        else if (id == "glide" || id == "transpose" || id == "bend_range"
                 || (id.startsWith("macro") && id.length() <= 6))
            knob->getProperties().set("knobStyle", 10);
        else if (id.startsWith("mod_route") || id.startsWith("mx_"))
            knob->getProperties().set("knobStyle", 11);
    }
    for (auto* label : labels)
    {
        const auto id = label->getComponentID().upToFirstOccurrenceOf("_label", false, false);
        label->setVisible(id == "master" || (isVisibleOnPage(id, page)
                          && !(page == Page::rack && id.startsWith("rack")
                               && id.length() > 4 && juce::CharacterFunctions::isDigit(id[4]))
                          && !id.startsWith("halo_t") && !id.startsWith("halo_v")));
    }
    if (haloDisplay != nullptr)
        haloDisplay->setVisible(page == Page::modular || page == Page::performance);
    for (auto* choice : choices)
        choice->setVisible(isVisibleOnPage(choice->getComponentID(), page));
    for (auto* button : wavetableButtons)
        button->setVisible(page == Page::oscillator);
    for (auto* button : sampleButtons)
        button->setVisible(page == Page::oscillator);
    for (auto* button : granularButtons)
        button->setVisible(page == Page::oscillator);
    for (auto* button : rackButtons)
        button->setVisible(page == Page::rack);
    for (auto* button : rackMoveButtons)
        button->setVisible(page == Page::rack);
    for (auto* button : lfoSyncButtons)
        button->setVisible(page == Page::modulation);
    for (auto* display : modulationDisplays)
        display->setVisible(page == Page::modulation);
    if (samplerDisplay != nullptr)
        samplerDisplay->setVisible(page == Page::oscillator);
    samplerLoopButton.setVisible(page == Page::oscillator);
    for (std::size_t i = 0; i < coresynth::effects::EffectsRackCore::slotCount; ++i)
        updateRackSlotVisibility(i);
    for (auto* display : waveDisplays)
    {
        const auto legacy = display->getComponentID() == "osc4_display";
        display->setVisible((page == Page::oscillator && !legacy) || page == Page::mix);
    }
    if (page == Page::oscillator || page == Page::mix)
    {
        for (int i = 0; i < 4; ++i)
        {
            const auto prefix = "osc" + juce::String(i + 1);
            const int x = 20 + i * 282;
            const auto moveChoice = [this](const juce::String& id, juce::Rectangle<int> bounds)
            {
                for (auto* choice : choices)
                    if (choice->getComponentID() == id)
                        choice->setBounds(bounds);
            };
            const bool mix = page == Page::mix;
            for (auto* knob : knobs)
                if (knob->getComponentID().startsWith(prefix + "_"))
                {
                    const auto id = knob->getComponentID();
                    const int mixStyle = id.endsWith("_level") ? 7 : id.endsWith("_pan") ? 8 : 9;
                    knob->getProperties().set("knobStyle", mix ? mixStyle : i == 3 ? 0 : i + 1);
                    knob->repaint();
                }
            if (!mix && i < 3)
            {
                // Distinct hardware-style knob arrangement for each oscillator module.
                const std::array<std::array<juce::Rectangle<int>, 3>, 3> arrangement {{
                    {{ { x + 16, 279, 76, 76 }, { x + 118, 291, 60, 60 }, { x + 196, 291, 60, 60 } }},
                    {{ { x + 18, 291, 60, 60 }, { x + 98, 279, 76, 76 }, { x + 194, 291, 60, 60 } }},
                    {{ { x + 18, 280, 64, 64 }, { x + 106, 296, 60, 60 }, { x + 190, 280, 64, 64 } }}
                }};
                const auto& slots = arrangement[static_cast<std::size_t>(i)];
                moveKnob(prefix + "_detune", slots[0]);
                moveKnob(prefix + "_level", slots[1]);
                moveKnob(prefix + "_pulse_width", slots[2]);
                moveKnob(prefix + "_wt_position", slots[2]);
                moveKnob(prefix + "_sample_position", slots[2]);
                moveKnob(prefix + "_pan", { x + 170, 335, 72, 72 });
            }
            else
            {
                moveKnob(prefix + "_level", { x + (mix ? 30 : 100), mix ? 312 : 280, 72, 72 });
                moveKnob(prefix + "_pan", { x + 170, mix ? 312 : 335, 72, 72 });
                moveKnob(prefix + "_detune", { x + 16, mix ? 490 : 280, 64, 64 });
                moveKnob(prefix + "_pulse_width", { x + 184, mix ? 490 : 280, 64, 64 });
                moveKnob(prefix + "_wt_position", { x + 184, mix ? 490 : 280, 64, 64 });
                moveKnob(prefix + "_sample_position", { x + 184, mix ? 490 : 280, 64, 64 });
            }
            if (mix)
            {
                moveKnob(prefix + "_unison", { x + 16, 418, 64, 64 });
                moveKnob(prefix + "_unison_detune", { x + 104, 418, 64, 64 });
                moveKnob(prefix + "_unison_spread", { x + 192, 418, 64, 64 });
            }
            const juce::StringArray grainIds {
                prefix + "_grain_size", prefix + "_grain_density",
                prefix + "_grain_position", prefix + "_grain_pitch"
            };
            for (int control = 0; control < grainIds.size(); ++control)
            {
                const int columnX = x + 16 + (control % 2) * 122;
                const int rowY = 233 + (control / 2) * 22;
                moveKnob(grainIds[control], { columnX + 48, rowY, 70, 20 });
                for (auto* label : labels)
                    if (label->getComponentID() == grainIds[control] + "_label")
                        label->setBounds(columnX, rowY, 48, 20);
            }
            moveChoice(prefix + "_engine", { x + 16, mix ? 280 : 229, 116, 27 });
            moveChoice(prefix + "_type", { x + 140, mix ? 280 : 229, 116, 27 });
            for (auto* display : waveDisplays)
                if (display->getComponentID() == prefix + "_display")
                    display->setBounds(x + 16, mix ? 200 : 146, 240, mix ? 62 : 60);
        }
    }
    if (page == Page::oscillator)
    {
        // Put both filter controls below the response display. This keeps the
        // graph clear and gives the value readouts and captions their own row.
        moveKnob("cutoff1", { 34, 548, 82, 68 });
        moveKnob("resonance1", { 166, 548, 82, 68 });
        moveKnob("cutoff2", { 316, 548, 82, 68 });
        moveKnob("resonance2", { 448, 548, 82, 68 });
        moveKnob("attack", { 604, 462, 72, 72 });
        moveKnob("decay", { 740, 462, 72, 72 });
        moveKnob("sustain", { 604, 556, 72, 72 });
        moveKnob("release", { 740, 556, 72, 72 });
        moveKnob("lfo_rate", { 886, 520, 72, 72 });
        moveKnob("lfo_depth", { 1038, 520, 72, 72 });
    }
    else if (page == Page::modulation)
    {
        moveKnob("lfo_rate", { 196, 322, 64, 64 });
        moveKnob("lfo_depth", { 288, 322, 64, 64 });
    }
    else
    {
        const juce::StringArray envIds { "attack", "decay", "sustain", "release" };
        for (int i = 0; i < envIds.size(); ++i)
            moveKnob(envIds[i], { 125 + i * 235, 220, 90, 90 });
        moveKnob("lfo_rate", { 38, 190, 72, 72 });
        moveKnob("lfo_depth", { 138, 190, 72, 72 });
    }
    for (auto* choice : choices)
        if (choice->getComponentID().startsWith("osc")
            && choice->getComponentID().endsWith("_engine") && choice->onChange)
            choice->onChange();
    presetFamilyFilter.setVisible(page == Page::presets);
    presetGenreFilter.setVisible(page == Page::presets);
    presetSearch.setVisible(page == Page::presets);
    presetBrowser.setVisible(page == Page::presets);
    presetDescription.setVisible(page == Page::presets);
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState(tabPages[static_cast<std::size_t>(i)] == page, juce::dontSendNotification);
    repaint();
}

void CORESynthAudioProcessorEditor::refreshPresetList()
{
    const auto& factoryPresets = coresynth::getFactoryPresets();
    const auto selectedFamily = presetFamilyFilter.getSelectedId() - 2;
    const auto selectedGenre = presetGenreFilter.getSelectedId() - 2;
    const auto search = presetSearch.getText().trim().toLowerCase();
    juce::StringArray genres;
    for (const auto& preset : factoryPresets)
        if (!genres.contains(preset.genre))
            genres.add(preset.genre);
    presetBrowser.clear(juce::dontSendNotification);
    for (std::size_t i = 0; i < factoryPresets.size(); ++i)
    {
        const auto& preset = factoryPresets[i];
        const auto family = static_cast<int>(preset.family);
        const auto genreIndex = genres.indexOf(preset.genre);
        if ((selectedFamily >= 0 && family != selectedFamily)
            || (selectedGenre >= 0 && genreIndex != selectedGenre))
            continue;
        const auto searchable = juce::String(preset.name).toLowerCase() + " "
                              + preset.genre + " " + coresynth::getSoundFamilyName(preset.family)
                              + " " + coresynth::getPresetRoleName(preset.role);
        if (search.isNotEmpty() && !searchable.toLowerCase().contains(search))
            continue;
        presetBrowser.addItem(preset.name, static_cast<int>(i + 1));
    }
    if (currentPreset >= 0 && presetBrowser.indexOfItemId(currentPreset + 1) >= 0)
        presetBrowser.setSelectedId(currentPreset + 1, juce::dontSendNotification);
}

void CORESynthAudioProcessorEditor::selectPreset(int index)
{
    const auto& factoryPresets = coresynth::getFactoryPresets();
    if (index < 0 || index >= static_cast<int>(factoryPresets.size()))
        return;
    currentPreset = index;
    processor.loadFactoryPreset(index);
    presetChoice.setSelectedId(index + 1, juce::dontSendNotification);
    if (presetBrowser.indexOfItemId(index + 1) >= 0)
        presetBrowser.setSelectedId(index + 1, juce::dontSendNotification);
    const auto& preset = factoryPresets[static_cast<std::size_t>(index)];
    presetDescription.setText(
        juce::String(preset.name) + "  /  " + preset.genre + "  /  "
        + coresynth::getSoundFamilyName(preset.family) + "  /  "
        + coresynth::getPresetRoleName(preset.role),
        juce::dontSendNotification);
}
