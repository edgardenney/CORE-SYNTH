# CORE//SYNTH Research Report

**Status:** Phase 1 specialist reports collected from Agents 02–16. Each agent
was asked to research independently and to avoid implementation. Several agents
could inspect local JUCE sources but could not fetch external pages; their
literature and algorithm suggestions below remain recommendations until
independently verified. The Chief Architect performed web searches on
2026-12-08; search-index results are not equivalent to a full-page technical
review. No hands-on comparison or commercial-host test is claimed.

## Agent 02 — Market & Technology

Official vendor pages/search results show convergence around multiple sound
generators, modulation and effect routing: Serum 2 describes wavetable, sample,
granular and spectral generators; Arturia's Pigments 7 support article mentions
audio-rate modulation, modulation-range feedback and CPU work; Kilohearts
documents analog, wavetable, sample, granular and noise generators with
modulation and audio-rate generator cross-modulation. The Vital source
repository describes a spectral-warping wavetable synth and is GPL-3.0.
Feature presence is verified only to the extent of the cited vendor/maintainer
search results; versions/pricing and comparative quality were not assessed.

Original opportunities proposed: explainable modulation, transparent
perceptual macros, deterministic randomness, reproducible patches, open
versioned presets, and visible CPU/quality costs. These are hypotheses, not
claims that competitors lack those features.

