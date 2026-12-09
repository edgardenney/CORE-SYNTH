#include "../Source/PluginProcessor.h"
#include "../Source/FactoryPresets.h"

#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void set(CORESynthAudioProcessor& synth, const char* id, float value)
{
    auto* parameter = synth.getAPVTS().getParameter(id);
    require(parameter != nullptr, "Parameter not found");
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void init(CORESynthAudioProcessor& synth, double rate)
{
    synth.prepareToPlay(rate, 256);
    for (int i = 1; i <= 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        set(synth, (prefix + "_level").toRawUTF8(), i == 1 ? 1.0f : 0.0f);
    }
    set(synth, "osc1_engine", 0.0f);
    set(synth, "osc1_type", 0.0f);
    set(synth, "filter1_type", 3.0f);
    set(synth, "filter2_type", 3.0f);
    set(synth, "attack", 0.01f);
    set(synth, "decay", 0.03f);
    set(synth, "sustain", 0.25f);
    set(synth, "release", 0.1f);
    set(synth, "mx_lfo_cutoff", 0.0f);
    set(synth, "mx_env_cutoff", 0.0f);
    set(synth, "mx_vel_cutoff", 0.0f);
    set(synth, "mx_vel_level", 0.0f);
    set(synth, "master", 1.0f);
}

float rms(const juce::AudioBuffer<float>& buffer, int start, int end)
{
    double sum = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto value = buffer.getSample(0, i);
        require(std::isfinite(value), "Non-finite audio output");
        sum += value * value;
    }
    return static_cast<float>(std::sqrt(sum / (end - start)));
}

float channelRms(const juce::AudioBuffer<float>& buffer, int channel, int start, int end)
{
    double sum = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto value = buffer.getSample(channel, i);
        require(std::isfinite(value), "Non-finite audio output");
        sum += value * value;
    }
    return static_cast<float>(std::sqrt(sum / (end - start)));
}

juce::AudioBuffer<float> render(CORESynthAudioProcessor& synth, int samples,
                                int note, float velocity, int noteOff = -1)
{
    juce::AudioBuffer<float> buffer(2, samples);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, velocity), 0);
    if (noteOff >= 0)
        midi.addEvent(juce::MidiMessage::noteOff(1, note), noteOff);
    synth.processBlock(buffer, midi);
    return buffer;
}

void testEnvelope()
{
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    auto buffer = render(synth, 14400, 69, 1.0f, 5760);
    const auto peak = rms(buffer, 700, 1100);
    const auto sustain = rms(buffer, 3000, 5000);
    require(peak > sustain * 2.0f && peak < sustain * 5.0f,
            "ADSR must decay from peak to sustain");
    require(rms(buffer, 7000, 8500) < sustain * 0.8f,
            "ADSR must release after note-off");
    require(rms(buffer, 11000, 14400) < 0.000001f,
            "Release must finish and silence the voice");
}

void testFilterAndVelocity()
{
    CORESynthAudioProcessor bypass, filtered;
    init(bypass, 48000.0);
    init(filtered, 48000.0);
    set(filtered, "filter1_type", 0.0f);
    set(filtered, "cutoff1", 200.0f);
    const auto open = render(bypass, 4800, 93, 1.0f);
    const auto closed = render(filtered, 4800, 93, 1.0f);
    require(rms(closed, 3000, 4800) < rms(open, 3000, 4800) * 0.25f,
            "Low-pass filter must attenuate high notes");

    CORESynthAudioProcessor soft, loud;
    init(soft, 48000.0);
    init(loud, 48000.0);
    set(soft, "mx_vel_level", 1.0f);
    set(loud, "mx_vel_level", 1.0f);
    auto quiet = render(soft, 4800, 69, 0.25f);
    auto strong = render(loud, 4800, 69, 1.0f);
    require(rms(quiet, 3000, 4800) < rms(strong, 3000, 4800) * 0.35f,
            "Velocity-to-level must respond to note velocity");

    CORESynthAudioProcessor dark, bright;
    init(dark, 48000.0);
    init(bright, 48000.0);
    for (auto* synth : { &dark, &bright })
    {
        set(*synth, "filter1_type", 0.0f);
        set(*synth, "cutoff1", 500.0f);
        set(*synth, "mx_vel_cutoff", 1.0f);
    }
    auto darkNote = render(dark, 4800, 93, 0.2f);
    auto brightNote = render(bright, 4800, 93, 1.0f);
    require(rms(brightNote, 3000, 4800) > rms(darkNote, 3000, 4800) * 2.0f,
            "Velocity-to-cutoff must respond to note velocity");
}

