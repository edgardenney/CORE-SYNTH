# CORE//SYNTH Design Specification

**Status:** evolving specification. Implementation status is stated explicitly
per feature below; references are design intent, not claims about the build.

## User-provided instrument reference

The user supplied a visual reference showing a compact synth signal strip with
dedicated SUB, OSC A, OSC B, OSC C, NOISE, FILTER 1 and FILTER 2 modules. It
requests wavetable and granular engine selections; their visual areas show the
active waveform/table or grain behavior, with per-module controls below.
Preserve this as a product/UI requirement: the
modules should be independently useful, and each visible control must affect
sound or visualization truthfully. The reference is conceptual only; create
original panel geometry, typography, control art and signal graphics rather
than copying its exact interface.

The user confirmed three main oscillator modules plus separate sub and noise.
Keep the existing fourth oscillator and its parameter semantics for older
projects; expose its controls in MIX as a legacy oscillator. A built-in
two-frame wavetable, WAV sample playback and a bounded granular sample engine
are implemented; the engine's exact control scope is recorded below.
The user also requested filter panels the same size as the OSC panels, freeing
room for useful functions. The current compact layout places the existing
ADSR and LFO controls beside the filters.
The later OSC display reference shows stacked wavetable frames, sampled-audio
waveforms and noise visualization. Implement original graphics driven by the
actual table/sample/noise data and selected position. The wavetable view uses
the same table bank as the audio engine at a fixed reference pitch; the sample
display uses the loaded WAV data and marks the scan offset, not a live playhead.
The current build draws the loaded sample waveform and marks the selected start
position in sample and granular modes. This is a parameter marker, not a live
grain playhead or grain-cloud visualization.

## Latest user OSC and granular references

These are long-term functional requirements, not a request to reproduce the
referenced commercial interface or artwork. Keep CORE//SYNTH's own visual
language, and do not display controls or modes until they have real behavior.

### Requested OSC direction

The latest OSC reference calls for three independent OSC A–C modules with
Wavetable, Multisample, Sample, Granular and Spectral modes; actual waveform
and position views; unison and detune; two independent warp stages; pan and
level; per-oscillator routing to filter 1 or 2; and pitch/modulation controls.
The same reference includes clip/arp elements, which are also aspirational.

**Implemented now:** the three main oscillator lanes have a built-in
two-frame wavetable mode, regular WAV sample playback and a separate granular
enable inside sample mode. Each has level, pan, detune and existing pitch and
modulation behavior. The editor displays the actual loaded sample waveform and
marks the selected sample/grain start position. The existing filters remain
serial; there is no per-oscillator filter routing.

**Not implemented:** Multisample and Spectral engines, oscillator unison,
dual warp stages, per-oscillator filter routing, clip launching and
arpeggiation. Do not present these as present or emulate them with decorative
controls.

### Requested granular direction

The additional user reference describes a WAV waveform view and possible
Classic/Cloud/Pitch modes; transport position, direction and speed; grain size,
density/period and selectable window controls; variation/jitter/position/pitch,
reverse, skip and duration; and voice count, spread, detune and pan. This list
records intended future exploration only.

**Implemented now:** a genuine sample-based granular engine in OSC 1–3,
selected by the GRAIN button while SAMPLE is enabled. DUR controls new-grain
duration (2–500 ms); RATE controls launch density (0–200 grains/s); START sets
each new grain's normalized sample start; PITCH is a semitone read-rate offset
and follows MIDI pitch relative to C4. Note-on schedules an initial grain.
Grains use a fixed Hann window, sample-rate-aware interpolation, and a fixed
32-grain pool; launches are dropped at pool saturation. The existing loop
switch sets grain sample wrapping. All four grain controls are smoothed. The
window shape, direction and grain voice count are not user-selectable. Sample
memory is caller-pinned for rendering; the grain engine retains no sample
ownership.

**Not implemented:** Classic/Cloud/Pitch mode selection; independent
transport direction/speed controls; selectable window or window shaping;
jitter, reverse, skip, duration variation, per-grain voice count, spread or
per-grain detune/pan. Do not add placeholder controls for these.

