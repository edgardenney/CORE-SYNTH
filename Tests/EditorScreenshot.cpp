#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <iostream>

namespace
{
juce::Component* findComponent(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id)
        return &parent;
    for (auto* child : parent.getChildren())
        if (auto* match = findComponent(*child, id))
            return match;
    return nullptr;
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "screenshots");
    outDir.createDirectory();

    CORESynthAudioProcessor synth;
    synth.prepareToPlay(48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    editor->setVisible(true);

    {
        // Hold a note so live displays (HALO-16 stage LEDs, meters) show activity.
        juce::AudioBuffer<float> buffer(2, 256);
        for (int block = 0; block < 170; ++block)
        {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
            buffer.clear();
            synth.processBlock(buffer, midi);
        }
    }

    for (const auto* tab : { "osc", "mod", "mix", "fx", "matrix", "global", "presets", "rack", "modular" })
    {
        if (auto* button = dynamic_cast<juce::Button*>(findComponent(*editor, juce::String("tab_") + tab)))
            button->onClick();

        const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
        const auto file = outDir.getChildFile(juce::String(tab) + ".png");
        juce::FileOutputStream stream(file);
        if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream))
        {
            std::cerr << "Failed to write " << file.getFullPathName() << '\n';
            return 1;
        }
    }
    editor.reset();
    return 0;
}
