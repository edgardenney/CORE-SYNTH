#include "PluginEditor.h"

namespace {
const juce::Colour bg(0xff17191b), panel(0xff24282b), panel2(0xff30363a), orange(0xffed922f), text(0xffeef0f1), muted(0xffaeb5ba);
}

CoreDrumachineAudioProcessorEditor::CoreDrumachineAudioProcessorEditor(CoreDrumachineAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(1120, 760);
    auto style = [](juce::TextButton& b, bool active = false) {
        b.setColour(juce::TextButton::buttonColourId, active ? orange : panel2);
        b.setColour(juce::TextButton::textColourOffId, active ? bg : text);
        b.setColour(juce::TextButton::buttonOnColourId, orange);
        b.setColour(juce::TextButton::textColourOnId, bg);
        b.setClickingTogglesState(false);
    };
    titleLabel.setText("CORE//DRUMACHINE", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(25.0f, juce::Font::bold)));
    titleLabel.setColour(juce::Label::textColourId, text);
    addAndMakeVisible(titleLabel);
    presetLabel.setText("DRUM SAMPLER  •  STEP SEQUENCER  •  FX ENGINE", juce::dontSendNotification);
    presetLabel.setColour(juce::Label::textColourId, muted);
    addAndMakeVisible(presetLabel);
    browserLabel.setText("SAMPLE LIBRARY", juce::dontSendNotification);
    mapLabel.setText("16 DRUM PADS", juce::dontSendNotification);
    editLabel.setText("SELECTED PAD", juce::dontSendNotification);
    sequencerLabel.setText("STEP SEQUENCER  •  16 STEPS", juce::dontSendNotification);
    for (auto* l : { &browserLabel, &mapLabel, &editLabel, &sequencerLabel }) {
        l->setColour(juce::Label::textColourId, orange);
        l->setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        addAndMakeVisible(*l);
    }
    for (int i = 0; i < 16; ++i) {
        padButtons[static_cast<size_t>(i)] = std::make_unique<juce::TextButton>(juce::String(i + 1).paddedLeft('0', 2) + "\nEMPTY");
        style(*padButtons[static_cast<size_t>(i)]);
        padButtons[static_cast<size_t>(i)]->onClick = [this, i] { selectedPad = i; refreshPadButtons(); refreshModulationControls(); repaint(); };
        addAndMakeVisible(*padButtons[static_cast<size_t>(i)]);
    }
    for (int lane = 0; lane < 4; ++lane) for (int step = 0; step < 16; ++step) {
        const int index = lane * 16 + step;
        stepButtons[static_cast<size_t>(index)] = std::make_unique<juce::TextButton>();
        auto& b = *stepButtons[static_cast<size_t>(index)];
        b.setClickingTogglesState(true);
        b.setToggleState(processor.getStep(lane, step), juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId, panel2);
        b.setColour(juce::TextButton::buttonOnColourId, orange);
        b.setColour(juce::TextButton::textColourOffId, muted);
        b.setColour(juce::TextButton::textColourOnId, bg);
        b.onClick = [this, lane, step, index] {
            selectedLane = lane;
            selectedStep = step;
            processor.setStep(lane, step, stepButtons[static_cast<size_t>(index)]->getToggleState());
            stepProbabilitySlider.setValue(processor.getStepProbability(lane, step), juce::dontSendNotification);
            stepVelocitySlider.setValue(processor.getStepVelocity(lane, step), juce::dontSendNotification);
        };
        addAndMakeVisible(b);
    }
    for (int lane = 0; lane < 4; ++lane) {
        auto& lengthBox = laneLengthBoxes[static_cast<size_t>(lane)];
        lengthBox.addItem("4", 4);
        lengthBox.addItem("8", 8);
        lengthBox.addItem("12", 12);
        lengthBox.addItem("16", 16);
        lengthBox.setSelectedId(processor.getLaneLength(lane), juce::dontSendNotification);
        lengthBox.setColour(juce::ComboBox::backgroundColourId, panel2);
        lengthBox.setColour(juce::ComboBox::textColourId, text);
        lengthBox.onChange = [this, lane] {
            processor.setLaneLength(lane, laneLengthBoxes[static_cast<size_t>(lane)].getSelectedId());
        };
        addAndMakeVisible(lengthBox);
    }
    for (auto* slider : { &stepProbabilitySlider, &stepVelocitySlider }) {
        slider->setSliderStyle(juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 16);
        slider->setColour(juce::Slider::trackColourId, orange);
        slider->setColour(juce::Slider::textBoxTextColourId, text);
        addAndMakeVisible(*slider);
    }
    stepProbabilitySlider.setRange(0.0, 1.0, 0.01);
    stepProbabilitySlider.setValue(1.0);
    stepProbabilitySlider.onValueChange = [this] {
        processor.setStepProbability(selectedLane, selectedStep, static_cast<float>(stepProbabilitySlider.getValue()));
    };
    stepVelocitySlider.setRange(0.0, 1.0, 0.01);
    stepVelocitySlider.setValue(1.0);
    stepVelocitySlider.onValueChange = [this] {
        processor.setStepVelocity(selectedLane, selectedStep, static_cast<float>(stepVelocitySlider.getValue()));
    };
    folderButton.onClick = [this] { chooseFolder(); };
    rescanButton.onClick = [this] { refreshSamples(); };
    style(folderButton, true); style(rescanButton);
    addAndMakeVisible(folderButton); addAndMakeVisible(rescanButton);
    for (int i = 0; i < 10; ++i) {
        sampleButtons[static_cast<size_t>(i)] = std::make_unique<juce::TextButton>("—");
        style(*sampleButtons[static_cast<size_t>(i)]);
        sampleButtons[static_cast<size_t>(i)]->onClick = [this, i] {
            if (i < static_cast<int>(sampleFiles.size())) selectSample(sampleFiles[static_cast<size_t>(i)]);
        };
        addAndMakeVisible(*sampleButtons[static_cast<size_t>(i)]);
    }
    modLabel.setText("PAD MODULATION", juce::dontSendNotification);
    modLabel.setColour(juce::Label::textColourId, orange);
    modLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    addAndMakeVisible(modLabel);
    for (auto* slider : { &modRateSlider, &modDepthSlider }) {
        slider->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
        slider->setColour(juce::Slider::rotarySliderFillColourId, orange);
        slider->setColour(juce::Slider::textBoxTextColourId, text);
        addAndMakeVisible(*slider);
    }
    modRateSlider.setRange(0.05, 20.0, 0.05);
    modRateSlider.setTextValueSuffix(" Hz");
    modDepthSlider.setRange(0.0, 1.0, 0.01);
    modRateSlider.onValueChange = [this] { processor.setPadModulation(selectedPad, static_cast<float>(modRateSlider.getValue()), static_cast<float>(modDepthSlider.getValue()), modDestinationBox.getSelectedId() - 1); };
    modDepthSlider.onValueChange = [this] { processor.setPadModulation(selectedPad, static_cast<float>(modRateSlider.getValue()), static_cast<float>(modDepthSlider.getValue()), modDestinationBox.getSelectedId() - 1); };
    modDestinationBox.addItem("Amplitude", 1);
    modDestinationBox.addItem("Pitch", 2);
    modDestinationBox.addItem("Pan", 3);
    modDestinationBox.setColour(juce::ComboBox::backgroundColourId, panel2);
    modDestinationBox.setColour(juce::ComboBox::textColourId, text);
    modDestinationBox.onChange = [this] { processor.setPadModulation(selectedPad, static_cast<float>(modRateSlider.getValue()), static_cast<float>(modDepthSlider.getValue()), modDestinationBox.getSelectedId() - 1); };
    addAndMakeVisible(modDestinationBox);
    const juce::StringArray modShapes { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Sample & Hold" };
    for (int i = 0; i < modShapes.size(); ++i) modShapeBox.addItem(modShapes[i], i + 1);
    modShapeBox.setColour(juce::ComboBox::backgroundColourId, panel2);
    modShapeBox.setColour(juce::ComboBox::textColourId, text);
    modShapeBox.onChange = [this] { processor.setPadModShape(selectedPad, modShapeBox.getSelectedId() - 1); };
    addAndMakeVisible(modShapeBox);
    refreshModulationControls();
    for (auto* slider : { &padStartSlider, &padEndSlider }) {
        slider->setSliderStyle(juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 16);
        slider->setRange(0.0, 1.0, 0.001);
        slider->setColour(juce::Slider::trackColourId, orange);
        slider->setColour(juce::Slider::textBoxTextColourId, text);
        addAndMakeVisible(*slider);
    }
    padStartSlider.onValueChange = [this] {
        processor.setPadSampleStart(selectedPad, static_cast<float>(padStartSlider.getValue()));
        padEndSlider.setValue(juce::jmax(padEndSlider.getValue(), padStartSlider.getValue() + 0.01), juce::dontSendNotification);
    };
    padEndSlider.onValueChange = [this] {
        processor.setPadSampleEnd(selectedPad, static_cast<float>(padEndSlider.getValue()));
        padStartSlider.setValue(juce::jmin(padStartSlider.getValue(), padEndSlider.getValue() - 0.01), juce::dontSendNotification);
    };
    padPitchSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    padPitchSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    padPitchSlider.setRange(-24.0, 24.0, 0.1);
    padPitchSlider.setTextValueSuffix(" st");
    padPitchSlider.setColour(juce::Slider::trackColourId, orange);
    padPitchSlider.setColour(juce::Slider::textBoxTextColourId, text);
    padPitchSlider.onValueChange = [this] { processor.setPadPitch(selectedPad, static_cast<float>(padPitchSlider.getValue())); };
    addAndMakeVisible(padPitchSlider);
    reverseButton.setColour(juce::TextButton::buttonColourId, panel2);
    reverseButton.setColour(juce::TextButton::textColourOffId, text);
    reverseButton.onClick = [this] { const bool next = !processor.getPadReverse(selectedPad); processor.setPadReverse(selectedPad, next); reverseButton.setButtonText(next ? "REVERSE ON" : "REVERSE OFF"); };
    addAndMakeVisible(reverseButton);
    masterSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    masterSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    masterSlider.setRange(0.0, 1.5, 0.01);
    masterSlider.setValue(processor.getMasterLevel());
    masterSlider.setColour(juce::Slider::rotarySliderFillColourId, orange);
    masterSlider.setColour(juce::Slider::textBoxTextColourId, text);
    masterSlider.onValueChange = [this] { processor.setMasterLevel(static_cast<float>(masterSlider.getValue())); };
    addAndMakeVisible(masterSlider);
    const auto folder = processor.getLibraryFolder();
    if (folder.isNotEmpty()) { currentFolder = juce::File(folder); refreshSamples(); }
}

void CoreDrumachineAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(bg);
    g.setColour(panel); g.fillRoundedRectangle(12.0f, 92.0f, 260.0f, 540.0f, 9.0f);
    g.fillRoundedRectangle(284.0f, 92.0f, 550.0f, 540.0f, 9.0f);
    g.fillRoundedRectangle(846.0f, 92.0f, 262.0f, 540.0f, 9.0f);
    g.fillRoundedRectangle(12.0f, 644.0f, 1096.0f, 104.0f, 9.0f);
    g.setColour(orange); g.fillRect(12, 82, 1096, 2);
    g.setColour(muted); g.setFont(12.0f);
    g.drawText("PAD OUTPUT  |  MIDI NOTES 36–51", 858, 604, 230, 18, juce::Justification::centredRight);
    g.drawText("MASTER LEVEL", 1000, 120, 90, 18, juce::Justification::centred);
    g.setColour(text);
    g.setFont(juce::Font(14.0f, juce::Font::bold));
    g.drawText("SELECTED PAD  " + juce::String(selectedPad + 1).paddedLeft('0', 2), 862, 280, 230, 22, juce::Justification::centredLeft);
    g.setColour(muted);
    g.setFont(11.0f);
    g.drawText(processor.getSampleName(selectedPad).isEmpty() ? "No sample loaded" : processor.getSampleName(selectedPad),
               862, 304, 230, 20, juce::Justification::centredLeft);
    drawWaveform(g);
    g.drawText("KICK", 22, 678, 58, 18, juce::Justification::centredLeft);
    g.drawText("SNARE", 22, 697, 58, 18, juce::Justification::centredLeft);
    g.drawText("HAT", 22, 716, 58, 18, juce::Justification::centredLeft);
    g.drawText("PERC", 22, 735, 58, 18, juce::Justification::centredLeft);
    g.drawText("LENGTH", 730, 648, 70, 18, juce::Justification::centredLeft);
    g.drawText("STEP PROBABILITY", 866, 652, 220, 18, juce::Justification::centredLeft);
    g.drawText("STEP VELOCITY", 866, 692, 220, 18, juce::Justification::centredLeft);
    g.drawText("START", 862, 390, 105, 16, juce::Justification::centredLeft);
    g.drawText("END", 862, 418, 105, 16, juce::Justification::centredLeft);
    g.drawText("PITCH / REVERSE", 862, 446, 226, 16, juce::Justification::centredLeft);
}