For terminology only, the research consulted the
[SuperCollider GrainBuf help page](https://github.com/supercollider/supercollider/blob/develop/HelpSource/Classes/GrainBuf.schelp):
position is a new grain's start, duration is its length, rate is sample read
speed, and windowing plus a grain limit matter. This reference is not a
commercial comparison and does not imply code reuse.

## Oscillator research and proposed controls

The [Surge XT technical reference](https://github.com/surge-synthesizer/surge-synthesizer.github.io/blob/master/src/content/manual_xt/12-technical-reference.mdx)
documents distinct analog-style, wavetable and FM oscillator algorithms:
analog-style controls include waveform, pulse width, sync and unison; wavetable
Morph scans between frames; FM uses modulator amounts and ratios. Its Nimbus
is a granular **effect**, not evidence of a granular oscillator. This single
source is not a survey of 2026 trends or other manufacturers.

The current granular engine implements position/start, size/duration,
density/launch rate and pitch/read-rate offset, with smoothing and an existing
sample-position modulation route. Position and pitch randomness, stereo
spread and added modulation destinations remain proposals, not present
behavior. The ordinary sample player still scans one playback stream; only the
explicit GRAIN mode schedules grains. Future parameter additions must retain
stable host IDs and old-project migration.

## User-provided modulation reference

The user clarified that their mapping/modulation example means an internal
modulation system, not external MIDI Learn. Use it as a functional reference
for an assignable macro bank, multiple envelope/LFO sources, custom path/MSEG
shapes, performance sources such as velocity/note, and visible source-to-
destination assignments. Macro controls should be able to affect one or more
destinations; routes need editable depth and clear assignment feedback.
Implement an original, readable layout and behavior rather than copying the
reference's exact graphics or arrangement.

The current build has one LFO, one ADSR envelope, velocity, eight assignable
routes and eight macros. Multiple LFOs/envelopes and custom MSEG remain future
work; do not imply they are already present.
The user's later references also depict an on-screen keyboard, clip/arp,
transpose, scale, swing, and portamento controls. These are references for
future functional design, not claims that a sequencer, arpeggiator, scale
quantizer or on-screen keyboard has been implemented.

Two later synth references suggest multiple visible oscillator/wavetable
visualizations and modulation curves, and clearly separated sound layers,
oscillators, modulation sources/targets, filters and envelopes. Treat these
as functional design inspiration, not a layout or identity to copy. Multiple
independent sound layers and editable modulation curves are not implemented;
the existing single envelope/LFO and matrix remain the current scope.

Another user reference suggests an analog modular hardware-rack direction:
tactile, dimensional rotary controls and clearly grouped modules and panels.
This is future visual inspiration, not a claim that the current UI implements
it. Retain CORE//SYNTH's own identity and avoid copying another manufacturer's
control artwork, branding or panel geometry.

## User-provided effects rack reference

The user wants an effects rack with a library of 50 distinct effect types and
up to eight active modules at once. Use the reference as a functional guide:
stacked effect cards with a distinct identity and controls, clear module
enable/bypass and reorder actions, rack-level input/output and mix, and rack
presets. Each active module should expose its own relevant parameters and
modulation targets where supported. The design must be original rather than a
pixel-for-pixel recreation of the reference.

The latest reference shows a scrollable effect-chain list beside vertically
stacked modules, with per-effect controls, bypass and ordering. Use it as
functional inspiration, not a claim that parallel band splitting or every
depicted control is implemented.

All 50 entries below are intended as working DSP effects, not visual
placeholders. The list is a target catalog, not a claim that every effect is
implemented. The separate legacy drive, delay and reverb remain available.

| Category | Requested effects |
| --- | --- |
| EQ & Filter | Parametric EQ; Graphic EQ; Low Pass Filter; High Pass Filter; Band Pass Filter; Notch Filter |
| Dynamics | Compressor; Multiband Compressor; Limiter; Gate; Transient Shaper; Clipper |
| Distortion & Saturation | Saturation; Tube Drive; Tape Saturation; Analog Distortion; Bit Crusher; Wavefolder |
| Modulation | Chorus; Flanger; Phaser; Tremolo; Vibrato; Ring Modulator |
| Reverb & Delay | Hall Reverb; Room Reverb; Plate Reverb; Shimmer Reverb; Stereo Delay; Ping Pong Delay |
| Spectral & Granular | Spectral Shaper; Spectral Freeze; Granular Processor; Frequency Shifter; Resonator |
| Stereo & Imaging | Stereo Widener; Mid/Side Processor; Haas Effect; Auto Panner; Stereo Enhancer |
| Creative FX | Glitch; Stutter; Reverse Delay; Frequency Modulation FX; Tape Stop |
| Enhancement | Exciter; Bass Enhancer; Harmonic Generator |
| Utility | Gain Utility; DC Offset Remover |

## Original design direction

- An opaque, dark studio instrument with a graphite chassis and restrained
  signal accents; matte surfaces carry dense information, raised depth is
  reserved for controls.
- Use one coherent lighting direction, crisp outlines and fixed panel gutters.
  Avoid blur/glass surfaces, excessive glow and noisy skeuomorphism.
- Use original geometry and iconography; do not reproduce the layout, knob
  silhouette, marks, palette or artwork of a named commercial synth.
- Every control gets stable anatomy: label, value, unit, range and host-friendly
  interaction. Numeric readouts use tabular figures and remain readable at
  normal Windows scaling.
- Visual states use at least two cues (e.g. label plus color/shape). Keyboard
  focus, reduced motion and keyboard/numeric entry are first-class.
- Make the current 1160x720 presentation the initial density reference. Add
  responsive resizing in a separate UI architecture milestone, not by stretching
  this absolute-coordinate layout without tests.
- Deliver a screenshot after each discrete visual change so the user can review
  the result and request edits before the next visual change.

## Control families

Interaction should be shared; appearance can vary by family:

| Family | Typical parameters | Visual/interaction intent |
|---|---|---|
| Analog | waveform, pulse width, drift | Centered marker, tactile arc, bounded smooth drag |
| Digital | FM index, ratio, phase | Precise ticks, typed values, explicit units |
| Spectral | harmonic levels, morph | Harmonic bars/spectrum with numeric readout |
| Wavetable | position, frame/morph | Position arc linked to frame display |
| Modulation | route amount, source depth | Bipolar center and live range indicator |
| Effects | time, feedback, wet, drive | Unit-aware controls grouped by effect |
| Master/global | output, transpose, bend | High visibility, safe value ranges |

## Interaction baseline proposal

- Double-click resets to parameter default; typed numeric entry is available.
- Host automation remains attached to the same stable parameter IDs and reports
  user gestures to the host.
- Internal modulation assignment is the confirmed mapping workflow: choose a
  source, assign one or more compatible destinations, set depth/polarity, and
  show the assignment on both the source and destination controls where useful.
- External MIDI Learn is not what the user meant by this reference and is not
  included in the confirmed scope.
- Right-click offers only actions that exist (reset, typed entry, copy/paste,
  modulation assignment).
- Do not add decorative controls or claim modulation where a destination is not
  implemented.
- Contrast values and Windows DPI behavior must be measured before calling the
  design accessible or complete.

## Pending UI decisions

- Fixed-aspect scaled editor vs. responsive page layout; minimum dimensions.
- Final color tokens, typography, focus treatment and reduced-motion behavior.
- Grain-cloud/live-playhead visualization beyond the implemented source-start
  marker, plus any future asset-selection improvements.
- Harmonic editor and spectrum update policy.
- Macro count, destination multiplicity, and whether macro values are per-preset.
- Modulation route capacity, bipolar depth behavior, and custom curve editing.
- The 50-effect catalog, effect categories and per-effect parameter sets.
- Rack slot identity/state migration and how effect-specific host automation
  parameters remain stable when changing a slot's effect type.
- Preset browser list/table, favorites, tags and current-preset modified state.
- Modulation drag/drop and live-ring interaction.

References: W3C WCAG 2.2 search result is in `RESEARCH.md`; it is guidance here,
not a claim of standards compliance.
