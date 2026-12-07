#include "PluginEditor.h"

namespace
{
    const juce::Colour backgroundColour { 0xff101214 };
    const juce::Colour panelColour { 0xff1a1e21 };
    const juce::Colour orangeColour { 0xffff8a24 };
    const juce::Colour mutedColour { 0xff9aa3a8 };

    void styleSlider(juce::Slider& slider)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 20);
        slider.setColour(juce::Slider::rotarySliderFillColourId, orangeColour);
        slider.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff3a4247));
        slider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
        slider.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, panelColour);
        slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    void styleButton(juce::TextButton& button, bool primary = false)
    {
        button.setColour(juce::TextButton::buttonColourId, primary ? orangeColour : panelColour);
        button.setColour(juce::TextButton::textColourOffId, primary ? juce::Colours::black : juce::Colours::white);
        button.setColour(juce::TextButton::buttonOnColourId, orangeColour.brighter(0.15f));
        button.setClickingTogglesState(false);
    }
}

CoreSynthAudioProcessorEditor::CoreSynthAudioProcessorEditor(CoreSynthAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p), scopeDisplay(p)
{
    setSize(1000, 660);
    setResizable(true, true);
    setResizeLimits(760, 560, 1500, 1000);

    logoLabel.setText("CORE//SYNTH", juce::dontSendNotification);
    logoLabel.setFont(juce::Font(juce::FontOptions(32.0f, juce::Font::bold)));
    logoLabel.setColour(juce::Label::textColourId, orangeColour);
    logoLabel.setJustificationType(juce::Justification::centredLeft);
    logoLabel.setInterceptsMouseClicks(true, false);
    addAndMakeVisible(logoLabel);

    subtitleLabel.setText("HYBRID DIGITAL-ANALOG SYNTHESIZER  /  V0.1", juce::dontSendNotification);
    subtitleLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    subtitleLabel.setColour(juce::Label::textColourId, mutedColour);
    addAndMakeVisible(subtitleLabel);

    oscillatorLabel.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
    oscillatorLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(oscillatorLabel);

    statusLabel.setText("MIDI IN  |  REAL-TIME OSCILLOSCOPE  |  PRESET STATE", juce::dontSendNotification);
    statusLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    statusLabel.setColour(juce::Label::textColourId, mutedColour);
    addAndMakeVisible(statusLabel);

    styleSlider(masterSlider);
    styleSlider(detuneSlider);
    styleSlider(attackSlider);
    styleSlider(decaySlider);
    styleSlider(sustainSlider);
    styleSlider(releaseSlider);

    masterLabel.setText("MASTER", juce::dontSendNotification);
    detuneLabel.setText("DETUNE", juce::dontSendNotification);
    attackLabel.setText("ATTACK", juce::dontSendNotification);
    decayLabel.setText("DECAY", juce::dontSendNotification);
    sustainLabel.setText("SUSTAIN", juce::dontSendNotification);
    releaseLabel.setText("RELEASE", juce::dontSendNotification);

    for (auto* label : { &masterLabel, &detuneLabel, &attackLabel, &decayLabel, &sustainLabel, &releaseLabel })
    {
        label->setJustificationType(juce::Justification::centred);
        label->setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        label->setColour(juce::Label::textColourId, mutedColour);
        addAndMakeVisible(*label);
    }

    addAndMakeVisible(masterSlider);
    addAndMakeVisible(detuneSlider);
    addAndMakeVisible(attackSlider);
    addAndMakeVisible(decaySlider);
    addAndMakeVisible(sustainSlider);
    addAndMakeVisible(releaseSlider);

    auto& state = audioProcessor.parameters;
    masterAttachment = std::make_unique<SliderAttachment>(state, "masterGain", masterSlider);
    detuneAttachment = std::make_unique<SliderAttachment>(state, "detune", detuneSlider);
    attackAttachment = std::make_unique<SliderAttachment>(state, "attack", attackSlider);
    decayAttachment = std::make_unique<SliderAttachment>(state, "decay", decaySlider);
    sustainAttachment = std::make_unique<SliderAttachment>(state, "sustain", sustainSlider);
    releaseAttachment = std::make_unique<SliderAttachment>(state, "release", releaseSlider);

    styleButton(addOscButton, true);
    styleButton(removeOscButton);
    styleButton(savePresetButton);
    styleButton(loadPresetButton);
    styleButton(aboutButton);

    addAndMakeVisible(addOscButton);
    addAndMakeVisible(removeOscButton);
    addAndMakeVisible(savePresetButton);
    addAndMakeVisible(loadPresetButton);
    addAndMakeVisible(aboutButton);
    addAndMakeVisible(scopeDisplay);

    addOscButton.onClick = [this]
    {
        auto* parameter = audioProcessor.parameters.getParameter("oscCount");
        const int current = static_cast<int>(std::round(audioProcessor.parameters.getRawParameterValue("oscCount")->load()));
        if (parameter != nullptr && current < 8)
            parameter->setValueNotifyingHost(static_cast<float>(current) / 7.0f);
        updateOscillatorLabel();
    };

    removeOscButton.onClick = [this]
    {
        auto* parameter = audioProcessor.parameters.getParameter("oscCount");
        const int current = static_cast<int>(std::round(audioProcessor.parameters.getRawParameterValue("oscCount")->load()));
        if (parameter != nullptr && current > 1)
            parameter->setValueNotifyingHost(static_cast<float>(current - 2) / 7.0f);
        updateOscillatorLabel();
    };

    savePresetButton.onClick = [this]
    {
        auto chooser = std::make_shared<juce::FileChooser>("Save CORE//SYNTH preset",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.coresynthpreset");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this, chooser](const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (file != juce::File())
                {
                    if (file.getFileExtension().isEmpty())
                        file = file.withFileExtension(".coresynthpreset");
                    audioProcessor.savePreset(file);
                }
            });
    };

    loadPresetButton.onClick = [this]
    {
        auto chooser = std::make_shared<juce::FileChooser>("Load CORE//SYNTH preset",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.coresynthpreset");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, chooser](const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (file.existsAsFile())
                {
                    if (!audioProcessor.loadPreset(file))
                        juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon,
                            "CORE//SYNTH", "Could not load this preset file.");
                    updateOscillatorLabel();
                }
            });
    };

    aboutButton.onClick = [this] { showAbout(); };
    updateOscillatorLabel();
    startTimerHz(30);
}

