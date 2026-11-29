// v0.6: the Chord split (the three Chord parameters read into exactly the EngineParams of v0.5.11's 16-way Chord choice) and the
// latency knob's detents. Included by OfflineTests.cpp.

// The Chord split (v0.6): Chord (Off / Freeze / Harmonize) x Chord Size (2 / 3 / 4 notes) x Key (12) read, through
// legacyChordIndexFor, into exactly the EngineParams of v0.5.11's 16 choices: all 1 + 3 + 12 old choices are reached, each by the
// combinations the spec names (Freeze + size n = Freeze n, whatever the key; Harmonize + key k = Harmonize k, whatever the size;
// Off whatever both), and a v0.5.11 index restores onto the three and back. Audio: on a Freeze phrase (the memory phrase) and a
// Harmonize phrase (the regression phrase), every combination = the old choice, bit for bit.
void testChordSplit()
{
    auto paramsFor = [] (const ChordChoice& c) {
        EngineParams p;
        p.chordMode = c.mode;
        p.key = c.key;
        p.memoryNotes = c.memoryNotes;
        return p;
    };
    auto same = [] (const ChordChoice& a, const ChordChoice& b) { return a.mode == b.mode && a.key == b.key && a.memoryNotes == b.memoryNotes; };
    bool tableOk = true, roundOk = true;
    std::set<int> reached;
    juce::String table;
    for (int type = 0; type < kChordTypeChoices; ++type)
        for (int size = 0; size < kChordSizeChoices; ++size)
            for (int key = 0; key < kChordKeyChoices; ++key)
            {
                const int legacy = legacyChordIndexFor (type, size, key);
                const int want = type == 0 ? 0 : type == 1 ? freezeChoice (kMemoryNotesMin + size) : harmonizeChoice (key);
                tableOk = tableOk && legacy == want && same (chordChoiceForSplit (type, size, key), chordChoiceFor (want));
                reached.insert (legacy);
            }
    for (int k = 0; k < kChordChoices; ++k)
    {
        const auto s = chordSplitFor (k);
        const auto c = chordChoiceFor (k);
        roundOk = roundOk && legacyChordIndexFor (s.type, s.sizeIndex, s.keyIndex) == k && same (chordChoiceForSplit (s.type, s.sizeIndex, s.keyIndex), c);
        // Off keeps the defaults; Freeze keeps the default key, Harmonize the default size.
        roundOk = roundOk && (s.type == 1 || s.sizeIndex == kDefaultChordSize) && (s.type == 2 || s.keyIndex == kDefaultChordKey);
        table << "\n      " << k << " -> " << (s.type == 0 ? "Off" : s.type == 1 ? "Freeze" : "Harmonize") << ", " << (kMemoryNotesMin + s.sizeIndex) << " notes, "
              << keyLabel (s.keyIndex) << " -> mode " << (int) c.mode << " key " << c.key << " notes " << c.memoryNotes;
    }
    check (tableOk && (int) reached.size() == kChordChoices, juce::String::formatted ("Chord x Chord Size x Key: all %d combinations read as v0.5.11's choices, every one of the %d reached",
                                                                                     kChordTypeChoices * kChordSizeChoices * kChordKeyChoices, (int) reached.size()));
    check (roundOk, "each v0.5.11 Chord index restores onto the three and reads back as itself (Off / Freeze keep the default key, Off / Harmonize the default size)" + table);
    check (kDefaultChordSize == kDefaultMemoryNotes - kMemoryNotesMin && kDefaultChordKey == 0 && legacyChordIndexFor (0, kDefaultChordSize, kDefaultChordKey) == 0,
           "defaults: Chord Off, 3 notes, C maj / A min (= v0.5.11's default, Off)");

    // Audio: every combination on both phrases = the old choice's EngineParams through the engine, sample for sample.
    const auto freezeIn = memoryPhrase (kFs), harmonizeIn = regressionPhrase (kFs);
    std::vector<std::future<int>> diffs;
    for (int type = 0; type < kChordTypeChoices; ++type)
        for (int size = 0; size < kChordSizeChoices; ++size)
            for (int key = 0; key < kChordKeyChoices; key += (type == 2 ? 1 : 5))
                for (const auto* in : { &freezeIn, &harmonizeIn })
                    diffs.push_back (std::async (std::launch::async, [=, &paramsFor] {
                        const int legacy = type == 0 ? 0 : type == 1 ? freezeChoice (kMemoryNotesMin + size) : harmonizeChoice (key);
                        Engine a, b;
                        a.prepare (kFs, 64);
                        b.prepare (kFs, 64);
                        return compareSamples (runEngine (a, *in, paramsFor (chordChoiceForSplit (type, size, key))), runEngine (b, *in, chordChoiceParams (legacy))).values;
                    }));
    int bad = 0;
    for (auto& d : diffs)
        bad += d.get() > 0 ? 1 : 0;
    check (bad == 0, juce::String::formatted ("audio: %d renders (each combination on a Freeze phrase and a Harmonize phrase) identical to the old choice", (int) diffs.size()));
}

