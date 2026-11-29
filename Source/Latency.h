#pragma once

// v0.6: the "set your latency" knob's detents (docs/history/SPEC-v0.6.md section 3). Pure; no JUCE.
//
// 1.1.1: 18 detents, one per semitone of lowest reliable note, E3 + k (k = 0 .. 17, E3 .. A4), on the `latency` parameter (its ID and
// default unchanged; its range now reaches down to E3): k = 0 is exactly its minimum (kWindowMinHz, 162.27 Hz, E3), k = 3 exactly the G3
// detent (g3WindowHz, 192.99 Hz: 1.0 .. 1.1.0's minimum), k = 7 exactly its default (defaultWindowHz, 240.62 Hz, B3), k = 17 exactly its
// top (kWindowMaxHz, 424.26 Hz, A4); between them equal ratios per step (3 steps E3 .. G3, 4 steps G3 .. B3, 10 steps B3 .. A4). Detents
// 3 .. 17 are 1.0 .. 1.1.0's 15 detents (0 .. 14), bit for bit, so a session saved at one of them is at a detent still. The knob turns
// right toward k = 17 (lower latency). Test `latency-detents` checks every detent's lowest reliable note is E3 + k at every common rate.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include "DSP/DspUtils.h"
#include "DSP/Macro.h"