void CoreDrumachineAudioProcessorEditor::drawWaveform(juce::Graphics& g)
{
    const auto peaks = processor.getWaveformPreview(selectedPad);
    const juce::Rectangle<float> area(862.0f, 330.0f, 228.0f, 54.0f);
    g.setColour(juce::Colour(0xff1a1d1f));
    g.fillRoundedRectangle(area, 5.0f);
    g.setColour(juce::Colour(0xff454b50));
    g.drawHorizontalLine(static_cast<int>(area.getCentreY()), area.getX(), area.getRight());
    g.setColour(orange);
    const float centre = area.getCentreY();
    for (int i = 0; i < 64; ++i) {
        const float height = peaks[static_cast<size_t>(i)] * area.getHeight() * 0.46f;
        const float x = area.getX() + 2.0f + i * 3.5f;
        g.drawLine(x, centre - height, x, centre + height, 2.0f);
    }
}

void CoreDrumachineAudioProcessorEditor::resized()
{
    titleLabel.setBounds(22, 12, 390, 38);
    presetLabel.setBounds(24, 49, 420, 22);
    browserLabel.setBounds(24, 98, 220, 24);
    mapLabel.setBounds(300, 98, 250, 24);
    editLabel.setBounds(862, 98, 220, 24);
    sequencerLabel.setBounds(22, 648, 340, 24);
    folderButton.setBounds(22, 130, 150, 30);
    rescanButton.setBounds(178, 130, 80, 30);
    for (int i = 0; i < 10; ++i)
        sampleButtons[static_cast<size_t>(i)]->setBounds(22, 170 + i * 40, 238, 34);
    const int padW = 122, padH = 112, gap = 10;
    for (int i = 0; i < 16; ++i) {
        const int x = 300 + (i % 4) * (padW + gap);
        const int y = 132 + (i / 4) * (padH + gap);
        padButtons[static_cast<size_t>(i)]->setBounds(x, y, padW, padH);

    }
    refreshPadButtons();
    masterSlider.setBounds(920, 160, 110, 125);
    padStartSlider.setBounds(910, 386, 178, 22);
    padEndSlider.setBounds(910, 414, 178, 22);
    padPitchSlider.setBounds(862, 462, 142, 22);
    reverseButton.setBounds(1012, 462, 76, 22);
    modLabel.setBounds(862, 488, 220, 18);
    modRateSlider.setBounds(866, 506, 82, 62);
    modDepthSlider.setBounds(952, 506, 82, 62);
    modDestinationBox.setBounds(862, 570, 226, 22);
    modShapeBox.setBounds(862, 594, 226, 22);
    for (int i = 0; i < 64; ++i) {
        const int lane = i / 16, step = i % 16;
        stepButtons[static_cast<size_t>(i)]->setBounds(88 + step * 39, 674 + lane * 18, 32, 15);
    }
    for (int lane = 0; lane < 4; ++lane)
        laneLengthBoxes[static_cast<size_t>(lane)].setBounds(730, 674 + lane * 18, 52, 16);
    stepProbabilitySlider.setBounds(866, 674, 220, 28);
    stepVelocitySlider.setBounds(866, 710, 220, 28);
}