// v0.7: the latency parameter's host text (Latency.h, Params.cpp): the faceplate's ms with the unit, the measured pick to sound (1.1.1:
// "8.4 ms" at the default, 48 kHz, also the rate before one is known; 1.1.0 showed the voice's delay D, "4.1 ms"); at every detent and every
// common rate the text reads back as that detent's value exactly (text -> value -> text the same), every detent's text is its own; a
// value between detents, or any typed ms, reads back as the detent whose number is nearest.
void testLatencyText()
{
    check (latencyHostText (48000.0, defaultWindowHz()) == "8.4 ms" && latencyHostText (0.0, defaultWindowHz()) == "8.4 ms",
           juce::String ("the default reads \"") + latencyHostText (48000.0, defaultWindowHz()) + "\" at 48 kHz and before a rate is known (\""
               + latencyHostText (0.0, defaultWindowHz()) + "\")");

    bool roundTrip = true, unique = true, faceplate = true;
    juce::String table = "\n      k   Hz        host text @ 44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz";
    for (int k = 0; k < kLatencyDetents; ++k)
    {
        const float hz = latencyDetentHz (k);
        table << juce::String::formatted ("\n      %-2d %8.3f  ", k, hz);
        for (double fs : kCommonSampleRates)
        {
            const auto text = latencyHostText (fs, hz);
            const double ms = juce::String (text).getDoubleValue();
            const auto back = (float) latencyHzForMs (fs, ms);
            roundTrip = roundTrip && back == hz && latencyHostText (fs, back) == text;
            faceplate = faceplate && text == latencyMsText (fs, hz) + " ms";
            for (int j = 0; j < k; ++j)
                unique = unique && latencyHostText (fs, latencyDetentHz (j)) != text;
            table << " " << juce::String (text).paddedLeft (' ', 7);
        }
    }
    check (roundTrip, "text -> value at every detent and every common rate: exactly the detent's value, and its text again" + table);
    check (unique, "every detent's text is its own at every common rate");
    check (faceplate, "the host text is the faceplate's readout (latencyMsText) with \" ms\"");

    // Between detents (and typed values): halfway's text sits between its neighbours' numbers and reads back as one of the two
    // neighbours (the nearer number); any typed ms is a detent; out of range clamps to the ends.
    bool between = true;
    for (double fs : kCommonSampleRates)
        for (int k = 0; k + 1 < kLatencyDetents; ++k)
        {
            const double hz = std::sqrt ((double) latencyDetentHz (k) * latencyDetentHz (k + 1));
            const double ms = measuredLatencyMs (fs, hz), lo = measuredDetentMs (fs, k + 1), hi = measuredDetentMs (fs, k);
            const auto back = (float) latencyHzForMs (fs, juce::String (latencyHostText (fs, hz)).getDoubleValue());
            between = between && ms < hi && ms > lo && std::abs (ms - 0.5 * (lo + hi)) < 1e-3
                      && (std::equal_to<float>() (back, latencyDetentHz (k)) || std::equal_to<float>() (back, latencyDetentHz (k + 1)));
        }
    bool typed = true;
    for (double fs : kCommonSampleRates)
        for (double ms = 0.05; ms < 30.0; ms += 0.05)
        {
            const auto back = (float) latencyHzForMs (fs, ms);
            const int k = nearestLatencyDetent (back);
            typed = typed && std::equal_to<float>() (back, latencyDetentHz (k));
            for (int j = 0; j < kLatencyDetents; ++j)
                typed = typed && std::abs (measuredDetentMs (fs, k) - ms) <= std::abs (measuredDetentMs (fs, j) - ms);
        }
    const bool clamped = std::equal_to<float>() ((float) latencyHzForMs (48000.0, 50.0), (float) kWindowMinHz)
                         && std::equal_to<float>() ((float) latencyHzForMs (48000.0, 1.0), (float) kWindowMaxHz)
                         && std::equal_to<float>() ((float) latencyHzForMs (48000.0, 0.0), (float) kWindowMaxHz);
    check (between && typed && clamped, "between detents: the number halfway between the neighbours', reading back as one of them; any typed ms (0.05 .. 30) "
                                        "reads back as the detent with the nearest number; 50 ms / 1 ms / 0 clamp to the range's ends");
}

