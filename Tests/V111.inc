// 1.1.1 (the knob E3 .. A4, its readout the measured median): pick-to-sound at every detent on real takes. Probe only (on request),
// outputs to build/test-output/v111/:
//
//   probe-v111-picks   every detent (E3 .. A4: 0 .. 17) at EngineParams {} (Retune Medium, Release Medium), at 44.1, 48 and 96 kHz
//                      (each take resampled to each rate, its note times scaled), on Guitar-TECHS's scale takes (P1, P2: 24 DI files,
//                      48 kHz, MIDI for the pitch), a folder of Telecaster DI takes (single plucks, any rate) and the RC takes flatpick
//                      and fingerpick (48 kHz). Its "knob's numbers" table (median, the middle 68% and 95%, per detent and rate) is where
//                      Latency.h's kMeasuredPickToSoundMs comes from.
//                      GTT_V111_GT=<dir>: Guitar-TECHS (default ~/Developer/ShortOrder/Recordings/External/guitar-techs, holding
//                      P1_scales_extracted/ and P2_scales_extracted/); GTT_V111_TELE=<dir>: the Telecaster takes (*.wav; none if unset);
//                      GTT_V111_DETENTS="0 7": only those detents; GTT_V111_RATES="48000": only those rates. The detailed tables
//                      are at 48 kHz (or the first rate given).
//
// The clock (t = 0) is the pick's edge on the input (edgeFoot): the level's steepest rise (within 20 dB of the note's level, so not the
// pick touching the string before it plucks) finds the attack, then the first sample where
// the input's first-difference envelope (|x[n] - x[n-1]| held over 0.25 ms) gets a quarter of the way from its level before the note to
// its peak in the attack; a note without a 6 dB rise, or whose attack isn't 9.5 dB over that level, has no clear edge and isn't timed. Guitar-TECHS's MIDI is aligned
// to the audio once per file (its notes against the input's dB rises, as the dataset's gt_align.py does) and gives each note's pitch;
// the edge is searched within 60 ms of the aligned MIDI time. The Tele and RC picks are found on the input (Tele: the 1 ms peak rising
// 12 dB over its 30 ms minimum; RC: blips::takePicks) and refined to the edge the same way.
//
// The truth: Guitar-TECHS's MIDI note, kept only where the input's own pitch agrees (the 55 Hz measuring detector, the median of its
// voiced hops at 0.9 confidence 50 .. 250 ms after the edge, within 0.5 semitone); Tele and RC: that median, rounded.
//
// The sound: the voice (Engine::voiceListener, every sample) open with its note N the truth, at output time (voice time + D). Searched
// on the note's own stretch of the timeline (voice time from the edge - L/2 to the next note's edge, at most 300 ms): a note shorter
// than the detector can read never sounds. From silence: the voice closed at output time 0; in a phrase: open (N then glides in at
// Retune). Wrong first note: before it sounds (output time 0 on), the voice open on a note that is neither the truth nor the note it
// held at output time 0.

