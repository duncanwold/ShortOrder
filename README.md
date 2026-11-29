# ShortOrder

**The 8ms Guitar Synthesizer**, by Yacht Pockets.

## Author's note

Thank you for checking out my guitar synthesizer plugin, ShortOrder. I love guitar synthesizer pedals (the Electro-Harmonix Synth 9 pedal is currently in my main signal chain) but have always found them a bit hard to work with due to the latency at the low end. So I built ShortOrder to be very fast, and very playable. You start by setting your latency, with the tradeoff of losing some of the lower notes on your neck. Octaves and harmonizers get a big, full, and low sound back.

I hope you enjoy playing with ShortOrder as much as I enjoyed building it. Please [reach out](../../issues) and let me know what you think!

![ShortOrder](images/shortorder.png)

ShortOrder turns a guitar's pitch into a hard-snapped monophonic synth voice with a fixed, low latency that you set. It is a free, MIT-licensed plug-in for macOS (AU, VST3 and AAX for Pro Tools) with a standalone app.

**[Download the latest release](../../releases/latest)**

| Latency setting | Lowest note | Knob shows (median, pick to sound) | 68% of notes within | 95% of notes within | Notes that sound |
|---|---|---|---|---|---|
| Slowest | E3 | 11.7 ms | 10.6–12.8 ms | 9.5–16.4 ms | 100% |
| | G3 (open G) | 10.1 ms | 9.1–11.2 ms | 8.3–14.7 ms | 100% |
| Default | B3 (open B) | 8.4 ms | 7.4–9.5 ms | 6.7–12.8 ms | 100% |
| | E4 (open high E) | 6.8 ms | 5.8–7.8 ms | 5.1–10.9 ms | 100% |
| Fastest | A4 | 5.5 ms | 4.5–6.5 ms | 4.0–9.4 ms | 100% |