// The latency knob's detents (v0.6, Latency.h; 1.1.1: 18, E3 .. A4): k = 0 / 3 / 7 / 17 exactly the window's minimum (E3) / the G3
// detent (1.1.0's minimum) / the default / the top, equal ratios in between (3 steps E3 .. G3, 4 steps G3 .. B3, 10 steps B3 .. A4),
// detents 3 .. 17 bit for bit 1.1.0's 0 .. 14; each detent's lowest reliable note (the fretboard's) is E3 + k at every common rate,
// also after the parameter's skewed normalised round trip; turning right (k up) lowers the latency at every rate; the readout text
// at 44.1 / 48 / 96 kHz at the default, both ends and the labelled detents; a value between detents sits at its true position.
void testLatencyDetents()
{
    const double windowMin = kWindowMinHz, windowMax = kWindowMaxHz;
    const auto range = latencyRange(); // the parameter's range (Params.cpp)
    const float kE3 = latencyDetentHz (0), kG3 = latencyDetentHz (kG3LatencyDetent), kB3 = latencyDetentHz (kDefaultLatencyDetent),
                kA4 = latencyDetentHz (kLatencyDetents - 1);
    const bool exact = kE3 == (float) windowMin && kG3 == (float) g3WindowHz() && kB3 == defaultWindowHz() && kA4 == (float) windowMax
                       && kLatencyDetents == 18 && kG3LatencyDetent == 3 && kDefaultLatencyDetent == 7;
    check (exact, juce::String::formatted ("18 detents; k = 0 / 3 / 7 / 17 = %.9g / %.9g / %.9g / %.9g Hz: exactly the window's minimum (E3), the G3 detent, "
                                           "the default and the top", kE3, kG3, kB3, kA4));

    // 1.1.0's 15 detents, as it computed them (G3 its minimum): detents 3 .. 17 are the same floats.
    bool same = true;
    {
        const double lo = g3WindowHz(), mid = (double) defaultWindowHz(), hi = kWindowMaxHz;
        for (int k = 0; k < 15; ++k)
        {
            const float old = k == 0 ? (float) lo : k == 4 ? defaultWindowHz() : k == 14 ? (float) hi
                              : k < 4 ? (float) (lo * std::pow (mid / lo, (double) k / 4)) : (float) (mid * std::pow (hi / mid, (double) (k - 4) / 10));
            same = same && std::equal_to<float>() (old, latencyDetentHz (kG3LatencyDetent + k));
        }
    }
    check (same, "detents 3 .. 17 are 1.1.0's detents 0 .. 14 bit for bit (a session saved at one of them is at a detent still)");

    bool ratios = true;
    const double bottom = std::pow ((double) kG3 / kE3, 1.0 / 3.0), low = std::pow ((double) kB3 / kG3, 0.25), high = std::pow ((double) kA4 / kB3, 0.1);
    for (int k = 1; k < kLatencyDetents; ++k)
        ratios = ratios && std::abs ((double) latencyDetentHz (k) / latencyDetentHz (k - 1) / (k <= 3 ? bottom : k <= 7 ? low : high) - 1.0) < 1e-6;
    check (ratios, juce::String::formatted ("equal ratios per step: x%.5f (E3 .. G3, 3 steps, %.2f c), x%.5f (G3 .. B3, 4 steps), x%.5f (B3 .. A4, 10 steps)", bottom,
                                            1200.0 * std::log2 (bottom), low, high));

    bool notes = true, monotone = true, positions = true;
    juce::String table = "\n      k  note     Hz        shown @ 44.1 / 48 / 96 kHz (L, D at 48)   (lowest reliable at 44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz)";
    for (int k = 0; k < kLatencyDetents; ++k)
    {
        const float hz = latencyDetentHz (k);
        const float roundTrip = range.convertFrom0to1 (range.convertTo0to1 (hz));
        juce::String lows;
        for (double fs : kCommonSampleRates)
        {
            const int n = lowestReliableNote (fs, hz);
            notes = notes && n == kLowestKnobNote + k && lowestReliableNote (fs, roundTrip) == n;
            lows << n << " ";
            if (k > 0)
                monotone = monotone && voiceDelayFor (fs, hz) <= voiceDelayFor (fs, latencyDetentHz (k - 1))
                           && measuredDetentMs (fs, k) < measuredDetentMs (fs, k - 1) && latencyMsText (fs, hz) != latencyMsText (fs, latencyDetentHz (k - 1))
                           && std::stod (latencyMsText (fs, hz)) < std::stod (latencyMsText (fs, latencyDetentHz (k - 1)));
        }
        positions = positions && std::abs (latencyKnobPosition (hz) - k) < 1e-5 && nearestLatencyDetent (hz) == k && nearestLatencyDetent (roundTrip) == k;
        table << juce::String::formatted ("\n      %-2d %-4s %8.3f   %4s / %4s / %4s (%.2f, %.2f)   (", k, (pitchClassName (kLowestKnobNote + k) + juce::String ((kLowestKnobNote + k) / 12 - 1)).toRawUTF8(),
                                          hz, latencyMsText (44100.0, hz).c_str(), latencyMsText (48000.0, hz).c_str(), latencyMsText (96000.0, hz).c_str(),
                                          windowMs (48000.0, hz), voiceDelayMs (48000.0, hz))
              << lows.trim() << ")";
    }
    check (notes, "every detent's lowest reliable note is E3 + k at every common rate (also after the parameter's normalised round trip); none nudged" + table);
    check (monotone && windowMs (48000.0, kA4) < windowMs (48000.0, kE3), "turning right (k up) lowers the latency at every common rate: L 12.3 ms (k = 0) .. 4.7 ms (k = 17) at 48 kHz, and the number shown "
                                                                                 "(the measured median) falls at every step, every rate");
    check (positions, "each detent sits at its own position on the knob (and the nearest detent to its value is itself)");

    // The readout text (1.1.1: the measured median, kMeasuredPickToSoundMs) at 44.1 / 48 / 96 kHz: the default, both ends, the labelled
    // detents. L is twice D exactly.
    struct Want { int k; const char* t441; const char* t48; const char* t96; };
    const Want wants[] = { { 0, "11.7", "11.7", "11.6" }, { 3, "10.2", "10.1", "10.1" }, { 7, "8.5", "8.4", "8.4" }, { 12, "6.8", "6.8", "6.8" },
                           { 17, "5.6", "5.5", "5.5" } };
    bool text = true;
    juce::String got;
    for (const auto& w : wants)
    {
        const float hz = latencyDetentHz (w.k);
        text = text && latencyMsText (44100.0, hz) == w.t441 && latencyMsText (48000.0, hz) == w.t48 && latencyMsText (96000.0, hz) == w.t96
               && std::abs (windowMs (48000.0, hz) - 2.0 * voiceDelayMs (48000.0, hz)) < 1e-12
               && latencyHostText (48000.0, hz) == std::string (w.t48) + " ms";
        got << juce::String::formatted (" k %d: %s / %s / %s;", w.k, latencyMsText (44100.0, hz).c_str(), latencyMsText (48000.0, hz).c_str(), latencyMsText (96000.0, hz).c_str());
    }
    std::vector<int> labels (std::begin (kLatencyLabelDetents), std::end (kLatencyLabelDetents));
    text = text && labels == std::vector<int> { 0, 3, 7, 12, 17 };
    check (text, "readout (44.1 / 48 / 96 kHz) at the labelled detents E3 G3 B3 (default) E4 A4:" + got);

    // The host's normalised mapping (LatencyRange.h): 1.1.0's own from 0.05 up, bit for bit (a 1.1.0 automation lane there plays what
    // it did), monotone, E3 at 0 and A4 at 1, the default at 1.1.0's normalised value.
    {
        const auto v110 = latencyRangeV110();
        bool same = true, monotone = true;
        float prev = 0.0f;
        int sameCount = 0;
        for (int i = 0; i <= 100000; ++i)
        {
            const float p = (float) i / 100000.0f;
            const float hz = range.convertFrom0to1 (p);
            monotone = monotone && (i == 0 || hz > prev);
            prev = hz;
            if (p >= kLatencyCompatNorm)
            {
                same = same && std::equal_to<float>() (hz, v110.convertFrom0to1 (p));
                ++sameCount;
            }
        }
        const float d = range.convertTo0to1 (defaultWindowHz()), dOld = v110.convertTo0to1 (defaultWindowHz());
        const bool ends = std::equal_to<float>() (range.convertFrom0to1 (0.0f), (float) kWindowMinHz) && std::equal_to<float>() (range.convertFrom0to1 (1.0f), (float) kWindowMaxHz);
        check (same && monotone && ends && std::equal_to<float>() (d, dOld),
               juce::String::formatted ("host mapping: 1.1.0's bit for bit at %d values from %.2f up (%.2f Hz and up), monotone, %.0f Hz at 0, %.2f Hz at 1, the default at %.6f "
                                        "(1.1.0 %.6f); 1.1.0's G3 end (0) now plays %.0f Hz",
                                        sameCount, (double) kLatencyCompatNorm, (double) range.convertFrom0to1 (kLatencyCompatNorm), (double) range.convertFrom0to1 (0.0f),
                                        (double) range.convertFrom0to1 (1.0f), (double) d, (double) dOld, (double) range.convertFrom0to1 (0.0f)));
    }

    // Between detents (a host's automation): the true position, the true latency and the true lowest note.
    for (int k : { 1, kG3LatencyDetent + 6 })
    {
        const float between = std::sqrt (latencyDetentHz (k) * latencyDetentHz (k + 1)); // halfway (geometrically) between two detents
        const double pos = latencyKnobPosition (between);
        check (std::abs (pos - (k + 0.5)) < 1e-4 && latencyKnobAngle (pos) > latencyKnobAngle (k) && latencyKnobAngle (pos) < latencyKnobAngle (k + 1)
                   && std::abs (latencyKnobAngle (0) + 135.0) < 1e-9 && std::abs (latencyKnobAngle (kLatencyDetents - 1) - 135.0) < 1e-9,
               juce::String::formatted ("%.2f Hz (between detents %d and %d) sits at position %.3f (%.1f deg), %s ms, lowest note %d", between, k, k + 1, pos,
                                        latencyKnobAngle (pos), latencyMsText (48000.0, between).c_str(), lowestReliableNote (48000.0, between)));
    }
}