namespace v111
{

juce::File dir()
{
    auto d = outDir.getChildFile ("v111");
    d.createDirectory();
    return d;
}

juce::String noteName (int midi) { return juce::String (pitchClassName (midi)) + juce::String (midi / 12 - 1); }

// --- The inputs ------------------------------------------------------------------------------------------------------------------
struct Note
{
    int64_t edge = 0, next = 0; // input samples: this note's edge, the next note's (or the take's end)
    int truth = -1;             // MIDI
    int64_t rise = -1;          // RC1's rise near the edge (a check on the clock), or -1
};
struct Take
{
    juce::String set, name;
    double fs = 48000.0;
    std::vector<float> x;
    std::vector<Note> notes;
    int candidates = 0, noEdge = 0, unpitched = 0, disagree = 0, unsteady = 0;
};

// The first-difference envelope: |x[n] - x[n-1]| held over 0.25 ms (a trailing max).
std::vector<float> diffEnvelope (const std::vector<float>& x, double fs)
{
    const int w = std::max (2, (int) std::lround (0.00025 * fs));
    std::vector<float> d (x.size(), 0.0f), e (x.size(), 0.0f);
    for (size_t n = 1; n < x.size(); ++n)
        d[n] = std::abs (x[n] - x[n - 1]);
    std::deque<size_t> q; // indices of a decreasing run (sliding max)
    for (size_t n = 0; n < x.size(); ++n)
    {
        while (! q.empty() && d[q.back()] <= d[n])
            q.pop_back();
        q.push_back (n);
        if (q.front() + (size_t) w <= n)
            q.pop_front();
        e[n] = d[q.front()];
    }
    return e;
}

// The edge in [lo, hi) (input samples), or -1 without a clear one. Coarse: the steepest rise of the level (2 ms RMS frames every
// 0.5 ms, in dB, against the frame 10 ms before), at least 6 dB, among frames within 20 dB of the loudest in the next 100 ms. Fine: the first sample, from 12 ms before that frame to 6 ms after
// it, where the first-difference envelope e reaches a quarter of the way from its level before the note (its 90th percentile over the
// 40 .. 15 ms before the frame) to its peak in the attack; the peak must be 9.5 dB over that level.
int64_t edgeFoot (const std::vector<float>& x, const std::vector<float>& e, double fs, int64_t lo, int64_t hi)
{
    const int64_t frame = (int64_t) std::lround (0.002 * fs), step = std::max<int64_t> (1, (int64_t) std::lround (0.0005 * fs)),
                  back = (int64_t) std::lround (0.010 * fs);
    lo = std::max<int64_t> (lo, (int64_t) (0.05 * fs));
    hi = std::min<int64_t> (hi, (int64_t) x.size() - frame - (int64_t) (0.01 * fs));
    if (hi <= lo)
        return -1;
    auto levelDb = [&] (int64_t f) {
        double sum = 0.0;
        for (int64_t i = f; i < f + frame; ++i)
            sum += (double) x[(size_t) i] * x[(size_t) i];
        return 10.0 * std::log10 (sum / (double) frame + 1e-18);
    };
    // the attack's own level: within 20 dB of the loudest frame up to 100 ms on (so a pick touching the string before it plucks,
    // tens of dB under the note, isn't taken for the pluck)
    double maxDb = -400.0;
    for (int64_t f = lo; f < std::min<int64_t> (hi + (int64_t) (0.1 * fs), (int64_t) x.size() - frame); f += step)
        maxDb = std::max (maxDb, levelDb (f));
    int64_t c = -1;
    double best = 6.0;
    for (int64_t f = lo; f < hi; f += step)
    {
        const double here = levelDb (f), r = here - levelDb (f - back);
        if (r > best && here >= maxDb - 20.0)
        {
            best = r;
            c = f;
        }
    }
    if (c < 0)
        return -1;
    const int64_t a = c - (int64_t) (0.012 * fs), b = std::min<int64_t> (c + (int64_t) (0.006 * fs), (int64_t) e.size());
    std::vector<float> before;
    for (int64_t n = c - (int64_t) (0.040 * fs); n < c - (int64_t) (0.015 * fs); ++n)
        before.push_back (e[(size_t) n]);
    std::sort (before.begin(), before.end());
    const float base = before[(size_t) (0.9 * (double) (before.size() - 1))];
    float peak = 0.0f;
    for (int64_t n = a; n < b; ++n)
        peak = std::max (peak, e[(size_t) n]);
    if (peak < 3.0f * base || peak <= 0.0f)
        return -1;
    const float thr = base + 0.25f * (peak - base);
    for (int64_t n = a; n < b; ++n)
        if (e[(size_t) n] >= thr)
            return n;
    return -1;
}

// The input's own pitch after the edge: the median of the measuring detector's voiced hops (0.9 confidence) 50 .. 250 ms after it
// (and 10 ms before the next note), unrounded MIDI; -1 with fewer than 3.
struct Measured
{
    std::vector<int64_t> t;
    std::vector<float> midi; // 0: unvoiced
};
Measured measured (const std::vector<float>& x, double fs)
{
    Measured m;
    PitchDetector d;
    d.prepare (fs, 64, 25.0);
    d.setWindow (kMeasureWindowHz);
    History h;
    h.prepare (4 * maxTauFor (fs, 25.0));
    const int hop = hopFor (fs), L = d.windowLength();
    for (size_t n = 0; n < x.size(); ++n)
    {
        h.push (x[n]);
        if ((n + 1) % (size_t) hop != 0)
            continue;
        const auto r = d.analyse (h, h.newest(), 0.9f);
        m.t.push_back (h.newest() + 1 - L / 2);
        m.midi.push_back (r.voiced && r.f0 > 0.0f ? (float) midiFromHz (r.f0) : 0.0f);
    }
    return m;
}
// steady (optional): at least 80% of those hops within 0.5 semitone of the median's note (no slide or bend through the note).
double pitchAfter (const Measured& m, double fs, int64_t edge, int64_t next, bool* steady = nullptr)
{
    const int64_t a = edge + (int64_t) (0.05 * fs), b = std::min (edge + (int64_t) (0.25 * fs), next - (int64_t) (0.01 * fs));
    std::vector<float> v;
    for (size_t k = 0; k < m.t.size(); ++k)
        if (m.t[k] >= a && m.t[k] < b && m.midi[k] > 0.0f)
            v.push_back (m.midi[k]);
    if (v.size() < 3)
        return -1.0;
    std::sort (v.begin(), v.end());
    const double med = v[v.size() / 2];
    if (steady != nullptr)
    {
        int in = 0;
        for (float x : v)
            in += std::abs (x - std::round (med)) < 0.5 ? 1 : 0;
        *steady = in >= (int) std::ceil (0.8 * (double) v.size());
    }
    return med;
}

// RC1's rise (probe-v11-takes' clock): the first 1 ms block (hopped by 0.25 ms) whose peak |x| is within 20 dB of the next 100 ms's
// maximum, searched from 30 ms before t; -1 if none.
int64_t riseNear (const std::vector<float>& x, double fs, int64_t t)
{
    const int blk = (int) std::lround (0.001 * fs), step = std::max (1, blk / 4);
    const int64_t a = t - (int64_t) (0.030 * fs), b = t + (int64_t) (0.110 * fs);
    if (a < 0 || b + (int64_t) (0.1 * fs) + blk >= (int64_t) x.size())
        return -1;
    std::vector<float> env;
    for (int64_t i = a; i < b; i += step)
    {
        float m = 0.0f;
        for (int j = 0; j < blk; ++j)
            m = std::max (m, std::abs (x[(size_t) (i + j)]));
        env.push_back (m);
    }
    const size_t nfut = (size_t) (0.1 * fs) / (size_t) step;
    for (size_t j = 0; j + nfut < env.size(); ++j)
    {
        float mx = 0.0f;
        for (size_t k = j; k < j + nfut; ++k)
            mx = std::max (mx, env[k]);
        if (env[j] >= mx * 0.1f)
            return j == 0 ? -1 : a + (int64_t) j * step; // already within 20 dB 30 ms before: not after a pause
    }
    return -1;
}

juce::File homeChild (const char* env, const char* rel)
{
    const auto e = juce::SystemStats::getEnvironmentVariable (env, {});
    return e.isNotEmpty() ? juce::File (e) : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (rel);
}

// Guitar-TECHS: the MIDI's note-ons (seconds, note), every track.
std::vector<std::pair<double, int>> midiNotes (const juce::File& f)
{
    std::vector<std::pair<double, int>> out;
    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in))
        return out;
    mf.convertTimestampTicksToSeconds();
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (const auto* ev : *mf.getTrack (t))
            if (ev->message.isNoteOn() && ev->message.getVelocity() > 0)
                out.push_back ({ ev->message.getTimeStamp(), ev->message.getNoteNumber() });
    std::sort (out.begin(), out.end());
    return out;
}

