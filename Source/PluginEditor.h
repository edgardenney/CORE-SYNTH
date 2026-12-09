#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "Engines/Wavetable/WavetableCore.h"

class CORESynthAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit CORESynthAudioProcessorEditor(CORESynthAudioProcessor&);
    ~CORESynthAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class Page { oscillator, mix, effects, matrix, global, presets };

    class SynthLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        SynthLookAndFeel();
        void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float,
                              juce::Slider&) override;
        void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int,
                          juce::ComboBox&) override;
        juce::Font getComboBoxFont(juce::ComboBox&) override;
    };

    class LogoButton : public juce::Button
    {
    public:
        LogoButton();
        void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    };

    class MasterMeter : public juce::Component, private juce::Timer
    {
    public:
        explicit MasterMeter(CORESynthAudioProcessor&);
        void paint(juce::Graphics&) override;

    private:
        void timerCallback() override;
        CORESynthAudioProcessor& processor;
        float peaks[2] {};
    };

    class WaveDisplay : public juce::Component, private juce::ComboBox::Listener,
                        private juce::Slider::Listener, private juce::Button::Listener
    {
    public:
        WaveDisplay(juce::ComboBox& engineChoice, juce::ComboBox& waveChoice,
                    juce::Slider& pulseWidthControl, juce::Button* wavetableControl,
                    juce::Slider* positionControl, const core::wavetable::Bank& wavetableBank);
        ~WaveDisplay() override;
        void paint(juce::Graphics&) override;

    private:
        void comboBoxChanged(juce::ComboBox*) override;
        void sliderValueChanged(juce::Slider*) override;
        void buttonClicked(juce::Button*) override;
        juce::ComboBox& engine;
        juce::ComboBox& waveform;
        juce::Slider& pulseWidth;
        juce::Button* wavetable;
        juce::Slider* position;
        const core::wavetable::Bank& bank;
    };

    CORESynthAudioProcessor& processor;
    SynthLookAndFeel lookAndFeel;
    LogoButton logo;
    MasterMeter masterMeter;
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::ComboBox> choices;
    juce::OwnedArray<juce::TextButton> wavetableButtons;
    juce::OwnedArray<WaveDisplay> waveDisplays;
    juce::OwnedArray<juce::TextButton> tabs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> choiceAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> wavetableAttachments;
    juce::ComboBox presetChoice;
    juce::ComboBox presetFamilyFilter;
    juce::ComboBox presetGenreFilter;
    juce::ComboBox presetBrowser;
    juce::TextEditor presetSearch;
    juce::Label presetDescription;
    Page currentPage = Page::oscillator;
    int currentPreset = -1;

    void addKnob(const juce::String& id, const juce::String& name,
                 juce::Rectangle<int> bounds, juce::Colour colour);
    void addChoice(const juce::String& id, const juce::String& name,
                   const juce::StringArray& options, juce::Rectangle<int> bounds);
    void showPage(Page);
    void refreshPresetList();
    void selectPreset(int index);
    bool isVisibleOnPage(const juce::String& id, Page) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CORESynthAudioProcessorEditor)
};
