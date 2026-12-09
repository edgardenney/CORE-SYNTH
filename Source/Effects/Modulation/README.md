# Standalone modulation DSP

Header-only C++17, with no JUCE or other dependencies. Include
`ModulationEffects.h`; types live in `coresynth::effects::modulation`.
These are DSP foundations, **not plugin/rack-integrated catalog entries**.

Each of `Chorus`, `Flanger`, `Phaser`, `Tremolo`, `Vibrato`, and
`RingModulator` exposes:

```cpp
bool prepare(double sampleRate) noexcept;
bool setParameters(EffectParameters) noexcept; // e.g. ChorusParameters
EffectParameters getParameters() const noexcept;
bool isPrepared() const noexcept;
void reset() noexcept;
bool processSample(float& left, float& right) noexcept;
bool process(float* left, float* right, std::size_t count) noexcept;
```

Prepare first, then configure. Rates must be finite and in [8000, 384000] Hz.
Invalid parameters, invalid rates, allocation failure, unprepared processing,
and overlapping/null nonempty buffers return `false`, leaving the previous
configuration, state and audio unchanged. Empty buffers are valid only after
prepare. Both buffers must actually contain the requested number of floats.
Reset is safe before preparation. Successful prepare/reset clears tails and
restarts LFO/carrier phase at zero; parameters are retained. Re-preparing at a
lower rate fails if retained phaser/ring frequencies exceed that rate's limit.
Parameters are applied atomically as a whole on the owning thread, **not**
through synchronization for concurrent access.

## Algorithms and accepted parameters

`stereoPhase` is always [0, 1] cycles of right-channel LFO/carrier offset.
Each channel has independent signal history: no crossfeed or mono summing.

| Effect | DSP | Parameters and inclusive ranges |
|---|---|---|
| Chorus | Two quarter-cycle-spaced fractional-delay voices, averaged and mixed with dry | `rateHz` .05–10; `baseDelayMs` 5–35; `depthMs` 0–15; base−depth ≥1 ms; `mix` 0–1 |
| Flanger | One short swept comb delay with signed feedback | `rateHz` .01–10; `baseDelayMs` .1–10; `depthMs` 0–9; base−depth ≥.05 ms; `feedback` −.95–.95; `mix` 0–1 |
| Phaser | Six first-order all-passes with logarithmic sweep and signed feedback; dry/wet cancellation creates three notches | `rateHz` .05–10; `minimumHz` and `maximumHz` 20–.45×sampleRate, min strictly less than max; `depth` 0–1 (log sweep fraction); `feedback` −.9–.9; `mix` 0–1 |
| Tremolo | Unipolar sine gain modulation, no delay | `rateHz` .05–20; `depth` 0–1 |
| Vibrato | Fully wet swept fractional delay, no dry path | `rateHz` .05–12; `baseDelayMs` 1–30; `depthMs` 0–10; base−depth ≥.1 ms |
| RingModulator | Bipolar sine multiplication; depth blends dry and multiplied audio | `carrierHz` 1–min(10000, .45×sampleRate); `depth` 0–1 |

All numeric fields reject NaN/infinity. Defaults are in the parameter structs.
Depth zero stops the excursion, not the underlying delay/phaser filtering;
tremolo/ring depth zero is unity. Chorus/flanger/phaser at mix zero and
tremolo/ring at depth zero preserve every finite dry float, including values
above ±32, ±`FLT_MAX` and signed zero. Wet histories and oscillator phase keep
advancing at neutral settings; selecting a wet mix does not restart the effect.

## Real-time contract and limitations

- Only delay preparation allocates; allocation failure preserves the previous
  prepared instance. No allocation, locks, I/O or hidden workers in processing,
  configuration or reset. Serialize all methods externally; there is no
  thread-safe host parameter transport. Delay effects are noncopyable and
  nonmovable to avoid implicit buffer allocations and invalid moved-from DSP
  state; construct them in their final owning location.
- Parameters update immediately without smoothing. Phase and histories survive
  changes; delay jumps, stereo phase jumps and coefficient changes can click.
  Ramp/crossfade outside these classes for automated use.
- Linear delay interpolation rolls off high frequencies; delays are at least
  one sample, so flanger settings below one sample clamp to one sample at low
  rates. Chorus/vibrato incur their time-varying delay (including startup
  silence); no host latency compensation or true through-zero flanging.
- No oversampling or anti-aliasing. Ring sidebands above Nyquist fold back;
  extreme delay modulation can reverse read direction and alias. The carrier
  limit alone cannot prevent aliasing of high-frequency source material.
- LFOs are free-running sine waves; no tempo sync, waveform selection, carrier
  input, selectable phaser stage count, or analog circuit emulation.
- Non-finite input becomes zero. Delayed wet input, internal feedback/all-pass
  states and fully wet chorus/flanger/phaser/vibrato signals clamp at ±32;
  this intentionally distorts overloads in those paths. The dry path and
  tremolo/ring amplitude modulation retain the full finite float range.
  Final stereo output saturates only at ±`FLT_MAX`. Mixing uses weighted
  dry/wet terms with exact endpoints, avoiding cancellation of a large dry
  signal at mix one. Feedback at normal levels can still raise level
  substantially; there is no loudness compensation.
- Floating point math is used per sample, including phaser transcendental
  functions; this is correctness-oriented DSP, not a SIMD-optimized engine.

Run the isolated tests from the repository root without changing CMake:

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic Tests/ModulationEffectsTests.cpp -o build/modulation-effects-tests
./build/modulation-effects-tests
```