// gt_align.py's alignment: 2 ms RMS in dB, its rise over 10 ms; the shift (-0.8 .. +3 s) that puts the MIDI's onsets on the most rise.
double midiShiftSeconds (const std::vector<float>& x, double fs, const std::vector<std::pair<double, int>>& notes)
{
    const int hop = (int) std::lround (0.002 * fs);
    const int n = (int) (x.size() / (size_t) hop);
    std::vector<double> le ((size_t) n), r ((size_t) n, 0.0);
    for (int i = 0; i < n; ++i)
    {
        double s = 0.0;
        for (int j = 0; j < hop; ++j)
            s += (double) x[(size_t) (i * hop + j)] * x[(size_t) (i * hop + j)];
        le[(size_t) i] = 20.0 * std::log10 (std::sqrt (s / hop) + 1e-9);
    }
    for (int i = 5; i < n; ++i)
        r[(size_t) i] = std::max (0.0, le[(size_t) i] - le[(size_t) i - 5]);
    std::vector<double> rs ((size_t) n, 0.0); // r summed over 5 frames centred (np.convolve 'same' of the events with ones(5))
    for (int i = 0; i < n; ++i)
        for (int j = -2; j <= 2; ++j)
            if (i + j >= 0 && i + j < n)
                rs[(size_t) i] += r[(size_t) (i + j)];
    double best = -1.0;
    int bestShift = 0;
    for (int sh = -400; sh < 1500; ++sh)
    {
        double sc = 0.0;
        for (const auto& nn : notes)
        {
            const int i = (int) (nn.first / 0.002) + sh;
            if (i >= 0 && i < n)
                sc += rs[(size_t) i];
        }
        if (sc > best)
        {
            best = sc;
            bestShift = sh;
        }
    }
    return bestShift * 0.002;
}

Take guitarTechs (const juce::File& base, const juce::String& player, const juce::String& key)
{
    Take t;
    t.set = "Guitar-TECHS";
    t.name = player + " " + key;
    const auto root = base.getChildFile (player + "_scales_extracted").getChildFile (player + "_scales");
    t.x = golden::readChannel (root.getChildFile ("audio/directinput/directinput_" + key + ".wav"), &t.fs);
    const auto notes = midiNotes (root.getChildFile ("midi/midi_" + key + ".mid"));
    if (t.x.empty() || notes.empty())
        return t;
    const double shift = midiShiftSeconds (t.x, t.fs, notes);
    const auto e = diffEnvelope (t.x, t.fs);
    const auto m = measured (t.x, t.fs);
    std::vector<std::pair<int64_t, int>> edges;
    for (const auto& nn : notes)
    {
        ++t.candidates;
        const auto c = (int64_t) std::lround ((nn.first + shift) * t.fs);
        const auto edge = edgeFoot (t.x, e, t.fs, c - (int64_t) (0.06 * t.fs), c + (int64_t) (0.06 * t.fs));
        if (edge < 0)
        {
            ++t.noEdge;
            continue;
        }
        if (! edges.empty() && edge - edges.back().first < (int64_t) (0.03 * t.fs))
        {
            ++t.noEdge; // the same edge as the note before
            continue;
        }
        edges.push_back ({ edge, nn.second });
    }
    for (size_t k = 0; k < edges.size(); ++k)
    {
        Note n;
        n.edge = edges[k].first;
        n.next = k + 1 < edges.size() ? edges[k + 1].first : (int64_t) t.x.size();
        bool steady = false;
        const double own = pitchAfter (m, t.fs, n.edge, n.next, &steady);
        if (own < 0.0)
        {
            ++t.unpitched;
            continue;
        }
        if (std::abs (own - edges[k].second) > 0.5)
        {
            ++t.disagree;
            continue;
        }
        if (! steady)
        {
            ++t.unsteady;
            continue;
        }
        n.truth = edges[k].second;
        n.rise = riseNear (t.x, t.fs, n.edge);
        t.notes.push_back (n);
    }
    return t;
}

// Picks found on the input: the peak |x| over the last 15 ms (hopped by 1 ms; longer than a low E's period) rising 12 dB over its
// minimum of the 15 .. 60 ms before (and over -50 dBFS), re-armed 100 ms later.
std::vector<int64_t> inputRises (const std::vector<float>& x, double fs)
{
    const int blk = std::max (1, (int) std::lround (0.001 * fs));
    const int n = (int) (x.size() / (size_t) blk);
    std::vector<float> pk ((size_t) n, 0.0f), env ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < blk; ++j)
            pk[(size_t) i] = std::max (pk[(size_t) i], std::abs (x[(size_t) (i * blk + j)]));
    for (int i = 0; i < n; ++i)
        for (int j = std::max (0, i - 14); j <= i; ++j)
            env[(size_t) i] = std::max (env[(size_t) i], pk[(size_t) j]);
    std::vector<int64_t> out;
    int armedAt = 0;
    for (int i = 60; i < n; ++i)
    {
        if (i < armedAt)
            continue;
        float mn = env[(size_t) i - 15];
        for (int j = i - 60; j <= i - 15; ++j)
            mn = std::min (mn, env[(size_t) j]);
        if (pk[(size_t) i] > 0.00316f && pk[(size_t) i] > 3.98f * std::max (mn, 1e-6f))
        {
            out.push_back ((int64_t) i * blk);
            armedAt = i + 100;
        }
    }
    return out;
}

