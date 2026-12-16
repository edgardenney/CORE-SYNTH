#include "SpectralCore.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace core::spectral
{
namespace
{
constexpr float pi = 3.14159265358979323846f;
constexpr float maxMagnitude = 1.0e6f;

bool finite(float value) noexcept
{
    return std::isfinite(value);
}
}

bool Processor::setParameters(const Parameters& parameters) noexcept
{
    if (!finite(parameters.blur) || !finite(parameters.shiftSemitones)
        || !finite(parameters.mix))
        return false;

    currentParameters.freeze = parameters.freeze;
    currentParameters.blur = std::clamp(parameters.blur, 0.0f, 1.0f);
    currentParameters.shiftSemitones = std::clamp(parameters.shiftSemitones, -24.0f, 24.0f);
    currentParameters.mix = std::clamp(parameters.mix, 0.0f, 1.0f);
    return true;
}

void Processor::transform(Spectrum& data, bool inverse) noexcept
{
    // In-place radix-2 Cooley-Tukey FFT. The fixed 1024-point size is known
    // at compile time; all scratch storage belongs to the Processor instance.
    for (std::size_t i = 1, j = 0; i < fftSize; ++i)
    {
        std::size_t bit = fftSize >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[i], data[j]);
    }

    for (std::size_t length = 2; length <= fftSize; length <<= 1)
    {
        const auto angle = (inverse ? 2.0f : -2.0f) * pi / static_cast<float>(length);
        const std::complex<float> root(std::cos(angle), std::sin(angle));
        for (std::size_t start = 0; start < fftSize; start += length)
        {
            std::complex<float> twiddle(1.0f, 0.0f);
            const auto half = length >> 1;
            for (std::size_t offset = 0; offset < half; ++offset)
            {
                const auto even = data[start + offset];
                const auto odd = data[start + offset + half] * twiddle;
                data[start + offset] = even + odd;
                data[start + offset + half] = even - odd;
                twiddle *= root;
            }
        }
    }

    if (inverse)
    {
        constexpr auto scale = 1.0f / static_cast<float>(fftSize);
        for (auto& value : data)
            value *= scale;
    }
}

float Processor::interpolate(const Magnitudes& values, float position) noexcept
{
    if (!finite(position) || position < 0.0f || position > static_cast<float>(binCount - 1))
        return 0.0f;
    const auto first = static_cast<std::size_t>(position);
    const auto second = std::min(first + 1, binCount - 1);
    const auto fraction = position - static_cast<float>(first);
    return values[first] + fraction * (values[second] - values[first]);
}

std::complex<float> Processor::interpolate(const Spectrum& values, float position) noexcept
{
    if (!finite(position) || position < 0.0f || position > static_cast<float>(binCount - 1))
        return {};
    const auto first = static_cast<std::size_t>(position);
    const auto second = std::min(first + 1, binCount - 1);
    const auto fraction = position - static_cast<float>(first);
    return values[first] + fraction * (values[second] - values[first]);
}

void Processor::processFrame(const float* input, float* output) noexcept
{
    if (input == nullptr || output == nullptr)
        return;

    for (std::size_t i = 0; i < fftSize; ++i)
    {
        const auto sample = finite(input[i]) ? std::clamp(input[i], -maxMagnitude, maxMagnitude) : 0.0f;
        dryFrame[i] = sample;
        spectrum[i] = { sample, 0.0f };
    }

    if (currentParameters.mix <= 0.0f)
    {
        std::copy(dryFrame.begin(), dryFrame.end(), output);
        return;
    }

    transform(spectrum, false);
    sourceSpectrum = spectrum;

    for (std::size_t bin = 0; bin < binCount; ++bin)
        magnitudes[bin] = std::abs(sourceSpectrum[bin]);

    if (currentParameters.freeze && !previousFreeze)
    {
        frozenMagnitudes = magnitudes;
        frozenValid = true;
    }
    previousFreeze = currentParameters.freeze;

    const auto& sourceMagnitudes = currentParameters.freeze && frozenValid
        ? frozenMagnitudes : magnitudes;

    for (std::size_t bin = 0; bin < binCount; ++bin)
    {
        const auto left = sourceMagnitudes[bin == 0 ? 0 : bin - 1];
        const auto centre = sourceMagnitudes[bin];
        const auto right = sourceMagnitudes[std::min(bin + 1, binCount - 1)];
        const auto average = (left + centre + right) / 3.0f;
        blurredMagnitudes[bin] = centre + currentParameters.blur * (average - centre);
    }

    const auto ratio = std::pow(2.0f, currentParameters.shiftSemitones / 12.0f);
    for (std::size_t bin = 0; bin < binCount; ++bin)
    {
        const auto sourcePosition = static_cast<float>(bin) / ratio;
        const auto phaseSource = interpolate(sourceSpectrum, sourcePosition);
        const auto targetMagnitude = interpolate(blurredMagnitudes, sourcePosition);

        if (bin == 0 || bin == fftSize / 2)
            spectrum[bin] = { targetMagnitude * (phaseSource.real() < 0.0f ? -1.0f : 1.0f), 0.0f };
        else
        {
            const auto phase = std::arg(phaseSource);
            spectrum[bin] = std::polar(targetMagnitude, phase);
            spectrum[fftSize - bin] = std::conj(spectrum[bin]);
        }
    }

    transform(spectrum, true);
    for (std::size_t i = 0; i < fftSize; ++i)
    {
        const auto wet = finite(spectrum[i].real()) ? spectrum[i].real() : 0.0f;
        output[i] = dryFrame[i] + currentParameters.mix * (wet - dryFrame[i]);
    }
}