void CoreDrumachineAudioProcessorEditor::refreshPadButtons()
{
    for (int i = 0; i < 16; ++i) {
        auto& button = *padButtons[static_cast<size_t>(i)];
        const bool selected = (i == selectedPad);
        button.setColour(juce::TextButton::buttonColourId, selected ? orange : panel2);
        button.setColour(juce::TextButton::textColourOffId, selected ? bg : text);
        const auto name = processor.getSampleName(i);
        button.setButtonText(juce::String(i + 1).paddedLeft('0', 2) + "\n"
            + (name.isEmpty() ? "EMPTY" : name.substring(0, 15)));
    }
}

void CoreDrumachineAudioProcessorEditor::refreshModulationControls()
{
    modRateSlider.setValue(processor.getPadModRate(selectedPad), juce::dontSendNotification);
    modDepthSlider.setValue(processor.getPadModDepth(selectedPad), juce::dontSendNotification);
    modDestinationBox.setSelectedId(processor.getPadModDestination(selectedPad) + 1, juce::dontSendNotification);
    modShapeBox.setSelectedId(processor.getPadModShape(selectedPad) + 1, juce::dontSendNotification);
    padPitchSlider.setValue(processor.getPadPitch(selectedPad), juce::dontSendNotification);
    padStartSlider.setValue(processor.getPadSampleStart(selectedPad), juce::dontSendNotification);
    padEndSlider.setValue(processor.getPadSampleEnd(selectedPad), juce::dontSendNotification);
    reverseButton.setButtonText(processor.getPadReverse(selectedPad) ? "REVERSE ON" : "REVERSE OFF");
}

