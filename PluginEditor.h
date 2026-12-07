#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

class CoreSynthAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit CoreSynthAudioProcessorEditor(CoreSynthAudioProcessor&);
    ~CoreSynthAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class ScopeDisplay final : public juce::Component
    {
    public:
        explicit ScopeDisplay(CoreSynthAudioProcessor& p) : processor(p) {}
        void paint(juce::Graphics& g) override;
    private:
        CoreSynthAudioProcessor& processor;
    };

    void timerCallback() override;
    void updateOscillatorLabel();
    void showAbout();

    CoreSynthAudioProcessor& audioProcessor;
    juce::Label logoLabel;
    juce::Label subtitleLabel;
    juce::Label oscillatorLabel;
    juce::Label statusLabel;
    juce::Slider masterSlider;
    juce::Slider detuneSlider;
    juce::Slider attackSlider;
    juce::Slider decaySlider;
    juce::Slider sustainSlider;
    juce::Slider releaseSlider;
    juce::Label masterLabel, detuneLabel, attackLabel, decayLabel, sustainLabel, releaseLabel;
    juce::TextButton addOscButton { "+ ADD OSC" };
    juce::TextButton removeOscButton { "- REMOVE OSC" };
    juce::TextButton savePresetButton { "SAVE PRESET" };
    juce::TextButton loadPresetButton { "LOAD PRESET" };
    juce::TextButton aboutButton { "ABOUT" };
    ScopeDisplay scopeDisplay;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAttachment> masterAttachment;
    std::unique_ptr<SliderAttachment> detuneAttachment;
    std::unique_ptr<SliderAttachment> attackAttachment;
    std::unique_ptr<SliderAttachment> decayAttachment;
    std::unique_ptr<SliderAttachment> sustainAttachment;
    std::unique_ptr<SliderAttachment> releaseAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoreSynthAudioProcessorEditor)
};