void testPitchWheel()
{
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    juce::AudioBuffer<float> buffer(2, 16000);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 6400);
    synth.processBlock(buffer, midi);
    const auto crossings = [&buffer](int start, int end)
    {
        int count = 0;
        for (int i = start + 1; i < end; ++i)
            if (buffer.getSample(0, i - 1) <= 0.0f && buffer.getSample(0, i) > 0.0f)
                ++count;
        return count;
    };
    require(crossings(9000, 13800) > crossings(1000, 5800) + 2,
            "Pitch wheel must change pitch during a held note");
}

void testSawAntialiasing()
{
    constexpr double rate = 48000.0;
    constexpr int note = 127;
    CORESynthAudioProcessor synth;
    init(synth, rate);
    set(synth, "osc1_type", 1.0f);
    set(synth, "sustain", 1.0f);
    const auto buffer = render(synth, 20000, note, 1.0f);
    const double frequency = juce::MidiMessage::getMidiNoteInHertz(note);
    const double aliasFrequency = rate - 2.0 * frequency;
    double real = 0.0, imag = 0.0, fundamentalReal = 0.0, fundamentalImag = 0.0;
    double naiveReal = 0.0, naiveImag = 0.0, naiveFundReal = 0.0, naiveFundImag = 0.0;
    for (int i = 4000; i < 20000; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * aliasFrequency * i / rate;
        const auto fundAngle = juce::MathConstants<double>::twoPi * frequency * i / rate;
        const double value = buffer.getSample(0, i);
        const double phase = std::fmod(frequency * (i + 1) / rate, 1.0);
        const double naive = 2.0 * phase - 1.0;
        real += value * std::cos(angle);
        imag += value * std::sin(angle);
        fundamentalReal += value * std::cos(fundAngle);
        fundamentalImag += value * std::sin(fundAngle);
        naiveReal += naive * std::cos(angle);
        naiveImag += naive * std::sin(angle);
        naiveFundReal += naive * std::cos(fundAngle);
        naiveFundImag += naive * std::sin(fundAngle);
    }
    const auto aliasRatio = std::hypot(real, imag) / std::hypot(fundamentalReal, fundamentalImag);
    const auto naiveRatio = std::hypot(naiveReal, naiveImag) / std::hypot(naiveFundReal, naiveFundImag);
    require(aliasRatio < naiveRatio * 0.6, "PolyBLEP saw must reduce the measured alias");
}

float positiveFraction(const juce::AudioBuffer<float>& buffer, int start, int end)
{
    int positiveSamples = 0;
    for (int i = start; i < end; ++i)
        positiveSamples += buffer.getSample(0, i) > 0.0f ? 1 : 0;
    return static_cast<float>(positiveSamples) / static_cast<float>(end - start);
}

void testPulseWidth()
{
    CORESynthAudioProcessor narrow, wide;
    init(narrow, 48000.0);
    init(wide, 48000.0);
    for (auto* synth : { &narrow, &wide })
    {
        set(*synth, "osc1_type", 2.0f);
        set(*synth, "sustain", 1.0f);
    }
    set(narrow, "osc1_pulse_width", 0.25f);
    set(wide, "osc1_pulse_width", 0.75f);
    const auto narrowWave = render(narrow, 20000, 69, 1.0f);
    const auto wideWave = render(wide, 20000, 69, 1.0f);
    const auto narrowDuty = positiveFraction(narrowWave, 6000, 18000);
    const auto wideDuty = positiveFraction(wideWave, 6000, 18000);
    require(std::abs(narrowDuty - 0.25f) < 0.04f,
            "Pulse width must set the square wave's positive duty cycle");
    require(std::abs(wideDuty - 0.75f) < 0.04f,
            "Pulse width must support asymmetric square waves");
}

