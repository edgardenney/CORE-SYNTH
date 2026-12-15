# CORE//SYNTH Implementation Report

Inventory of code actually present in the inspected working project:

Filter integration verification: Linux standalone and CTest were built against
the local JUCE tree. Rack response, plugin rendering, automation, state
migration and headless GUI controls are covered by tests. This is not a DAW
compatibility or hardware-audio test.

- JUCE/C++ polyphonic instrument with 16 voices and four oscillator slots.
- Oscillator choices currently include Analog, Harmonic, Texture A and
  Texture B. Analog has sine, saw, square and triangle; saw/square use PolyBLEP.
- Three oscillator modules are presented on OSC, with a dedicated SUB generator
  and a SAMPLER (which replaced the former white NOISE generator; its level keeps
  the `noise_level` parameter ID). The sampler plays a WAV from sample slot 4 with
  root note, tune, start, pan and loop controls. SUB supports sine/square and one
  or two octaves below the played note; both levels are modulation destinations.
  OSC 4 remains active and editable on MIX for compatibility with existing projects.
- Harmonic is a fixed small additive sum. Texture A/B are experimental formulas,
  not general spectral, wavetable, sample or granular engines.
- OSC 1-3 can opt into a two-frame built-in wavetable engine, with a
  position control and antialiased tables shared by sound rendering and its
  model preview. The preview uses a fixed reference pitch, not a live scope.
  Custom table import and wavetable-position modulation remain future work.
- OSC 1-3 can load mono or stereo WAV samples (up to 3 MiB each), with
  one-shot or loop playback, pitch tracking from MIDI 60, and scan position
  controllable through the modulation matrix. WAV data is embedded in host
  state; decoding on restore runs on a worker. State callbacks still use JUCE
  locking/allocation and are not realtime-safe. The restore queue preallocates
  three 16 MiB buffers per instance, retained until destruction, to avoid
  allocating or freeing those buffers in the state callback. Physical memory
  use depends on the operating system. The raw WAV copy is released after
  decoding; the embedded encoding and decoded audio remain available for
  portable saves and playback.
- OSC 1-3 can use a bounded granular sample engine with Hann windows and
  duration, density, start and pitch controls. Cubic interpolation is not
  band-limited and can alias on upward transposition. A worst-case 16-voice,
  three-oscillator benchmark exceeded the real-time budget; see the README.
- Two serial state-variable filters; ADSR and one LFO.
- Per-oscillator level/detune/pan, master output, glide, transpose and pitch
  bend; drive, delay and JUCE reverb.
- The user requested an effects rack with 50 distinct effect types and up to
  eight simultaneous active modules. The original drive/delay/reverb remain
  fixed effects. A separate rack after them now supports eight ordered slots,
  with saturator, stereo delay, gain utility, DC offset remover and four
  second-order low-pass, high-pass, band-pass and notch filters, a three-band
  parametric EQ and a five-band fixed-frequency graphic EQ; it starts
  bypassed for compatibility.
  Rack parameters and order are saved with host state. The remaining effect
  catalog, oversampling and rack-specific presets are not implemented.
- DSP cores exist for six EQ/filter types and six dynamics types.
  All six EQ/filter types are connected to the rack; dynamics remain
  standalone. Parametric bands have frequency, Q and gain controls; graphic
  bands have fixed 100, 250, 500, 1000 and 2000 Hz centres with adjustable gains.
  Rack filter and EQ controls use 20 ms smoothing, while type/order
  changes fade through bypass. Rapid resonant automation can still produce
  transients. Filters and EQ support 8–384 kHz; variable frequency is limited to 0.49 times the
  sample rate, and selecting a filter or EQ below 8 kHz bypasses the rack with an
  error indicator. The dynamics cores include a
  sample-peak limiter (not true-peak) and a non-oversampled clipper.