void Processor::reset() noexcept
{
    spectrum.fill({});
    sourceSpectrum.fill({});
    dryFrame.fill(0.0f);
    magnitudes.fill(0.0f);
    frozenMagnitudes.fill(0.0f);
    blurredMagnitudes.fill(0.0f);
    previousFreeze = false;
    frozenValid = false;
}

StreamingProcessor::StreamingProcessor() noexcept
{
    for (std::size_t i = 0; i < fftSize; ++i)
    {
        const auto hann = 0.5f - 0.5f * std::cos(2.0f * pi
            * static_cast<float>(i) / static_cast<float>(fftSize));
        window[i] = std::sqrt(std::max(0.0f, hann));
    }
}

bool StreamingProcessor::setParameters(const Processor::Parameters& parameters) noexcept
{
    const auto left = channelProcessors[0].setParameters(parameters);
    const auto right = channelProcessors[1].setParameters(parameters);
    return left && right;
}

void StreamingProcessor::processFrame() noexcept
{
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        for (std::size_t i = 0; i < fftSize; ++i)
        {
            const auto historyIndex = static_cast<std::size_t>(
                (samplesSeen - fftSize + i) % fftSize);
            frameInput[channel][i] = inputHistory[channel][historyIndex] * window[i];
        }
        channelProcessors[channel].processFrame(frameInput[channel].data(),
                                                frameOutput[channel].data());
    }

    // The completed frame is scheduled one sample after its final input
    // sample, yielding a fixed fftSize-sample streaming latency.
    const auto outputStart = static_cast<std::size_t>(samplesSeen % ringSize);
    for (std::size_t i = 0; i < fftSize; ++i)
    {
        const auto slot = (outputStart + i) % ringSize;
        const auto weight = window[i] * window[i];
        outputWeights[slot] += weight;
        for (std::size_t channel = 0; channel < 2; ++channel)
            outputAccumulation[channel][slot] += frameOutput[channel][i] * window[i];
    }
}

void StreamingProcessor::processBlock(const float* inputLeft, const float* inputRight,
                                      float* outputLeft, float* outputRight,
                                      std::size_t numSamples) noexcept
{
    for (std::size_t i = 0; i < numSamples; ++i)
    {
        const auto leftInput = inputLeft != nullptr ? inputLeft[i] : 0.0f;
        const auto rightInput = inputRight != nullptr ? inputRight[i] : leftInput;
        const auto readSlot = static_cast<std::size_t>(samplesSeen % ringSize);
        const auto weight = outputWeights[readSlot];
        const auto left = weight > 1.0e-12f ? outputAccumulation[0][readSlot] / weight : 0.0f;
        const auto right = weight > 1.0e-12f ? outputAccumulation[1][readSlot] / weight : 0.0f;
        if (outputLeft != nullptr)
            outputLeft[i] = std::isfinite(left) ? left : 0.0f;
        if (outputRight != nullptr)
            outputRight[i] = std::isfinite(right) ? right : 0.0f;
        outputAccumulation[0][readSlot] = 0.0f;
        outputAccumulation[1][readSlot] = 0.0f;
        outputWeights[readSlot] = 0.0f;
        const auto writeSlot = static_cast<std::size_t>(samplesSeen % fftSize);
        inputHistory[0][writeSlot] = leftInput;
        inputHistory[1][writeSlot] = rightInput;
        ++samplesSeen;

        if (samplesSeen >= fftSize
            && ((samplesSeen - fftSize) % hopSize) == 0)
            processFrame();
    }
}

void StreamingProcessor::reset() noexcept
{
    for (auto& channel : inputHistory)
        channel.fill(0.0f);
    for (auto& channel : frameInput)
        channel.fill(0.0f);
    for (auto& channel : frameOutput)
        channel.fill(0.0f);
    for (auto& channel : outputAccumulation)
        channel.fill(0.0f);
    outputWeights.fill(0.0f);
    samplesSeen = 0;
    for (auto& processor : channelProcessors)
        processor.reset();
}
}
