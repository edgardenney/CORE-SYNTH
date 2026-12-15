#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace core::modulation
{
// Fixed-capacity multi-segment envelope for audio-rate modulation.
//
// The caller owns thread synchronization: configure the shape and trigger it
// from the same thread that calls process(), or publish an immutable copy
// before audio processing. No allocation, locks, or dynamic dispatch occur in
// process(). Positions are normalized [0, 1]; values are bipolar [-1, 1].
class Mseg final
{
public:
    static constexpr std::size_t maxPoints = 16;
    static constexpr double minDurationSeconds = 0.001;
    static constexpr double maxDurationSeconds = 60.0;

    enum class Curve
    {
        linear,
        smooth
    };

    struct Point
    {
        double position = 0.0;
        double value = 0.0;
        Curve curveToNext = Curve::linear;
    };

    enum class ShapeStatus
    {
        valid,
        invalidCount,
        invalidPoint,
        invalidOrder,
        invalidEndpoints
    };

    bool prepare(double sampleRate) noexcept
    {
        if (!std::isfinite(sampleRate) || sampleRate < 8000.0 || sampleRate > 384000.0)
        {
            prepared = false;
            return false;
        }
        rate = sampleRate;
        prepared = true;
        return true;
    }

    bool setDuration(double seconds) noexcept
    {
        if (!std::isfinite(seconds))
            return false;
        duration = seconds < minDurationSeconds ? minDurationSeconds
                 : seconds > maxDurationSeconds ? maxDurationSeconds : seconds;
        return true;
    }

    bool setLooping(bool shouldLoop) noexcept
    {
        looping = shouldLoop;
        return true;
    }

    // Sustain-loop between two existing control points while the note gate is
    // held. noteOff() releases the loop and lets the envelope reach its end.
    bool setSustainLoop(std::size_t startPoint, std::size_t endPoint) noexcept
    {
        if (startPoint >= pointCount || endPoint >= pointCount
            || startPoint >= endPoint)
            return false;
        sustainStart = points[startPoint].position;
        sustainEnd = points[endPoint].position;
        sustainLoopEnabled = true;
        return true;
    }

    void clearSustainLoop() noexcept
    {
        sustainLoopEnabled = false;
    }

    void noteOff() noexcept
    {
        gateHeld = false;
    }

    bool isGateHeld() const noexcept { return gateHeld; }

    ShapeStatus setShape(const Point* newPoints, std::size_t count) noexcept
    {
        if (newPoints == nullptr || count < 2 || count > maxPoints)
            return ShapeStatus::invalidCount;

        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& point = newPoints[i];
            if (!std::isfinite(point.position) || !std::isfinite(point.value)
                || point.position < 0.0 || point.position > 1.0
                || point.value < -1.0 || point.value > 1.0)
                return ShapeStatus::invalidPoint;
            if (i > 0 && point.position <= newPoints[i - 1].position)
                return ShapeStatus::invalidOrder;
        }

        if (newPoints[0].position != 0.0 || newPoints[count - 1].position != 1.0)
            return ShapeStatus::invalidEndpoints;

        for (std::size_t i = 0; i < count; ++i)
            points[i] = newPoints[i];
        pointCount = count;
        phase = 0.0;
        active = false;
        gateHeld = false;
        // A sustain loop refers to point indices in the previous shape.
        // Clear it when replacing the shape so stale positions cannot wrap
        // the new envelope unexpectedly.
        clearSustainLoop();
        return ShapeStatus::valid;
    }

    void trigger() noexcept
    {
        phase = 0.0;
        gateHeld = true;
        active = prepared && pointCount >= 2;
    }

    void stop() noexcept
    {
        active = false;
        gateHeld = false;
        phase = 0.0;
    }

    bool isActive() const noexcept { return active; }
    double getPhase() const noexcept { return phase; }
    std::size_t getPointCount() const noexcept { return pointCount; }

    double process() noexcept
    {
        if (!active || !prepared || pointCount < 2)
            return pointCount == 0 ? 0.0 : points[pointCount - 1].value;

        const auto output = evaluate(phase);
        phase += 1.0 / (duration * rate);
        if (sustainLoopEnabled && gateHeld && phase >= sustainEnd)
        {
            const auto loopLength = sustainEnd - sustainStart;
            // Wrap even when a large processing step crosses the loop more
            // than once (e.g. low sample rates or very short MSEG durations).
            phase = sustainStart + std::fmod(phase - sustainStart, loopLength);
        }
        else if (phase >= 1.0)
        {
            if (looping)
                phase -= std::floor(phase);
            else
            {
                phase = 1.0;
                active = false;
                gateHeld = false;
            }
        }
        return output;
    }

private:
    double evaluate(double normalizedPosition) const noexcept
    {
        for (std::size_t i = 0; i + 1 < pointCount; ++i)
        {
            const auto& a = points[i];
            const auto& b = points[i + 1];
            if (normalizedPosition > b.position)
                continue;

            auto t = (normalizedPosition - a.position) / (b.position - a.position);
            t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
            if (a.curveToNext == Curve::smooth)
                t = t * t * (3.0 - 2.0 * t);
            return a.value + t * (b.value - a.value);
        }
        return points[pointCount - 1].value;
    }

    std::array<Point, maxPoints> points {};
    std::size_t pointCount = 0;
    double rate = 0.0;
    double duration = 1.0;
    double phase = 0.0;
    bool prepared = false;
    double sustainStart = 0.0;
    double sustainEnd = 1.0;
    bool looping = false;
    bool sustainLoopEnabled = false;
    bool gateHeld = false;
    bool active = false;
};
}