Take fromRises (const juce::String& set, const juce::String& name, std::vector<float> x, double fs, std::vector<int64_t> cands, double before, double after)
{
    Take t;
    t.set = set;
    t.name = name;
    t.fs = fs;
    t.x = std::move (x);
    const auto e = diffEnvelope (t.x, fs);
    const auto m = measured (t.x, fs);
    std::vector<int64_t> edges;
    for (auto c : cands)
    {
        ++t.candidates;
        const auto edge = edgeFoot (t.x, e, fs, c - (int64_t) (before * fs), c + (int64_t) (after * fs));
        if (edge < 0)
        {
            ++t.noEdge;
            continue;
        }
        if (! edges.empty() && edge - edges.back() < (int64_t) (0.03 * fs))
        {
            ++t.noEdge;
            continue;
        }
        edges.push_back (edge);
    }
    for (size_t k = 0; k < edges.size(); ++k)
    {
        Note n;
        n.edge = edges[k];
        n.next = k + 1 < edges.size() ? edges[k + 1] : (int64_t) t.x.size();
        bool steady = false;
        const double own = pitchAfter (m, fs, n.edge, n.next, &steady);
        if (own < 0.0)
        {
            ++t.unpitched;
            continue;
        }
        if (! steady)
        {
            ++t.unsteady;
            continue;
        }
        n.truth = (int) std::lround (own);
        n.rise = riseNear (t.x, fs, n.edge);
        t.notes.push_back (n);
    }
    return t;
}

std::vector<Take> loadTakes()
{
    std::vector<std::function<Take()>> jobs;
    const auto gt = homeChild ("GTT_V111_GT", "Developer/ShortOrder/Recordings/External/guitar-techs");
    for (const char* player : { "P1", "P2" })
        for (const char* key : { "A", "Ab", "B", "Bb", "C", "D", "Db", "E", "Eb", "F", "G", "Gb" })
            if (gt.getChildFile (juce::String (player) + "_scales_extracted").isDirectory())
                jobs.push_back ([gt, player, key] { return guitarTechs (gt, player, key); });
    const auto teleDir = juce::SystemStats::getEnvironmentVariable ("GTT_V111_TELE", {});
    for (const auto& f : teleDir.isEmpty() ? juce::Array<juce::File>() : juce::File (teleDir).findChildFiles (juce::File::findFiles, false, "*.wav"))
        jobs.push_back ([f] {
            double fs = 0.0;
            auto x = golden::readChannel (f, &fs);
            auto c = inputRises (x, fs);
            return fromRises ("Tele", f.getFileNameWithoutExtension(), std::move (x), fs, std::move (c), 0.010, 0.060);
        });
    for (int take : { 0, 1 })
        jobs.push_back ([take] {
            const auto& x = golden::dry (take);
            std::vector<int64_t> c;
            for (const auto& p : blips::takePicks (x))
                c.push_back (p.t);
            // takePicks' times are the shared onset detector's (stamped where the level's rise began) or the input's clicks: the
            // edge within 15 ms either side
            return fromRises ("RC", golden::kTakes[take].id, x, kFs, std::move (c), 0.015, 0.015);
        });
    std::vector<Take> takes (jobs.size());
    sputter::parallelFor ((int) jobs.size(), [&] (int i) { takes[(size_t) i] = jobs[(size_t) i](); });
    takes.erase (std::remove_if (takes.begin(), takes.end(), [] (const Take& t) { return t.x.empty(); }), takes.end());
    return takes;
}

// Any rate to any rate (both whole Hz): golden::resample441's filter (windowed sinc, 64 taps a side, Kaiser beta 9, cut off at
// 20 kHz), its taps tabled per phase (the ratio's denominator), so the long Guitar-TECHS takes resample in seconds. Deterministic.
std::vector<float> resample (const std::vector<float>& x, double fromHz, double toHz)
{
    if (std::equal_to<double>() (fromHz, toHz))
        return x;
    constexpr double cutoff = 20000.0, beta = 9.0;
    constexpr int half = 64;
    auto besselI0 = [] (double v) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (v / (2.0 * k)) * (v / (2.0 * k));
            sum += term;
        }
        return sum;
    };
    const auto from = (int64_t) std::lround (fromHz), to = (int64_t) std::lround (toHz);
    const int64_t g = std::gcd (from, to), P = from / g, Q = to / g; // output m sits at input m * P / Q
    const double i0b = besselI0 (beta), fc = cutoff / fromHz;
    std::vector<double> taps ((size_t) (Q * 2 * half));
    for (int64_t ph = 0; ph < Q; ++ph)
        for (int j = 0; j < 2 * half; ++j)
        {
            const double d = (double) ph / (double) Q + (double) (half - 1 - j); // t - k, k = centre - half + 1 + j
            const double r = d / half;
            double h = 0.0;
            if (std::abs (r) < 1.0)
            {
                const double arg = 2.0 * fc * d;
                const double sinc = std::abs (arg) < 1e-12 ? 1.0 : std::sin (M_PI * arg) / (M_PI * arg);
                h = 2.0 * fc * sinc * besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b;
            }
            taps[(size_t) (ph * 2 * half + j)] = h;
        }
    const auto n = (size_t) ((int64_t) x.size() * Q / P);
    std::vector<float> y (n);
    for (size_t m = 0; m < n; ++m)
    {
        const int64_t num = (int64_t) m * P, centre = num / Q, ph = num % Q;
        const double* h = taps.data() + ph * 2 * half;
        double acc = 0.0;
        for (int j = 0; j < 2 * half; ++j)
        {
            const int64_t k = centre - half + 1 + j;
            if (k >= 0 && k < (int64_t) x.size())
                acc += x[(size_t) k] * h[j];
        }
        y[m] = (float) acc;
    }
    return y;
}