void testAssignableModulationRoute()
{
    CORESynthAudioProcessor dry, modulated;
    init(dry, 48000.0);
    init(modulated, 48000.0);
    set(dry, "sustain", 1.0f);
    set(modulated, "sustain", 1.0f);
    set(modulated, "mod_route1_source", 3.0f);
    set(modulated, "mod_route1_destination", 1.0f);
    set(modulated, "mod_route1_depth", -1.0f);
    const auto dryAudio = render(dry, 8000, 69, 1.0f);
    const auto modulatedAudio = render(modulated, 8000, 69, 1.0f);
    require(rms(modulatedAudio, 3000, 7000) < rms(dryAudio, 3000, 7000) * 0.01f,
            "Velocity modulation route must control oscillator level");

    CORESynthAudioProcessor dryFx, modulatedFx;
    init(dryFx, 48000.0);
    init(modulatedFx, 48000.0);
    set(dryFx, "fx_drive_mix", 1.0f);
    set(modulatedFx, "fx_drive_mix", 1.0f);
    set(modulatedFx, "mod_route1_source", 3.0f);
    set(modulatedFx, "mod_route1_destination",
        static_cast<float>(coresynth::modulation::Destination::drive));
    set(modulatedFx, "mod_route1_depth", 1.0f);
    const auto cleanFx = render(dryFx, 8000, 69, 1.0f);
    const auto drivenFx = render(modulatedFx, 8000, 69, 1.0f);
    double difference = 0.0;
    for (int i = 3000; i < 7000; ++i)
    {
        const auto delta = cleanFx.getSample(0, i) - drivenFx.getSample(0, i);
        difference += delta * delta;
    }
    require(std::sqrt(difference / 4000.0) > 0.05,
            "Velocity modulation route must control the global drive effect");
}

void testSampleRatesAndState()
{
    for (double rate : { 8000.0, 11025.0, 44100.0, 48000.0, 96000.0 })
    {
        CORESynthAudioProcessor synth;
        init(synth, rate);
        set(synth, "filter1_type", 0.0f);
        set(synth, "filter2_type", 0.0f);
        set(synth, "cutoff1", 20000.0f);
        set(synth, "cutoff2", 20000.0f);
        auto buffer = render(synth, 2000, 84, 1.0f);
        require(rms(buffer, 0, 2000) > 0.0f, "Synth must produce sound at supported sample rates");
    }

    CORESynthAudioProcessor source, restored;
    set(source, "filter1_type", 2.0f);
    set(source, "osc1_type", 2.0f);
    set(source, "sustain", 0.4f);
    set(source, "osc1_pulse_width", 0.25f);
    juce::MemoryBlock state;
    source.getStateInformation(state);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    require(restored.getAPVTS().getRawParameterValue("filter1_type")->load() == 2.0f,
            "Filter type must survive state restore");
    require(restored.getAPVTS().getRawParameterValue("osc1_type")->load() == 2.0f,
            "Waveform must survive state restore");
    require(std::abs(restored.getAPVTS().getRawParameterValue("sustain")->load() - 0.4f) < 0.0001f,
            "Envelope must survive state restore");
    require(std::abs(restored.getAPVTS().getRawParameterValue("osc1_pulse_width")->load() - 0.25f) < 0.0001f,
            "Pulse width must survive state restore");

    CORESynthAudioProcessor oldVersion, loadingOldState;
    set(loadingOldState, "osc1_pulse_width", 0.8f);
    auto oldState = oldVersion.getAPVTS().copyState();
    oldState.removeChild(oldState.getChildWithProperty("id", "osc1_pulse_width"), nullptr);
    juce::MemoryBlock oldStateData;
    if (auto oldStateXml = oldState.createXml())
        juce::AudioProcessor::copyXmlToBinary(*oldStateXml, oldStateData);
    loadingOldState.setStateInformation(oldStateData.getData(), static_cast<int>(oldStateData.getSize()));
    require(std::abs(loadingOldState.getAPVTS().getRawParameterValue("osc1_pulse_width")->load() - 0.5f) < 0.0001f,
            "Pulse width must default safely when loading an older state");
}