**The knob shows the measured time from the pick to the sound** of a new note: the median of about 1,200 to 3,900 real picked notes at each setting. Half the notes come sooner and half later. The spread is close to flat over one 2.7 ms reading step, plus a short tail of slower notes, so it is given as ranges of real notes rather than as a bell-curve sigma: the "68%" and "95%" columns are the middle 68% and 95% of the notes (the "1 sigma" and "2 sigma" ranges). Not counted: your interface's round trip, the DI, other plug-ins and the host's buffer. How it works, and how it was measured, is [below](#how-latency-works).

Every playable note gets the same delay at a given setting: most notes land within about ±1 ms of the knob's number, and a few take a reading or two longer. Notes below the lowest note are not tracked. To reach them, turn the knob left, or play higher and use Octave to drop the voice.

## The faceplate

- **Status (header):** `listening`, `tracking E4`, `too low – try octave` or `above board`.
- **Latency:** the large knob. Turn it right for less latency and a higher lowest note. It has 18 steps, one per semitone from E3 to A4, labelled at E3, the open G, B and high E strings, and A4. It shows the measured time in ms from the pick to the sound of a new note (the median).
- **Neck:** 21 frets of LEDs. Green frets play at the current setting. Orange shows the note you are playing (every position of it, since the plug-in cannot tell which string you're on). Blue shows Freeze's held notes. A ring marks a note below range, and an arrow marks one above the board.
- **Note Shape:**
  - **Sustain** (0–100%): how much of the guitar's natural fade the synth ignores while a note is detected.
  - **Retune** (Fast / Med / Slow): how quickly a note change glides to its new pitch.
  - **Release** (Fast / Med / Long): how long the last note holds after the guitar stops.
- **Voice:**
  - **Wave:** saw, square, NES lead, triangle, sine, half-sine, organ or folded.
  - **Octave:** 0, −1, −2 or −3.
- **Chord:**
  - **Freeze** holds your last 2–4 notes (set with **Size**) under the note you're playing. **HELD** lights while they hold.
  - **Harmonize** adds diatonic harmony in the **Key** you choose.
  - The box beside it shows the chord that's sounding.

A new pick within 100 ms of the last note glides in from that note.

## Install

Download from [Releases](../../releases/latest). Everything is signed and notarized.

**Installer:** open `ShortOrder-1.1.1-macOS.pkg`, click **Customize**, and choose the formats you want: AU, VST3, AAX or the standalone app.

**Zips:**

1. Unzip the zip for your format.
2. In Finder, press **Cmd + Shift + G** and go to the folder for your format:
   - AU: `/Library/Audio/Plug-Ins/Components`
   - VST3: `/Library/Audio/Plug-Ins/VST3`
   - AAX (Pro Tools): `/Library/Application Support/Avid/Audio/Plug-Ins`
   - Standalone: `/Applications`
3. Drag the plug-in or app into that folder.
4. Open your DAW, and rescan plug-ins if ShortOrder doesn't appear.

`ShortOrder-Install-Guide.md` on the release page has setup steps for Logic Pro, REAPER and the standalone app.

**Requirements:** macOS 11 or later on Apple silicon or Intel, and an audio interface with an instrument input.

**For the lowest total latency:**
- Set the interface buffer to 64 samples or lower. At 256 samples, the buffer alone adds about 11 ms.
- In Logic, turn on Low Latency Mode. Logic turns it off at every launch, so add its button to the control bar.
- Turn off direct or hardware monitoring on the interface.
- Use a clean, dry DI signal, with the guitar tuned to A440. ShortOrder snaps to the nearest semitone, so a string more than about 40 cents off can flip to the neighbouring note.

**Uninstall:** move whichever you installed to the Trash (Finder, **Cmd + Shift + G**, paste the path):

- `/Library/Audio/Plug-Ins/Components/ShortOrder.component`
- `/Library/Audio/Plug-Ins/VST3/ShortOrder.vst3`
- `/Library/Application Support/Avid/Audio/Plug-Ins/ShortOrder.aaxplugin`
- `/Applications/ShortOrder.app`

---

## How latency works

**The maths, briefly.**

- **The knob names the lowest note you want to play.** A single-note pitch detector has to see about two cycles of the lowest note it allows, so the knob sets a window of two periods of that note: L = 2 / f. (Each setting's f sits a little under its note, so a slightly flat note still reads.)
- **The synth plays half a window behind your input,** D = L / 2. The detector takes a reading every 128 samples (2.7 ms at 48 kHz), and each reading describes the middle of its window, so the voice waits half a window for it. That delay is the same for every note at a given setting. The plug-in reports no latency to your DAW; this delay is part of the sound.
- **A new note sounds about one window after the pick.** Its first confident reading is centred half a window after the pick, and the voice plays it half a window later: about L, plus up to one 2.7 ms reading step, depending on where the pick falls between two readings.
- **The spread.** That step is the jitter: spread evenly over 2.7 ms, it has a standard deviation of about 0.8 ms (2.7 / √12). A few notes take a reading or two more, which makes the tail.
- **Worked example, the default (B3):** f = 240.6 Hz, so L = 2 / 240.6 Hz = 8.3 ms and D = 4.1 ms. L is the guide for the lowest note; higher notes are often read a little sooner. Measured: 8.4 ms median (what the knob shows), 68% of notes within 7.4–9.5 ms, 95% within 6.7–12.8 ms.
- **Why the knob shows a measurement and not L.** At the slow end most notes come a little sooner than L (a note above the window's lowest note can be read before the whole window holds it): E3 shows 11.7 ms against L = 12.3. At the fast end the reading step weighs more: A4 shows 5.5 ms against L = 4.7.

**In practice.**

- **Lower note, longer window, later note.** Each semitone you move the lowest note down adds about 6% to the window and about 0.3 to 0.5 ms to the knob's number: 8.4 ms at B3, 10.1 ms at G3, 11.7 ms at E3.
- **Lead playing:** the default (B3) or faster. Every note from B3 (the open B string) up plays, on any string, and new notes speak in about 8.4 ms.
- **Fast runs up the neck:** E4 (6.8 ms) or A4 (5.5 ms). You give up every note below the knob's note: at A4, the high E string from the 5th fret up and the top of the neck on the B, G and D strings. The neck on the faceplate shows what still plays.
- **Lower lines:** set the knob to the lowest note you play. E3 (the slowest setting, 11.7 ms) plays E3 and up: the G, B and high E strings whole, the D string from the 2nd fret, the A string from the 7th and the low E from the 12th. For lower notes, the way ShortOrder was built around: play the line an octave or two higher, keep a short window, and use **Octave** to drop the voice.
- **In a phrase and from silence.** A new pitch takes about one window either way: after a rest, after a damped note, or over a note still ringing. Within a phrase, though, the voice is already sounding, and it follows your picking dynamics at the shorter delay D (4.1 ms at the default). Slides and legato notes change pitch only as fast as the detector can read the new note, and then glide in at the **Retune** speed (Fast doesn't glide).
- **Not quite every note right first.** About 5 notes in 100 sound a wrong note for a few milliseconds before the right one at the default, and about 7 in 100 at the slowest setting (E3).
- **What's not counted.** These figures are measured from the pick at the plug-in's input to the synth at its output. On top come your audio interface's round trip (usually about 3–6 ms at a 64-sample buffer), the DI, any other plug-ins on the track, and the host's buffer if your DAW adds one.

**How it was measured.** Offline, at the default settings, on about 1,200 to 3,900 picked notes per setting: the DI scale recordings of a public research dataset (two players), a Telecaster's DI plucks on every string, and two of my own test takes. The clock starts at the pick's edge in the input (the foot of the attack) and stops when the synth first sounds the right note. Every setting was measured at 44.1, 48 and 96 kHz (each recording resampled); the medians agree to within 0.1 ms, and the knob shows the one for your session's rate (the table is 48 kHz). Notes below each setting's lowest note aren't counted at that setting. Most of the notes are from that dataset; on my own Telecaster takes, notes came about 1 ms later than the knob shows (0.6 to 1.3 ms), mostly from the occasional wrong first note.

## Signal path

```
input -> mono -> YIN pitch detector -> quantizer (hysteresis, glide) -> oscillator (x1, 1/2, 1/4, 1/8)
      -> 5 kHz low-pass -> level (envelope follower, Sustain, Dynamics) -> chord tones -> voice gate
      -> headroom gain -> safety clip -> output
```

- **Detector:** YIN with FFT autocorrelation, evaluated every 128 samples at 48 kHz, and capped at 1400 Hz.
- **Quantizer:** snaps to the nearest semitone with 11.25-cent hysteresis, then glides at the Retune speed.
- **Level:** follows the delayed input, so the synth's dynamics track your picking.
- **Protections:** a set of rules keeps decaying notes from sputtering, jumping octaves or retriggering. They cover the release grace, harmonic lock, mute detection, the fall lock and the range edges.
- **Waves:** band-limited (PolyBLEP / PolyBLAMP) and loudness-matched.
- **Headroom:** the output is held under −1 dB from the clip knee by a predicted-peak gain.

The DSP in `Source/DSP/` depends on nothing in JUCE except `juce::dsp::FFT`. The code uses `gtt` as its internal name.

## Build from source

Requirements: macOS, CMake, Xcode command-line tools, and JUCE 8.0.12 installed locally. CMake looks in `~/JUCE-installed`, or wherever `-DCMAKE_PREFIX_PATH` points. The AAX build also needs Avid's AAX SDK at `~/AAX_SDK`, which is not included.

```
./build-install.sh        # build AU, VST3, Standalone (and AAX if the SDK is present); ad hoc sign; install AU and VST3; run auval
./run-tests.sh            # offline DSP tests
./release.sh --dry-run    # the full release flow, unsigned, into dist/dry-run/
```

Signed releases use `./release.sh` with a local `signing.env`, copied from `signing.env.example`.

The full test suite and the golden renders use DI recordings that are not in this repository. The tests that need them report the missing files.

## Parameters

There are ten host parameters, frozen at 1.0. Their IDs, ranges and choice order will not change, and new parameters will be added only at the end.

`latency`, `sustain`, `retuneSpeed`, `release`, `wave`, `octave`, `chordType`, `chordSize`, `chordKey`, `bypass`

AU: `aufx ShOr Ypkt`. Bundle ID: `com.yachtpockets.shortorder`.

## Credits and license

Built by Duncan Wold with Claude Code. Duncan directed the design and did the play-testing on guitar. The code and tests were written with Claude Code.

MIT (`LICENSE`). Third-party components are listed in `THIRD-PARTY-NOTICES.md`: JUCE 8 (building from source needs a JUCE licence or the AGPLv3), the VST3 SDK and Didact Gothic (OFL 1.1).

ShortOrder and Yacht Pockets are names of Duncan Wold. The MIT license covers the code, not the names: forks must use a different name and plugin ID.