// A take at another rate: the input resampled, every note's times scaled (the filter has no delay).
Take atRate (const Take& t, double fs)
{
    if (std::equal_to<double>() (fs, t.fs))
        return t;
    Take r = t;
    r.fs = fs;
    r.x = resample (t.x, t.fs, fs);
    const double k = fs / t.fs;
    auto scale = [k] (int64_t s) { return s < 0 ? s : (int64_t) std::llround ((double) s * k); };
    for (auto& n : r.notes)
    {
        n.edge = scale (n.edge);
        n.next = std::min (scale (n.next), (int64_t) r.x.size());
        n.rise = scale (n.rise);
    }
    return r;
}

// --- One run --------------------------------------------------------------------------------------------------------------------
struct Result
{
    int truth = -1;
    bool fromSilence = false, sounds = false, wrong = false, wrong3 = false, octave = false, inZone = false;
    bool repick = false;  // the voice already held this note at output time 0 (a re-pick of the sounding note): not timed
    double ms = -1.0;     // pick to sound (output time), ms: the voice first open on the right note
    double settledMs = -1.0; // the start of the first run of the right note lasting 20 ms (or to the note's end)
    double wrongMs = 0.0; // how long a wrong note sounded first
};
std::vector<Result> runTake (const Take& t, float hz)
{
    EngineParams p;
    p.windowHz = hz;
    // GTT_V111_RELEASE=fast: Release Fast (more notes start from silence)
    if (juce::SystemStats::getEnvironmentVariable ("GTT_V111_RELEASE", {}) == "fast")
        p.holdMs = noteReleaseMsFor (NoteRelease::Fast);
    Engine e;
    e.prepare (t.fs, 64);
    std::vector<HopInfo> hops;
    const bool debug = juce::SystemStats::getEnvironmentVariable ("GTT_V111_DEBUG", {}) == t.name;
    if (debug)
        e.hopListener = [&] (const HopInfo& h) { hops.push_back (h); };
    std::vector<int8_t> v (t.x.size(), -1); // per voice-time sample: the note while open, -1 closed
    e.voiceListener = [&] (const VoiceProbe& vp) {
        if (vp.t >= 0 && vp.t < (int64_t) v.size())
            v[(size_t) vp.t] = vp.gate > 0.0f ? (int8_t) std::clamp (vp.note, 0, 127) : (int8_t) -1;
    };
    std::vector<float> out (64);
    for (size_t s = 0; s < t.x.size(); s += 64)
    {
        const int n = (int) std::min ((size_t) 64, t.x.size() - s);
        e.process (t.x.data() + s, out.data(), n, p);
    }
    const int64_t D = e.currentLatencySamples(), L = e.readout().windowLength.load();
    const int lowest = lowestReliableNote (t.fs, clampWindow (hz));
    const double perMs = t.fs / 1000.0;
    std::vector<Result> res;
    for (const auto& n : t.notes)
    {
        Result r;
        r.truth = n.truth;
        r.inZone = n.truth >= lowest;
        const int64_t at0 = n.edge - D; // the voice time sounding at output time 0
        const int held = at0 >= 0 ? v[(size_t) at0] : -1;
        r.fromSilence = held < 0;
        r.repick = held == n.truth;
        const int64_t end = std::min ({ n.next, n.edge + (int64_t) (0.3 * t.fs), (int64_t) v.size() });
        const auto run20 = (int64_t) (0.02 * t.fs);
        for (int64_t k = std::max<int64_t> (0, n.edge - L / 2), runStart = -1; k < end; ++k)
        {
            if (k + D < n.edge)
                continue;
            if (v[(size_t) k] == n.truth)
            {
                if (runStart < 0)
                    runStart = k;
                if (k - runStart + 1 >= run20 || k + 1 == end)
                {
                    r.settledMs = (double) (runStart + D - n.edge) / perMs;
                    break;
                }
            }
            else
                runStart = -1;
        }
        for (int64_t k = std::max<int64_t> (0, n.edge - L / 2); k < end; ++k)
        {
            if (k + D < n.edge)
                continue; // before the pick at output time
            const int note = v[(size_t) k];
            if (note == n.truth)
            {
                r.sounds = true;
                r.ms = (double) (k + D - n.edge) / perMs;
                break;
            }
            if (note >= 0 && note != held)
            {
                r.wrong = true;
                r.wrongMs += 1.0 / perMs;
                r.octave = r.octave || std::abs (note - n.truth) == 12;
            }
        }
        r.wrong3 = r.wrongMs >= 3.0;
        // GTT_V111_DEBUG=<take name>: what the voice does after each note's edge (output time, every 2 ms: the note, or '.' closed)
        if (juce::SystemStats::getEnvironmentVariable ("GTT_V111_DEBUG", {}) == t.name)
        {
            juce::String line = juce::String::formatted ("%s %.1f kHz L %d D %d | edge %.3f s truth %s held %d -> %.1f ms:", t.name.toRawUTF8(), t.fs / 1000.0,
                                                         (int) L, (int) D, (double) n.edge / t.fs, noteName (n.truth).toRawUTF8(), held, r.ms);
            for (int64_t ms = 0; ms < 80; ms += 2)
            {
                const int64_t k = n.edge - D + (int64_t) (ms * perMs);
                line << " " << (k >= 0 && k < (int64_t) v.size() && v[(size_t) k] >= 0 ? juce::String ((int) v[(size_t) k]) : juce::String ("."));
            }
            std::printf ("%s\n", line.toRawUTF8());
            for (const auto& h : hops)
                if (h.time + L / 2 >= n.edge - (int64_t) (0.003 * t.fs) && h.time + L / 2 <= n.edge + (int64_t) (0.06 * t.fs))
                    std::printf ("    hop ends %+6.1f ms: voiced %d conf %.3f rms %.5f f0 %7.1f midi %5.1f | N %d onset %d open %d lock %d muted %d revival %d edge %d event %d\n",
                                 1000.0 * (double) (h.time + L / 2 - n.edge) / t.fs, (int) h.detector.voiced, h.detector.confidence, h.detector.rms, h.detector.f0, h.midi,
                                 h.noteN, (int) h.onset, (int) h.voiceOpen, (int) h.lockHeld, (int) h.muted, (int) h.revivalBlocked, (int) h.edgeLag, h.event);
        }
        res.push_back (r);
    }
    return res;
}