namespace gtt
{
constexpr int kLatencyDetents = 18;
constexpr int kG3LatencyDetent = 3;                    // 1.0 .. 1.1.0's detent 0, the range's minimum then
constexpr int kDefaultLatencyDetent = 7;               // B3, the parameter's default
constexpr int kLatencyLabelDetents[] = { 0, 3, 7, 12, 17 }; // the latency labels round the knob: E3 (the bottom), G3 B3 E4 (the open
                                                            // strings) and A4 (the top)

// The detent's window (Hz), as the parameter stores it (float). Detents 3 .. 17 are computed exactly as 1.0 .. 1.1.0's 0 .. 14 were.
inline float latencyDetentHz (int k)
{
    const double bottom = kWindowMinHz, lo = g3WindowHz(), mid = (double) defaultWindowHz(), hi = kWindowMaxHz;
    if (k <= 0)
        return (float) bottom;
    if (k < kG3LatencyDetent)
        return (float) (lo * std::pow (bottom / lo, (double) (kG3LatencyDetent - k) / kG3LatencyDetent));
    if (k == kG3LatencyDetent)
        return (float) lo;
    if (k == kDefaultLatencyDetent)
        return defaultWindowHz();
    if (k >= kLatencyDetents - 1)
        return (float) hi;
    if (k < kDefaultLatencyDetent)
        return (float) (lo * std::pow (mid / lo, (double) (k - kG3LatencyDetent) / (kDefaultLatencyDetent - kG3LatencyDetent)));
    return (float) (mid * std::pow (hi / mid, (double) (k - kDefaultLatencyDetent) / (kLatencyDetents - 1 - kDefaultLatencyDetent)));
}

// Where a window value sits on the knob, in detents (0 .. 17, continuous): the inverse of the detents' geometric steps, so a value
// a host has automated between detents shows at its true position.
inline double latencyKnobPosition (double hz)
{
    const double bottom = kWindowMinHz, lo = g3WindowHz(), mid = (double) defaultWindowHz(), hi = kWindowMaxHz;
    hz = clampWindow (hz);
    if (hz <= lo)
        return kG3LatencyDetent * (1.0 - std::log (hz / lo) / std::log (bottom / lo));
    if (hz <= mid)
        return kG3LatencyDetent + (kDefaultLatencyDetent - kG3LatencyDetent) * std::log (hz / lo) / std::log (mid / lo);
    return kDefaultLatencyDetent + (kLatencyDetents - 1 - kDefaultLatencyDetent) * std::log (hz / mid) / std::log (hi / mid);
}

inline int nearestLatencyDetent (double hz)
{
    const int k = (int) std::lround (latencyKnobPosition (hz));
    return k < 0 ? 0 : k > kLatencyDetents - 1 ? kLatencyDetents - 1 : k;
}

// The knob's angle for a position (degrees, 0 = up, clockwise): the 270 degree sweep, -135 (k = 0) .. +135 (k = 17).
inline double latencyKnobAngle (double position) { return -135.0 + position * 270.0 / (kLatencyDetents - 1); }

// Three times per setting (ms at a rate), and which one the faceplate shows:
//  - windowMs: the detector's window L = 2 * round(fs / Hz), two periods of the knob's lowest note. A new note can't be read before a
//    whole window of it has arrived, and the voice speaks it D later, so a new note sounds about L after the pick (plus up to one hop).
//  - voiceDelayMs: the voice's delay D = L / 2 (voiceDelayFor): how far behind the input the voice plays, the level's latency within a
//    phrase (the reading is stamped at the window's centre, L / 2 behind its newest sample).
//  - measuredLatencyMs: the measured median time from the pick to the sound of a new note (kMeasuredPickToSoundMs below).
// 1.1.1: the readout, the knob's labels and the host's text show the measured median, what players get from the pick to the sound
// (the product principle, CLAUDE.md: "you set a latency and every note hits it"). The first 1.1.1 build showed L, 1.1.0 D, 1.0.x L.
inline double windowMs (double fs, double hz) { return 1000.0 * windowLengthFor (fs, hz) / fs; }
inline double voiceDelayMs (double fs, double hz) { return 1000.0 * voiceDelayFor (fs, hz) / fs; }

// The measured pick to sound (ms), per detent (k = 0 .. 17) at the three rates measured. From probe-v111-picks (Tests/V111.inc: its
// "knob's numbers" table, docs/reports/V1.1.1-REPORT.md): EngineParams {} at each detent; the median over the notes in the detent's
// zone (its lowest reliable note and up) of Guitar-TECHS's P1 / P2 scale takes, the Telecaster DI plucks and the RC flatpick and
// fingerpick takes, about 1,200 (A4) to 3,900 (E3) notes, each take resampled to the rate; the clock is the pick's edge on the input, the sound
// the voice open on the right note at the output. Raw medians, not smoothed: every row falls detent by detent, and the rates agree to
// 0.08 ms. To regenerate: GTT_V111_TELE=<the Telecaster takes> ./run-tests.sh --only probe-v111-picks, then copy the code block under
// "The medians" in build/test-output/v111/picks.md here. The engine never reads this; only the display, the host's text and typed
// values do.
struct MeasuredLatencyRow
{
    double fs;
    double ms[kLatencyDetents];
};
constexpr MeasuredLatencyRow kMeasuredPickToSoundMs[] = {
    { 44100.0, { 11.701, 11.202, 10.658, 10.159, 9.660, 9.229, 8.821, 8.458, 8.095, 7.755, 7.438, 7.098, 6.780, 6.485, 6.213, 5.941, 5.782, 5.601 } },
    { 48000.0, { 11.667, 11.146, 10.604, 10.125, 9.688, 9.292, 8.854, 8.438, 8.042, 7.688, 7.417, 7.104, 6.792, 6.521, 6.250, 6.000, 5.771, 5.521 } },
    { 96000.0, { 11.646, 11.125, 10.583, 10.104, 9.688, 9.250, 8.854, 8.438, 8.042, 7.688, 7.417, 7.104, 6.771, 6.521, 6.250, 5.979, 5.750, 5.521 } },
};
// The row for a rate: the measured rate nearest it (by ratio), so 88.2 and 192 kHz read 96 kHz's, 32 kHz 44.1's.
inline const MeasuredLatencyRow& measuredRowFor (double fs)
{
    const MeasuredLatencyRow* best = &kMeasuredPickToSoundMs[0];
    for (const auto& row : kMeasuredPickToSoundMs)
        if (std::abs (std::log (fs / row.fs)) < std::abs (std::log (fs / best->fs)))
            best = &row;
    return *best;
}
// The detent's measured median at a rate.
inline double measuredDetentMs (double fs, int k)
{
    return measuredRowFor (fs).ms[k < 0 ? 0 : k > kLatencyDetents - 1 ? kLatencyDetents - 1 : k];
}
// Any value: at a detent (to within 1e-6 of its knob position, so a detent's float value) its median exactly; between detents (a
// host's automation) the line between the two medians, by knob position.
inline double measuredLatencyMs (double fs, double hz)
{
    const double pos = latencyKnobPosition (hz);
    if (std::abs (pos - std::round (pos)) < 1e-6)
        return measuredDetentMs (fs, (int) std::lround (pos));
    const int k = std::min ((int) std::floor (pos), kLatencyDetents - 2);
    const double t = pos - k;
    return (1.0 - t) * measuredDetentMs (fs, k) + t * measuredDetentMs (fs, k + 1);
}

// One decimal place, as the readout and the labels show it: "8.4".
inline std::string oneDecimalText (double ms)
{
    char buf[16];
    std::snprintf (buf, sizeof (buf), "%.1f", std::round (ms * 10.0) / 10.0);
    return buf;
}
// The latency the faceplate shows: the measured median (measuredLatencyMs), "8.4" at the default.
inline std::string latencyMsText (double fs, double hz) { return oneDecimalText (measuredLatencyMs (fs, hz)); }

// v0.7: the host's text for the latency parameter: the faceplate's ms with the unit, "8.4 ms" at the default (1.1.1: the measured
// median; 1.1.0 showed D, "4.1 ms"). The rate is the processor's; before one is known (0), 48 kHz, as the editor does.
constexpr double kHostTextFallbackRate = 48000.0;
inline double hostTextRate (double fs) { return fs > 0.0 ? fs : kHostTextFallbackRate; }
inline std::string latencyHostText (double fs, double hz) { return latencyMsText (hostTextRate (fs), hz) + " ms"; }

// Back from a typed ms value (read as the knob's number) to the parameter's Hz: the detent whose measured median (at this rate) is
// nearest, exactly its value, so a detent's text reads back as itself; 0 or less is the top (A4).
inline double latencyHzForMs (double fs, double ms)
{
    fs = hostTextRate (fs);
    if (! (ms > 0.0))
        return latencyDetentHz (kLatencyDetents - 1);
    int best = 0;
    for (int k = 1; k < kLatencyDetents; ++k)
        if (std::abs (measuredDetentMs (fs, k) - ms) < std::abs (measuredDetentMs (fs, best) - ms))
            best = k;
    return latencyDetentHz (best);
}
} // namespace gtt
