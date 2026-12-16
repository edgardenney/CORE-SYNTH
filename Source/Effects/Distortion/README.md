# Standalone distortion DSP

Header-only C++17; include `DistortionEffects.h`. All types are in
`coresynth::effects::distortion`. These processors are not integrated into the
plugin or effects rack. The names describe the sound-shaping approach, not
accurate circuit, tube, or tape emulations.

Each class (`TubeDrive`, `TapeSaturation`, `AnalogDistortion`, `BitCrusher`,
`Wavefolder`) has a corresponding `*Parameters` struct and exposes:

```cpp
bool prepare(double sampleRate) noexcept;
bool setParameters(const EffectParameters&) noexcept;
EffectParameters getParameters() const noexcept;
bool isPrepared() const noexcept;
void reset() noexcept;
bool processSample(float& left, float& right) noexcept;
bool process(float* left, float* right, std::size_t count) noexcept;
```

`setParameters` returns false for invalid values and preserves the entire
previous configuration. It may be called before prepare. `prepare` accepts
finite sample rates from 8000 through 384000 Hz; failure leaves the existing
instance unchanged, while success retains parameters and resets histories.
Processing before prepare, aliased sample references, null nonempty buffers,
or overlapping stereo buffers returns false without modifying state or audio.
An empty block is allowed after prepare. The caller must supply valid arrays
containing `count` samples each.

Parameters use inclusive ranges; all floating-point values must be finite.
`mix` is the linear dry/wet blend, 0–1, and defaults to 1.

| Class | Algorithm | Other parameters |
|---|---|---|
| TubeDrive | Biased tanh, subtracting its zero-input offset | `drive` 1–20 (linear); `bias` −0.75–0.75 |
| TapeSaturation | Tanh with a 180 Hz one-pole low-frequency memory contribution | `drive` 1–12; `warmth` 0–1 |
| AnalogDistortion | Symmetric hard clipping followed by a one-pole low-pass | `drive` 1–30; `toneHz` 100–3500 Hz |
| BitCrusher | Midtread rounding and stereo sample-and-hold | `bits` 2–16; `holdSamples` 1–64 |
| Wavefolder | Periodic triangle reflection of the driven signal | `drive` 1–20 |

BitCrusher clips its wet input to ±1 before quantization. Its symmetric
quantizer has `2^bits - 1` levels including zero and both endpoints, with
spacing `1 / (2^(bits-1) - 1)`. It captures both channels
on the first sample after reset and every `holdSamples` samples thereafter.
Each channel has its own held value, but shares the capture clock. Changes to
bits or hold length do not reset the clock or previously captured values; they
take effect on the next capture. `mix` takes effect immediately.

## Real-time behavior and limitations

- Processing, prepare, reset, and parameter changes allocate no memory, take
  no locks, and perform no I/O. Calls must be serialized by the owner; these
  classes do not provide concurrent parameter transport.
- Parameters are not smoothed. Automation may click, and host-side smoothing
  or crossfading is needed. Reset clears histories and the crusher clock.
- No oversampling or anti-aliasing is provided. Nonlinear harmonics and
  sample-rate reduction can alias, even at moderate settings. The analog
  tone filter is not an anti-aliasing filter.
- Non-finite input is replaced by zero. Finite input is not clamped on the
  dry path: mix zero preserves every finite float, including values above
  ±1. The effects still shape or clip their wet signals according to their
  algorithms (the hard clipper and crusher explicitly clip to ±1). The final
  blend is bounded to the finite float range, not ±1. Wet state continues
  to advance at zero mix. No loudness compensation is applied.
- Very large finite signals are processed in double precision to avoid
  overflow. At such levels, wavefolder phase resolution is limited by
  floating-point precision and tape's low-frequency state may take time to
  decay; reset clears that history.

Run the isolated tests from the repository root:

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic Tests/DistortionEffectsTests.cpp -o build/distortion-effects-tests
./build/distortion-effects-tests
```