// --- Tables ---------------------------------------------------------------------------------------------------------------------
struct Agg
{
    int n = 0, sounds = 0, wrong = 0, wrong3 = 0, octave = 0, repicks = 0;
    std::vector<double> ms, silence, phrase, settled;
    void add (const Result& r)
    {
        if (r.repick)
        {
            ++repicks;
            return;
        }
        ++n;
        if (r.settledMs >= 0.0)
            settled.push_back (r.settledMs);
        sounds += r.sounds ? 1 : 0;
        wrong += r.wrong ? 1 : 0;
        wrong3 += r.wrong3 ? 1 : 0;
        octave += r.octave ? 1 : 0;
        if (r.sounds)
        {
            ms.push_back (r.ms);
            (r.fromSilence ? silence : phrase).push_back (r.ms);
        }
    }
};
double pct (int a, int n) { return n > 0 ? 100.0 * a / n : 0.0; }
juce::String medP90 (std::vector<double> v)
{
    if (v.empty())
        return "-";
    std::sort (v.begin(), v.end());
    auto rank = [&v] (double q) { return v[(size_t) std::max (0.0, std::ceil (q * (double) v.size()) - 1.0)]; }; // nearest rank
    return juce::String::formatted ("%.1f / %.1f (%d)", rank (0.5), rank (0.9), (int) v.size());
}
// The q quantile of sorted v, nearest rank (as medP90).
double rankOf (const std::vector<double>& v, double q) { return v.empty() ? -1.0 : v[(size_t) std::max (0.0, std::ceil (q * (double) v.size()) - 1.0)]; }

// The clock on plucks whose start is known: Karplus-Strong plucks (E2, A2, G3, E4, A5) starting at a known sample after silence and
// over another note still ringing (a fifth below, 12 dB down): the edge's error in ms.
juce::String clockCheck()
{
    juce::String out = "Clock check (synthetic plucks, the edge minus the true start, ms):";
    for (int midi : { 40, 45, 55, 64, 81 })
        for (bool over : { false, true })
        {
            const double hz = hzFromMidi (midi), lowHz = hzFromMidi (midi - 7);
            const auto pluck = ksPluck ([&] (double) { return hz; }, 0.6, 0.5f, ksLossFor (hz, 3.0), 3);
            const auto ring = ksPluck ([&] (double) { return lowHz; }, 1.0, 0.125f, ksLossFor (lowHz, 3.0), 5);
            const int64_t n0 = (int64_t) (0.4 * kFs) + 37;
            std::vector<float> x ((size_t) (1.2 * kFs), 0.0f);
            for (size_t i = 0; i < pluck.size() && n0 + (int64_t) i < (int64_t) x.size(); ++i)
                x[(size_t) n0 + i] += pluck[i];
            if (over)
                for (size_t i = 0; i < ring.size() && i < x.size(); ++i)
                    x[i] += ring[i];
            const auto e = diffEnvelope (x, kFs);
            const auto edge = edgeFoot (x, e, kFs, n0 - (int64_t) (0.06 * kFs), n0 + (int64_t) (0.06 * kFs));
            out << " " << noteName (midi) << (over ? " over a ring " : " from silence ") << (edge < 0 ? juce::String ("none") : juce::String (1000.0 * (double) (edge - n0) / kFs, 2)) << ";";
        }
    return out;
}

