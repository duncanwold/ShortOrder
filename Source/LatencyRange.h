#pragma once

// 1.1.1: the latency parameter's normalised mapping, the value a host stores for automation (the AU shows it to the host as 0 .. 1).
//
// The parameter's range grew from G3 .. A4 (1.0 .. 1.1.0: 192.99 .. 424.26 Hz, skewed about their geometric middle) to E3 .. A4
// (162.27 .. 424.26 Hz). A plain skew over the new range would move every 1.1.0 automation value but the top: a lane drawn at 1.1.0's
// default would play A#3 (L 9.0 ms instead of 8.3). So from kLatencyCompatNorm (0.05) up the mapping is 1.1.0's own, bit for bit (the
// same NormalisableRange, built as 1.1.0's Params.cpp built it): a 1.1.0 lane anywhere there plays what it did, and that covers every
// 1.1.0 detent but its slowest (G3, at 0); the default keeps its normalised value (0.2998). Below 0.05 the new range E3 .. 197.53 Hz
// (1.1.0's value at 0.05), log-uniform; G3 (192.99 Hz) sits at 0.044. A 1.1.0 lane under 0.05 (the G3 end) now plays lower, down to E3
// at 0. Saved sessions store Hz
// and aren't affected. The faceplate's knob works in Hz (Latency.h) and doesn't see this mapping.

#include <cmath>
#include <juce_core/juce_core.h>
#include "DSP/DspUtils.h"

namespace gtt
{
constexpr float kLatencyCompatNorm = 0.05f;

// 1.0 .. 1.1.0's mapping: G3 .. A4, skewed about the geometric middle (286.1 Hz), exactly as their Params.cpp built it.
inline juce::NormalisableRange<float> latencyRangeV110()
{
    const float windowMin = (float) g3WindowHz(), windowMax = (float) kWindowMaxHz;
    juce::NormalisableRange<float> r (windowMin, windowMax);
    r.setSkewForCentre (std::sqrt (windowMin * windowMax));
    return r;
}

// 1.1.1's: E3 .. A4; 1.1.0's own from kLatencyCompatNorm up, log-uniform below.
inline juce::NormalisableRange<float> latencyRange()
{
    const auto v110 = latencyRangeV110();
    const float bottom = (float) kWindowMinHz, top = (float) kWindowMaxHz;
    const float joint = v110.convertFrom0to1 (kLatencyCompatNorm); // 197.53 Hz
    auto from0to1 = [v110, bottom, joint] (float, float, float p) {
        if (p >= kLatencyCompatNorm)
            return v110.convertFrom0to1 (p);
        return bottom * std::pow (joint / bottom, p / kLatencyCompatNorm);
    };
    auto to0to1 = [v110, bottom, joint] (float, float, float hz) {
        if (hz >= joint)
            return std::max (kLatencyCompatNorm, v110.convertTo0to1 (hz));
        if (hz <= bottom)
            return 0.0f;
        return std::min (kLatencyCompatNorm, kLatencyCompatNorm * std::log (hz / bottom) / std::log (joint / bottom));
    };
    return { bottom, top, from0to1, to0to1 };
}
} // namespace gtt
