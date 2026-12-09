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

    for (const auto* tab : { "osc", "mix", "fx", "matrix", "global", "presets", "rack" })
    {
        if (auto* button = dynamic_cast<juce::Button*>(findComponent(*editor, juce::String("tab_") + tab)))
            button->onClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);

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