void probePicks()
{
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<int> detents;
    for (int d = 0; d < kLatencyDetents; ++d)
        detents.push_back (d);
    const auto only = juce::SystemStats::getEnvironmentVariable ("GTT_V111_DETENTS", {});
    if (only.isNotEmpty())
    {
        detents.clear();
        for (auto s : juce::StringArray::fromTokens (only, " ,", ""))
            detents.push_back (s.getIntValue());
    }
    std::vector<double> rates { 44100.0, 48000.0, 96000.0 };
    const auto onlyRates = juce::SystemStats::getEnvironmentVariable ("GTT_V111_RATES", {});
    if (onlyRates.isNotEmpty())
    {
        rates.clear();
        for (auto s : juce::StringArray::fromTokens (onlyRates, " ,", ""))
            rates.push_back (s.getDoubleValue());
    }
    // The detailed tables' rate: 48 kHz, or the first given.
    const size_t mainRate = (size_t) std::distance (rates.begin(), std::find (rates.begin(), rates.end(), 48000.0)) % rates.size();
    std::vector<std::vector<Take>> takesAt (rates.size());
    takesAt[mainRate] = loadTakes();
    for (size_t r = 0; r < rates.size(); ++r)
        if (r != mainRate)
        {
            const auto& from = takesAt[mainRate];
            takesAt[r].resize (from.size());
            sputter::parallelFor ((int) from.size(), [&] (int i) { takesAt[r][(size_t) i] = atRate (from[(size_t) i], rates[r]); });
        }
    // the rate's own takes: from here on `takes` is the detailed tables' rate
    const auto& takes = takesAt[mainRate];

    juce::String md;
    md << "# Pick to sound at every detent (1.1.1 engine, EngineParams {} at each detent)\n\n";
    md << "Clock: t = 0 at the pick's edge on the input (V111.inc's header); sound = the voice open on the right note, at output time.\n\n";
    md << clockCheck() << "\n\n";
    md << "## The notes\n\nedge - rise: the pick's edge (this probe's clock) after RC1's rise (probe-v11-takes' clock), median [p10 .. p90] ms.\n\n";
    md << "| set | take | rate | candidates | no clear edge | unpitched | MIDI disagrees | slides / bends | notes | edge - rise |\n|---|---|---|---|---|---|---|---|---|---|\n";
    std::map<juce::String, int> perSet;
    std::map<juce::String, std::vector<double>> riseBySet;
    for (const auto& t : takes)
    {
        std::vector<double> er;
        for (const auto& n : t.notes)
            if (n.rise >= 0)
                er.push_back (1000.0 * (double) (n.edge - n.rise) / t.fs);
        riseBySet[t.set].insert (riseBySet[t.set].end(), er.begin(), er.end());
        std::sort (er.begin(), er.end());
        md << "| " << t.set << " | " << t.name << " | " << juce::String (t.fs / 1000.0, 1) << " | " << t.candidates << " | " << t.noEdge << " | " << t.unpitched
           << " | " << t.disagree << " | " << t.unsteady << " | " << (int) t.notes.size() << " | "
           << (er.empty() ? juce::String ("-") : juce::String::formatted ("%.2f [%.2f .. %.2f]", er[er.size() / 2], er[er.size() / 10], er[er.size() * 9 / 10])) << " |\n";
        perSet[t.set] += (int) t.notes.size();
    }
    for (auto& [set, er] : riseBySet)
    {
        std::sort (er.begin(), er.end());
        if (! er.empty())
            md << "\n" << set << ": edge - rise median " << juce::String (er[er.size() / 2], 2) << " ms [p10 " << juce::String (er[er.size() / 10], 2) << " .. p90 "
               << juce::String (er[er.size() * 9 / 10], 2) << "] (" << (int) er.size() << " notes)";
    }
    md << "\n";
    md << "\nNotes per set:";
    for (auto& [s, c] : perSet)
        md << " " << s << " " << c << ";";
    md << "\n";

    // every (rate, take, detent) run
    struct Job { size_t rate, take; int detent; };
    std::vector<Job> allJobs;
    for (size_t r = 0; r < rates.size(); ++r)
        for (size_t t = 0; t < takes.size(); ++t)
            for (int d : detents)
                allJobs.push_back ({ r, t, d });
    std::vector<std::vector<Result>> allResults (allJobs.size());
    sputter::parallelFor ((int) allJobs.size(), [&] (int i) {
        const auto& j = allJobs[(size_t) i];
        allResults[(size_t) i] = runTake (takesAt[j.rate][j.take], latencyDetentHz (j.detent));
    });

    // The knob's numbers: per rate and detent, the notes in its zone, all sets: the median (what the knob shows), the middle 68%
    // (p16 .. p84, "1 sigma") and 95% (p2.5 .. p97.5, "2 sigma"), p90, and the share that sounds at all; then the medians as code.
    md << "\n## The knob's numbers (every set, the notes in each detent's zone)\n\n";
    md << "Percentiles by nearest rank. sounds: the share of the zone's notes the voice plays right within the note.\n\n";
    juce::String code;
    for (size_t r = 0; r < rates.size(); ++r)
    {
        const double fs = rates[r];
        md << "### " << juce::String (fs / 1000.0, 1) << " kHz\n\n| detent | lowest | L ms | notes | sounds | median | 68% within | 95% within | p90 |\n|---|---|---|---|---|---|---|---|---|\n";
        code << juce::String ((int) fs) << ": {";
        for (int d : detents)
        {
            Agg a;
            for (size_t i = 0; i < allJobs.size(); ++i)
                if (allJobs[i].rate == r && allJobs[i].detent == d)
                    for (const auto& res : allResults[i])
                        if (res.inZone)
                            a.add (res);
            std::sort (a.ms.begin(), a.ms.end());
            const float hz = latencyDetentHz (d);
            md << "| " << d << " | " << noteName (lowestReliableNote (fs, hz)) << " | " << juce::String (windowMs (fs, hz), 2) << " | " << a.n << " | "
               << juce::String (pct (a.sounds, a.n), 1) << "% | " << juce::String (rankOf (a.ms, 0.5), 2) << " | " << juce::String (rankOf (a.ms, 0.16), 1) << " .. "
               << juce::String (rankOf (a.ms, 0.84), 1) << " | " << juce::String (rankOf (a.ms, 0.025), 1) << " .. " << juce::String (rankOf (a.ms, 0.975), 1) << " | "
               << juce::String (rankOf (a.ms, 0.9), 1) << " |\n";
            code << (d > detents.front() ? ", " : " ") << juce::String (rankOf (a.ms, 0.5), 3);
        }
        code << " }\n";
        md << "\n";
    }
    md << "The medians, detent by detent (ms):\n\n```\n" << code << "```\n";

    // the detailed tables: the main rate's runs
    std::vector<Job> jobs;
    std::vector<std::vector<Result>> results;
    for (size_t i = 0; i < allJobs.size(); ++i)
        if (allJobs[i].rate == mainRate)
        {
            jobs.push_back (allJobs[i]);
            results.push_back (allResults[i]);
        }

    auto rangeOf = [] (int midi) { return midi < 48 ? 0 : midi < 59 ? 1 : 2; };
    const char* const ranges[] = { "E2-B2", "C3-A#3", "B3 up" };
    const std::vector<juce::String> sets { "Guitar-TECHS", "Tele", "RC", "all" };

    // The README table: per detent, notes in its zone (lowest reliable and up), every set.
    md << "\n## Per detent, the notes in its zone (all sets; " << juce::String (rates[mainRate] / 1000.0, 1) << " kHz)\n\n";
    md << "pick to sound: median / p90 ms (n). sounds: the share of the zone's notes the voice plays right within the note. wrong first: a wrong note "
          "before the right one (any / 3 ms or more), and the octave share of them.\n\n";
    md << "| detent | lowest | L ms | D ms | set | notes (re-picks) | sounds | all: pick to sound | settled (20 ms run) | from silence | in a phrase | wrong first (any / 3 ms+) | of which octave |\n";
    md << "|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    for (int d : detents)
    {
        const float hz = latencyDetentHz (d);
        for (const auto& s : sets)
        {
            Agg a;
            for (size_t i = 0; i < jobs.size(); ++i)
                if (jobs[i].detent == d && (s == "all" || takes[jobs[i].take].set == s))
                    for (const auto& r : results[i])
                        if (r.inZone)
                            a.add (r);
            md << "| " << d << " | " << noteName (lowestReliableNote (kFs, hz)) << " | " << juce::String (windowMs (kFs, hz), 1) << " | " << juce::String (voiceDelayMs (kFs, hz), 2)
               << " | " << s << " | " << a.n << " (" << a.repicks << ") | " << juce::String (pct (a.sounds, a.n), 1) << "% | " << medP90 (a.ms) << " | " << medP90 (a.settled) << " | " << medP90 (a.silence) << " | "
               << medP90 (a.phrase) << " | " << juce::String (pct (a.wrong, a.n), 2) << "% / " << juce::String (pct (a.wrong3, a.n), 2) << "% | " << a.octave << " |\n";
        }
    }

    // The low settings by note range (every note, in the zone or not).
    md << "\n## By note range (every note, in the setting's zone or not)\n\n";
    md << "| detent | set | range | notes | sounds | pick to sound | from silence | in a phrase | wrong first (any / 3 ms+) | of which octave |\n|---|---|---|---|---|---|---|---|---|---|\n";
    for (int d : detents)
        for (const auto& s : sets)
            for (int rg = 0; rg < 3; ++rg)
            {
                Agg a;
                for (size_t i = 0; i < jobs.size(); ++i)
                    if (jobs[i].detent == d && (s == "all" || takes[jobs[i].take].set == s))
                        for (const auto& r : results[i])
                            if (rangeOf (r.truth) == rg)
                                a.add (r);
                if (a.n == 0)
                    continue;
                md << "| " << d << " (" << noteName (kLowestKnobNote + d) << ") | " << s << " | " << ranges[rg] << " | " << a.n << " | " << juce::String (pct (a.sounds, a.n), 1)
                   << "% | " << medP90 (a.ms) << " | " << medP90 (a.silence) << " | " << medP90 (a.phrase) << " | " << juce::String (pct (a.wrong, a.n), 2) << "% / "
                   << juce::String (pct (a.wrong3, a.n), 2) << "% | " << a.octave << " |\n";
            }

    // Per take at the default (a check on the clock and the takes).
    md << "\n## Per take at the default (B3, detent 7)\n\n| take | notes | in zone | sounds | pick to sound | from silence | in a phrase | wrong first |\n|---|---|---|---|---|---|---|---|\n";
    for (size_t i = 0; i < jobs.size(); ++i)
        if (jobs[i].detent == kDefaultLatencyDetent)
        {
            Agg a;
            int all = 0;
            for (const auto& r : results[i])
            {
                ++all;
                if (r.inZone)
                    a.add (r);
            }
            md << "| " << takes[jobs[i].take].set << " " << takes[jobs[i].take].name << " | " << all << " | " << a.n << " | " << juce::String (pct (a.sounds, a.n), 1)
               << "% | " << medP90 (a.ms) << " | " << medP90 (a.silence) << " | " << medP90 (a.phrase) << " | " << a.wrong << " |\n";
        }
    md << juce::String::formatted ("\n(%.0f s)\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
    dir().getChildFile ("picks.md").replaceWithText (md);
    std::printf ("%s\n", md.toRawUTF8());
}

} // namespace v111