- Rack EQ timing (Linux release build, AMD EPYC 9V74, two available logical
  CPUs, 48 kHz, stereo, 256 samples/block, 5.333 ms/block budget): the
  `CORESynthTests --rack-eq-benchmark` harness times only
  `EffectsRackIntegration::process`, not host parameter writes or the rest of
  the synth. Eight enabled EQs run serially at full mix; 100 warmup and 600
  measured blocks use a nonzero stereo signal. Static settings use −2 dB per
  band. Automation alternates each block between ±2 dB on every band and, for
  all parametric bands, 0.8/1.2 Q and 0.8/1.2 times their default frequencies.
  Thus 40 graphic or 72 parametric parameters retarget their 20 ms ramps every
  5.333 ms.
  In a lightly loaded alternating before/after run, mean/p95 milliseconds per
  block were: parametric static 0.208/0.243 → 0.046/0.046; parametric automated
  0.422/0.471 → 0.372/0.401; graphic static 0.226/0.244 → 0.067/0.068;
  graphic automated 0.561/0.600 → 0.425/0.462. An earlier loaded baseline
  reached 8.56 ms and 12.60 ms maximum blocks for automated parametric and
  graphic EQ respectively; scheduler contention makes these wall-clock results
  unsuitable as a real-time guarantee. This is not a full synth, Windows, DAW,
  low-buffer, or multi-instance benchmark.
  Settled enabled racks configure once per block; active ramps and switches
  still run per sample. EQ caches sine/cosine only while frequency and sample
  rate are unchanged; coefficients still update per sample with no
  interpolation approximation. Block/sample equivalence, automation, bypass,
  delay tails and coefficient-cache invalidation are covered by tests. No
  separate pre-EQ legacy-FX CPU baseline was measured; their settled path
  benefits from the same optimization, while automated legacy slots still
  incur EQ bookkeeping.
- Analog pulse width is now a host parameter with an OSC-page control and a
  shared waveform implementation.
- Eight assignable modulation routes support LFO, envelope and velocity
  sources. Continuous targets cover all oscillator level/tune/pan/pulse-width
  parameters, filter cutoff/resonance, master and drive/delay/reverb controls.
  The original fixed modulation parameters remain for state/preset compatibility.
  Each route can additionally target SUB or NOISE level with the same source
  and depth. Its separate selector preserves the legacy destination choices
  and their normalized host automation.
- The user clarified that mapping means internal modulation assignment. The
  reference additionally requests an assignable macro bank, multiple
  LFO/envelope sources, custom path/MSEG shapes and performance sources. The
  current implementation has one LFO, one ADSR, velocity, eight macros and
  eight routes. A selected macro overrides that route's legacy source and may
  control multiple destinations via multiple routes. Multiple LFOs/envelopes
  and MSEG remain future work. External MIDI Learn was a misinterpretation and
  is not in the confirmed scope.
- OSC, MIX, FX, MATRIX, GLOBAL and PRESETS UI pages; the factory catalog
  defines 200 named/genre-tagged presets and generates parameters
  algorithmically from metadata.
- The rack's remaining effects and rack presets are future work.
- APVTS state save/restore and a Windows x64 VST3 build workflow.

Not implemented: five independently selectable complete engines, user
wavetable loading, FM/PM/AM routing, spectral FFT processing,
8 LFOs/envelopes, MSEG, step sequencer, random/S&H sources, aftertouch,
drag-and-drop matrix, modulation of discrete engine/waveform/filter choices or
envelope timing, favorites/user preset management, preset library migration,
50-effect catalog, resizable responsive GUI and complete VST3 validation.

Known validation: Linux core tests and GUI tests passed in the inspected
working project, including PWM state compatibility and assignable modulation
tests. Windows x64 VST3 and configured audio tests passed for the modulation
commit in GitHub Actions run 48275388041. The host was not launched in Bitwig, and no
performance/CPU profiling claim is made here. Public `main` contains a
different, older starter project; development work is isolated on
`copilot/windows-test-20261208`.