void CoreSynthAudioProcessorEditor::updateOscillatorLabel()
{
    const int count = static_cast<int>(std::round(audioProcessor.parameters.getRawParameterValue("oscCount")->load()));
    oscillatorLabel.setText("OSCILLATOR RACK     " + juce::String(count) + " / 8 ACTIVE", juce::dontSendNotification);
}

void CoreSynthAudioProcessorEditor::showAbout()
{
    juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon,
        "About CORE//SYNTH",
        "CORE//SYNTH\nHYBRID DIGITAL-ANALOG SYNTHESIZER\n\n"
        "Version 0.1.0\n\n"
        "Created by: EDGARS DZENIS\n"
        "Original Concept & Product Design: Edgars Dzenis\n\n"
        "Built for sound exploration.\nDesigned for the underground.");
}

void CoreSynthAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(backgroundColour);

    g.setColour(panelColour);
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(12.0f), 12.0f);

    g.setColour(orangeColour);
    g.fillRect(juce::Rectangle<float>(28.0f, 93.0f, 4.0f, 44.0f));

    g.setColour(juce::Colour(0xff30383d));
    g.drawHorizontalLine(150, 28.0f, static_cast<float>(getWidth() - 28));
    g.drawHorizontalLine(getHeight() - 54, 28.0f, static_cast<float>(getWidth() - 28));

    g.setColour(mutedColour);
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawText("CORE//SYNTH  |  EDGARS DZENIS  |  VST3", 30, getHeight() - 42, getWidth() - 60, 20,
               juce::Justification::centredLeft);
}

void CoreSynthAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced(28);
    auto header = area.removeFromTop(112);

    logoLabel.setBounds(header.removeFromTop(48));
    subtitleLabel.setBounds(header.removeFromTop(22));
    aboutButton.setBounds(area.getRight() - 100, 34, 100, 30);

    auto rackHeader = area.removeFromTop(42);
    oscillatorLabel.setBounds(rackHeader.removeFromLeft(340));
    addOscButton.setBounds(rackHeader.removeFromRight(125).reduced(2));
    removeOscButton.setBounds(rackHeader.removeFromRight(145).reduced(2));

    auto scopeArea = area.removeFromTop(static_cast<int>(getHeight() * 0.36f));
    scopeDisplay.setBounds(scopeArea.reduced(0, 4));

    auto controlsArea = area.removeFromTop(205);
    const int knobWidth = juce::jmax(90, controlsArea.getWidth() / 6);
    juce::Component* sliders[] = { &masterSlider, &detuneSlider, &attackSlider, &decaySlider, &sustainSlider, &releaseSlider };
    juce::Label* labels[] = { &masterLabel, &detuneLabel, &attackLabel, &decayLabel, &sustainLabel, &releaseLabel };

    for (int i = 0; i < 6; ++i)
    {
        auto column = controlsArea.removeFromLeft(knobWidth);
        labels[i]->setBounds(column.removeFromTop(22));
        sliders[i]->setBounds(column.reduced(5, 0));
    }

    auto bottom = area.removeFromBottom(42);
    savePresetButton.setBounds(bottom.removeFromLeft(130).reduced(2));
    loadPresetButton.setBounds(bottom.removeFromLeft(130).reduced(2));
    statusLabel.setBounds(bottom.reduced(8, 0));
}

void CoreSynthAudioProcessorEditor::timerCallback()
{
    scopeDisplay.repaint();
}

void CoreSynthAudioProcessorEditor::ScopeDisplay::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0c0f11));
    g.fillRoundedRectangle(bounds, 8.0f);

    g.setColour(juce::Colour(0xff273137));
    for (int i = 1; i < 8; ++i)
    {
        const float x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) / 8.0f;
        g.drawVerticalLine(static_cast<int>(x), bounds.getY() + 10.0f, bounds.getBottom() - 10.0f);
    }
    for (int i = 1; i < 4; ++i)
    {
        const float y = bounds.getY() + bounds.getHeight() * static_cast<float>(i) / 4.0f;
        g.drawHorizontalLine(static_cast<int>(y), bounds.getX() + 10.0f, bounds.getRight() - 10.0f);
    }

    g.setColour(orangeColour.withAlpha(0.18f));
    g.drawHorizontalLine(static_cast<int>(bounds.getCentreY()), bounds.getX() + 8.0f, bounds.getRight() - 8.0f);

    juce::Path waveform;
    const int points = 512;
    for (int i = 0; i < points; ++i)
    {
        const float x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) / static_cast<float>(points - 1);
        const float y = bounds.getCentreY() - processor.getScopeSample(i) * bounds.getHeight() * 0.42f;
        if (i == 0)
            waveform.startNewSubPath(x, y);
        else
            waveform.lineTo(x, y);
    }

    g.setColour(orangeColour);
    g.strokePath(waveform, juce::PathStrokeType(2.0f));

    g.setColour(mutedColour);
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawText("LIVE OSCILLOSCOPE  /  OUTPUT WAVEFORM", 14, 8, 300, 16, juce::Justification::left);
}
