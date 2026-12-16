#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "Engines/Wavetable/WavetableCore.h"
#include "Engines/Sample/SampleCore.h"
#include <array>
#include <functional>

class CORESynthAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CORESynthAudioProcessorEditor(CORESynthAudioProcessor&);
    ~CORESynthAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
#if defined(CORE_SYNTH_TESTING)
    friend struct CORESynthEditorTestAccess;
#endif
    enum class Page { oscillator, mix, effects, matrix, global, presets, rack, modulation, modular, performance, spectral };

    class HaloDisplay : public juce::Component, private juce::Timer
    {
    public:
        explicit HaloDisplay(CORESynthAudioProcessor&);
        void paint(juce::Graphics&) override;
        void visibilityChanged() override;
        std::function<void(int previousStage, int stage)> onStageChanged;

    private:
        void timerCallback() override;
        float parameter(const juce::String& id) const;
        CORESynthAudioProcessor& processor;
        int lastStage = -2;
        float lastValue = -1.0f;
        float lastParameterHash = 0.0f;
    };

    class ModulationDisplay : public juce::Component, private juce::Timer
    {
    public:
        // index 0-2 = LFO 1-3, 3-4 = Mod Env 1-2.
        ModulationDisplay(CORESynthAudioProcessor&, int index, juce::Colour accent);
        void paint(juce::Graphics&) override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        float parameter(const char* id) const;
        CORESynthAudioProcessor& processor;
        int index;
        juce::Colour accent;
        float phase = 0.0f;
    };

    class SamplerDisplay : public juce::Component, public juce::SettableTooltipClient,
                           public juce::FileDragAndDropTarget, private juce::Timer
    {
    public:
        explicit SamplerDisplay(CORESynthAudioProcessor&);
        void paint(juce::Graphics&) override;
        bool isInterestedInFileDrag(const juce::StringArray&) override;
        void filesDropped(const juce::StringArray&, int, int) override;
        void mouseUp(const juce::MouseEvent&) override;
        void loadFile(const juce::File&);

    private:
        void timerCallback() override;
        void refresh();
        CORESynthAudioProcessor& processor;
        std::unique_ptr<juce::FileChooser> fileChooser;
        std::shared_ptr<const core::sample::SampleData> previewSample;
        std::vector<std::pair<float, float>> previewPeaks;
        juce::String error;
    };

    class SynthLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        SynthLookAndFeel();
        void refreshColours();
        void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float,
                              juce::Slider&) override;
        void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                                  bool, bool) override;
        void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int,
                          juce::ComboBox&) override;
        juce::Font getComboBoxFont(juce::ComboBox&) override;
        juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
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
        juce::String lastStateError;
    };

    class WaveDisplay : public juce::Component, public juce::FileDragAndDropTarget,
                        private juce::ComboBox::Listener,
                        private juce::Slider::Listener, private juce::Button::Listener,
                        private juce::Timer
    {
    public:
        WaveDisplay(juce::ComboBox& engineChoice, juce::ComboBox& waveChoice,
                    juce::Slider& pulseWidthControl, juce::Button* wavetableControl,
                    juce::Slider* positionControl, const core::wavetable::Bank& wavetableBank,
                    CORESynthAudioProcessor& processor, int oscillatorIndex,
                    juce::Button* sampleControl, juce::Slider* samplePositionControl,
                    juce::Button* granularControl, juce::Slider* grainPositionControl);
        ~WaveDisplay() override;
        void paint(juce::Graphics&) override;
        bool isInterestedInFileDrag(const juce::StringArray&) override;
        void filesDropped(const juce::StringArray&, int, int) override;
        void mouseUp(const juce::MouseEvent&) override;

    private:
        void loadFile(const juce::File&);
        void refreshSamplePreview();
        void timerCallback() override;
        void comboBoxChanged(juce::ComboBox*) override;
        void sliderValueChanged(juce::Slider*) override;
        void buttonClicked(juce::Button*) override;
        juce::ComboBox& engine;
        juce::ComboBox& waveform;
        juce::Slider& pulseWidth;
        juce::Button* wavetable;
        juce::Slider* position;
        const core::wavetable::Bank& bank;
        CORESynthAudioProcessor& processor;
        int oscillatorIndex;
        juce::Button* sample;
        juce::Slider* samplePosition;
        juce::Button* granular;
        juce::Slider* grainPosition;
        std::unique_ptr<juce::FileChooser> fileChooser;
        std::shared_ptr<const core::sample::SampleData> previewSample;
        std::vector<std::pair<float, float>> previewPeaks;
        juce::String previewError;
        bool restoringSample = false;
    };

    CORESynthAudioProcessor& processor;
    SynthLookAndFeel lookAndFeel;
    juce::Image backgroundCache;
    LogoButton logo;
    MasterMeter masterMeter;
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::ComboBox> choices;
    juce::OwnedArray<juce::TextButton> wavetableButtons;
    juce::OwnedArray<juce::TextButton> sampleButtons;
    juce::OwnedArray<juce::TextButton> sampleLoopButtons;
    juce::OwnedArray<juce::TextButton> granularButtons;
    juce::OwnedArray<WaveDisplay> waveDisplays;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::OwnedArray<juce::TextButton> rackButtons;
    juce::OwnedArray<juce::TextButton> rackMoveButtons;
    juce::OwnedArray<juce::TextButton> rackEqEditButtons;
    juce::OwnedArray<juce::TextButton> lfoSyncButtons;
    juce::OwnedArray<ModulationDisplay> modulationDisplays;
    std::unique_ptr<SamplerDisplay> samplerDisplay;
    std::unique_ptr<HaloDisplay> haloDisplay;
    juce::TextButton samplerLoopButton { "LOOP" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> samplerLoopAttachment;
    std::vector<Page> tabPages;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> choiceAttachments;
    juce::OwnedArray<juce::ParameterAttachment> routeSourceAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> wavetableAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> sampleAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> rackButtonAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> lfoSyncAttachments;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> rackTypeAttachments;
    std::array<std::function<void()>, 3> oscillatorModeUpdates;
    juce::ComboBox presetChoice;
    juce::ComboBox presetFamilyFilter;
    juce::ComboBox presetGenreFilter;
    juce::ComboBox presetBrowser;
    juce::TextEditor presetSearch;
    juce::Label presetDescription;
    juce::Label rackStatus;
    Page currentPage = Page::oscillator;
    juce::String lastModelNames;
    int lastSubState = -1;
    juce::String oscillatorModelName(int index) const;
    std::array<float, 6> lastFilterState {};
    int selectedRackEqSlot = -1;
    int currentPreset = -1;

    void addKnob(const juce::String& id, const juce::String& name,
                 juce::Rectangle<int> bounds, juce::Colour colour);
    void addChoice(const juce::String& id, const juce::String& name,
                   const juce::StringArray& options, juce::Rectangle<int> bounds);
    void bindRouteSource(juce::ComboBox& combo, int route);
    void showPage(Page);
    void updateRackSlotVisibility(std::size_t slot);
    void updateRackEqSelection();
    void updateRackStatus();
    void timerCallback() override;
    void refreshPresetList();
    void selectPreset(int index);
    bool isVisibleOnPage(const juce::String& id, Page) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CORESynthAudioProcessorEditor)
};