Sources: [Serum 2](https://xferrecords.com/products/serum-2) (vendor page,
2024-07-17; search-indexed 2026-12-07);
[Pigments 7](https://support.arturia.com/hc/en-us/articles/23729034214940-Pigments-New-in-Pigments-7)
(Arturia support, 2025-12-16; search-indexed 2026-12-06);
[Phase Plant docs](https://kilohearts.com/docs/phase_plant) and
[product page](https://kilohearts.com/products/phase_plant) (maintainer/vendor
documentation, search-indexed 2026-12-08 / 2026-09-15);
[Vital README](https://github.com/mtytel/vital/blob/main/README.md)
(maintainer source repository, GPL-3.0 notice).

## Agent 03 — Industrial Design

Proposal: opaque matte graphite surfaces, restrained signal accents, a
consistent light direction, depth reserved for actionable controls, fixed
control anatomy (name/value/unit), tabular numerals, visible keyboard focus,
and no state encoded by color alone. The suggested hex colors and exact type
sizes are initial design values, not tested. W3C contrast guidance is relevant
as a usability floor, not a legal compliance claim for a desktop plugin.

Sources: [WCAG 2.2 contrast minimum](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html)
(W3C; search-indexed 2026-12-08). Secondary visual-trend articles cited by the
agent were not independently reviewed and are not treated as verified evidence.

## Agent 04 — UI/UX

Local source inspection confirms the editor uses six page buttons and absolute
pixel bounds at 1160x720; no responsive resizing was found. Recommendation:
move toward page containers and a responsive layout or a clear fixed-aspect
scale strategy, add keyboard/focus behavior, and test host scaling/DPI. The
current preset browser is a small combo-box-based browser, not a full library
manager. Do not upgrade JUCE based only on the agent's upstream-version
observation; keep the validated JUCE 8.0.8 baseline until a separate upgrade
proposal and CI comparison are ready.

Sources: local `Source/PluginEditor.cpp`, `Source/PluginEditor.h`,
`README.md`; [JUCE AudioProcessorEditor reference](https://docs.juce.com/master/classjuce_1_1AudioProcessorEditor.html)
(JUCE API search result for resizable editors).

## Agent 05 — Knobs & Controls

Existing knobs use JUCE `Slider`/`SliderAttachment`, but parameter formatting,
unit-aware entry, and explicit default-reset behavior are not consistently
configured. Proposal: one interaction model across styles, with family-specific
painting only; use log mappings for frequency/time where perceptually useful,
display units, support typed entry/reset, keyboard focus, and preserve host
automation gestures. Any range/skew change must be treated as an automation
compatibility change.

Sources: local JUCE 8.0.8 Slider/APVTS headers and current
`Source/PluginEditor.cpp`/`PluginProcessor.cpp`;
[VST3 Parameters & Automation](https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Parameters+Automation/Index.html)
(Steinberg developer portal; search-indexed 2026-11-14).

## Agent 06 — Analog Engine

Proposal: retain/centralize PolyBLEP; add pulse-width modulation with a safe
minimum pulse width, sub and noise, then unison, sync and drift; separately
profile waveshaping/oversampling. The existing editor waveform preview duplicates
part of the DSP waveform math, so one shared definition is preferable. Agent
recommendations for minBLEP/BLAMP, noise color and oversampling require source
verification and listening/alias benchmarks before selection.

Sources: local `PluginProcessor.cpp` PolyBLEP and saw alias test;
[Välimäki & Huovilainen, “Antialiasing Oscillators in Subtractive Synthesis”](https://ieeexplore.ieee.org/document/4117934)
(IEEE Signal Processing Magazine, 2007; bibliographic result).

## Agent 07 — Digital Engine

Proposal: describe the first digital milestone explicitly as phase modulation
(PM), define whether the UI calls it FM and how index scales; implement a small
bounded operator graph, with fixed algorithms first and no delay-free feedback
loops. Add AM/ring modulation and phase distortion only with separately tested
semantics and anti-aliasing. Suggested literature was not fetched by the agent;
its cited formulas/thresholds need verification.

Sources: agent-proposed bibliography includes Chowning (JAES, 1973),
Holm (Computer Music Journal, 1992), and
[Smith's CCRMA audio DSP books](https://ccrma.stanford.edu/~jos/).
These bibliographic references have not yet been individually verified in this
session.

## Agent 08 — Spectral Engine

Proposal: make the first spectral generator an additive oscillator bank with
editable harmonic amplitudes and morphing; it is zero algorithmic latency and
suited to note generation. Reserve STFT/FFT spectral processing for a later,
explicitly latency-reported path. JUCE FFT buffers and latency constraints need
to be implemented/tested against the pinned local JUCE version.

Sources: local `juce_dsp/frequency/juce_FFT.h`, `juce_Windowing.h`, and
`AudioProcessor::setLatencySamples`; [CCRMA Spectral Audio Signal Processing](https://ccrma.stanford.edu/~jos/sasp/).
Agent could not fetch CCRMA/JUCE pages externally, so detailed DSP proposals
remain unverified.

## Agent 09 — Wavetable Engine

Proposal: offline-built immutable table assets, band-limited mip levels,
crossfaded frame/phase interpolation, bounded table/frame counts, and
non-audio-thread import/build. Kilohearts' official documentation describes a
256-frame table with 2048 samples per frame. This is an example of a
commercial format, not a required CORE//SYNTH table size. Do not copy GPL
implementation code or assume Serum/Vital private formats are stable contracts.

Sources: [Kilohearts Phase Plant docs](https://kilohearts.com/docs/phase_plant)
(maintainer documentation, search-indexed 2026-12-08); JUCE local FFT/audio
format sources. Agent's mipmap/interpolation references need verification.

## Agent 10 — Sampler & Granular

Local JUCE source confirms `SamplerSound` loads and allocates an in-memory
buffer, and the stock sampler has a narrower feature set than the requested
engine. Proposal: share immutable sample assets; keep sample voice playback
separate from a fixed-capacity granular scheduler; import/validate off-thread;
bound bytes, voices and grains; retire replaced assets off the audio thread.
JUCE sampler should be treated as reference, not adopted without reviewing its
rate, interpolation and lifetime behavior.

Sources: local `juce_audio_formats/sampler/juce_Sampler.cpp`,
`juce_Interpolators.h`, `juce_AudioFormatManager.h`, and
`juce_BufferingAudioSource.h`. Granular DSP literature was not fetched.

## Agent 11 — Modulation

Proposal: keep host-automated base parameters in APVTS; calculate modulation as
a separate, bounded offset, never write modulation back to host values. Use
fixed automatable route slots plus versioned route topology if route depth must
be automatable; publish immutable snapshots or bounded command queues to the
audio thread. Start with fixed sources/destinations and staged rate classes;
do not implement a dynamic host parameter list.

Sources: [JUCE APVTS tutorial](https://juce.com/tutorials/tutorial_audio_processor_value_tree_state/);
[VST3 Parameters & Automation](https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Parameters+Automation/Index.html)
(official documentation search results); implementation details need local
JUCE 8.0.8/API review.

## Agent 12 — Filters

JUCE's `StateVariableTPTFilter` is documented as a 12 dB/octave TPT low/band/
high-pass filter designed for fast modulation. Proposal: retain it as the
baseline; add filter modes/models incrementally, with ladder/nonlinear models
only after bounded resonance, stability, latency and alias tests. Filter
feedback and oversampling recommendations are not verified for this project.

Sources: [JUCE StateVariableTPTFilter](https://docs.juce.com/develop/classjuce_1_1dsp_1_1StateVariableTPTFilter.html)
(JUCE API reference, search-indexed 2026-10-20); Zavalishin and Simper
references proposed by Agent 12 remain bibliographic suggestions to verify.

## Agent 13 — Effects

Local JUCE headers expose Reverb, Chorus, Phaser, Compressor, DelayLine,
Oversampling, DryWetMixer, WaveShaper and filters. Current plugin already has
drive, stereo delay and reverb. Proposal: formalize fixed effect order first;
smooth continuous parameters, bypass genuinely unused DSP, keep memory
preallocated, and report any nonzero latency. Replace the delay implementation
only after behavior/regression comparison.

Sources: `/root/JUCE/modules/juce_dsp` local headers; current
`PluginProcessor.cpp`. No measured CPU figures or external implementation code
are claimed.

## Agent 14 — Presets

Current factory presets are formula-generated from name/genre/family/role/
variation metadata and are selected by array index. There is no versioned
user-preset format, favorites or import/export. Proposal: stable preset IDs,
versioned schema/migrations, allow-listed parameter IDs and strict file-size/
range validation; keep user metadata separate from factory assets; never parse
files on the audio thread. Do not replace APVTS state in a way that invalidates
attachments.

Sources: local `FactoryPresets.{h,cpp}`, `PluginProcessor.cpp`,
`PluginEditor.cpp`, and bundled VST3 SDK headers; [JUCE APVTS tutorial](https://juce.com/tutorials/tutorial_audio_processor_value_tree_state/).
No current online standards/security pages were fetched by the agent.

## Agent 15 — DSP & Performance

JUCE local sources support per-block smoothing/oversampling/latency APIs; the
agent did not live-fetch its research bibliography. Proposal: no allocation,
blocking, file access or logging on the audio callback; preallocate in
`prepareToPlay`; benchmark voice/engine/FX budgets before fixing caps; measure
latency and use tests for sample/block-size variation. Inspect all host callbacks
and synth internals for lock behavior before claiming realtime safety.

Sources: local JUCE `SmoothedValue`, `Oversampling`, `AudioProcessor` headers.
The agent's industry references (Bencina, Doumler, RtSanitizer, DAFx) need
verification; no performance measurement has been done.

## Agent 16 — QA & Build

The Windows x64 GitHub Actions build and CTest passed for run `48143932682`.
The uploaded bundle contained a PE32+ x86-64 VST3. Linux audio/UI tests also
passed locally. Neither CI nor these tests confirm Bitwig loading. Proposal:
keep Windows build+CTest as a gate, add pluginval and parameter/state fixture
tests, run debug/sanitizer builds where available, and maintain a manual
Bitwig smoke-test checklist.

Sources: [pluginval command-line docs](https://github.com/Tracktion/pluginval/blob/master/docs/Command%20line%20options.md)
(fetched 2026-12-08: recommends strictness >=5); local
`CMakeLists.txt`, `Tests/SynthTests.cpp`, JUCE CMake docs, and GitHub Actions
run/artifact. Steinberg validator setup was not verified.

## Research limitations

- External search results were gathered on 2026-12-08; direct page fetches for
  most vendor/JUCE/W3C sites failed due DNS restrictions in this environment.
- Only the pluginval command-line documentation was directly fetched among the
  external documents above. Search-index snippets are cited as such.
- The literature lists under Agents 06–15 contain unverified titles/claims.
- None of the agents audited commercial products hands-on or tested CORE//SYNTH
  in Bitwig.
- No copyrighted source code, assets or commercial presets were copied.
