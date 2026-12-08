# Proposed Source Layout

This is the target organization; directories are created as their first
buildable module is approved, rather than committing empty or decorative code
stubs.

```text
Source/
  Core/                 voice, render context, bounded buffers, asset handoff
  Parameters/           static IDs, ranges, formatting, migrations
  Engines/
    Analog/
    Digital/
    Spectral/
    Wavetable/
    Sampler/            sample and granular code share validated assets
  Modulation/           sources, route registry, evaluator, snapshot exchange
  Filters/              multimode, ladder, comb/formant models
  Effects/              drive, delay, reverb, modulation FX and dynamics
  Presets/              schema, factory bank, validation and user storage
  GUI/
    Main/
    Panels/
    Knobs/
    Buttons/
    Displays/
    Visualizers/
  PluginProcessor.cpp
  PluginProcessor.h
  PluginEditor.cpp
  PluginEditor.h
Tests/
  Core/
  Engines/
  Modulation/
  Presets/
  GUI/
Documentation/
  Research/
  Architecture/
  Design/
  AgentReports/
  Testing/
```

The current project remains in `Source/` and `Tests/SynthTests.cpp` until
approved refactoring stages move code with tests.
