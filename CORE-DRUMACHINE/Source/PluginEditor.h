#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class CoreDrumachineAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit CoreDrumachineAudioProcessorEditor(CoreDrumachineAudioProcessor&);
    ~CoreDrumachineAudioProcessorEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void chooseFolder();
    void refreshSamples();
    void selectSample(const juce::File& file);
    void refreshPadButtons();
    void drawWaveform(juce::Graphics& g);
    void refreshModulationControls();
    CoreDrumachineAudioProcessor& processor;
    juce::TextButton folderButton { "ADD SAMPLE FOLDER" };
    juce::TextButton rescanButton { "RESCAN" };
    juce::Label titleLabel, presetLabel, bpmLabel, browserLabel, mapLabel, editLabel, sequencerLabel;
    juce::Slider masterSlider, modRateSlider, modDepthSlider, stepProbabilitySlider, stepVelocitySlider;
    std::array<juce::ComboBox, 4> laneLengthBoxes;
    juce::ComboBox modDestinationBox, modShapeBox;
    juce::Slider padPitchSlider, padStartSlider, padEndSlider;
    juce::TextButton reverseButton { "REVERSE OFF" };
    juce::Label modLabel;
    std::array<std::unique_ptr<juce::TextButton>, 16> padButtons;
    std::array<std::unique_ptr<juce::TextButton>, 64> stepButtons;
    std::array<std::unique_ptr<juce::TextButton>, 10> sampleButtons;
    std::vector<juce::File> sampleFiles;
    int selectedPad = 0;
    int selectedLane = 0;
    int selectedStep = 0;
    juce::File currentFolder;
    std::unique_ptr<juce::FileChooser> chooser;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoreDrumachineAudioProcessorEditor)
};