void CoreDrumachineAudioProcessorEditor::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Choose a folder containing drum samples", currentFolder, "*");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this](const juce::FileChooser& fc) {
            const auto folder = fc.getResult();
            if (folder.isDirectory()) {
                currentFolder = folder;
                processor.setLibraryFolder(folder.getFullPathName());
                refreshSamples();
            }
        });
}

void CoreDrumachineAudioProcessorEditor::refreshSamples()
{
    sampleFiles.clear();
    if (currentFolder.isDirectory()) {
        juce::Array<juce::File> found;
        currentFolder.findChildFiles(found, juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        for (const auto& file : found) {
            if (sampleFiles.size() >= 10) break;
            sampleFiles.push_back(file);
        }
    }
    for (int i = 0; i < 10; ++i)
        sampleButtons[static_cast<size_t>(i)]->setButtonText(i < static_cast<int>(sampleFiles.size())
            ? sampleFiles[static_cast<size_t>(i)].getFileName() : "—");
}

void CoreDrumachineAudioProcessorEditor::selectSample(const juce::File& file)
{
    if (processor.loadSample(selectedPad, file)) {
        padButtons[static_cast<size_t>(selectedPad)]->setButtonText(
            juce::String(selectedPad + 1).paddedLeft('0', 2) + "\n" + file.getFileName().substring(0, 15));
        refreshPadButtons();
        processor.triggerPad(selectedPad);
    }
}

juce::AudioProcessorEditor* CoreDrumachineAudioProcessor::createEditor()
{
    return new CoreDrumachineAudioProcessorEditor(*this);
}