void testMixAndEffects()
{
    CORESynthAudioProcessor left, right;
    init(left, 48000.0);
    init(right, 48000.0);
    set(left, "osc1_pan", -1.0f);
    set(right, "osc1_pan", 1.0f);
    const auto leftPan = render(left, 4800, 69, 1.0f);
    const auto rightPan = render(right, 4800, 69, 1.0f);
    require(channelRms(leftPan, 0, 1500, 4000) > channelRms(leftPan, 1, 1500, 4000) * 100.0f,
            "Oscillator pan must route the signal left");
    require(channelRms(rightPan, 1, 1500, 4000) > channelRms(rightPan, 0, 1500, 4000) * 100.0f,
            "Oscillator pan must route the signal right");

    CORESynthAudioProcessor dry, delayed;
    init(dry, 48000.0);
    init(delayed, 48000.0);
    for (auto* synth : { &dry, &delayed })
    {
        set(*synth, "release", 0.01f);
        set(*synth, "fx_delay_time", 20.0f);
        set(*synth, "fx_delay_feedback", 0.6f);
    }
    set(delayed, "fx_delay_mix", 0.8f);
    const auto dryAudio = render(dry, 6000, 69, 1.0f, 300);
    const auto wetAudio = render(delayed, 6000, 69, 1.0f, 300);
    const auto dryTail = channelRms(dryAudio, 0, 2200, 5800);
    const auto wetTail = channelRms(wetAudio, 0, 2200, 5800);
    require(wetTail > dryTail * 4.0f && wetTail > 0.0001f,
            "Delay must produce an audible tail after the note ends");

    CORESynthAudioProcessor clean, reverberant;
    init(clean, 48000.0);
    init(reverberant, 48000.0);
    for (auto* synth : { &clean, &reverberant })
        set(*synth, "release", 0.01f);
    set(reverberant, "fx_reverb_mix", 0.8f);
    const auto cleanAudio = render(clean, 6000, 69, 1.0f, 300);
    const auto reverbAudio = render(reverberant, 6000, 69, 1.0f, 300);
    require(channelRms(reverbAudio, 0, 2200, 5800) > channelRms(cleanAudio, 0, 2200, 5800) * 4.0f,
            "Reverb must produce an audible tail after the note ends");
}

void testFactoryPresets()
{
    const auto& presets = coresynth::getFactoryPresets();
    require(presets.size() == 200, "Factory bank must contain exactly 200 presets");
    std::set<juce::String> names;
    bool families[3] {};
    juce::StringArray genres;
    for (const auto& preset : presets)
    {
        require(names.insert(preset.name).second, "Factory preset names must be unique");
        families[static_cast<unsigned int>(preset.family)] = true;
        if (!genres.contains(preset.genre))
            genres.add(preset.genre);
    }
    require(families[0] && families[1] && families[2],
            "Factory bank must include analog, digital, and hybrid families");
    require(genres.size() == 20, "Factory bank must cover 20 electronic genres");

    CORESynthAudioProcessor synth;
    synth.loadFactoryPreset(0);
    const auto firstCutoff = synth.getAPVTS().getRawParameterValue("cutoff1")->load();
    const auto firstEngine = synth.getAPVTS().getRawParameterValue("osc1_engine")->load();
    synth.loadFactoryPreset(199);
    require(std::abs(synth.getAPVTS().getRawParameterValue("cutoff1")->load() - firstCutoff) > 1.0f,
            "Selecting a factory preset must load its sound parameters");
    require(std::abs(synth.getAPVTS().getRawParameterValue("osc1_engine")->load() - firstEngine) > 0.001f,
            "Factory presets must vary oscillator engines");

    set(synth, "fx_reverb_mix", 0.63f);
    juce::MemoryBlock state;
    synth.getStateInformation(state);
    CORESynthAudioProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    require(std::abs(restored.getAPVTS().getRawParameterValue("fx_reverb_mix")->load() - 0.63f) < 0.001f,
            "New effect parameters must survive host state restore");
}

juce::Component* findComponent(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            return child;
        if (auto* match = findComponent(*child, id))
            return match;
    }
    return nullptr;
}

void testEditor()
{
    juce::ScopedJuceInitialiser_GUI gui;
    CORESynthAudioProcessor synth;
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    require(editor != nullptr, "Editor must be created");
    require(editor->getWidth() <= 1200 && editor->getHeight() <= 720,
            "Editor must fit on a 1280x800 screen with host window chrome");
    editor->setVisible(true);

    juce::StringArray sliders {
        "cutoff1", "resonance1", "cutoff2", "resonance2",
        "attack", "decay", "sustain", "release", "lfo_rate", "lfo_depth", "master",
        "glide", "transpose", "bend_range",
        "fx_drive", "fx_drive_mix", "fx_delay_time", "fx_delay_feedback",
        "fx_delay_mix", "fx_reverb_room", "fx_reverb_damping", "fx_reverb_mix",
        "mod_route1_depth", "mod_route2_depth", "mod_route3_depth", "mod_route4_depth",
        "mod_route5_depth", "mod_route6_depth", "mod_route7_depth", "mod_route8_depth"
    };
    juce::StringArray combos { "filter1_type", "filter2_type" };
    for (int i = 1; i <= 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        sliders.add(prefix + "_level");
        sliders.add(prefix + "_pan");
        sliders.add(prefix + "_detune");
        sliders.add(prefix + "_pulse_width");
        combos.add(prefix + "_engine");
        combos.add(prefix + "_type");
    }
    for (int i = 1; i <= coresynth::modulation::routeCount; ++i)
    {
        const auto prefix = "mod_route" + juce::String(i);
        combos.add(prefix + "_source");
        combos.add(prefix + "_destination");
    }

    std::vector<std::pair<juce::String, juce::Rectangle<int>>> visibleControls;
    const auto checkLayout = [&editor, &visibleControls](juce::Component& component,
                                                        const juce::String& id)
    {
        const auto bounds = editor->getLocalArea(&component, component.getLocalBounds());
        require(!bounds.isEmpty() && editor->getLocalBounds().contains(bounds),
                "Controls must fit inside the editor");
        for (auto* parent = &component; parent != editor.get(); parent = parent->getParentComponent())
            if (parent == nullptr || !parent->isVisible())
                return;
        for (const auto& other : visibleControls)
            if (bounds.intersects(other.second))
                throw std::runtime_error(("Overlapping controls: " + id + " and " + other.first).toStdString());
        visibleControls.emplace_back(id, bounds);
    };

    for (const auto& id : sliders)
    {
        auto* slider = dynamic_cast<juce::Slider*>(findComponent(*editor, id));
        if (slider == nullptr)
            throw std::runtime_error(("Missing slider: " + id).toStdString());
        checkLayout(*slider, id);
        auto* parameter = synth.getAPVTS().getParameter(id);
        require(parameter != nullptr, "Slider parameter must exist");
        const auto parameterValue = parameter->convertFrom0to1(0.7f);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(parameterValue));
        require(std::abs(slider->getValue() - parameterValue) < 0.001,
                "Slider must reflect host parameter changes");
        const auto sliderValue = parameter->convertFrom0to1(0.3f);
        slider->setValue(sliderValue, juce::sendNotificationSync);
        require(std::abs(synth.getAPVTS().getRawParameterValue(id)->load() - sliderValue) < 0.001,
                "Slider must update its parameter");
    }

    for (const auto& id : combos)
    {
        auto* combo = dynamic_cast<juce::ComboBox*>(findComponent(*editor, id));
        if (combo == nullptr)
            throw std::runtime_error(("Missing selector: " + id).toStdString());
        checkLayout(*combo, id);
        combo->setSelectedItemIndex(2, juce::sendNotificationSync);
        require(synth.getAPVTS().getRawParameterValue(id)->load() == 2.0f,
                "Selector must update its parameter");
        set(synth, id.toRawUTF8(), 0.0f);
        require(combo->getSelectedItemIndex() == 0,
                "Selector must reflect host parameter changes");
    }

    juce::Component* displays[4] {};
    for (int i = 0; i < 4; ++i)
    {
        const auto id = "osc" + juce::String(i + 1) + "_display";
        displays[i] = findComponent(*editor, id);
        if (displays[i] == nullptr)
            throw std::runtime_error(("Missing oscillator waveform display: " + id).toStdString());
        require(displays[i]->getWidth() >= 180 && displays[i]->getHeight() >= 60,
                "Oscillator waveform display must be readable");
        checkLayout(*displays[i], id);
    }

    const auto displayImage = [](juce::Component& component)
    {
        juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
        juce::Graphics graphics(image);
        component.paintEntireComponent(graphics, true);
        std::uint64_t checksum = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                checksum = checksum * 33u + image.getPixelAt(x, y).getARGB();
        return checksum;
    };

    auto* engine = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "osc1_engine"));
    auto* waveform = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "osc1_type"));
    auto* pulseWidthControl = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_pulse_width"));
    require(engine != nullptr && waveform != nullptr && pulseWidthControl != nullptr,
            "Oscillator selectors and pulse-width control must exist");
    require(!pulseWidthControl->isEnabled(), "Pulse width must be inactive for nonsquare waves");
    const auto analogSine = displayImage(*displays[0]);
    waveform->setSelectedItemIndex(1, juce::sendNotificationSync);
    const auto analogSaw = displayImage(*displays[0]);
    require(analogSaw != analogSine, "Waveform display must update when the waveform changes");
    waveform->setSelectedItemIndex(0, juce::sendNotificationSync);
    engine->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(!waveform->isEnabled(), "Waveform must be disabled for Harmonic mode");
    const auto harmonic = displayImage(*displays[0]);
    require(harmonic != analogSine, "Waveform display must update for Harmonic mode");
    engine->setSelectedItemIndex(2, juce::sendNotificationSync);
    require(waveform->isEnabled(), "Waveform must be enabled for Texture A mode");
    const auto textureA = displayImage(*displays[0]);
    require(textureA != analogSine && textureA != harmonic,
            "Waveform display must show the experimental Texture A shape");
    engine->setSelectedItemIndex(3, juce::sendNotificationSync);
    require(!waveform->isEnabled(), "Waveform must be disabled for Texture B mode");
    const auto textureB = displayImage(*displays[0]);
    require(textureB != analogSine && textureB != harmonic && textureB != textureA,
            "Waveform display must show the experimental Texture B shape");
    engine->setSelectedItemIndex(0, juce::sendNotificationSync);
    require(waveform->isEnabled(), "Waveform must be enabled for Analog mode");
    waveform->setSelectedItemIndex(2, juce::sendNotificationSync);
    require(pulseWidthControl->isEnabled(), "Pulse width must be active for square waves");
    engine->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(!pulseWidthControl->isEnabled(), "Pulse width must be inactive for non-analog engines");

    auto* logo = dynamic_cast<juce::Button*>(findComponent(*editor, "about"));
    require(logo != nullptr && logo->isEnabled(), "Logo must be an enabled button");
    checkLayout(*logo, "about");

    auto* fxTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_fx"));
    auto* fxMix = dynamic_cast<juce::Slider*>(findComponent(*editor, "fx_delay_mix"));
    auto* presetTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_presets"));
    auto* presetFilter = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "preset_family_filter"));
    auto* presetSearch = dynamic_cast<juce::TextEditor*>(findComponent(*editor, "preset_search"));
    auto* presetList = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "preset_browser"));
    require(fxTab != nullptr && fxMix != nullptr && presetTab != nullptr
            && presetFilter != nullptr && presetSearch != nullptr && presetList != nullptr,
            "Functional FX and factory browser controls must exist");
    fxTab->onClick();
    require(fxMix->isVisible(), "FX tab must reveal its controls");
    auto* matrixTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_matrix"));
    require(matrixTab != nullptr, "Modulation page must exist");
    matrixTab->onClick();
    auto* routeSource = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_source"));
    auto* routeDestination = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_destination"));
    auto* routeDepth = dynamic_cast<juce::Slider*>(findComponent(*editor, "mod_route1_depth"));
    require(routeSource != nullptr && routeDestination != nullptr && routeDepth != nullptr
            && routeSource->isVisible() && routeDestination->isVisible() && routeDepth->isVisible(),
            "Modulation route source, destination and depth controls must be visible");
    routeSource->setSelectedItemIndex(3, juce::sendNotificationSync);
    routeDestination->setSelectedItemIndex(1, juce::sendNotificationSync);
    routeDepth->setValue(-0.5, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("mod_route1_source")->load() == 3.0f
            && synth.getAPVTS().getRawParameterValue("mod_route1_destination")->load() == 1.0f
            && std::abs(synth.getAPVTS().getRawParameterValue("mod_route1_depth")->load() + 0.5f) < 0.001f,
            "Modulation route UI must update its host parameters");
    presetTab->onClick();
    require(presetFilter->isVisible() && presetSearch->isVisible() && presetList->isVisible(),
            "Preset tab must reveal its browser and filters");
    presetFilter->setSelectedId(2, juce::sendNotificationSync);
    require(presetList->getNumItems() > 0 && presetList->getNumItems() < 200,
            "Preset family filter must narrow the factory list");
    presetSearch->setText("basement", true);
    presetSearch->onTextChange();
    require(presetList->getNumItems() == 1, "Preset search must narrow results by name");
    presetList->setSelectedId(1, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("cutoff1")->load() > 0.0f,
            "Choosing a preset must load values into the processor");

    init(synth, 48000.0);
    auto* oscTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_osc"));
    auto* level = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_level"));
    auto* pulseWidth = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_pulse_width"));
    require(oscTab != nullptr && level != nullptr && pulseWidth != nullptr,
            "OSC page and oscillator controls must exist");
    oscTab->onClick();
    require(level->isVisible() && pulseWidth->isVisible(),
            "Oscillator level and pulse-width controls must exist on the OSC page");
    level->setValue(0.0, juce::sendNotificationSync);
    const auto silent = render(synth, 7200, 69, 1.0f, 500);
    require(rms(silent, 0, 7200) < 0.000001f, "Zero oscillator level must produce silence");
    level->setValue(1.0, juce::sendNotificationSync);
    const auto audible = render(synth, 4800, 69, 1.0f);
    require(rms(audible, 3000, 4800) > 0.01f, "Oscillator level control must affect audio");
}
}

int main(int argc, char* argv[])
{
    try
    {
        if (argc == 2 && juce::String(argv[1]) == "--gui")
        {
            testEditor();
            std::cout << "CORE//SYNTH editor tests passed\n";
            return 0;
        }
        testEnvelope();
        testFilterAndVelocity();
        testPitchWheel();
        testSawAntialiasing();
        testPulseWidth();
        testAssignableModulationRoute();
        testSampleRatesAndState();
        testMixAndEffects();
        testFactoryPresets();
        std::cout << "CORE//SYNTH tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
