# B-Side factory bank: sound specification (S4b, extended to 64 by 8.22)

The 64 programs of Exitium B-Side's factory bank: A1 to B8 (S4b, described by the sections up to "Coverage") and C1 to H8
("The bank of 64", the last section). The first 16 programs of the bank (`presets/bside/factory/<slot>-<name>.json`, embedded at
build time; contract: `docs/architecture.md` 8.21.2 and 8.22). This file is the written specification the programs
were drafted from, the rules they are measured against, and the measurements that show each program does
what its line says. The owner auditions the bank (the S4 audition gate). The numbers show what a program
does (registers, pitches, levels, spectra); they do not say how it sounds, and nothing here claims that.

All names are our own: no brand, part number, nickname of a chip or machine, name of a tune, game,
composer, demo group or tracker, and nothing that reads as a reference to one. The repository's hashed
name check (`scripts/preflight/docs-check.sh`) covers `presets/` and this file.

## Layout

| Group | Theme |
|---|---|
| A | A1 Init, then leads (A2 to A4), basses (A5, A6) and the two table arpeggios (A7, A8) |
| B | Percussion (B1 to B3), pads (B4, B5), a sound effect (B6), a Dual layer (B7) and a Split (B8) |
| C to H | The 48 programs of 8.22: see "The bank of 64" below (before it, slots 16 to 63 held the default program) |

The bank is 64 slots of 8 x 8, all designed since 8.22 (`makeBankFromFiles` still fills a slot that has no file
with Init). The sections from here to "Coverage" describe A1 to B8 as of the third audition; the tests of those
sections now run over 64 programs (`Bank: 64 programs A1 to H8 in slot order ...`).

## Programs

Key mode: W = Whole, D = Dual, S = Split (split point G3, MIDI 55; Lower below, Upper at or above).
Every program is Model B unless named. "What it does" says what the program is made of (settings and
table rows); "Listen for" is an instruction to the listener, not a claim. Parameter IDs are in
`PartParamList.h`; the table format is `docs/architecture.md` 8.6 as amended by 8.13 to 8.16.

| Slot | Name | Category | Key mode | What it does | Listen for |
|---|---|---|---|---|---|
| A1 | Init | Init | W | Every parameter at its default: one pulse oscillator at 50 % through the low-pass at register 1024; the starting point and the level reference | Play a chord and compare the level of every other program with it |
| A2 | Moving Pulse | Lead | W | Pulse lead, Solo with Legato glide (`porta.time` 0.232; 0.3 before the second audition). The pulse lane sets the width to 768 and ping-pongs it between 768 and 3328 at 40 per tick; the wave lane holds the key's pitch for 8 ticks and then alternates it by +-0.2 semitone every three ticks (a six-tick period) | Hold one key for two seconds and follow whether the tone changes while you hold it; play two keys legato and follow the pitch between them |
| A3 | Synced Climb | Lead | W | Hard-sync lead: oscillator 2 (sawtooth) synced to oscillator 1, which is silent (waveform Off) and runs at the key's pitch as the sync source. The wave lane of oscillator 2 steps its pitch from +3 to +24 semitones above the key and back down, one semitone every two ticks | Hold one key for two seconds and follow how the pitch relation between the two oscillators moves |
| A4 | Glass Ring | Lead | W | Triangle on oscillator 1, ring-modulated by oscillator 3 for the first ten ticks (the wave lane sets the ring bit, then clears it); oscillator 3 is a silent ring source (a triangle with no gate) whose pitch the wave3 lane drops from +10.5 to +8.5 to +6.5 semitones above the key. The envelope decays from 15 to a sustain of 11. Not through the filter | Play one key and compare its first quarter second with the rest of the held note |
| A5 | Closing Door | Bass | W | Filter bass: sawtooth plus a pulse an octave down through the low-pass (resonance 9, base cutoff 1800); the filter lane sweeps the cutoff down by 75 per tick for 20 ticks and stops; `vel.cutoff` 0.6 lowers the cutoff for softer keys; Solo | Play the same low key softly and hard and compare how open the filter starts |
| A6 | Blip Bass | Bass | W | Pulse bass, width 512 (12.5 %), no filter (oscillator 1 is not routed through it), Solo. The wave lane plays the first two ticks one octave up (+12) and then the key's pitch | Play a low key and listen to its first forty milliseconds |
| A7 | Major Steps | Arpeggio | W | Chip arpeggio in the wave lane (the shell's arpeggiator is off): one key steps +0 +4 +7 +12 +7 +4 semitones, one pitch per tick, repeating; tick rate Tempo, 12 ticks per beat, multiplier 1; pulse width 25 %. The note-off clears the gate and ends the lane | Hold C4 for four seconds, then change `arp.tempo` and play it again |
| A8 | Minor Steps | Arpeggio | W | The minor counterpart: +0 +3 +7 +10 +12 +10 +7 +3, tick multiplier 2 (twice the rate of A7), and the pulse lane ping-pongs the width between 640 and 3200 at 128 per tick | Hold C4 for four seconds and compare the pace and the width movement with A7 |
| B1 | Short Kick | Percussion | W | One noise tick (tick 0, `=C7`) and then a triangle whose pitch falls by table `=55 =43 =36 =33 =31 =29 =28 =27` over eight ticks of 9.98 ms (tick multiplier 2) to 38.9 Hz; absolute pitches, so every key plays the same drum; decay 8, sustain 0; oscillator 2 doubles oscillator 1 in phase (the level) | Play three different keys and compare the drum |
| B2 | Dry Snare | Percussion | W | Noise and pulse alternate by table (`noise =D7`, `pulse =G3`, `noise =C7`, `pulse =E3`, then `noise =B6` held, the gate cleared at tick 10), pulse width 1536, tick multiplier 2; absolute pitches; oscillator 2 doubles oscillator 1 in phase (the level); the restart section is `mode classic`, `lead 2`, as drafted (restored once Clean stopped waiting, see "Percussion in time") | Play three different keys and compare the drum |
| B3 | Tick Hat | Percussion | W | Noise at `=E7` through the high-pass (cutoff 500, resonance 2), decay 6, sustain 0: decay only; oscillators 2 and 3 double oscillator 1 in phase, also through the high-pass (the level); the restart section is `mode off` (see "After the owner's audition") | Play eight hits and follow how long each one rings |
| B4 | Slow Saw Pad | Pad | W | Model A, Per Note: three sawtooths detuned by -14, 0 and +14 cents through the low-pass (cutoff 900, resonance 5); attack 9, sustain 12, release 9 | Play a four-note chord and follow how the sound arrives |
| B5 | Shared Chord Pad | Pad | W | Model A, Shared: a sawtooth and a 35 % pulse (+7 cents) of every note into one low-pass (cutoff 1100, resonance 6); attack 8, sustain 12, release 9 | Play the four-note chord in this program and in B4 and compare how the chord sounds against the single notes |
| B6 | Band Sweep | Sound FX | W | Noise through the band-pass (resonance 10); the filter lane sets the cutoff to 100 and adds 16 per tick for 120 ticks (to 2020); attack 5, release 11 (2.4 s nominal) | Hold a key for three seconds and then let go, and follow the sweep and the end |
| B7 | Pulse Over Pad | Dual | D | Lower: its own copy of the earlier pulse lead (Model B, pan -0.6): the pulse sweep of A2 (768 to 3328, +40 per tick) with the vibrato A2 had before the owner's audition (starts after 15 ticks, +-20 cents every 2 ticks, 12.53 Hz), no glide, cutoff 1500 resonance 3, `mix.level` -7.5; Upper: a Model A pad of two sawtooths at -10 and +10 cents (pan +0.6); both parts play every key | Play a chord and follow which side each layer is on |
| B8 | Bass And Lead | Split | S | Lower (below G3): the bass of A5; Upper (G3 and above): its own copy of the earlier pulse lead (the same table as B7's Lower: vibrato after 15 ticks at 12.53 Hz, not A2's 8 ticks and 8.35 Hz) with a glide (`porta.time` 0.3, Legato; A2's is 0.232); both Solo | Play low keys with one hand and a melody above G3 with the other |

## Standard phrases and level groups

Every program is measured with the phrase of its category (`tests/bside/integration/BankSound.h`), at
velocity 100, 48 kHz, the default master volume (-6 dB) and the fixed output trim (-6.02 dB), rendered
through the real preset path (`PresetManager::selectProgram` on `BSideProcessor`). Levels are measured with
the output limiter **off**, so the rule compares programs and not the limiter. The phrases are Vintage's
(`docs/factory-sounds.md`) where B-Side has the same categories; the two B-Side ones are fixed by the
contract (8.21.2).

| Phrase | Categories | Notes |
|---|---|---|
| Chord | Init, Pad, Sound FX, Dual | C4 E4 G4 C5 held 3 s |
| Melody | Lead | eight legato notes G4 to G5, 0.35 s each (each note-off 10 ms after the next note-on) |
| Bass line | Bass | eight staccato notes C2 to C3, 0.3 s apart (0.22 s held) |
| Percussion | Percussion | eight hits of C3 (note 48), 0.25 s apart, each held 0.2 s |
| Arpeggio | Arpeggio | C4 held 4 s: one key plays the chord |
| Split phrase | Split | ten staccato bass notes C2 to C3 below the split point with C4 E4 G4 held 3 s above |

**Level groups** (8.21.2 after the drafting): *sustained* (Lead, Pad, Sound FX, Dual, Split, and the table
arpeggios A7 and A8: one held voice), *percussive* (Percussion) and *bass* (Bass). Init is the reference and
belongs to no group.

**Level offsets** (8.21.2 after the owner's audition; `kLevelOffsetDb` in `BankSound.h`, the test and the hidden
render read it): a program may sit a set number of dB above its group's target, by the owner's ear.

| Slot | Name | Group | Offset dB |
|---|---|---|---|
| B1 | Short Kick | percussive | +4.5 (+3 before the second audition) |
| B2 | Dry Snare | percussive | +1.5 (0 before) |
| B3 | Tick Hat | percussive | +2.0 (+3.5 before the third audition, +5 before the second) |
| B4 | Slow Saw Pad | sustained | +3 |
| every other program | | | 0 |

B1, B2 and B3 are judged by their peak (the offset applies to the peak target; the percussive group has no program with offset 0 any more, and its target is the sustained group's median peak), B4 by its RMS. The sustained
group's median RMS is unchanged by leaving B4 out (-32.02 dB over the nine programs with offset 0); its
median phrase peak, the percussion target, moves from -20.44 to -20.47 dBFS (the 5th of nine peaks, A4's).
The headroom checks (rule 2) are unchanged.

**Level rule** (enforced over the embedded bank by `BankTests.cpp`, one test case over the 16 programs):

1. Loudness = unweighted RMS of both channels from the first note-on to the last note-off of the standard
   phrase. Each sustained and bass program is within 2 dB of its group's median RMS plus its offset (below).
   **Percussion is judged by its peak:** a drum's phrase peak is within 2 dB of the median phrase peak of the
   sustained group plus its offset, so a drum hit sits as loud as a lead note. A group's median is taken over
   its programs with offset 0.
2. An eight-note chord (C3 E3 G3 C4 E4 G4 C5 E5) at velocity 127, held 2 s: neither its RMS (from 0.55 s)
   nor its peak is more than 3 dB above Init's (Init: -19.49 dB RMS, -10.11 dBFS peak, so the limits are
   -16.49 dB and -7.11 dBFS), and its peak is below 0 dBFS. For percussion the check is only "below 0 dBFS
   with two keys down" (C3 and C4 at velocity 127, held 2 s): eight identical fixed-pitch hits summing in
   phase is not a playing situation and must not set the level.
3. The standard phrase peaks below 0 dBFS, and with the limiter **on** at its defaults (ceiling -1 dBFS,
   knee from -4 dBFS) it stays below the knee, so the limiter never shapes a factory sound played normally.
4. Also tested for every program in the same case: it loads (the selected slot holds the file's program), is
   finite, is not silent (peak above -50 dBFS, RMS above -60 dB; the drums play eight short hits, so
   Vintage's -40 dB would not fit them), is below -80 dBFS (10 ms windows, mean removed) from the end of the
   tail the processor reports, for the phrase and for one key held 1 s, and that tail is at most max (1 s, twice)
   the time it sounds (8.23; "The reported tail (8.23)" below), saves and restores its state (every parameter and both tables the same, and saving
   again gives the same bytes), and, applied over three held keys, releases them to silence.

Levels are trimmed with `mix.level` (a smoothed per-part gain, -24 to +6 dB; the chip's volume register
cannot trim, 8.21.2). Master volume, the limiter switch and its ceiling are session settings, not part of
a program. The programs' own sounds were drafted first; `mix.level` was then set so that the phrase RMS
lands on its group's target (sustained -32.0 dB, bass -33.5 dB) and a drum's phrase peak on the sustained
group's median peak (-20.44 dBFS), within the limits of rule 2. A3 is the program held closest by rule 2 (its
chord peak is the highest relative to its phrase).

**Raised in their content: B1, B2 and B3.** The drums needed +10.2, +11.2 and +5.7 dB on their drafted
`mix.level` (-2.3, -3.4 and +6.0), so B1 and B2 would have ended at +7.9 and +7.8 and B3 at +11.7 dB, beyond
`mix.level`'s +6 dB. Their chip volume is at 15 already, their envelopes start at full level (attack 0) and
the peak of a decay-only hit does not depend on the sustain, so none of those can raise them. What does:
**oscillator 2 doubles oscillator 1**: the same parameters (`osc2.*` as `osc1.*`) and a `[wave2]` lane that
is a copy of `[wave1]` (B2 also `[pulse2]` as `[pulse1]`), so the two oscillators get the same register writes
on the same cycles and sum in phase (+6.0 dB at the output, measured). The trims are then +1.9, +1.7 and
+5.6 dB. Each drum's test of what its row says was run again and passes unchanged, and now also checks that
oscillator 2's seven registers and envelope counter equal oscillator 1's at every 1 ms read (`Bank B1`,
`Bank B2`, `Bank B3`). After the owner's audition B3 doubles with oscillators 2 and 3 (the third oscillator
is a further +3.4 dB), see below.

### Measured figures

From `bside_metrics.tsv` of the hidden render (below), macOS arm64, 2026-11-25, after the third audition (the B3 row changed: `mix.level` 4.2 to 2.7, offset +3.5 to +2.0; the rows of B1 and B2 are those of the second audition; A2's glide does not move its phrase figures).
`mix.level` is Lower / Upper in dB. Phrase RMS and peak with the limiter off. The chord is the eight-note
chord of rule 2, for percussion the two-key chord (its RMS from 0.55 s says nothing for a drum, whose hits
are over by then). The deviation is from the group's median RMS plus the offset, for percussion from the
sustained group's median peak plus the offset; the offset column is `kLevelOffsetDb`.

| Slot | File | Name | Category | Group | Offset dB | `mix.level` | Phrase RMS dB | Phrase peak dBFS | Deviation dB | Chord peak dBFS | Chord RMS dB | Reported tail s | Phrase peak, limiter on |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| A1 | A1-init | Init | Init | reference | 0 | 0 | -23.53 | -16.83 |  | -10.11 | -19.49 | 0.61 | -16.83 |
| A2 | A2-moving-pulse | Moving Pulse | Lead | sustained | 0 | -1.5 | -31.97 | -25.71 | +0.06 (RMS) | -24.69 | -30.49 | 0.50 | -25.71 |
| A3 | A3-synced-climb | Synced Climb | Lead | sustained | 0 | +2.2 | -32.05 | -20.37 | -0.02 (RMS) | -8.53 | -22.54 | 0.50 | -20.37 |
| A4 | A4-glass-ring | Glass Ring | Lead | sustained | 0 | +4.3 | -31.99 | -20.47 | +0.04 (RMS) | -11.28 | -22.67 | 0.72 | -20.47 |
| A5 | A5-closing-door | Closing Door | Bass | bass | 0 | -1.2 | -33.52 | -21.53 | -0.01 (RMS) | -20.81 | -31.32 | 0.34 | -21.53 |
| A6 | A6-blip-bass | Blip Bass | Bass | bass | 0 | +1.6 | -33.50 | -24.08 | +0.01 (RMS) | -22.85 | -32.77 | 0.22 | -24.08 |
| A7 | A7-major-steps | Major Steps | Arpeggio | sustained | 0 | -1.3 | -32.03 | -25.62 | -0.01 (RMS) | -10.88 | -21.49 | 0.34 | -25.62 |
| A8 | A8-minor-steps | Minor Steps | Arpeggio | sustained | 0 | -2.2 | -31.99 | -26.89 | +0.03 (RMS) | -10.18 | -20.22 | 0.34 | -26.89 |
| B1 | B1-short-kick | Short Kick | Percussion | percussive | +4.5 | +6.0 | -30.89 | -16.23 | -0.26 (peak) | -9.58 (two keys) | -92.84 | 0.61 | -16.23 |
| B2 | B2-dry-snare | Dry Snare | Percussion | percussive | +1.5 | +3.2 | -32.54 | -18.97 | -0.00 (peak) | -12.29 (two keys) | -88.06 | 0.61 | -18.97 |
| B3 | B3-tick-hat | Tick Hat | Percussion | percussive | +2.0 | +2.7 | -36.04 | -18.47 | -0.00 (peak) | -11.77 (two keys) | -106.91 | 0.61 | -18.47 |
| B4 | B4-slow-saw-pad | Slow Saw Pad | Pad | sustained | +3 | -3.1 | -29.01 | -15.66 | +0.01 (RMS) | -10.81 | -26.46 | 2.25 | -15.66 |
| B5 | B5-shared-chord-pad | Shared Chord Pad | Pad | sustained | 0 | -2.4 | -32.04 | -18.60 | -0.02 (RMS) | -18.18 | -43.37 | 2.25 | -18.60 |
| B6 | B6-band-sweep | Band Sweep | Sound FX | sustained | 0 | +2.7 | -32.02 | -15.87 | +0.00 (RMS) | -12.26 | -28.60 | 7.20 | -15.87 |
| B7 | B7-pulse-over-pad | Pulse Over Pad | Dual | sustained | 0 | -7.5 / -7.5 | -31.97 | -20.40 | +0.06 (RMS) | -15.49 | -28.62 | 2.25 | -20.40 |
| B8 | B8-bass-and-lead | Bass And Lead | Split | sustained | 0 | -4 / -4 | -32.03 | -21.22 | -0.00 (RMS) | -21.62 | -30.65 | 0.50 | -21.22 |

Targets (programs with offset 0): sustained median RMS -32.02 dB, bass median RMS -33.51 dB, sustained median
phrase peak -20.47 dBFS (the percussion target; A4's, the 5th of the nine sustained peaks with offset 0). With
the offsets the targets are B1 -15.97 dBFS (peak), B2 -18.97 dBFS (peak), B3 -18.47 dBFS (peak; -16.97 before the third audition) and B4 -29.02 dB (RMS).
Loudest phrase peak: B4, -15.66 dBFS (B6 -15.87, B1 -16.23, B3 -18.47; the limiter's knee is at -4 dBFS). Highest eight-note chord peak of the
designed programs: A3, -8.53 dBFS, 1.42 dB inside the -7.11 dBFS limit (Init's own is -10.11 dBFS); then A8
(-10.18) and A7 (-10.88). A3's chord is the sum of eight sawtooths whose accumulators all start at the same
cycle, so their peaks coincide. Before this rule the drums and the arpeggios were trimmed 13 dB below the
leads by that eight-note chord (eight identical absolute-pitch hits, in phase); with two keys a drum peaks at
-13.7 dBFS or below.

The level rule with offsets can fail (figures of the first audition round's offsets, +5 for B3; not repeated for the third audition's +2.0, whose test is the same code): B3 with `mix.level` 2.5 dB lower (+3.1) fails the level test with a
deviation of -2.60 dB from its target plus offset (-15.47 dBFS), and B4 at its earlier `mix.level` (-6.1,
before its +3 dB offset) with a deviation of -3.0 dB from -29.02 dB (both run on 2026-11-25, then restored).

### Cost of the tests

The level test is the one case that renders every program (about 12 s of the new default time on this
Mac); the per-program tests below take 0.1 to 0.6 s each.

## What each program does, measured

Registers are read back from the chip of the part's newest voice (`chain.chip().registerValue`) after every
1 ms block while the program plays, through the real processor (`probe` in `BankSound.h`; `VS_BANK_VERBOSE=1`
prints the series). A tick index n is the n-th tick the voice has run (tick 0 is the note-on tick). Tick
period at the default 50 Hz system clock: 19 656 cycles = 19.95 ms (multiplier 1), 9 828 cycles = 9.98 ms
(multiplier 2). Pitches are the frequency register F times clock / 2^24, compared with the note's
equal-tempered frequency to within one register step (0.059 Hz). Each line is a test in `BankTests.cpp`
(`Bank A2` ... `Bank B8`).

- **A2** (note C4, held 1.6 s). Pulse width register per tick, ticks 0 to 71: `768 808 848 ... 3288 3328
  3288 3248 ... 3048` (+40 per tick from tick 1, 3328 at tick 64, then back down at -40). Pitch of
  oscillator 1: constant for ticks 0 to 7 (159.6 ms), then in cents against the key `+19.7 +19.7 +19.7 -20.3
  -20.3 -20.3` repeating (the register's step is 0.4 cent) from tick 8: a six-tick period, 119.7 ms, 8.35 Hz.
  Before the owner's audition: constant for ticks 0 to 14 (299.3 ms), `+19.7 +19.7 -20.3 -20.3` from tick 15,
  a four-tick period, 79.8 ms, 12.53 Hz. Assign mode Solo and `porta.time` 0.232 (0.3 before the second audition, see there), Legato glide. The
  test presses C4 at 0.1 s, G4 at 0.4 s and lets go of C4 at 0.41 s, renders to 0.8 s, and reads the frequency register of the voice every
  1 ms (48 samples). It uses the program's own `porta.time` (it set 0.3 explicitly until the review; the control run sets 0). The window is
  the 401 reads from the second note-on to the end of the 0.8 s render, not 0.4 to 0.9 s after the second note-on. In it the pitch is between
  0.5 and 6.5 semitones above C4 for 150 reads (150 ms), against 0 with `porta.time` 0 (and 272 reads with 0.3; the figure of 251 reads that
  stood here fitted neither). The first read is +0.20 semitones (C4 with the table's vibrato at +20 cents) and the last is +7.19 (G4 with the
  vibrato at +19 cents: the glide has arrived, the 0.2 is the vibrato, not part of the interval). With 0.3 the last read was +7.08: the
  glide had not finished its approach, and 7.08 is not "0.2 + 7" of any table step.
- **A3** (C4, 1.5 s). Oscillator 2's control register 0x23 (sawtooth, sync, gate), oscillator 1's 0x00 with F
  at C4 (261.63 Hz). Oscillator 2 above oscillator 1 per tick, in semitones: `3 3 4 4 5 5 ... 24 24 23 23 22
  22 ...` (two ticks per step, up to +24 at ticks 42 and 43, then down). The same note with the table's
  `+sync` removed (through `PresetManager::setTable`): bit 1 is clear and the octave-band energies of the
  steady part (0.2 to 1.0 s) differ by up to 31.1 dB (centroid 4427 Hz with sync, 4498 Hz without).
- **A4** (C4, 1.0 s). Oscillator 1's control per tick: `0x15` for ticks 0 to 9, `0x11` from tick 10 (ring
  bit cleared); its pitch never moves. Oscillator 3's control `0x10` (triangle, no gate) and its frequency per
  tick: `479.8 479.8 479.8 427.5 427.5 427.5 380.8 ...` Hz (+10.5, +8.5, +6.5 semitones above C4). The same
  note with `+ring` removed: first 60 to 200 ms, spectral centroid 3896 Hz with ring and 589 Hz without
  (octave-band difference up to 39.0 dB); 0.5 to 1.0 s, 584 Hz in both (difference 0.0 dB).
- **A5** (C4, 1.0 s). Oscillator 1 `0x21` (sawtooth), oscillator 2 `0x41` (pulse) at 130.8 Hz (an octave
  below), mode Low, resonance 9, filters oscillators 1 and 2. Cutoff register per tick at velocity 100:
  `1594 1519 1444 ... 244 169 169 169 ...` (-75 per tick for 20 ticks, then constant). The cutoff at tick 0
  for velocity 127, 100, 64 and 20: `1725 1594 1420 1207`. Spectral centroid 2971 Hz in 0.06 to 0.25 s and
  695 Hz in 0.6 to 1.0 s of the audio.
- **A6** (C4, 0.3 s). Oscillator 1 frequency: 523.24 Hz at ticks 0 and 1, 261.62 Hz from tick 2 (the blip lasts
  39.0 ms, two ticks of 19.95 ms, to within the 1 ms of the read; before the owner's audition 523.24 Hz at tick 0
  only and 19.0 ms); pulse width register 512 (12.5 %);
  routing bit for oscillator 1 clear (`routing` = 6: oscillators 2 and 3 only, and neither sounds).
- **A7** (C4, 1.2 s). Semitones above the key per tick: `0 4 7 12 7 4` repeating for 24 ticks. Tick period
  41 052 cycles = 41.67 ms at 120 bpm (`arp.tempo`; the host gave no tempo), equal to the formula clock x 60
  / (bpm x 12 x 1); at 90 bpm the period is 120/90 as long. `arp.mode` is Off. One key: one voice sounds,
  and four different frequency registers appear. After the note-off the gate is clear and the pitch no
  longer moves.
- **A8** (C4, 1.0 s). Semitones per tick: `0 3 7 10 12 10 7 3` repeating for 40 ticks; the tick period is
  exactly half of A7's (20 526 cycles); pulse width register `640 768 896 ... 2560` (+128 per tick from tick
  1), 3200 at tick 20, 3072 at tick 21.
- **B1** (keys 36 and 60, 0.3 s). Oscillator 1 control `0x81` (noise, gate) at tick 0, `0x11` after; frequency
  per tick: `2093.0 196.0 98.0 65.4 55.0 49.0 43.6 41.2 38.9 38.9 ...` Hz (the fall is -1897, -98, -32.6, -10.4,
  -6.0, -5.4, -2.4, -2.3 Hz per tick, then none); before the owner's audition `2093.0 329.6 196.0 130.8 98.0 82.4
  73.4 73.4 ...`; the same for both keys. Envelope registers `0x08 0x08`. Oscillator 2's
  seven registers and envelope counter equal oscillator 1's at every read (the doubling).
- **B2** (key 48, 0.3 s). Oscillator 1 control per tick: `81 41 81 41 81 81 81 81 81 81 80 80 80 80` (noise,
  pulse, noise, pulse, noise ... then the gate cleared at tick 10); pitches `=D7 =G3 =C7 =E3 =B6`; pulse
  width 1536. Oscillator 2 equals oscillator 1 at every read (the doubling).
- **B3** (key 48, 0.5 s). Control `0x81`, F at `=E7` (2637.0 Hz; `=C7`, 2093.0 Hz, before the owner's audition),
  envelope registers `0x06 0x06`, mode High (4), cutoff register 500 and resonance 2 (1500 and 0 before),
  oscillators 1, 2 and 3 routed (`routing` 7), oscillators 2 and 3 equal to oscillator 1 at every read (the
  doubling). The envelope counter peaks at 253 at 3 ms, is at or below 128 at 37 ms, at or below 16 at 120 ms
  and 0 at 208 ms (the key goes up at 500 ms); the audio's RMS in the 150 ms before the key goes up is -91.7 dB
  with its DC and -102.0 dB without (-107.2 dB at the level before the owner's audition, which was measured with
  its DC; the test's bound is -100 dB and the test now takes the RMS with the window's mean removed, see
  "After the owner's audition"). 85 % of the energy of the note (0.05 to 0.3 s) is at or above 4 kHz (centroid
  11 052 Hz; 99 % and 13 730 Hz before).
- **B4** (chord, 1.2 s). `chip.model` Model A and `filter.topology` Per Note in the parameters the audio
  thread used; the newest voice's own filter reports Model A. Three oscillators `0x21`; the detune of
  oscillators 1 and 3 against 2: -14.0 and +13.9 cents. Mode Low, resonance 5, all three routed; attack
  nibble 9 (register `0x90`); the envelope counter reaches 200 of 255 at 199 ms.
- **B5** (chord). Model A, Shared in the parameters used; with the chord held there are four voices, and the
  part's shared filter reports Model A, mode Low (`0x10`), resonance 6, cutoff register 1100. The same chord
  with the topology set to Per Note: RMS -26.81 dB against -33.34 dB Shared (6.5 dB apart; octave bands differ
  by up to 7.5 dB).
- **B6** (C4, 2.7 s then 4 s). Control `0x81`, mode Band (2), routing 1, resonance 10; cutoff register
  `100 + 16 x tick` up to tick 120 (2020), read at ticks 0, 15 ... 120: `100 340 580 820 1060 1300 1540 1780
  2020`; release nibble 11; after the note-off the envelope counter is below 32 of 255 after 1.05 s.
- **B7** (keys 60 and 64). Key mode Dual; `chip.model` Lower Model B, Upper Model A; pan -0.6 and +0.6; both
  parts hold voices for both keys (60 and 64). Lower oscillator 1 control `0x41` and pulse width `768 + 40 x
  tick`; Upper oscillators 1 and 2 `0x21`, oscillator 3 `0x00`. With only the Lower part audible the left
  channel is 7.1 dB above the right; with only the Upper part audible the right is 6.9 dB above the left.
- **B8** (keys 48, 64 and the pair 54 and 55). Key mode Split, split point 55; both parts Solo. With the
  keys 48, 64, 54 and 55 pressed together Lower sounds 54 and Upper sounds 55 (Lower below the split point,
  Upper at or above). One key each: 48 sounds one voice in Lower and none in Upper; 64 the reverse. Lower:
  oscillator 1 `0x21`, oscillator 2 `0x41`, the cutoff falls by 75 per tick. Upper: control `0x41`, pulse
  width `768 + 40 x tick`, pitch constant to tick 14 and moving at tick 16.

## After the owner's audition (2026-11-25)

The owner's verdicts are in `docs/architecture.md` 8.21.2 ("After the owner's audition"). What changed, measured
before (the bank as the audition had it) and after (macOS arm64, 2026-11-25, `bside_metrics.tsv` and the register
and timing figures of the tests; every number is a measurement, none says how a program sounds).

| Program | Before | After |
|---|---|---|
| A2 Moving Pulse | vibrato starts after 15 ticks = 299.3 ms; period 4 ticks = 79.8 ms, 12.53 Hz | starts after 8 ticks = 159.6 ms (-46.7 %); period 6 ticks = 119.7 ms, 8.35 Hz (-33.4 %). `mix.level` -1.5 (unchanged), phrase RMS -31.97 dB, peak -25.71 dBFS (both unchanged) |
| A6 Blip Bass | octave blip lasts 1 tick, measured 19.0 ms | 2 ticks, measured 39.0 ms (x2.05); nothing else changed. `mix.level` +1.6 (unchanged), phrase RMS -33.51 to -33.50 dB, peak -24.02 to -24.08 dBFS |
| B1 Short Kick | `mix.level` +1.9, phrase peak -20.45 dBFS, RMS -34.94 dB; triangle `=64 =55 =48 =43 =40 =38` (329.6 Hz to 73.4 Hz in six ticks); energy 0 to 125 Hz -4.24 dB (re the sum of the nine bands) | `mix.level` +4.8, peak -17.43 dBFS (target -17.47), RMS -32.09 dB; triangle `=55 =43 =36 =33 =31 =29 =28 =27` (196 Hz to 38.9 Hz in eight ticks); 0 to 125 Hz -2.13 dB; length 270 ms against 265 ms (below) |
| B3 Tick Hat | `mix.level` +5.6, peak -20.37 dBFS, RMS -40.38 dB; two oscillators at `=C7`, high-pass cutoff 1500 resonance 0, `[restart]` classic lead 2 | `mix.level` +5.6, peak -15.57 dBFS (target -15.47), RMS -33.14 dB; three oscillators at `=E7`, cutoff 500 resonance 2, `[restart]` `mode off` |
| B4 Slow Saw Pad | `mix.level` -6.1, RMS -32.01 dB, peak -18.66 dBFS, chord peak -13.81 dBFS, chord RMS -29.46 dB | `mix.level` -3.1, RMS -29.01 dB (target -29.02), peak -15.66 dBFS, chord peak -10.81 dBFS (limit -7.11), chord RMS -26.46 dB (limit -16.49) |

`mix.level` stayed inside -24 to +6 dB; B3 is raised in its content (the third oscillator and the lower cutoff
give +5.0 dB of peak at an unchanged `mix.level`), B1 needed only the trim. Octave-band energies of the phrase
(dB re the sum; bands 0 to 125 Hz, 125 to 250, 250 to 500, 500 to 1k, 1k to 2k, 2k to 4k, 4k to 8k, 8k to 16k,
above 16k):

| | 0 | 125 | 250 | 500 | 1k | 2k | 4k | 8k | 16k |
|---|---|---|---|---|---|---|---|---|---|
| B1 before | -4.2 | -5.6 | -6.6 | -17.2 | -17.1 | -15.8 | -15.3 | -15.9 | -19.6 |
| B1 after | -2.1 | -6.5 | -15.9 | -16.6 | -17.0 | -16.1 | -15.6 | -15.3 | -18.8 |
| B3 before | -38.7 | -51.5 | -48.5 | -45.3 | -35.4 | -22.7 | -12.2 | -2.4 | -4.4 |
| B3 after | -33.6 | -48.5 | -46.0 | -33.7 | -20.7 | -9.1 | -4.0 | -5.9 | -6.7 |

B1's length is the time from a single hit's note-on (held 0.2 s) to the end of the last 5 ms of audio whose RMS is
within 43 dB of the hit's sample peak: 265 ms before, 270 ms after (the envelope is unchanged: decay 8); the test
asks for at most 1.5 times the earlier length.

### Second audition (2026-11-25): A2's glide and the kit balance

The owner's verdicts are in `docs/architecture.md` 8.21.2 ("Second audition"): A6, B1, B3 and B4 are right; A2's glide to
the played note is about 40 % faster; the kit balance (the three drums together) becomes B1 +4.5 dB, B2 +1.5 dB,
B3 +3.5 dB. Measured on macOS arm64, 2026-11-25.

**A2.** Only `porta.time` changed, 0.3 to 0.232 (the glide's 99 % time `5 x porta.time^2` s: 0.450 to 0.269 s). Measured
by the test `Bank A2 Moving Pulse` on a legato octave step (C4 held, C5 pressed 0.3 s later; osc 1's frequency register read
every 0.25 ms from the second note-on):

| | before (0.3) | after (0.232) |
|---|---|---|
| until within 50 cents of the played note | 279.5 ms | 166.2 ms (-40.5 %) |
| first sample within 10 cents of the played note | 399.2 ms | 215.2 ms (-46.1 %) |

The 10-cent figure is not the one that scales with the glide: the table's vibrato (+-20 cents once it has started, 159.6 ms
after the note-on) takes the pitch in and out of a 10-cent window, so the first crossing jumps with the vibrato's phase
(for `porta.time` 0.230, 0.232 and 0.235 it is 211, 215 and 280 ms; the 50-cent time is 163, 166 and 170 ms). The test
gates the 50-cent time at 167.7 ms (60 % of 279.5) within 4 ms and reports the 10-cent one. Nothing else in A2 changed:
phrase RMS -31.97 dB and peak -25.71 dBFS as before, the octave-band energies identical to 0.1 dB. B7's pulse lead has no
glide, and B8's lead is its own table; neither changed.

**Kit balance.** The tables of the drums are unchanged; only `mix.level` moved (B1 4.8 to 6.0, B2 1.7 to 3.2, B3 5.6 to
4.2). Targets: the sustained group's median phrase peak (-20.47 dBFS) plus the offset.

| | offset | target peak | `mix.level` before / after | peak before / after dBFS | RMS before / after dB | deviation after |
|---|---|---|---|---|---|---|
| B1 Short Kick | +4.5 | -15.97 | +4.8 / +6.0 | -17.43 / -16.23 | -32.09 / -30.89 | -0.26 dB |
| B2 Dry Snare | +1.5 | -18.97 | +1.7 / +3.2 | -20.47 / -18.97 | -34.04 / -32.54 | 0.00 dB |
| B3 Tick Hat | +3.5 (+2.0 after the third audition) | -16.97 (-18.47) | +5.6 / +4.2 (+2.7) | -15.57 / -16.97 (-18.47) | -33.14 / -34.54 (-36.04) | 0.00 dB |

B1 is at the top of `mix.level`'s range (+6 dB), 0.26 dB under its target, which is inside the test's 2 dB and which
`mix.level` cannot close. Raising B1 in content was tried and rejected (the files are not kept): a third oscillator
doubling the other two (`osc3.*` as `osc2.*`, a copy of `[wave2]` as `[wave3]`, `mix.level` +2.7) gave a peak of -16.01 dBFS
but a hit-to-hit peak spread of 1.09 dB, over the gate's 1 dB (0.84 dB with two oscillators), and a third oscillator on the
triangle alone gave 1.32 dB. A change that moves the spread is also a change of character, so B1 keeps its content and
sits 0.26 dB short.

Octave-band energies of the phrase (dB re the sum; 0 to 125 Hz, 125 to 250, 250 to 500, 500 to 1k, 1k to 2k, 2k to 4k,
4k to 8k, 8k to 16k, above 16k) are identical before and after, to the 0.1 dB the table prints, as the tables are unchanged:

| | 0 | 125 | 250 | 500 | 1k | 2k | 4k | 8k | 16k |
|---|---|---|---|---|---|---|---|---|---|
| B1 | -2.1 | -6.5 | -15.9 | -16.6 | -17.0 | -16.1 | -15.6 | -15.3 | -18.8 |
| B2 | -11.2 | -3.7 | -8.6 | -10.8 | -11.8 | -12.3 | -12.2 | -12.2 | -15.1 |
| B3 | -33.6 | -48.5 | -46.0 | -33.7 | -20.7 | -9.1 | -4.0 | -5.9 | -6.7 |

Lengths are unchanged (B1 270 ms; the reported tail 0.61 s). Percussion in time, after (onset ms / peak dBFS; every gate
holds; an onset is counted from -30 dB of each hit's own peak, so the onsets did not move, B1's are identical to the
table below):

| Program | Hit 1 | Hit 2 | Hit 3 | Hit 4 | Hit 5 | Hit 6 | Hit 7 | Hit 8 | Spread |
|---|---|---|---|---|---|---|---|---|---|
| B1 | 0.56 / -16.58 | 0.65 / -16.76 | 0.60 / -16.23 | 0.62 / -16.93 | 0.56 / -16.30 | 0.60 / -17.07 | 0.56 / -16.91 | 0.54 / -16.56 | 0.10 ms, 0.84 dB |
| B2 | 0.56 / -19.29 | 0.67 / -18.97 | 0.71 / -19.52 | 0.67 / -19.63 | 0.73 / -19.39 | 0.56 / -19.77 | 0.62 / -19.08 | 0.62 / -19.39 | 0.17 ms, 0.80 dB |
| B3 (second audition) | 0.90 / -17.26 | 0.81 / -17.45 | 0.67 / -17.49 | 0.67 / -16.97 | 0.67 / -17.35 | 0.58 / -17.26 | 0.62 / -17.22 | 0.65 / -17.60 | 0.31 ms, 0.62 dB |
| B3 (third audition) | 0.90 / -18.76 | 0.81 / -18.95 | 0.67 / -18.99 | 0.67 / -18.47 | 0.67 / -18.85 | 0.58 / -18.76 | 0.62 / -18.72 | 0.65 / -19.10 | 0.31 ms, 0.63 dB |

Mean onset delays: B1 0.59 ms, B2 0.64 ms, B3 0.70 ms. The two-key headroom peaks are -9.58 (B1), -12.29 (B2) and
-10.27 dBFS (B3; -11.77 after the third audition). Goldens: `prog_a2_moving_pulse` and `prog_b2_dry_snare` are regenerated (A2: the glide; B2: +1.5 dB);
A5, A7, B4 and B7 are byte-identical, B1 and B3 have no golden. Each regenerated golden fails on a changed parameter
(A2 with `porta.time` 0.3, the old sound: cells over 3 dB 2.4 %, 245 % of the limit; B2 with `mix.level` 0: 94 % of
cells, level 3.2 dB).

### Third audition (2026-11-25): the hat 1.5 dB down

The owner's verdict (`docs/architecture.md` 8.21.2, "Third audition"): A2 is right; the hat goes down another 1.5 dB, B3's
offset becomes +2.0 dB, and with that the kit and the bank are accepted. Only `mix.level` of B3 moved, 4.2 to 2.7 dB (the table
and the content are unchanged), so every spectral figure of B3 and its onsets are those of the second audition. Measured on
macOS arm64, 2026-11-25 (`bside_metrics.tsv`, `Bank B1 to B3 in time ...`, `Bank B3 Tick Hat ...`):

| | offset | target peak | `mix.level` before / after | peak before / after dBFS | RMS before / after dB | deviation after | two-key chord peak before / after dBFS |
|---|---|---|---|---|---|---|---|
| B3 Tick Hat | +3.5 / +2.0 | -16.97 / -18.47 | +4.2 / +2.7 | -16.97 / -18.47 | -34.54 / -36.04 | 0.00 dB | -10.27 / -11.77 |

The level test, the in-time gate, the headroom check, the limiter-knee check and the silence check of B3 pass at the new level.
Percussion in time, B3 after the third audition (onset ms / peak dBFS; the onsets are those of the table below):

| Program | Hit 1 | Hit 2 | Hit 3 | Hit 4 | Hit 5 | Hit 6 | Hit 7 | Hit 8 | Spread |
|---|---|---|---|---|---|---|---|---|---|
| B3 | 0.90 / -18.76 | 0.81 / -18.95 | 0.67 / -18.99 | 0.67 / -18.47 | 0.67 / -18.85 | 0.58 / -18.76 | 0.62 / -18.72 | 0.65 / -19.10 | 0.31 ms, 0.63 dB |

Mean onset delay B3 0.70 ms (unchanged), reported tail 0.61 s. The loudest phrase peak of the bank stays B4's (-15.66 dBFS);
B3's is now below B1's (-16.23) and B6's (-15.87). The kit of the three drums: peaks -16.23, -18.97 and -18.47 dBFS, each on its target
plus offset (B1 0.26 dB short, the rest 0.00). The silence check of B3 measures -94.6 dB over its last 150 ms with the DC, -104.9 dB with the
mean removed, and a mean of -95.0 dBFS (see "The silence check of B3").

### Percussion in time (B1 to B3)

The gate (`Bank B1 to B3 in time ...`, `BankTests.cpp`): over the eight hits of the percussion phrase (0.25 s apart,
each held 0.2 s, rendered through the real processor with the limiter off), per hit the onset is the first sample
(of either channel) at or above -30 dB of that hit's peak, counted from the hit's note-on (the hit's window runs to
the next note-on), and the peak is that hit's sample peak. Every hit's onset within 1 ms of the others', every
hit's peak within 1 dB of the others', and the three drums' mean onset delays within 2 ms. Per hit, onset in ms /
peak in dBFS:

| Program | Hit 1 | Hit 2 | Hit 3 | Hit 4 | Hit 5 | Hit 6 | Hit 7 | Hit 8 | Spread |
|---|---|---|---|---|---|---|---|---|---|
| B1 before | 0.56 / -20.68 | 0.54 / -20.73 | 0.67 / -21.08 | 0.65 / -20.45 | 0.58 / -21.68 | 0.62 / -20.74 | 0.67 / -20.90 | 0.62 / -21.08 | 0.12 ms, 1.23 dB |
| B2 before and after | 0.56 / -20.79 | 0.67 / -20.47 | 0.71 / -21.02 | 0.67 / -21.13 | 0.73 / -20.89 | 0.56 / -21.27 | 0.62 / -20.58 | 0.62 / -20.89 | 0.17 ms, 0.80 dB |
| B3 before | 1.04 / -24.02 | **33.94** / -21.94 | 0.71 / -21.50 | **33.96** / -20.37 | 0.75 / -21.37 | **33.92** / -21.31 | 0.75 / -20.82 | **33.94** / -21.57 | 33.25 ms, 3.64 dB |
| B1 after | 0.56 / -17.78 | 0.65 / -17.96 | 0.60 / -17.43 | 0.62 / -18.13 | 0.56 / -17.50 | 0.60 / -18.27 | 0.56 / -18.11 | 0.54 / -17.76 | 0.10 ms, 0.84 dB |
| B3 after | 0.90 / -15.86 | 0.81 / -16.05 | 0.67 / -16.09 | 0.67 / -15.57 | 0.67 / -15.95 | 0.58 / -15.86 | 0.62 / -15.82 | 0.65 / -16.20 | 0.31 ms, 0.62 dB |

Mean onset delays after: B1 0.59 ms, B2 0.64 ms, B3 0.70 ms (the three drums within 0.11 ms); the largest single
onset is 0.90 ms (B3's first hit). These are the times from the note-on to the point where a hit reaches -30 dB
of its peak (attack 0).

**Diagnosis of B3 (the audition round).** Hits 2, 4, 6 and 8 began 33.9 ms after their note-on, hits 1, 3, 5,
7 at 0.7 to 1.0 ms: the envelope counter read back every millisecond stayed at 0 for 32 ms with the gate set and
then rose: 33.3 ms is 32 768 cycles, the wait of the envelope's rate counter. The hits that waited had come to the
note-on 42 ms after their voice went idle (idle at 258 ms, note-on at 300 ms), more than the full lead of
`[restart] mode classic, lead 2` (2 ticks of 19.95 ms = 39.9 ms), and `ProgramEngine::noteOn` cleared the envelope
counters under Clean only for a note without the full lead. With `lead 4` (79.9 ms) the same wait appeared on a hit
0.5 s (second hit) and 0.7 s (fourth hit) after the previous one (notes held 0.2 s, B3 with two oscillators). B2
(tick multiplier 2, lead 2 = 20 ms) showed it at spacings of 0.35, 0.5 and 0.7 s; B1 at no spacing from 0.125 to
1.0 s. The first hit of the old B3 (-24.02 dBFS) equals every hit when the hits are 1.0 s apart (the voice is back
at its power-on state), 3 dB below the hits that follow it in the phrase. For the audition B2 and B3 were given
`[restart]` `mode off` (a note on a voice with no restart state was always cleared).

**The mechanism, proven in the engine (S4b, after the audition).** The round above inferred that the restart
state, once older than the lead, should leave the envelope ready and that only the missing clear was at fault. An
engine-and-chip test (`ProgramEngineChipTests.cpp`, "Clean never waits: the mechanism") shows why the lead cannot
help: the restart state's `sr 00` (release rate 0, match position 8) keeps the idle voice's rate counter looping over
positions 0 to 8 for as long as it is idle (a ten-cycle loop: 8 is held one more cycle with its reset pending), so
an old restart state is not a fixed state. The note's gate edge starts the envelope's two-step phase pipeline,
whose first step sets the compare to the **decay** match (decay 6: 266) and whose second sets the attack match
(attack 0: 8). When the note's cycle finds the counter AT 8 with its reset not yet pending, the first step moves it
to 9 under the decay compare, the second sets the compare to 8 with the counter at 10, and the counter runs through
all 32 767 positions before it meets 8 again: the attack's first step comes 32 771 cycles after the note instead of
fewer than 16 (12 with the clear; both models, leads 2, 4 and 8 alike; one phase in ten). It needs an attack-0 tone (a longer attack's
match is above the loop) whose decay is not 0. The writes that matter are the note's gate (its pipeline), on the
note's cycle; the counter's phase at that cycle depends only on how long the voice has been idle, which the spacing
of the hits sets. A clear on the note's cycle before tick 0's writes therefore cures it (the counter starts at 0
and is at 2 when the attack match arrives): the contract's remedy is right, the inferred cause ("the lead was
thought to suffice") is what was wrong.

**The fix: Clean never waits (8.21.2).** Under Clean the engine clears the envelope counters of all three
oscillators at every note start, full lead or not (`ProgramEngine::noteOn`; Precondition and Authentic unchanged).
The gate (`Clean never waits: every hit starts as soon as the first ...`, `bside_unit`, engine and chip, digital
only, about 2.8 s): restart modes off, classic and phase, leads 1 to 8, spacings 0.125, 0.25, 0.35, 0.5, 0.7 and
1.0 s, Models A and B, two attack-0 tones (B3's hat, a host-envelope pulse), five hits each (576 cases): every
onset within 1 ms of the first hit's. Before the fix the largest difference was 33.25 ms (64 cases: the hat at
0.7 and 1.0 s in modes classic and phase); after it 0.10 ms. The former hidden test (B3's old restart section, two
hits 0.5 s apart) is now a default test: 33.04 ms before, 0.90 / 0.67 ms after.

**B2 back to its drafted restart section** (`mode classic`, `lead 2`, as on commit 7d78b61; the owner kept it as
drafted). Six hits held 0.2 s at each spacing, through the processor (`Bank B2 in time at wider spacings`, a
default test), onset ms per hit:

| B2, spacing | Hit 1 | Hit 2 | Hit 3 | Hit 4 | Hit 5 | Hit 6 | Largest difference |
|---|---|---|---|---|---|---|---|
| 0.35 s, engine before the fix | 0.56 | 0.65 | 0.65 | **33.83** | 0.65 | 0.69 | 33.27 ms |
| 0.35 s, after | 0.56 | 0.65 | 0.65 | 0.58 | 0.65 | 0.69 | 0.12 ms |
| 0.5 s, engine before the fix | 0.56 | 0.71 | **33.83** | 0.67 | 0.65 | 0.69 | 33.27 ms |
| 0.5 s, after | 0.56 | 0.71 | 0.73 | 0.67 | 0.65 | 0.69 | 0.17 ms |
| 0.7 s, engine before the fix | 0.56 | **33.81** | 0.67 | 0.60 | 0.75 | 0.69 | 33.25 ms |
| 0.7 s, after | 0.56 | 0.65 | 0.67 | 0.62 | 0.75 | 0.69 | 0.19 ms |

The percussion phrase's B2 line above is unchanged by the restored section (the same eight onsets and peaks), and
so is B2's render golden (every feature 0.000 from the reference). B3 keeps `mode off` (the owner's audition
verdict). Under Precondition and Authentic a note does not clear the counters (8.6.4), so the wait can still
happen there; the drums were not measured under them.

**Peaks.** The peak of a noise hit depends on which values of the noise register fall in its loudest few
milliseconds, so it varies from hit to hit by an amount that depends on the content (B3 with `=C7`, cutoff 1500,
two oscillators: 3.64 dB spread; B1 with its previous table: 1.23 dB) and on the spacing of the hits. The values
above are what the gate phrase gives with the content now in the bank; they are deterministic (the render is),
and the bank was chosen among variants for a peak spread under 1 dB with some margin (B3 0.62 dB, B1 0.84 dB, B2
0.80 dB). At other spacings of the same hits (re-measured in the review, `[.s4b-measure]`: spacings 0.125, 0.15, 0.2, 0.25, 0.3,
0.4, 0.5, 0.7 and 1.0 s, notes held 0.8 of the spacing and, from 0.3 s on, also 0.2 s; B3 at its level after the third audition) the peak
spread is 0.83 to 2.14 dB for B1 (2.14 dB at 0.2 s held 0.16 s; 0.84 dB at 0.25 s), 0.75 to 1.47 dB for B2 (and 0 at 1.0 s held 0.2 s) and
0.62 to 1.58 dB for B3 (1.58 dB at 0.15 s; 0 at 1.0 s). The hold changes the figure only for B2 at 1.0 s (1.06 dB held 0.8 s, 0 held 0.2 s).
The earlier statement (0.8 to 1.9 dB for B1, 0.7 to 1.5 dB for B2, 0.7 to 1.6 dB for B3) missed the 0.2 s spacing for B1. The onset spread
over the same cases stays at or below 0.90 ms (B3 at 0.125 s), inside the 1 ms bound; B1's and B2's are 0.62 ms or below; only the phrase of the contract is gated.

**The gate can fail.** On the previous bank the same test reported the B3 line above (onset spread 33.25 ms, peak
spread 3.64 dB; it also failed B1's 1 dB peak bound with 1.23 dB), and a second default test feeds the measurement
a synthetic late hit (34 ms) and a weak one (3 dB) and checks that it sees both.

**The silence check of B3.** `Bank B3 Tick Hat` asks that the audio of the last 150 ms before the key goes up
(350 to 500 ms after the note-on) be below -100 dB. The measure is the RMS of that window with its mean
removed, the threshold the same -100 dB. Reason (a measurement): the window holds a constant DC, the slow tail (the
board's 1.2 Hz high-pass: e-fold every 0.13 s) of the DC that the envelope pushed through during the hit; it grows with the
drum's level and with the number of oscillators (B3's DC residual in the window: -111.9 dB with one oscillator, -99.9 dB with two
and -92.9 dB with three at the same cutoff, against peaks of -25.8, -19.8 and -16.4 dBFS), and it had been -107.2 dB at the level
before the owner's audition. At the level of the second audition (`mix.level` 4.2) the window measured -102.0 dB with the mean
removed and -91.7 dB with it; at the third audition's (2.7) it measures -104.9 dB and -94.6 dB, and the mean is -95.0 dBFS.
Nothing in the window moves.

With the mean removed the RMS would pass any constant offset (review, W1). The same test therefore also asks that the absolute value of the
window's mean (the larger of the two channels) be below -80 dBFS (the DC tail is 15 dB under that). It can fail: with a constant 5.0e-4
added to the left channel before the measure (a temporary edit, reverted), the RMS check passed (-104.9 dB) and the mean bound failed
(-66.3 dBFS, against -80).

## The measuring and rendering tool

`tests/bside/integration/BankSound.h` holds the phrases, the measurements and the register probe; the
enforcing tests (`BankTests.cpp`) and the hidden render (`BankRender.cpp`) both use it, so both measure the
same thing. It includes nothing of Vintage (Vintage's figure enters as a documented constant, below).

```
VS_RENDER_DIR=<dir> build/<dir>/tests/bside/BSideTests "Render bside_bank*"
```

(hidden, `[.render]`) writes one WAV per program (`<slot>-<name>.wav`, the phrase plus up to 4 s of release, 48
kHz, 24 bit), `bside_audition.wav` (all 16 with 0.4 s of silence between them), `bside_index.txt` (start
time of each program) and `bside_metrics.tsv` (per program: `mix.level`, peak, RMS and its deviation from
the group median, for percussion the peak's from the sustained median peak, spectral centroid, the chord's
peak and RMS (for percussion the two-key chord's), the reported tail, the phrase and chord
peaks with the limiter on, and the energy of nine octave bands, dB re the sum, 0 to 125 Hz ... above 16 kHz).
Nothing is written without `VS_RENDER_DIR`, and never into the repository. With `VS_BANK_DIR=<folder>` the
render reads program files from that folder (named like the factory files) instead of the embedded bank, so a
draft can be measured without rebuilding. The audition files are rendered with the limiter on at its
defaults, as a new instance plays; the table is also printed to the console.

## The `kChipGain` calibration (8.21.2)

`kChipGain` (`source/bside/engine/Part.h`) is the one gain between the chip's units and the part's output.
8.21.1 calibrated it so that one note of Init at velocity 1 peaked at -12 dBFS at the part's output on Model
B. 8.21.2 moves it once, to the rule: B-Side's Init, on the Chord phrase (C4 E4 G4 C5 held 3 s, velocity
100), measures within 1 dB of Exitium Vintage Synth's Init on the same phrase, unweighted RMS of both
channels from the first note-on to the last note-off, so the two instruments sit at the same loudness in a
session; the eight-note chord's headroom still holds, and if both could not, the headroom would win.

How both were measured: the real plugin processor, 48 kHz, real-time path, block size 256, velocity 100,
output limiter off, master volume at its default (-6 dB), the fixed output trim (-6.02 dB), unweighted RMS of
both channels.

| | Vintage's Init | B-Side's Init, old `kChipGain` 0.9739 | B-Side's Init, new `kChipGain` 1.2822 |
|---|---|---|---|
| Chord phrase, RMS | -23.530 dB | -25.920 dB | -23.531 dB |
| Chord phrase, peak | -10.660 dBFS | -19.218 dBFS | -16.829 dBFS |
| Eight-note chord at velocity 127, peak | -6.993 dBFS | -12.500 dBFS | -10.111 dBFS |
| Eight-note chord, RMS from 0.55 s | -20.535 dB | | -19.494 dB |

Vintage's figures come from its own tooling, unchanged: `FactoryRig (0, false)`, `phraseFor`, `measure` of
`tests/preset_unit/FactorySound.h`, as the hidden `Render m6b_factory audition and measurements` runs them (its
printout, with three decimals for this measurement: `A1 Init ... peak -10.660, rms -23.530, chord_peak -6.993,
chord_rms -20.535`, 2026-11-24, macOS arm64). They enter B-Side's tests as a documented constant,
`kVintageInitChordRmsDb = -23.530` in `PartTests.cpp`, never through an include.

The move is x1.3166 (+2.39 dB): 0.9739 to 1.2822. The new gain lands 0.001 dB from Vintage's figure (the rule
asks for 1 dB). Headroom: B-Side's eight-note chord on Init at full velocity peaks at -10.11 dBFS (10.1 dB
below full scale) through the processor, and at +8.45 dBFS at the part's own output, before the master volume
and the trim (+6.06 dBFS before the move; the part's output was never limited to 0 dBFS: the master volume and
the trim are what bring it below). Both conditions hold, so the headroom did not have to win.

Assertions moved by the new gain (every one is a threshold measured at the part's output that scales with
the gain; none was loosened beyond what the gain moves):

- `PartTests.cpp`, "Part: one note of the Init program at velocity 1 peaks at -12 dBFS +-0.5 dB on Model B
  (kChipGain)": rewritten to the rule of 8.21.2 (Init's Chord phrase within 1 dB of the Vintage constant, and the
  full-velocity eight-note chord below 0 dBFS through the processor), in the same commit as the gain.
- `PartLevelTests.cpp`, the fingerprint of the 0 dB render (macOS arm64): regenerated,
  `0x1eec9dec60bde539` to `0xcc5c9c3f74e56c40`.
- `PartTests.cpp`, "Part Shared: a silent idle voice leaves ...": `leftAfter[1] <= leftAfter[0] + 5` became `+ 8`.
  The quiet level is -120 dB at the part's output (`kQuietLevel`), so +2.39 dB of gain asks 2.4 dB more decay
  of the voice's own signal: the Shared voice leaves 9 ms after going idle (Per Note 1 ms); the bound was met
  at 6 ms or less before.
- `PartReviewTests.cpp`, "Review: random parameters every block ...": `worst < 4.0` became `worst < 5.3`
  (4.0 x 1.3166 = 5.27); measured peaks 4.81, 5.01 and 5.17 at the three host configurations.
- `host_smoke` (B-Side windows only, `tests/host_smoke/HostSmoke.cpp`): the note's peak window 0.045 .. 0.072
  became 0.059 .. 0.095 (x1.3166). Program 2 of the test is now A3 Synced Climb rather than Init, and its note
  at velocity 0.8 peaks at 0.0778 (44.1, 48 and 96 kHz: 0.0796, 0.0778, 0.0780); the names expected for programs
  1 and 2 became "Moving Pulse" and "Synced Climb".

Changed by the bank, not by the gain: `ShellTests.cpp`, "B-Side: 64 programs, all Init ...", now expects the
16 designed names and Init from slot 16 on.

## Where the specification could not be met as written

- **A3, "the sweep macro moving the synced pitch".** `macro.sweep_depth` scales only the `sweep` and
  `pingpong` steps of the pulse and filter lanes (8.7, `ProgramEngine::stepSweep`); the wave lane has no pitch
  sweep command, and no macro moves a lane's pitch. What is built is the closest thing: the wave lane of
  oscillator 2 steps its own pitch row by row (one semitone every two ticks, up 21 and down 20), so the synced
  pitch moves by the table, not by the macro. What is missing is a pitch sweep in the wave lane (a command that
  adds a number of semitones per tick, scaled by `macro.sweep_depth`) if the macro is meant to move it.
- **B3**'s "a longer open variant on velocity above 100 is not required" is not built.

## Applying a program while notes sound

A program applied while keys are held fades the sounding voices of each part whose parameters it changes over
3 ms and makes them idle **before** the new program's parameters take effect, as a structural switch does
(`docs/architecture.md` 8.21.2 after the drafting; `Part.h`, "PROGRAM APPLY"). Held keys do not retrigger; a key
pressed during the fade starts when it ends, with the new program, and keeps its length. The part recognises an
apply by its committed table: every program, tone and state apply publishes the part's table inside the hold
that writes its parameters, so a new table generation arriving with changed parameters is an apply; a
parameter moved by hand or by automation, the pedal, All Notes Off, a key-mode change and a table set by hand
(which changes no parameter) never fade the part.
**A waveform parameter changed by hand on a held note is a register write and steps the output at once, as on
the chip: that is a property of the instrument, not a defect.**

**A program that differs from the sounding one only in its table** (its parameters equal the ones in force; for example A7's parameters
with A8's table) is not faded (`docs/architecture.md` 8.21.2, "An apply that changes only the table", review finding D1). The shell
releases the held notes as for any preset change; they end in the old table's release (A7's release lane: `gate off`), and the new table
plays from the next note. Measured (`S4bReviewTests.cpp`, a default test): `appliesFaded()` stays 0; the voice is still active 5 ms after
the apply and idle by 1 s; the largest step after the apply is within Vintage's rule (3 x the largest before + 0.002); a note played after it
steps through the new table's semitones (A8's `0 3 7 10 12 ...`, the same as an instance that had the variant from the start), not the old
one's (`0 4 7 12 ...`).

Measured with three keys held (C3 G3 E4, velocity 100) and the change 0.25 s later; the largest sample step in
the 9 600 samples before the change and in the 4 800 after it, against Vintage's rule (after at most 3 x before
+ 0.002; `PresetManagerTests.cpp`, "Applying a program while notes sound releases them without a click"):

| Change | Step before | Step after, before the fade was built | Step after, now |
|---|---|---|---|
| Cutoff 300 to 1500 by hand (Init, triangles) | 0.00205 | 0.00200 | 0.00200 (holds) |
| Waveform Triangle to Pulse by hand | 0.00205 | 0.02241 | 0.02241 (steps: the property) |
| Each of the 16 programs applied over Init in Dual (triangles, cutoff 300, Lower hard left, Upper hard right), per part | 0.00195 to 0.00205 | up to 0.06685; 29 of the 32 parts break the rule | 0.00078 on every part (holds) |
| Each program applied over the one before it (A1 over B8, ...), per channel | 0.0004 to 0.088 | within the rule | within the rule |

The tests are the `[apply]` cases of `BankTests.cpp`: the step rule for all 16 programs in both directions,
the waveform property (it steps, no fade, the notes keep sounding), a key pressed during the fade, a tone
applied to one part (the other part bit-identical whatever the tone), and block lengths 1, 61 and 512.

## Run time

Since the faster tests (2026-11-26) the slower test cases of this step are tagged `[slow]`: they run in
the full tier, not in the smoke tier. The times below were measured before that.

The default `BSideTests` run took 76 s on this Mac before this step (1:16, `time`, arm64 Release, no other
build running) and 93 s after (+17 s; the limit is +20 s): the level test 12.3 s, the fifteen program tests
0.1 to 0.6 s each (about 4 s together), the bank test 0.1 s, the rewritten level test of `PartTests.cpp`
about 0.1 s. Nothing is hidden behind a tag except the audition render. `bside_unit` is unchanged (about 250 s
with `--durations yes`; its five slowest cases are 38.5, 28.0, 22.8, 17.6 and 13.2 s).

After the drafting (the silent apply and the level groups): 92.1 s before and 93.2 s after (`time`; the sum
of `--durations yes` 91.9 s and 93.2 s). The five `[apply]` cases take 1.2 s together (the step rule for
all 16 programs in both directions 0.33 s: two processors, each used for all 16); the level test stays at
about 12 s (the two-key chord of the drums replaces their eight-note chord).

After the owner's audition (2026-11-25): the default `BSideTests` run took 94.0 s (`time`, `--durations yes`; 93.2 s
before this round): the level test 12.0 s, the percussion-in-time gate 0.36 s, the synthetic check of the gate
under 0.01 s, the rewritten B1 test 0.63 s (it renders the earlier table too), B3 0.21 s. The hidden known-defect
test and the audition render are not in the default run.

Clean never waits (S4b, after the audition; one binary, run with and without the new cases, `time`, macOS arm64
Release): `BSideTests` 94.9 s without and 96.5 s with them (the hat test, formerly hidden, 0.18 s; B2 at three
spacings 0.43 s); `bside_unit` 256.0 s without and 255.4 s with them (the noise of the machine; `--durations yes`
gives the gate 2.83 s and the mechanism test 0.04 s). The default B-Side run grows by about 3.5 s.

## Deliberate exclusions

- The shell's arpeggiator and step sequencer are off in every program: A7 and A8 show the chip technique (the
  wave lane), not the shell's.
- No effects: no program uses the chorus, delay or reverb, so the level rule measures the instrument.
- Tables that loop end their wave lane at the note-off (`release:` with `gate off` and `end`), so a released
  voice goes idle once its envelope has run out and the part does not keep stepping a silent arpeggio.
- Slots C1 to H8 were Init until 8.22 (see "The bank of 64").

## Coverage

Computed from the files (each row: programs that use the feature in a part that sounds).

| Feature | Programs |
|---|---|
| Model A | B4 B5 B7 (Upper) |
| Shared topology | B5 |
| Dual / Split | B7 / B8 |
| Solo | A2 A5 A6 B8 |
| Legato glide | A2 B8 |
| Hard sync | A3 |
| Ring modulation | A4 |
| Pulse lane (set, ping-pong) | A2 A7 A8 B2 B7 B8 |
| Wave lane pitch rows | A2 A3 A4 A6 A7 A8 B1 B2 B3 B7 B8 |
| Wave lane absolute pitch | B1 B2 B3 |
| Filter lane (sweep, set) | A5 B6 B8 |
| Hard restart section | B1 B2 |
| Restart section with `mode off` (no restart state) | B3 |
| Tick rate Tempo | A7 A8 |
| Tick multiplier above 1 | A8 B1 B2 |
| Two oscillators doubled in phase (the level) | B1 B2 |
| Three oscillators doubled in phase (the level) | B3 |
| Velocity to cutoff | A5 B8 |
| Noise waveform | B1 B2 B3 B6 |
| High-pass / band-pass / low-pass | B3 / B6 / A2 A3 A5 A7 A8 B4 B5 B7 B8 |

## The bank of 64 (8.22, 2026-11-27)

Slots C1 to H8 are 48 further programs (`presets/bside/factory/C1-...` to `H8-...`), drafted by three agents
and integrated in this step: fixed level targets, the gates over all 64 programs, final trims, and this
section. Contract: `docs/architecture.md` 8.22 on top of 8.21.2; everything above this heading describes the
first 16 and stays as it was, except where this section says so. A1 to B8 do not change: a test pins their
16 files by content hash (SHA-256 of each file with carriage returns removed, `Bank: the 16 files A1 to B8 are
unchanged`). What the owner's ear has not yet judged: C1 to H8 start with offset 0 (the owner sets offsets at
the audition); the Model column of the contract is the survey's proposal.

### Layout of the 64

| Group | Theme |
|---|---|
| A | A1 Init, then leads (A2 to A4), basses (A5, A6) and the two tempo-tick arpeggios (A7, A8) |
| B | Percussion (B1 to B3), pads (B4, B5), a sound effect (B6), a Dual layer (B7) and a Split (B8) |
| C | Leads C1 to C8 |
| D | Leads D1 to D3, basses D4 to D8 |
| E | Basses E1 to E3, frame-rate table arpeggios E4 to E8 |
| F | Table arpeggios F1 and F2, percussion F3 to F8 |
| G | Percussion G1 to G3, pads G4 to G7, sound effect G8 |
| H | Sound effects H1 to H4, Dual H5 and H6, Split H7 (kick and snare) and H8 (bass and chords) |

Tick rate Frame, multiplier 1 and restart policy Clean for every new program (the Tempo tick stays with A7 and
A8). Drums use absolute pitches (every key plays the same drum) except F6, which plays at the key's pitch.
The bank test (`Bank: 64 programs A1 to H8 in slot order, ...`) names all 64 in slot order (`kBank` in
`BankTests.cpp`, a `static_assert` that it has 64 rows), checks each file's name, category, author, key mode
(Dual: B7 H5 H6; Split: B8 H7 H8; the split point G3, MIDI 55, and C3, MIDI 48, for H7), that its tables pass the
real reader, that no program differs from Init in fewer than three settings (a table counts as one setting: G8
and H3 are two parameters and a table), that no program is equal to an earlier one, and that no program of
C1 to H8 has `mix.level` above +5 dB.

### Fixed level targets (8.22 "Level rule" and "After the drafting")

The targets are constants (`BankSound.h`): they are the figures this file gives above for the first 16
programs (the medians of the programs with offset 0, measured: -32.0246, -33.5100 and -20.4716, taken with three decimals) and do not move when programs are added.

| Group | Judged by | Target | Source |
|---|---|---|---|
| Sustained (Lead, Pad, Sound FX, Dual, Split, Arpeggio) | phrase RMS | -32.025 dB | "Targets" under the first measured table: sustained median RMS |
| Bass | phrase RMS | -33.510 dB | the bass median RMS |
| Percussive (Percussion and H7) | phrase peak | -20.472 dBFS | the sustained median phrase peak (A4's) |

The first 16 pass unchanged with their offsets (B1 +4.5, B2 +1.5, B3 +2.0, B4 +3 dB): their deviations are
those of the first table. The level test also asserts that the constants equal the first 16 programs'
medians (within 0.05 dB, 8.22 after the independent review, so that another platform's floating point cannot fail it), so the constants cannot drift from the figures. Each program is within 2 dB of its
target plus offset (the rule), and the final trims below aim at 0.2 dB. **H7 is judged as percussion** (8.22):
its Lower half is measured with the percussion phrase on C2 (MIDI 36) and its Upper half with it on C4 (MIDI
60), each against -20.472 dBFS; its headroom is checked with three chords at velocity 127 held 2 s, two keys of
the lower half (C2, B2), two keys of the upper half (C4, C5) and one key of each (C2, C4), each below 0 dBFS.
H7's category stays Split in the file and the browser. Percussion is judged by its peak with two keys for
headroom (below 0 dBFS); every other new program meets the eight-note chord rule (peak and RMS at most 3 dB
above Init's: -7.11 dBFS and -16.49 dB).

### Programs C1 to H8

Key mode: W Whole, D Dual, S Split. Model: A or B of the part(s); the drums carry no `chip.model` setting and
are Model B (the default; see "Differences from 8.22"). Facts that say "Measured" were read from the chip's
registers while the program plays (the register probe of `BankSound.h`, one key, velocity 100, a tick being 19.95
ms at the Frame rate), or from the render; everything else is read from the file. "Listen for" is an
instruction to the listener, not a claim about how the program sounds.

| Slot | Name | Category | Key mode | Model | What it does (measured where stated) | Listen for |
|---|---|---|---|---|---|---|
| C1 | Noise Edge Lead | Lead | W | A | Solo, restart `classic` lead 2. Wave lane: tick 0 a noise tick at a fixed pitch, from tick 1 a pulse at the key's pitch; pulse lane sweeps the width from 1024 up by 48 per tick for 40 ticks. Envelope 0 0 10 8 from the table. Not through the filter. Measured at C4: control 0x81 (noise, gate) at tick 0, 0x41 (pulse, gate) from tick 1, width 1072 at tick 1 and +48 per tick; reported tail 0.90 s. | Play one key and compare its first 20 ms with the rest of the note. |
| C2 | Warm Saw Lead | Lead | W | A | Solo. Sawtooth through the low-pass (cutoff 1500, resonance 3), envelope 1 9 10 9. The wave lane holds the key's pitch for 8 ticks and then runs an 8-tick vibrato of +0.13 +0.26 +0.13 0 -0.13 -0.26 -0.13 0 semitones (159.6 ms period, 6.3 Hz). Measured at C4: pitch constant to tick 7 (160 ms), +0.13 st at tick 8. | Hold one key for a second and compare its first 150 ms with what follows. |
| C3 | Hollow Triangle | Lead | W | B | Whole, polyphonic. Triangle with envelope 0 0 15 2 (full level from tick 1, release 72 ms nominal). Wave lane: 3 ticks at the key's pitch, then an 8-tick vibrato of +-0.14 st. Measured with the register probe (`[.bank64-dump]`): envelope counter 109 at the first 1 ms sample of tick 0 and 255 from tick 1 (the vibrato, not the envelope, starts at tick 3); reported tail 0.14 s. | Press and release a key and compare how the note starts and how it stops. |
| C4 | Short Pluck | Lead | W | A | Solo. Pulse (width 50 %) with envelope attack 0, decay 9 (750 ms nominal), sustain 0, release 0; the table ends after one row. Measured: envelope counter 109 at 1 ms and falling; reported tail 0.02 s; the eight-note chord RMS from 0.55 s is -59.7 dB (the decay has run out). | Hold one key for two seconds and listen for where the sound ends. |
| C5 | Bright Filter Lead | Lead | W | A | Solo, restart `classic` lead 2. Pulse through the low-pass (resonance 15, cutoff 1000, `vel.cutoff` 0.5); the filter lane lowers the cutoff by 64 per tick for 6 ticks at every note (register 827 at tick 0 to 507 at tick 5 for C4 at velocity 100); pulse width from 1024 up by 32 per tick for 60 ticks. Envelope 0 0 10 7 (table release changed from 10, see "Open points"). | Play the same key hard and soft, several times, and compare the first 120 ms. |
| C6 | Mixed Wave Lead | Lead | W | B | Solo. Combined waveform (triangle and pulse on one oscillator, control 0x51), envelope 0 10 10 5; wave lane: 6 ticks at the key's pitch, then an 8-tick vibrato of +-0.14 st; pulse width from 1024 up by 64 per tick for 20 ticks (2304). | Hold one key for half a second and follow how the tone changes over it. |
| C7 | Ring Sync Lead | Lead | W | A | Solo, restart `classic`. Triangle with hard sync and ring modulation (control 0x17); oscillator 3, not gated, is the source at the key's pitch (Fixed: the interval is fixed). The wave lane steps oscillator 1 from +19 to +17, +15, +13, +12 semitones above the key over ticks 0 to 4, while the attack (7) rises (counter 251 at tick 4), and holds +12. | Play a key and listen to its first 100 ms against the held tone. |
| C8 | Flicker Octave | Lead | W | A | Solo. Pulse whose pitch alternates every tick between the key and its octave above (+12, +0); width ping-pong 512 to 2048 by 64; envelope 0 7 14 7. Measured: +12.00 st at odd ticks, 0.00 at even. | Hold one key for a second. |
| D1 | Ring Square Lead | Lead | W | B | Solo. Combined triangle and pulse (control 0x55) ring-modulated by oscillator 3 one octave below the key (`osc3.coarse` -12; Fixed: fixed interval); width ping-pong 512 to 2560 by 48; envelope 0 9 10 9. | Hold one key for a second. |
| D2 | Narrow Band Lead | Lead | W | B | Solo. Oscillators 1 and 2 doubled in phase (a pulse of width 1536 each, doubling raises the level by 6 dB) through the band-pass (route 12, resonance 10); the filter lane sweeps the cutoff up by 8 per tick for 40 ticks; the cutoff itself is the host value 500 and `filter.key_follow` is 50 %, which is 8 register steps per semitone away from C4. Measured, cutoff register at tick 0 for C2, C4, C6: 308, 500, 692. Envelope 4 8 15 9. | Play C2, C4 and C6 in turn and compare where the band sits. |
| D3 | Scoop Pulse | Lead | W | A | Solo, restart `classic`. A noise tick at tick 0, then a pulse that slides up into the key from -12 semitones: -12 -8 -6 -4 -3 -2 -1 0 over ticks 1 to 8; width ping-pong 1024 to 3072 by 64; envelope 0 8 8 9. | Play a key and listen to the first 160 ms. |
| D4 | Thump Bass | Bass | W | A | Solo, restart `classic`. Tick 0 a triangle at the key, tick 1 a noise tick, from tick 2 a pulse at the key; width from 1024 up by 48 per tick for 40 ticks; envelope 0 0 10 8. | Play a low key and listen to its first 60 ms. |
| D5 | Sweep Pulse Bass | Bass | W | A | Solo, restart `classic`. Pulse bass; width ping-pong between 1040 and 1900 by 48 per tick, restarted at every note (Fixed: no sweep that runs on across notes); envelope 0 9 8 9. | Play the same low key a few times in a row. |
| D6 | Rubber Bass | Bass | W | A | Solo, restart `classic`. Tick 0 the test bit (silent), tick 1 a noise tick, from tick 2 a pulse; through the low-pass (resonance 15, cutoff 640, `vel.cutoff` 0.4); the filter lane opens the cutoff by 80 per tick for 4 ticks and closes it by 40 per tick for 16 ticks. Envelope 0 9 12 6 (table release changed from 13, see "Open points"). | Play a low key and follow the filter over the first 400 ms. |
| D7 | Octave Hop Bass | Bass | W | A | Solo, restart `classic`. Pulse that hops every tick between the octave below the key and the key (-12, +0; the row reads "an octave" without a direction, see 8.22 after the drafting); width from 1024 up by 16 per tick for 60 ticks; envelope 0 9 7 2. | Hold a low key for a second. |
| D8 | Round Saw Bass | Bass | W | A | Solo. Sawtooth through a static low-pass (cutoff 880, resonance 11), envelope attack 0, decay 9, sustain 0, release 9; no table. Reported tail 2.25 s. | Play a low key and listen to how the tone decays; play a higher one and compare. |
| E1 | Sync Growl Bass | Bass | W | A | Solo. Oscillator 2 (sawtooth, hard-synced to oscillator 1, which is silent) steps down from +19 to +7 semitones over 13 ticks (Fixed: the sync source is at a fixed interval); through the low-pass (cutoff 1400, resonance 6); envelope 0 10 10 4. | Play a low key and listen to the first 260 ms. |
| E2 | Ring Bass | Bass | W | B | Solo. Combined triangle and pulse ring-modulated by oscillator 3 one octave above the key (`osc3.coarse` +12; Fixed); width from 1536 down by 48 per tick for 16 ticks; through the low-pass (resonance 15, cutoff 1200 lowered by 60 per tick for 14 ticks); envelope 0 9 10 8. | Play a low key and follow the first 300 ms. |
| E3 | Sub Triangle Bass | Bass | W | B | Solo. Triangle; a noise tick at tick 0, then the triangle at the key; envelope 0 0 15 2. | Play and release a low key: compare the first 20 ms with the held tone. |
| E4 | Open Major Steps | Arpeggio | W | B | Whole, polyphonic, frame-rate steps (20 ms per step). Sawtooth stepping +0 +5 +9 (a major chord in second inversion) every tick through the wave lane, looping; `release:` ends the lane with gate off. One key plays the chord (Fixed: the shape does not follow the held keys). | Hold one key for two seconds; then compare with A7, which steps on the tempo tick. |
| E5 | Minor Seventh Steps | Arpeggio | W | A | Whole. Pulse stepping +0 +3 +7 +10 every tick; pulse lane ping-pong 1024 to 2560 by 64 (Fixed). | Hold one key for two seconds. |
| E6 | Filtered Chord | Arpeggio | W | A | Whole. Pulse (width 1536) stepping +0 +4 +7 every tick; through the low-pass (resonance 15, cutoff 1300 lowered by 40 per tick for 20 ticks) at every note (Fixed). | Hold one key for two seconds and follow the filter over the first 400 ms. |
| E7 | Fifth Stab | Arpeggio | W | A | Whole. A noise tick at tick 0, then a pulse (width 50 %) stepping +0 +7 every tick. | Play short, repeated presses of one key. |
| E8 | Shifting Chord | Arpeggio | W | A | Whole. Pulse and sawtooth alternating through the wave lane: pulse +0, +3, +7, then sawtooth +0, +3, +7, looping; low-pass (cutoff 1500, resonance 8); pulse width fixed at 2048 (changed from a sweep: see "Open points"; Fixed). | Hold one key for two seconds. |
| F1 | Suspended Steps | Arpeggio | W | B | Whole. Pulse (width 25 %) stepping +0 +5 +7 every tick (Fixed). | Hold one key for two seconds. |
| F2 | Major Seventh Steps | Arpeggio | W | B | Whole. Sawtooth stepping +0 +4 +7 +11 every tick (Fixed). | Hold one key for two seconds. |
| F3 | Square Kick | Percussion | W | B | Kick. Oscillators 1 and 2 doubled in phase; restart `phase` lead 2; a noise tick (`=81`) then five pulse ticks whose absolute pitch steps down (`=52 =47 =43 =40 =38`); envelope 0 0 15 5. Same recipe as the kick half of H7. | Play it with B1 and compare the two kicks. |
| F4 | Falling Noise Snare | Percussion | W | B | Snare. Oscillators 1 and 2 doubled; restart `phase`; noise whose absolute pitch falls in 2-tick steps through seven pitches from G7 to C#7; envelope 0 7 0 7. | Play it with B2 and compare the two snares. |
| F5 | Body Snare | Percussion | W | B | Snare. Oscillators 1 and 2 doubled; restart `phase`; a triangle tick, then noise and pulse alternating tick by tick, then a triangle tail (`=G3`, 3 ticks); envelope 0 0 15 8. Same recipe as the snare half of H7. | Play it with F4 and compare how the two snares end. |
| F6 | Key Tom | Percussion | W | B | Tom at the key's pitch (relative pitches; measured at C3). Oscillators 1 and 2 doubled; restart `phase`; a noise tick, then a triangle at +24, +16, +10, +6, +3, +1, +0 semitones above the key; envelope 0 0 15 7. | Play three keys an octave apart in turn. |
| F7 | Open Hat | Percussion | W | B | Open hat. Oscillators 1 to 3 doubled in phase; restart `phase`; noise at a fixed high pitch (`=F7`) through the high-pass (cutoff 1500, resonance 2), gate off after one tick, envelope release 9 (changed from `=F#7`, cutoff 1200: see "Open points"). | Play it with B3 and compare the two hats, then play eight hits in a row. |
| F8 | Rattle Snare | Percussion | W | B | Snare. Oscillators 1 and 2 doubled; restart `phase`; noise and pulse alternating every tick over six ticks (`=C7 =G5 =B6 =F5 =A6 =D5`), then a noise tail; envelope 0 0 15 5. | Play it next to F4 and F5. |
| G1 | Swept Snare | Percussion | W | B | Snare. Oscillators 1 and 2 doubled and routed through the low-pass (route 12, resonance 15); a noise tick, a pulse tick (`=E4`), then noise (`=A6`); the filter lane lowers the cutoff from 1800 by 128 per tick for 10 ticks; envelope 0 0 15 8. | Play it next to F4 and F5. |
| G2 | Shimmer Cymbal | Percussion | W | B | Cymbal. Oscillators 1 to 3 noise, each stepping through the pitches C7, F#7, B7 in a different rotation for 14 ticks, through the high-pass (cutoff 900); envelope 0 0 15 8 (pitches G7 and A#7 of the draft moved to F#7 and B7, cutoff 800 to 900: see "Open points"). The pitch `=B7` (MIDI 107, 3951 Hz) is above the frequency register's maximum and clamps: measured register 65535 at tick 0 of oscillator 3, 3848.6 Hz, 46 cents below B7 (see "Open points").. | Play it with B3 and F7 and compare the three hats and cymbals. |
| G3 | Rim Click | Percussion | W | B | Rim click. Oscillators 1 and 2 doubled; restart `phase`; a pulse tick (`=C6`, width 12.5 %), a noise tick (`=C7`), a pulse tick; envelope 0 3 0 3. The envelope counter is 0 from 80 ms; the reported 310 ms "length to -43 dB" is the output's DC level decaying (see "Open points"). | Play it eight times in a row, evenly. |
| G4 | Slow Pulse Pad | Pad | W | B | Whole. Two pulses (oscillator 2 +8 fine) with a slow attack (9), sustain 12, release 9; width ping-pong 600 to 2300 by 16 on each, in opposite phase (oscillator 2 starts at 2300); vibrato after 25 ticks of +-0.2 st; mix level -8.7 dB. | Hold a chord for three seconds. |
| G5 | Filter Swell Pad | Pad | W | A | Whole, Model A. Two sawtooths (oscillator 2 +7 fine) through the low-pass (resonance 15, cutoff 400 raised by 8 per tick for 100 ticks); slow attack 8, sustain 12, release 10; reported tail 4.5 s. | Hold a chord for four seconds. |
| G6 | Soft Triangle Pad | Pad | W | B | Whole. Plain triangle, attack 7, decay 8, sustain 6 (changed from 5: see "Open points"), release 9; no table. | Hold a chord for three seconds. |
| G7 | Mixed Wave Pad | Pad | W | B | Whole. Combined sawtooth and pulse with attack 8, sustain 12, release 9; pulse width ping-pong 1024 to 3072 by 24. | Hold a chord for three seconds. |
| G8 | Zap Down | Sound FX | W | B | Whole. A pulse whose pitch falls from +36 to -24 semitones around the key in steps of 3 over 21 ticks; envelope 0 0 15 6. | Play one key and listen to the 420 ms of the fall. |
| H1 | Siren Loop | Sound FX | W | B | Whole. Triangle whose pitch rises +1 to +12 semitones above the key and falls back in 24 steps, looping while the key is held (`jump loop`); `release:` ends the lane. | Hold one key for two seconds and release it. |
| H2 | Wind Gust | Sound FX | W | A | Whole, Model A. Noise with a slow attack (9) and release 11, through the band-pass (resonance 12); the filter lane loops: cutoff from 300 up by 24 per tick for 40 ticks, then down by 24 for 40 ticks. Reported tail 7.2 s. | Hold a chord for four seconds. |
| H3 | Data Chatter | Sound FX | W | B | Whole. Pulse (width 1632) stepping through eight absolute pitches (`=G7 =D6 =A7 =E5 =B6 =F#5 =C#7 =C5`) one per tick, looping; the same on every key (absolute pitches); mix level -14.0 dB. | Hold any key for one second, then another key. |
| H4 | Low Blast | Sound FX | W | A | Whole, Model A. Noise whose absolute pitch falls over 16 ticks (`=C5` to `=30`); through the low-pass (resonance 4, cutoff 1500 lowered by 40 per tick for 30 ticks); envelope release 12; reported tail 9.0 s. | Play one key and listen for how long the sound lasts. |
| H5 | Octave Stack | Dual | D | A + B | Dual. Lower Model A: sawtooth one octave below the played key (`osc1.coarse` -12) through the low-pass (cutoff 900, resonance 8), pan -0.4. Upper Model B: pulse lead (envelope 0 9 10 9) with a vibrato of +-0.2 st starting after 10 ticks and width ping-pong 1024 to 2560, pan +0.4. | Play a key and then each half alone (mute one part). |
| H6 | Chord Shimmer | Dual | D | B + B | Dual. Lower Model B: plain triangle pad (envelope 7 8 5 9), pan -0.3. Upper Model B: pulse (width 25 %) whose pitch flips every tick between +24 and +12 semitones above the key, pan +0.3. | Hold a chord for three seconds. |
| H7 | Kick And Snare | Split | S | B + B | Split at C3 (MIDI 48): Lower the kick of F3 and Upper the snare of F5, both at the key-independent absolute pitches (Fixed: a full kit needs kit mode). Judged as percussion: each half with the percussion phrase on its own key range (C2 for the kick, C4 for the snare). | Play a key below C3 and a key at or above it alternately. |
| H8 | Bass And Chords | Split | S | A + A | Split at G3 (MIDI 55): Lower Model A the bass of D4 (triangle tick, noise tick, pulse; mix 0.0), Upper Model A the chord steps of E6 (pulse stepping +0 +4 +7 every tick through the low-pass; mix -11.5 dB). | Play a low line with the left hand and hold a key above G3 with the right. |

### Measured figures, all 64

From `bside_metrics.tsv` of the hidden render (below), macOS arm64, 2026-11-27, after the final trims.
`mix.level` is Lower / Upper in dB. Phrase RMS and peak with the limiter off; the deviation is from the
group's fixed target plus the offset (RMS for sustained and bass, peak for percussive and H7); the chord is
the eight-note chord of rule 2, for percussion the two-key chord (for H7 the highest over its three chords,
and its two rows are the two halves' phrases); a drum's chord RMS says nothing (its hits are over by 0.55 s).
Reported tail is the processor's `getTailLengthSeconds` under the rule before 8.23 (3 x the longest release parameter); the
tails of the current rule are in "The reported tail (8.23)" below. The first 16 rows are those of the earlier table
within rounding; their deviations are now taken from the fixed targets (A2 +0.05 where the earlier table gave
+0.06, B1 to B3 unchanged).

| Slot | Name | Group | Offset dB | `mix.level` (L / U) | Phrase peak dBFS | Phrase RMS dB | Deviation dB | Chord peak dBFS | Chord RMS dB | Reported tail s | Phrase peak, limiter on | Centroid Hz |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| A1 | Init | reference | 0.0 | 0.0 / 0.0 | -16.83 | -23.53 |  | -10.11 | -19.49 | 0.61 | -16.83 | 2223.33 |
| A2 | Moving Pulse | sustained | 0.0 | -1.5 / 0.0 | -25.71 | -31.97 | +0.05 (RMS) | -24.68 | -30.49 | 0.50 | -25.71 | 4705.56 |
| A3 | Synced Climb | sustained | 0.0 | 2.2 / 0.0 | -20.37 | -32.05 | -0.03 (RMS) | -8.53 | -22.54 | 0.50 | -20.37 | 4919.3 |
| A4 | Glass Ring | sustained | 0.0 | 4.3 / 0.0 | -20.47 | -31.99 | +0.03 (RMS) | -11.28 | -22.67 | 0.72 | -20.47 | 3930.79 |
| A5 | Closing Door | bass | 0.0 | -1.2 / 0.0 | -21.53 | -33.52 | -0.01 (RMS) | -20.81 | -31.32 | 0.34 | -21.53 | 2337.34 |
| A6 | Blip Bass | bass | 0.0 | 1.6 / 0.0 | -24.08 | -33.50 | +0.01 (RMS) | -22.85 | -32.77 | 0.22 | -24.08 | 3131.14 |
| A7 | Major Steps | sustained | 0.0 | -1.3 / 0.0 | -25.62 | -32.03 | -0.01 (RMS) | -10.88 | -21.49 | 0.34 | -25.62 | 3422.94 |
| A8 | Minor Steps | sustained | 0.0 | -2.2 / 0.0 | -26.89 | -31.99 | +0.03 (RMS) | -10.18 | -20.22 | 0.34 | -26.89 | 3432.79 |
| B1 | Short Kick | percussive | 4.5 | 6.0 / 0.0 | -16.23 | -30.89 | -0.26 (peak) | -9.58 (two keys) | n/a | 0.61 | -16.23 | 6350.81 |
| B2 | Dry Snare | percussive | 1.5 | 3.2 / 0.0 | -18.97 | -32.54 | -0.00 (peak) | -12.29 (two keys) | n/a | 0.61 | -18.97 | 7511.89 |
| B3 | Tick Hat | percussive | 2.0 | 2.7 / 0.0 | -18.47 | -36.04 | -0.00 (peak) | -11.77 (two keys) | n/a | 0.61 | -18.47 | 11308.2 |
| B4 | Slow Saw Pad | sustained | 3.0 | -3.1 / 0.0 | -15.66 | -29.01 | +0.01 (RMS) | -10.81 | -26.46 | 2.25 | -15.66 | 3275.05 |
| B5 | Shared Chord Pad | sustained | 0.0 | -2.4 / 0.0 | -18.60 | -32.04 | -0.02 (RMS) | -18.18 | -43.37 | 2.25 | -18.60 | 4083.25 |
| B6 | Band Sweep | sustained | 0.0 | 2.7 / 0.0 | -15.87 | -32.02 | -0.00 (RMS) | -12.26 | -28.60 | 7.20 | -15.87 | 7122.47 |
| B7 | Pulse Over Pad | sustained | 0.0 | -7.5 / -7.5 | -20.40 | -31.97 | +0.05 (RMS) | -15.49 | -28.62 | 2.25 | -20.40 | 3645.09 |
| B8 | Bass And Lead | sustained | 0.0 | -4.0 / -4.0 | -21.22 | -32.03 | -0.01 (RMS) | -21.62 | -30.65 | 0.50 | -21.22 | 3313.89 |
| C1 | Noise Edge Lead | sustained | 0.0 | 1.0 / 0.0 | -24.34 | -31.99 | +0.03 (RMS) | -23.36 | -31.44 | 0.90 | -24.34 | 5860.72 |
| C2 | Warm Saw Lead | sustained | 0.0 | 4.7 / 0.0 | -20.19 | -32.06 | -0.04 (RMS) | -19.22 | -31.94 | 0.61 | -20.19 | 5111.06 |
| C3 | Hollow Triangle | sustained | 0.0 | 2.2 / 0.0 | -21.36 | -31.99 | +0.03 (RMS) | -11.55 | -22.07 | 0.14 | -21.36 | 1376.07 |
| C4 | Short Pluck | sustained | 0.0 | 2.4 / 0.0 | -20.00 | -32.03 | -0.01 (RMS) | -19.20 | -59.70 | 0.02 | -20.00 | 3736.29 |
| C5 | Bright Filter Lead | sustained | 0.0 | -0.9 / 0.0 | -22.39 | -31.99 | +0.03 (RMS) | -22.55 | -31.14 | 0.61 | -22.39 | 2095.41 |
| C6 | Mixed Wave Lead | sustained | 0.0 | 4.0 / 0.0 | -22.19 | -32.04 | -0.02 (RMS) | -22.98 | -37.84 | 0.61 | -22.19 | 5750.81 |
| C7 | Ring Sync Lead | sustained | 0.0 | 1.6 / 0.0 | -22.06 | -32.04 | -0.02 (RMS) | -21.38 | -31.08 | 0.61 | -22.06 | 4887.14 |
| C8 | Flicker Octave | sustained | 0.0 | -1.8 / 0.0 | -25.02 | -32.05 | -0.03 (RMS) | -23.79 | -31.11 | 0.61 | -25.02 | 4691.74 |
| D1 | Ring Square Lead | sustained | 0.0 | 4.9 / 0.0 | -21.34 | -32.05 | -0.03 (RMS) | -21.19 | -32.25 | 0.61 | -21.34 | 4985.92 |
| D2 | Narrow Band Lead | sustained | 0.0 | 0.9 / 0.0 | -19.43 | -31.99 | +0.03 (RMS) | -18.43 | -31.73 | 0.61 | -19.43 | 5069.82 |
| D3 | Scoop Pulse | sustained | 0.0 | 2.6 / 0.0 | -20.85 | -32.02 | +0.00 (RMS) | -19.87 | -31.59 | 0.61 | -20.85 | 5599.48 |
| D4 | Thump Bass | bass | 0.0 | 0.2 / 0.0 | -23.67 | -33.51 | -0.00 (RMS) | -25.41 | -32.24 | 0.61 | -23.67 | 3641.37 |
| D5 | Sweep Pulse Bass | bass | 0.0 | -0.8 / 0.0 | -24.32 | -33.54 | -0.03 (RMS) | -22.27 | -35.06 | 0.61 | -24.32 | 3151.27 |
| D6 | Rubber Bass | bass | 0.0 | -3.1 / 0.0 | -24.70 | -33.50 | +0.01 (RMS) | -23.67 | -42.95 | 0.61 | -24.70 | 2144.99 |
| D7 | Octave Hop Bass | bass | 0.0 | -0.6 / 0.0 | -24.12 | -33.46 | +0.05 (RMS) | -22.25 | -35.21 | 0.61 | -24.12 | 2736.96 |
| D8 | Round Saw Bass | bass | 0.0 | 3.1 / 0.0 | -21.37 | -33.50 | +0.01 (RMS) | -19.98 | -58.26 | 2.25 | -21.37 | 2129 |
| E1 | Sync Growl Bass | bass | 0.0 | 2.1 / 0.0 | -22.50 | -33.52 | -0.01 (RMS) | -21.85 | -34.56 | 0.61 | -22.50 | 3441.03 |
| E2 | Ring Bass | bass | 0.0 | 2.3 / 0.0 | -22.73 | -33.48 | +0.03 (RMS) | -22.62 | -30.68 | 0.61 | -22.73 | 3117.75 |
| E3 | Sub Triangle Bass | bass | 0.0 | 2.0 / 0.0 | -26.23 | -33.50 | +0.01 (RMS) | -25.59 | -31.34 | 0.61 | -26.23 | 3773.59 |
| E4 | Open Major Steps | sustained | 0.0 | 2.4 / 0.0 | -25.30 | -32.01 | +0.01 (RMS) | -11.16 | -22.47 | 0.34 | -25.30 | 4034.19 |
| E5 | Minor Seventh Steps | sustained | 0.0 | -3.4 / 0.0 | -25.78 | -32.01 | +0.01 (RMS) | -8.05 | -21.08 | 0.34 | -25.78 | 3814.87 |
| E6 | Filtered Chord | sustained | 0.0 | -2.2 / 0.0 | -24.36 | -32.05 | -0.03 (RMS) | -8.17 | -20.59 | 0.34 | -24.36 | 1437.05 |
| E7 | Fifth Stab | sustained | 0.0 | -3.6 / 0.0 | -26.32 | -32.06 | -0.04 (RMS) | -7.51 | -22.08 | 0.34 | -26.32 | 3699.22 |
| E8 | Shifting Chord | sustained | 0.0 | -1.5 / 0.0 | -23.98 | -32.01 | +0.01 (RMS) | -8.47 | -22.10 | 0.34 | -23.98 | 3769.04 |
| F1 | Suspended Steps | sustained | 0.0 | -1.2 / 0.0 | -25.80 | -32.06 | -0.04 (RMS) | -11.08 | -21.47 | 0.34 | -25.80 | 3882.45 |
| F2 | Major Seventh Steps | sustained | 0.0 | 2.4 / 0.0 | -25.32 | -32.01 | +0.01 (RMS) | -11.30 | -22.49 | 0.34 | -25.32 | 4099.2 |
| F3 | Square Kick | percussive | 0.0 | 0.9 / 0.0 | -20.43 | -26.39 | +0.04 (peak) | -13.43 (two keys) | n/a | 0.61 | -20.43 | 3871.51 |
| F4 | Falling Noise Snare | percussive | 0.0 | 2.4 / 0.0 | -20.46 | -37.82 | +0.01 (peak) | -13.89 (two keys) | n/a | 0.61 | -20.46 | 8923.05 |
| F5 | Body Snare | percussive | 0.0 | 0.9 / 0.0 | -20.46 | -28.49 | +0.01 (peak) | -13.50 (two keys) | n/a | 0.61 | -20.46 | 6901.21 |
| F6 | Key Tom | percussive | 0.0 | 1.3 / 0.0 | -20.49 | -30.93 | -0.02 (peak) | -13.92 (two keys) | n/a | 0.61 | -20.49 | 5728.15 |
| F7 | Open Hat | percussive | 0.0 | 2.2 / 0.0 | -20.47 | -34.01 | -0.00 (peak) | -13.72 (two keys) | n/a | 0.61 | -20.47 | 14566.8 |
| F8 | Rattle Snare | percussive | 0.0 | 0.3 / 0.0 | -20.42 | -28.37 | +0.05 (peak) | -13.84 (two keys) | n/a | 0.61 | -20.42 | 7111.99 |
| G1 | Swept Snare | percussive | 0.0 | -3.4 / 0.0 | -20.46 | -34.45 | +0.01 (peak) | -13.49 (two keys) | n/a | 0.61 | -20.46 | 7338.1 |
| G2 | Shimmer Cymbal | percussive | 0.0 | 4.5 / 0.0 | -20.43 | -32.89 | +0.04 (peak) | -13.44 (two keys) | n/a | 0.61 | -20.43 | 12510.8 |
| G3 | Rim Click | percussive | 0.0 | 1.4 / 0.0 | -20.46 | -36.78 | +0.01 (peak) | -13.46 (two keys) | n/a | 0.61 | -20.46 | 5698.97 |
| G4 | Slow Pulse Pad | sustained | 0.0 | -8.7 / 0.0 | -20.10 | -32.05 | -0.03 (RMS) | -16.20 | -27.38 | 2.25 | -20.10 | 4697.95 |
| G5 | Filter Swell Pad | sustained | 0.0 | -5.7 / 0.0 | -17.39 | -32.07 | -0.05 (RMS) | -12.10 | -29.03 | 4.50 | -17.39 | 3793.07 |
| G6 | Soft Triangle Pad | sustained | 0.0 | 3.9 / 0.0 | -17.05 | -32.04 | -0.02 (RMS) | -13.07 | -28.35 | 2.25 | -17.05 | 772.991 |
| G7 | Mixed Wave Pad | sustained | 0.0 | -2.1 / 0.0 | -20.54 | -31.98 | +0.04 (RMS) | -14.48 | -28.87 | 2.25 | -20.54 | 4995.69 |
| G8 | Zap Down | sustained | 0.0 | -8.5 / 0.0 | -24.42 | -32.05 | -0.03 (RMS) | -18.39 | -28.00 | 0.61 | -24.42 | 3137.26 |
| H1 | Siren Loop | sustained | 0.0 | -3.7 / 0.0 | -22.11 | -32.00 | +0.02 (RMS) | -16.78 | -28.00 | 0.61 | -22.11 | 1220.23 |
| H2 | Wind Gust | sustained | 0.0 | 2.1 / 0.0 | -16.77 | -31.99 | +0.03 (RMS) | -12.22 | -27.87 | 7.20 | -16.77 | 5631.39 |
| H3 | Data Chatter | sustained | 0.0 | -14.0 / 0.0 | -27.92 | -32.02 | -0.00 (RMS) | -20.93 | -25.03 | 0.61 | -27.92 | 5014.21 |
| H4 | Low Blast | sustained | 0.0 | -7.6 / 0.0 | -21.60 | -32.03 | -0.01 (RMS) | -14.61 | -25.43 | 9.00 | -21.60 | 972.081 |
| H5 | Octave Stack | sustained | 0.0 | -5.3 / -5.6 | -19.84 | -32.04 | -0.02 (RMS) | -15.73 | -29.43 | 0.61 | -19.84 | 3926.92 |
| H6 | Chord Shimmer | sustained | 0.0 | 3.3 / -5.7 | -15.89 | -32.05 | -0.03 (RMS) | -12.18 | -28.12 | 2.25 | -15.89 | 4140.47 |
| H7 kick half | Kick And Snare | percussive | 0.0 | 0.9 / 0.9 | -20.43 | -26.39 | +0.04 (peak) | -13.43 (two keys) | n/a | 0.61 | -20.43 | 3871.51 |
| H7 snare half | Kick And Snare | percussive | 0.0 | 0.9 / 0.9 | -20.46 | -28.49 | +0.01 (peak) | -13.43 (two keys) | n/a | 0.61 | -20.46 | 6901.21 |
| H8 | Bass And Chords | sustained | 0.0 | 0.0 / -11.5 | -22.93 | -32.06 | -0.04 (RMS) | -18.47 | -28.96 | 0.61 | -22.93 | 2760.7 |

Highest eight-note chord peak of the new programs: E7, -7.51 dBFS (0.40 dB inside the limit of -7.11), then
E8 -8.47 (1.36 dB; it was -7.28, 0.17 dB, before the trim and content change below), E5 -8.05 (0.94 dB) and
E6 -8.17 (1.06 dB). Highest phrase peak: G6 -17.05, D2 -19.43 and C2 -20.19 dBFS; the limiter's knee is at
-4 dBFS. Largest deviation of the new programs: 0.06 dB (E8 was -0.59 before the trim).

### Percussion in time: B1 to B3, F3 to G3 and both halves of H7

The gate of 8.21.2 as 8.22 corrects it ("After the independent review"; test `Bank percussion in time: over the
eight hits ...`, slow tier): **the onsets of every drum are read on the eight hits of the percussion phrase (0.25 s
apart)**, the first sample at or above -30 dB of the hit's peak counted from its note-on. They are within 1 ms of
each other, the peaks within 1 dB, and the mean onset delays of the 14 drums within 2 ms. F6 is measured at C3
(note 48), H7's kick half on C2 and its snare half on C4.

**Where a tail hides the onset.** Where the previous hit still sounds above -33 dB of the next hit's peak at its
note-on (`residualBeforeHitsDb`: the largest |x| in the 2 ms before the note-on, in dB re that hit's peak; -33 dB is
3 dB under the onset threshold), the tail would already be at or above the -30 dB threshold when the hit starts, so a
reading on the phrase says about 0 ms whatever the hit's own delay is. The onset of hit h is then read from a
**difference render**: the phrase up to and including hit h minus the phrase up to hit h-1, both rendered from a
fresh instance (`phrasePrefix`); the onset is the first sample of that difference at or above -30 dB of its peak,
counted from the note-on. The first form of the gate (hits 1.0 s apart *instead of* the phrase for nine drums) is
withdrawn: with restart policy Precondition F8 and G1 start hits 2 to 8 25 to 34 ms late in the phrase and it passed
them. A check on eight hits 1.0 s apart is kept as an addition for every drum whose tail is above -40 dB at a later
note-on of the phrase (the 1.0 s tail is asserted below -40 dB); it replaces nothing.

**The difference render is exact.** Both renders are made from a fresh `BSideProcessor` with the same blocks; the
test compares them sample by sample before hit h's note-on and fails unless they are bit-identical (`exact`).
Measured on all 14 drums, every difference read: 0 bit differences, the largest |difference| before the note-on
is 0 (-400 dBFS in the table). Limit of the reading: a repeated note re-uses its voice (see the open points), so
the render without hit h carries the old tail on in the same voice and the difference is hit h minus that tail;
a start that is late by tens of milliseconds is still seen on the other hits, but the reading of an individual
hit can fall short of its delay (F8 with Precondition: hits read from a difference render 2.31, 3.58, 5.38 and
33.67 ms where the true delay is about 33 ms). For the program as committed this changes nothing: every hit is
within 0.46 ms.

Measured (`VS_BANK_VERBOSE=1`, arm64 Release): `d` marks a hit read from a difference render.

| Drum | Worst tail at a note-on (dB re the hit) | Hits from a difference render | Onset spread (ms) | Peak spread (dB) | Mean onset (ms) | Hits 1.0 s apart: onset spread (ms) |
|---|---|---|---|---|---|---|
| B1 | -34.9 | 0 | 0.104 | 0.836 | 0.589 | 0.146 |
| B2 | -41.8 | 0 | 0.167 | 0.795 | 0.643 | not made |
| B3 | -62.9 | 0 | 0.312 | 0.621 | 0.695 | not made |
| F3 | -47.2 | 0 | 0.250 | 0.096 | 0.651 | not made |
| F4 | -57.5 | 0 | 0.188 | 0.685 | 0.641 | not made |
| F5 | -23.8 | 7 | 0.354 | 0.102 | 0.523 | 0.000 |
| F6 | -33.1 | 0 | 0.146 | 0.723 | 0.570 | 0.000 |
| F7 | -13.1 | 7 | 0.458 | 0.513 | 0.589 | 0.312 |
| F8 | -31.9 | 4 | 0.104 | 0.664 | 0.628 | 0.000 |
| G1 | -30.8 | 5 | 0.167 | 0.053 | 0.643 | 0.000 |
| G2 | -14.7 | 7 | 0.437 | 0.786 | 0.568 | 0.000 |
| G3 | -37.3 | 0 | 0.062 | 0.113 | 0.549 | 0.000 |
| H7 kick half | -47.2 | 0 | 0.250 | 0.096 | 0.651 | not made |
| H7 snare half | -23.8 | 7 | 0.354 | 0.102 | 0.523 | 0.000 |

The mean onset delays of the 14 drums run from 0.523 to 0.695 ms (spread 0.172 ms against the 2 ms bound). Hits
read from a difference render are the ones above -33 dB: F5, F7, G2 and H7's snare half at every later hit, F8
(hits 2, 3, 5, 6 of the eight, counting from 1) and G1 (hits 2, 4, 5, 6, 7). The onsets of F7 on the phrase
(0.94 then 0.54 0.52 0.48 0.56 0.58 0.52 0.56 ms) and G2 (0.92 then 0.50 0.54 0.56 0.50 0.48 0.50 0.54 ms) read
0.00 to 0.04 ms on the phrase itself, which says nothing about their delay.

**The gate can fail.** Test `Bank percussion in time: the gate sees a late start on the phrase of the drums whose
tail hides it ...` sets the restart policy of the drum's part to Precondition (a late start of 25 to 34 ms) and
asserts that the corrected gate's onset spread exceeds 1 ms for B1, F3, F8 and G1, and that it is within 1 ms
for the same four with Clean. Measured with Precondition: B1 33.27 ms (4 hits from a difference render), F3 33.04
ms (none needed), F8 33.08 ms (4), G1 25.10 ms (4), against 0.10, 0.25, 0.10 and 0.17 ms with Clean. The gate
itself, run over all 14 drums with Precondition (temporary override, not committed), fails 19 assertions: the onset
spread of B1, B2, B3, F3, F4, F8, G1 and G3, the 2 ms bound between drums, the peak spread of B1, B2, B3, F4, F6, F7, G2
and G3, and the 1.0 s check of B1; F5, F7, G2 and H7 do not start late with Precondition.

The synthetic tests are unchanged: `Bank percussion in time: the measurement sees a late hit and a weak hit` and
`a long tail hides a late hit in the phrase, and the isolated hits show it` (a synthetic drum whose second hit starts
34 ms late and whose tail is -12 dB at the next note-on: `hitTimings` on the phrase reads less than 1 ms after the
first, `residualBeforeHitsDb` flags it above -40 dB, and on hits 1.0 s apart the late start reads more than 30 ms).

### Open points left by the drafting, settled by measurement

- **G3 Rim Click, "310 ms length to -43 dB" with the envelope counter 0 at 80 ms.** Explained, no change. The
  drafting measured the length on the RMS of the output, which includes its DC level. With the envelope at 0
  the oscillator's output is a constant (the waveform's offset, which the output's DC blocker lets decay): per
  10 ms window from 80 ms on, the mean equals the RMS (`mean -28.4 dB` and `rms -28.4 dB` re peak at 80 ms), and
  both fall by 0.65 dB per 10 ms (-43.4 dB at 310 ms, which is where the "length" came from). Mean-removed,
  the tail is over: the loudest 10 ms window between 100 and 200 ms is -63.0 dB re peak; the AC RMS over 0 to 40
  ms is -9.4 dB. Test `Bank G3 Rim Click: after its envelope ends (80 ms) what remains is the output's DC
  decay, not a tail of the sound`: AC RMS 0 to 40 ms above -12 dB, loudest 10 ms window from 100 to 200 ms below
  -60 dB, the |mean| from 100 to 200 ms between -43 and -30 dB re peak.
- **D2 `filter.key_follow` 50.** The unit is right: the parameter is a percentage (0 to 100 %), 50 % is half of
  16 register steps per semitone, 8 steps per semitone from C4 (`Part.cpp`: `percentToFraction (key follow) x 16
  x (note - 60)`). But it did nothing: the draft's filter lane wrote an absolute `cutoff 500` at every note, which
  overrides the key-followed cutoff, so the register read 500 at every key (measured at C2, C4, C6). Fixed in
  content: the lane no longer sets the cutoff (it keeps `route`, `mode bp`, `res 10` and the sweep), the host
  `filter.cutoff` is 500, key follow 50 %. Measured cutoff register at tick 0: 308 (C2), 500 (C4), 692 (C6).
- **D2 and G6 at the end of the trim range.** D2 (+6.0): oscillator 2 now doubles oscillator 1 (same pulse,
  width 1536; `[wave2]` and `[pulse2]` copies, route 12), +6.14 dB at the output, `mix.level` +0.9. With the
  key follow now working the phrase RMS of the single oscillator fell to -33.03 dB at +6.0 (the melody is above C4), so
  doubling was the one change that reached the level. G6 (+5.3): sustain 5 to 6 (+1.37 dB over the phrase),
  `mix.level` +3.9; it is still a plain triangle. Neither is above +5 dB; the bank test asserts it for all of C1 to H8.
- **E8 and the headroom (E5, E7, E8).** E8's phrase RMS was -32.61 dB (-0.59 dB from the target) with its chord
  peak at -7.28 dBFS, 0.17 dB inside the limit: raising `mix.level` by 0.59 dB would have broken the headroom.
  The chord peak minus the phrase RMS was 25.3 dB at every filter resonance tried (0, 4, 8) and 24.0 dB with a
  static square pulse; the program now keeps its pulse at width 2048 (the draft swept it from 1024 by 24 per tick),
  `mix.level` -1.5: RMS -32.01 dB, chord peak -8.47 dBFS (1.36 dB inside). The alternation of pulse and sawtooth
  is unchanged. E5 (0.94 dB), E6 (1.06 dB) and E7 (0.40 dB) stay legal as drafted.
- **F7 and G2, close to the 1 dB peak-spread limit (0.82 and 0.96 dB), and why noise drums differ from hit to hit.**
  Margin by content, not by loosening the gate, noise only in both; found by measurement and **not general**.
  Mechanism (corrected by 8.22 "Noise drums differ from hit to hit", which corrects 8.6.4's sentence on `phase`): a
  repeated note re-uses its voice, and the noise register carries on from the previous hit, because a restart lead of a few
  ticks latches the register and does not reset it (8.15.5). Successive hits therefore start on different noise
  registers and their peaks differ. Only a voice taken fresh gives identical hits (the register probe shows the same
  register at every hit then: B3 `70007f`, F4 `00ffc0`, F7 `0007fe`, G2 `01f000`). The earlier text here said the
  difference came from hits landing on different voices; that was wrong: with the contract's phrase every hit of
  these four drums is on voice 0. It is not the tails (the drafted G2's spread is identical to three decimals with
  release 7, 8 and 9) and not the sample alignment (the first-hit peak moves by 0.03 dB over ten note-on offsets).
  F7: noise pitch `=F#7` to `=F7` and cutoff 1200 to 1500 Hz (peak spread 0.82 to 0.51 dB, `mix.level` 2.4 to 2.25);
  across 18 pitch and cutoff combinations the spread ran from 0.51 to 2.54 dB, so this is the best of a chaotic set.
  G2: a search of 54 noise-only variants (pitch shifts of the three pitches by -1, 0, +1 semitone, cutoff 800 or 900)
  gave 0.79 dB at best; taken: pitches G7 to F#7 and A#7 to B7, cutoff 900, spread 0.96 to **0.786 dB, margin
  0.214 dB**, `mix.level` 4.1 to 4.5 (peak -20.43 dBFS, deviation +0.04 dB; the draft's 3.5 dB variant with a pulse
  on oscillator 3 was tried and rejected: the row says noise). The "peaks within 1 dB" gate holds on the contract's
  phrase and is not a statement about other spacings.

  Peak spread (dB, largest minus smallest of the eight hit peaks, `hitTimings`' window) of B3, F4, F7 and G2 at other
  spacings, played on C3 with the program's own settings (polyphonic, as saved), eight hits, hold min(0.2 s, 0.8 x
  spacing), measured with the reviewer's hidden case `[.bank64-spread]` (its Solo rows are in the same output):

  | Spacing (s) | Hold (s) | B3 | F4 | F7 | G2 |
  |---|---|---|---|---|---|
  | 0.125 | 0.10 | 0.73 | 1.11 | 1.37 | 1.40 |
  | 0.15 | 0.12 | 1.58 | 2.14 | 1.45 | 1.30 |
  | 0.2 | 0.16 | 0.95 | 1.41 | 2.40 | 1.00 |
  | 0.25 (the phrase) | 0.20 | 0.62 | 0.68 | 0.51 | 0.79 |
  | 0.35 | 0.20 | 0.71 | 1.59 | 1.00 | 1.52 |
  | 0.5 | 0.20 | 1.41 | 1.56 | 1.31 | 0.98 |
  | 0.7 | 0.20 | 0.95 | 1.50 | 0.96 | 1.01 |
  | 1.0 | 0.20 | 0.00 (new voice at every hit) | 0.00 (new voice) | 1.66 (voice 0 every hit) | 0.00 (new voice) |
  | 1.5 | 0.20 | 0.00 (new voice) | 0.00 (new voice) | 0.00 (new voice) | 0.00 (new voice) |

  From 0.125 to 0.7 s every hit of all four drums is on voice 0 and the spread is 0.51 to 2.40 dB (largest: F7 at
  0.2 s, 2.40 dB; F4 at 0.15 s, 2.14 dB); the spread is within 1 dB at the phrase's 0.25 s for all four, for B3
  also at 0.125, 0.2, 0.35 and 0.7 s, for F4 nowhere else, for F7 also at 0.7 s (1.00 at 0.35 s) and for G2 also at
  0.5 s (1.00 at 0.2 s). Where the voice is idle again (1.0 s for B3, F4 and G2, 1.5 s for all four)
  the hits are bit-identical; F7 at 1.0 s still re-uses voice 0 (its release has not ended) and differs by 1.66 dB.
  Whether Clean should also put the noise register into a fixed state at a note start is an owner question for the
  audition, and would be its own step (it moves B2, B3 and their golden).
- **G2's top pitch clamps (found by the independent review, verified).** The table's third pitch for oscillator 3 and
  the rotations after it use `=B7` (MIDI 107, 3951 Hz). The frequency register tops out at 65535, which is
  3848.6 Hz, about 46 cents below B7, so the pitch clamps there. Measured with the register probe
  (`[.bank64-legato]`, G2 at tick 0): registers 35640, 50403 and 65535 for `=C7`, `=F#7` and `=B7` (the last is the
  register's top). The table format has no way to state it honestly: absolute pitches are whole MIDI notes (`=A#7` is
  3729 Hz, 100 cents below B7 and 54 cents below the clamp, but it would change the sound and the spread figures above), so
  the file keeps `=B7` and the clamp is stated here. No other program uses a pitch above A#7 (searched in the
  factory files).
- **Programs that did not meet the tail check.** C5 (table release `a`, 1.5 s nominal) and D6 (table release `d`,
  9 s) rang on after the processor's reported tail (0.61 s, from the host release parameter: the processor does
  not know a table's own release), failing "silent 0.75 s after the reported tail" (-62.7 and -33.1 dBFS in the
  last 100 ms). C5's table release is now 7 (240 ms nominal) and D6's 6; D6's `mix.level` -3.4 to -3.1 (RMS -33.80
  to -33.50 dB). The reported tail itself is not changed (`source/` is outside this step); the next point is the cause.
- **The reported tail leaves out a table's envelope release: a defect of 8.21.1's rule, fixed in a later step (8.22
  "After the independent review").** `getTailLengthSeconds` is 3 x the longest host release among the enabled
  oscillators (`synthTailSeconds`); a table envelope release longer than the parameter release is not in it. 12 new programs
  and A6 and A7 therefore still sound after the reported tail. Measured with the reviewer's hidden case `[.bank64-tail]`:
  one key held 1 s at the key the dump uses, then 12 s; the time after the note-off of the last sample above -80 dBFS
  with the mean of each 10 ms window removed (the "AC" column: the output's slow DC decay through the board's high-pass is
  not sound), and the same without the mean removed:

  | Program | Reported tail (s) | Last sample above -80 dBFS, AC (s) | Over the tail (s) | Same, with its DC (s) | Over the tail (s) |
  |---|---|---|---|---|---|
  | A6 Blip Bass | 0.22 | 0.60 | +0.38 | 0.60 | +0.38 |
  | A7 Major Steps | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | C2 Warm Saw Lead | 0.61 | 0.66 | +0.05 | 1.05 | +0.44 |
  | C7 Ring Sync Lead | 0.61 | 0.80 | +0.19 | 0.80 | +0.19 |
  | D1 Ring Square Lead | 0.61 | 0.66 | +0.05 | 1.00 | +0.39 |
  | D2 Narrow Band Lead | 0.61 | 0.75 | +0.14 | 0.75 | +0.14 |
  | D3 Scoop Pulse | 0.61 | 0.63 | +0.02 | 1.00 | +0.39 |
  | D5 Sweep Pulse Bass | 0.61 | 0.63 | +0.02 | 0.96 | +0.35 |
  | E5 Minor Seventh Steps | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | E6 Filtered Chord | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | E7 Fifth Stab | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | E8 Shifting Chord | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | F1 Suspended Steps | 0.34 | 0.61 | +0.27 | 0.62 | +0.28 |
  | H5 Octave Stack (both parts) | 0.61 | 0.63 | +0.02 | 0.72 | +0.11 |

  The 12 new programs (C2 to H5 in the table) ring 0.02 to 0.27 s past the reported tail on the AC measure; A7 is
  0.27 s and A6 0.38 s (8.22 gives 0.27 s as the upper figure; A6 measures above it). The other programs end inside their reported tail on
  that measure (a few, such as A2 and A5, show a DC tail past it only without the mean removed). **The bank's tail
  check stays as it is** (silence in the last 100 ms, 0.75 s after the reported tail): all 64 pass it, and none of
  these programs is above -80 dBFS 0.75 s after its tail. The rule (a table's envelope release in the reported tail) and
  a strict check (below -80 dBFS when the reported tail ends) come with the fix, as their own step before the release.
  (Done: "The reported tail (8.23)" below.)

### The reported tail (8.23, 2026-11-28)

**The rule.** The synth's tail (`synthTailSeconds`, before the effects' tails and the shell's 30 s cap) is
`max (E, 0.3 s) + 0.516 s`, E the largest, over the parts that can sound (both outside Whole) and their oscillators
that can sound (the parameter's waveform is not Off, or the oscillator's wave lane has rows: the engine's own "active"
rule), of `(756 x (P[R] + 1) + 32 768 x (1 + A)) / clock`: R the largest of the release parameter and every `adsr`
release in that oscillator's wave lane, P the chip's rate periods, A the changes of release the lane's `adsr` rows can
make after the note-off, clock the chip clock. 756 rate periods take the envelope from full level to 0; 32 768 cycles
are one turn of the rate counter (the delay quirk) at each change of rate. 0.516 s is the leave: the 500 ms rule, the
3 ms fade, one control interval, the latency and one 10 ms measuring window. The table's part is worked out when the
table is prepared (`program/TableTail`) and published with it as one 64-bit word per part.

**The four cases the analysis covers (after the independent review).**
1. **Repeat counters carried into the release section.** A note-off jumps to the `release:` row and keeps the lane's
   repeat counters, so which rows run after it depends on when it came. The analysis runs the lane's held trajectory
   once, collects every distinct state of the counters of the repeat rows the release section can reach (at most 64),
   and runs the release section from each; more states than that, or runs beyond the tick budget, count as "rates
   recur". Exact for every table the reviewer's fuzz produced and for all factory tables; the work stays bounded
   (worst table measured: 28 ms, three lanes).
2. **A lane with rows makes its oscillator count,** whether or not it writes a waveform: a lane that only raises the
   gate makes the oscillator sound with its parameter at Off, and its envelope then moves the held output.
3. **Rates that recur after the note-off report the cap.** A loop after the note-off that writes two release rates
   can keep the rate counter from ever matching at some tick periods: the envelope stalls until the 30 s rule
   (measured: more than 60 s at chip level, 30.03 s through the processor). For such a table E is the 30 s rule plus E
   as above, and the shell caps the reported total at 30 s. The withdrawn formula `756 x (P[R] + 1 + 32 768) / clock`
   (about 26 s) was not a bound. No factory table does this. A lane with more than 255 changes of rate after the
   note-off (the count is stored in 8 bits) counts as "rates recur" too, finite or not: a finite table of 51 712 changes
   sounded 30.03 s after its note-off while 255 was reported (10.53 s); it now reports the cap.
4. **`firstwave`:** with the restart section on, each wave lane's row 0 runs at tick 1, so a note released before
   tick 1 hears row 0's writes: they count.

**Why the old rule was short (measured, hidden case `[.tail-diagnosis]`).** No gate survives a note-off (the table
cannot raise one after it), so release sections, slow ticks and loops were never the cause. The causes: a table
`adsr` release longer than the parameter's (C2, D1, D2, D3, D5, H5; C7 in part), and, after the envelopes reach 0, the
DC the note left in the board's high-pass (1.196 Hz): a voice whose wave lanes have ended goes idle, is not quiet
(-120 dB) and leaves by the 500 ms rule; the 3 ms fade of the remaining DC (about -72 dB) is its last sound (A6, A7,
E5 to E8, F1, C7, and on the phrase C4, D4, D6, E1 and H8).

**The idle rule (changed by 8.23).** Once a voice's note is off it is idle when its three envelopes are at 0 and its
wave lanes have ended or 0.3 s have passed since the note-off (before: only when the lanes had ended, or after 30 s).
The voices that looping tables (C2, C3, C6, C8, D7) held for 30 s are free 0.3 s after the note-off. 0.3 s is a bound,
not a cover: B1's holding row (`ticks 255`, 10 ms ticks) runs up to 2.62 s after a note-off and is cut there; G8 (0.42 s)
and H4 (0.32 s) lose their last silent steps on notes released right after the first tick; all other tables' lanes end
within 0.28 s of a note-off (G2 0.28, E1 and F4 0.26, A4 0.22 s; hidden case `[.tail-lanes]`).

**Before and after, all 64.** Reported tail in seconds (before: 3 x the longest release parameter; after: the rule
above); the time the output last sounds above -80 dBFS (10 ms windows, mean removed) after the note-off, for one key
held 1 s and for the category phrase, on the new engine:

| Program | Before | After | Held key | Phrase | Program | Before | After | Held key | Phrase |
|---|---|---|---|---|---|---|---|---|---|
| A1 Init | 0.61 | 0.82 | 0.21 | 0.21 | E1 Sync Growl Bass | 0.61 | 0.82 | 0.60 | 0.64 |
| A2 Moving Pulse | 0.50 | 0.82 | 0.19 | 0.17 | E2 Ring Bass | 0.61 | 0.85 | 0.30 | 0.30 |
| A3 Synced Climb | 0.50 | 0.82 | 0.17 | 0.17 | E3 Sub Triangle Bass | 0.61 | 0.82 | 0.05 | 0.05 |
| A4 Glass Ring | 0.72 | 0.82 | 0.22 | 0.22 | E4 Open Major Steps | 0.34 | 0.82 | 0.11 | 0.11 |
| A5 Closing Door | 0.34 | 0.82 | 0.11 | 0.10 | E5 Minor Seventh Steps | 0.34 | 0.82 | 0.62 | 0.62 |
| A6 Blip Bass | 0.22 | 0.82 | 0.61 | 0.57 | E6 Filtered Chord | 0.34 | 0.82 | 0.62 | 0.62 |
| A7 Major Steps | 0.34 | 0.82 | 0.62 | 0.62 | E7 Fifth Stab | 0.34 | 0.82 | 0.62 | 0.62 |
| A8 Minor Steps | 0.34 | 0.82 | 0.18 | 0.11 | E8 Shifting Chord | 0.34 | 0.82 | 0.62 | 0.62 |
| B1 Short Kick | 0.61 | 0.85 | 0.00 | 0.11 | F1 Suspended Steps | 0.34 | 0.82 | 0.62 | 0.62 |
| B2 Dry Snare | 0.61 | 0.82 | 0.00 | 0.04 | F2 Major Seventh Steps | 0.34 | 0.82 | 0.11 | 0.11 |
| B3 Tick Hat | 0.61 | 0.82 | 0.00 | 0.01 | F3 Square Kick | 0.61 | 0.82 | 0.00 | 0.07 |
| B4 Slow Saw Pad | 2.25 | 1.30 | 0.70 | 1.20 | F4 Falling Noise Snare | 0.61 | 0.82 | 0.00 | 0.04 |
| B5 Shared Chord Pad | 2.25 | 1.30 | 0.70 | 1.20 | F5 Body Snare | 0.61 | 0.85 | 0.00 | 0.20 |
| B6 Band Sweep | 7.20 | 2.95 | 2.39 | 2.40 | F6 Key Tom | 0.61 | 0.82 | 0.00 | 0.12 |
| B7 Pulse Over Pad | 2.25 | 1.30 | 0.70 | 0.74 | F7 Open Hat | 0.61 | 1.30 | 0.00 | 0.57 |
| B8 Bass And Lead | 0.50 | 0.82 | 0.17 | 0.17 | F8 Rattle Snare | 0.61 | 0.82 | 0.00 | 0.09 |
| C1 Noise Edge Lead | 0.90 | 0.85 | 0.27 | 0.31 | G1 Swept Snare | 0.61 | 0.85 | 0.00 | 0.14 |
| C2 Warm Saw Lead | 0.61 | 1.30 | 0.67 | 0.67 | G2 Shimmer Cymbal | 0.61 | 0.85 | 0.00 | 0.26 |
| C3 Hollow Triangle | 0.14 | 0.82 | 0.05 | 0.05 | G3 Rim Click | 0.61 | 0.82 | 0.00 | 0.00 |
| C4 Short Pluck | 0.02 | 0.82 | 0.00 | 0.04 | G4 Slow Pulse Pad | 2.25 | 1.30 | 0.70 | 0.70 |
| C5 Bright Filter Lead | 0.61 | 0.82 | 0.26 | 0.33 | G5 Filter Swell Pad | 4.50 | 2.05 | 1.40 | 1.40 |
| C6 Mixed Wave Lead | 0.61 | 0.82 | 0.36 | 0.80 | G6 Soft Triangle Pad | 2.25 | 1.30 | 0.60 | 0.60 |
| C7 Ring Sync Lead | 0.61 | 0.85 | 0.80 | 0.80 | G7 Mixed Wave Pad | 2.25 | 1.30 | 0.70 | 0.70 |
| C8 Flicker Octave | 0.61 | 0.82 | 0.80 | 0.37 | G8 Zap Down | 0.61 | 0.82 | 0.19 | 0.20 |
| D1 Ring Square Lead | 0.61 | 1.30 | 0.67 | 0.67 | H1 Siren Loop | 0.61 | 0.82 | 0.20 | 0.21 |
| D2 Narrow Band Lead | 0.61 | 1.30 | 0.75 | 0.75 | H2 Wind Gust | 7.20 | 2.95 | 2.40 | 2.40 |
| D3 Scoop Pulse | 0.61 | 1.30 | 0.63 | 0.63 | H3 Data Chatter | 0.61 | 0.82 | 0.19 | 0.20 |
| D4 Thump Bass | 0.61 | 0.85 | 0.27 | 0.77 | H4 Low Blast | 9.00 | 3.55 | 2.87 | 3.00 |
| D5 Sweep Pulse Bass | 0.61 | 1.30 | 0.63 | 0.63 | H5 Octave Stack | 0.61 | 1.30 | 0.64 | 0.71 |
| D6 Rubber Bass | 0.61 | 0.82 | 0.28 | 0.69 | H6 Chord Shimmer | 2.25 | 1.30 | 0.57 | 0.77 |
| D7 Octave Hop Bass | 0.61 | 0.82 | 0.26 | 0.31 | H7 Kick And Snare | 0.61 | 0.85 | 0.00 | 0.20 |
| D8 Round Saw Bass | 2.25 | 1.30 | 0.00 | 0.54 | H8 Bass And Chords | 0.61 | 0.85 | 0.27 | 0.69 |

Regenerated after the fixes of the independent review (2026-11-28, bank test with `VS_BANK_VERBOSE`): every reported
tail and every measured time is unchanged to the table's precision. No factory table carries a repeat counter that
matters into its release section, uses `firstwave`, has rates that recur after the note-off, or has a wave lane with
rows under an oscillator whose parameter is Off that changes the largest E. The smallest margin to the upper bound
(max (measured + 1 s, 2 x measured) minus reported) is G3's 0.18 s; the largest reported tail is H4's 3.55 s.

Every program now ends within its reported tail on both measures, and no reported tail exceeds what sounds by more
than max (1 s, a factor of 2) (the bank test asserts both). The pads' tails get shorter (B4 2.25 to 1.30 s, H4 9.0 to
3.55 s): the old rule took 3 x a nominal time that is already the real release from full level.

**Programs that now end later than before.** Three looping tables used to hold their voice until the 30 s rule, so
their DC decayed uncut; now the voice goes idle 0.3 s after the note-off and leaves by the 500 ms rule, and the fade of
what is left of the DC is heard: C6 Mixed Wave Lead on the phrase 0.39 to 0.80 s, C8 Flicker Octave on the held key 0.41
to 0.80 s; D7 Octave Hop Bass measured 0.58 s on both with the first form of the rule (idle at once) and is back to
0.26 / 0.31 s with the 0.3 s bound. All stay inside the new tail (0.82 s). The loudest looping case (16 keys, velocity
127, Model A, pulse width 0, release 0) sounded 0.81 s on the old engine, its tail reported as 0.02 s; on the new one
0.80 s against 0.816 s (test `B-Side tail: the loudest looping case`).

**B1 at long hit spacings (old engine `origin/main`, new engine).** Eight hits of C3, each held 0.2 s; onset spread,
peak spread, mean onset (first sample at -30 dB of the hit's peak) and the voice each hit starts on (hidden case
`[.tail-spacing]`):

| Spacing (s) | Old: onset spread (ms) | Old: peak spread (dB) | Old: mean onset (ms) | Old: voices | New: onset spread (ms) | New: peak spread (dB) | New: mean onset (ms) | New: voices |
|---|---|---|---|---|---|---|---|---|
| 0.5 | 0.188 | 0.832 | 0.643 | v0 x 8 | 0.188 | 0.832 | 0.643 | v0 x 8 |
| 0.75 | 0.167 | 0.837 | 0.656 | v0 x 8 | 0.167 | 0.837 | 0.656 | v0 x 8 |
| 1.0 | 0.146 | **1.594** | 0.641 | v0 x 8 | 0.146 | 0.622 | 0.635 | v0 x 4, v1 x 4 |
| 1.5 | 0.167 | **1.246** | 0.648 | v0 x 8 | 0.000 | 0.000 | 0.562 | v0 .. v7 |
| 2.0 | 0.146 | **2.139** | 0.651 | v0 x 8 | 0.000 | 0.000 | 0.562 | v0 .. v7 |
| 3.0 | 0.000 | 0.000 | 0.562 | v0 .. v7 | 0.000 | 0.000 | 0.562 | v0 .. v7 |

No figure gets worse; at 1.0 to 2.0 s the old engine was above 1 dB of peak spread (every hit on voice 0, its holding
row still running) and the new one is within the in-time bounds (the voice is free 0.3 s after the note-off, and a
voice not used since starts the hit). At 0.25 s (the phrase) and 0.5 s nothing changes.
G8 and H4, a 30 ms note and the same note 0.5 s later: the second note's peak (-35.93 and -36.26 dBFS) and RMS (-48.11 and
-45.49 dB) are identical old and new; its octave bands are identical for H4 and within 0.1 dB for G8 except the
125 to 250 Hz band (-50.96 to -52.78 dB, 51 dB under the strongest band).

**What moved on six programs (accepted; old engine `origin/main` against the new one, hidden case `[.tail-moved]`).**
58 of the 64 programs render bit-identical to before. On B1, C2, C3, C6, C8 and D7, the tables the 0.3 s bound cuts,
a later note can land on a voice that became free earlier and start from another state. Renders: the category phrase;
one key (the category's) hit six times, each held 0.2 s, at spacings of 0.4, 0.6, 0.9 and 1.5 s; a 16-note chord
held 0.3 s and replayed 0.4 s after its release. "Difference" is the peak of new minus old re the render's peak; per
note (or chord), the largest change of RMS and of peak between its onset and the next; "same" means below -48 dB and
no note's figures change.

| Program | Phrase | Repeat 0.4 s | Repeat 0.6 s | Repeat 0.9 s | Repeat 1.5 s | Chord replay |
|---|---|---|---|---|---|---|
| B1 Short Kick | same | same | same (-48 dB) | +2.9 dB; RMS -0.17, peak +1.01 | +4.3 dB; RMS +0.33, peak -0.77 | same |
| C2 Warm Saw Lead | same | same | same | +2.3 dB; RMS 0.00, peak -0.11 | +2.5 dB; RMS 0.00, peak +0.01 | same |
| C3 Hollow Triangle | +1.5 dB; notes 6 to 8, RMS -0.08, peak -0.75 | same | +5.7 dB; RMS 0.00, peak -0.03 | +5.4 dB; RMS 0.00, peak +0.03 | +5.0 dB; RMS 0.00, peak +0.02 | -2.9 dB; RMS 0.00, peak 0.00 |
| C6 Mixed Wave Lead | same | same | +5.3 dB; RMS -0.01, peak +0.01 | +5.4 dB; RMS -0.01, peak +0.02 | +4.1 dB; RMS 0.00, peak +0.05 | +2.1 dB; RMS 0.00, peak -0.10 |
| C8 Flicker Octave | same | same | +1.4 dB; RMS +0.01, peak -1.09 | +1.4 dB; RMS 0.00, peak -0.48 | +1.2 dB; RMS -0.01, peak +1.00 | +1.2 dB; RMS 0.00, peak -0.13 |
| D7 Octave Hop Bass | same | same | +1.3 dB; RMS -0.21, peak -0.99 | +0.9 dB; RMS +0.21, peak +0.71 | +1.2 dB; RMS +0.15, peak +1.09 | +1.0 dB; RMS +0.02, peak +0.11 |

A difference near or above the render's peak is a waveform that starts at another phase or noise state, not a louder
note: per note the RMS stays within 0.33 dB and the peak within 1.09 dB, the registers are the same.
C3 moves on its own category phrase: notes 4 and 5 differ below -99 dB, notes 6 to 8 by more, in phase (peak
-0.50, -0.75 and +0.72 dB; RMS within 0.08 dB). A 16-note chord replayed after 0.4 s no longer has to steal 16
voices on these tables: the voices of the first chord are free 0.3 s after its release.

**Not covered by the rule (8.23).** A table replaced while notes sound: the sounding voices keep the old table (their
own copy), while the reported tail follows the new one. A switch to Whole while the Upper part still sounds: the tail
counts Lower only from that moment.

### Coverage of C1 to H8

Computed from the files (each row: programs that use the feature in a part that sounds).

| Feature | Programs |
|---|---|
| Model A | C1 C2 C4 C5 C7 C8 D3 D4 D5 D6 D7 D8 E1 E5 E6 E7 E8 G5 H2 H4, H5 (Lower), H8 (both parts) |
| Model B | C3 C6 D1 D2 E2 E3 E4 F1 F2 the nine drums F3 to G3 and H7, G4 G6 G7 G8 H1 H3, H5 (Upper), H6 (both parts) |
| Solo | C1 C2 C4 C5 C6 C7 C8 D1 D2 D3 D4 D5 D6 D7 D8 E1 E2 E3, H8 (Lower) |
| Hard sync | C7 E1 |
| Ring modulation | C7 D1 E2 |
| Combined waveform | C6 D1 E2 G7 |
| Noise in a wave lane | C1 D3 D4 D6 E3 E7 F3 F4 F5 F6 F7 F8 G1 G2 G3 H4 H7 H8 |
| Absolute pitch rows | C1 D3 D4 D6 E3 E7 F3 F4 F5 F6 F7 F8 G1 G2 G3 H3 H4 H7 H8 |
| Relative pitch rows | C2 C3 C6 C7 C8 D3 D7 E1 E4 E5 E6 E7 E8 F1 F2 F6 G4 G8 H1 H5 H6 H8 |
| Looping wave lane (`jump`) | C2 C3 C6 C8 D7 E4 E5 E6 E7 E8 F1 F2 G4 H1 H2 H3 H5 H6 H8 |
| Pulse lane | C1 C4 C5 C6 C8 D1 D2 D3 D4 D5 D6 D7 E2 E5 E6 E7 E8 F1 F3 F5 F8 G1 G2 G3 G4 G7 H3 H5 H6 H7 H8 |
| Pulse ping-pong | C8 D1 D3 D5 E5 G4 G7 H5 |
| Filter lane | C5 D2 D6 E2 E6 G1 G5 H2 H4 H8 |
| Filter key follow | D2 |
| Velocity to cutoff | C5 D6 |
| Low-pass / band-pass / high-pass | C2 C5 D6 D8 E1 E2 E6 G1 G5 H4 H8 / D2 H2 / F7 G2 |
| Restart `classic` / `phase` | C1 C5 C7 D3 D4 D5 D6 D7 / F3 F4 F5 F6 F7 F8 G1 G2 G3 H7 |
| Oscillators doubled in phase (the level) | D2 (two), F3 F4 F5 F6 F8 G1 G3 H7 (two), F7 (three) |
| Frame-rate table arpeggios | E4 E5 E6 E7 E8 F1 F2, H8 (Upper) |
| Dual / Split | H5 H6 / H7 H8 |
| Slow envelope (attack 7 or more) | C7 G4 G5 G6 G7 H2 |

### Differences from 8.22

- **Percussion is Model B for all nine drums (F3 to G3) and H7's two halves,** against the Model column (F3 to F6, F8,
  G1 A; F7, G2, G3 B). The drums have no `chip.model` setting: they are the default, Model B. Cause of the Model A
  peak-gate finding is diagnosed in its own step (8.22 "After the drafting"); the programs go back to the row's model
  there if the gate then holds.
- **"Fixed" rows built as compromises** (the engine has no such feature yet; 8.22 "Fixed today"): C7, D1, E1, E2 (a ring
  or sync source at a fixed interval: oscillator 3 or oscillator 1 sounds at a fixed interval from the key, not at a second key);
  D5 (the width sweep restarts at every note); E4 to F2 (the chord shape is the table's, it does not follow the
  held keys: major second inversion, minor seventh, major, fifth, minor, suspended, major seventh);
  E5 (the width sweeps by ping-pong but restarts at every note), E6 (the filter sweep restarts at every note), E8 (pulse
  and sawtooth alternate; the width is fixed) and H7 (two drums, each in its own key range, not a kit).
- **Readings of rows (8.22 "Readings of rows"):** D7 hops to the octave below, C8 hops above; C4, C8 and D1 are
  Solo; H3 plays the same pattern on every key; the arpeggios use the parameter envelope (osc release 4) and no table
  envelope row, so their first step lasts one tick like the others (E4 to F2 and H8's Upper).
- **Content changed after the drafting** (reasons above): D2 (key follow made effective; oscillators doubled), G6 (sustain 6), E8
  (static pulse width), C5 and D6 (table release), F7 (noise pitch and cutoff), G2 (two of the three noise pitches moved by a semitone and the cutoff 800 to 900, for peak-spread margin; still noise only).
- **E4 at the frame rate** (arpeggio tick, owner's audition decides); the tempo-tick form of E4 is not built here (A7 and A8 are
  the tempo-tick examples).
- **No offsets for C1 to H8** (the owner sets them); the level test holds each within 2 dB of its fixed target, and the final trims within 0.06 dB.
- **The bank test's "own sound" check** counts a table as one setting (G8 and H3 differ from Init in two parameters and carry a table).
- **Six new goldens** (after the owner's audition, see "Goldens for C5 to H8" below).

### Goldens for C5 to H8

`bside_render` (`tests/bside/render`) holds twelve render goldens: A2, A5, A7, B2, B4 and B7 (unchanged, byte-identical when
regenerated) and, one per new kind of content, `prog_c5_bright_filter_lead` (a lead: the same key hard and soft, then a legato
pair), `prog_d6_rubber_bass` (a bass: eight staccato low notes, four at velocity 120 and four at 50), `prog_e6_filtered_chord`
(an arpeggio: one held key), `prog_f5_body_snare` (percussion: four hits of one key), `prog_g5_filter_swell_pad` (a pad: a
four-note chord and its release, 8 s) and `prog_h8_bass_and_chords` (a Split: low notes below G3, then a chord above it while a
low note sounds). Same harness features and tolerances as the first six; nothing was loosened. Generated on macOS arm64 Release
(`VS_UPDATE_GOLDENS=1`), the same way as the first six; the harness compares features within tolerances, not samples (Windows and Linux x86_64 are confirmed by CI only). Each new golden was shown to fail on one changed value of its program (all restored; the left channel's figures, the same at block sizes 512, 97 and 16):

| Golden | Changed value | Result |
|---|---|---|
| C5 | `filter.cutoff` 1000 to 1500 | cells over 3 dB 53.7 % (5367 % of the limit), mean 7.76 dB, level 4.20 dB |
| D6 | `filter.cutoff` 640 to 900 | cells over 3 dB 30.4 % (3039 %), mean 3.40 dB, level 0.90 dB |
| E6 | `mix.level` -2.2 to -4.2 | mean 2.00 dB (499 % of the limit), level 2.00 dB |
| F5 | `mix.level` 0.9 to 3.9 | cells over 3 dB 1.48 % (148 %), mean 2.94 dB, level 3.00 dB |
| G5 | `mix.level` -5.7 to -8.7 | mean 2.95 dB (738 %), level 3.00 dB, tail shift 2 frames |
| H8 | Upper `mix.level` -11.5 to -5.5 | cells over 3 dB 45.1 % (4507 %), mean 2.67 dB, level 6.00 dB |

The render label takes 5.8 s for the B-Side golden case with twelve programs (about 0.48 s per program, so about 2.9 s more than
with six).

### Tests, run time and what shows they can fail

The enforcing cases over the 64 programs are in `BankTests.cpp`: `Bank: 64 programs A1 to H8 in slot order ...` and
`Bank: the 16 files A1 to B8 are unchanged` (smoke tier, 0.15 s and 0.02 s); `Bank level rule: ...` (slow, 51 s: loads, sounds,
finite, chord headroom, the level against the fixed targets, the limiter's knee, the state round-trip, applied over
held notes, and "silent 0.75 s after the reported tail" for every program, H7's halves each on its own phrase);
`Bank: a program applied while notes sound fades them first: Vintage's step rule for all 64 programs ...` (slow,
0.76 s: from Init in Dual and from the previous program; the direction into Init is `S4bReviewTests.cpp`, a smoke case now over 64
programs, 0.37 s); `Bank percussion in time: over the eight hits ...` (slow, 8.8 s with eight jobs: the phrase for every
drum, the difference renders, the 1.0 s additions) and `... the gate sees a late start ...` (slow, 6.0 s: the mutation
proof on B1, F3, F8 and G1 with Precondition), and the two synthetic cases (under 0.01 s each); the G3 case (0.15 s).
The first 16 programs' own cases are unchanged.

The independent review's harness is `tests/bside/review/Bank64ReviewTests.cpp` (in `BSideTests`; written from the
contract and the program files, not from the authors' tests): a test holds each of the 48 rows of C1 to H8 (wave lanes
per tick, filters, widths, velocity, models, key modes, Solo and split points, from the registers per tick). Its
default cases: `Bank64 review: wave-lane sequences ...` (slow, 5.8 s), `... filter, width and velocity rows ...` (slow,
1.7 s) and `... models, key modes, Solo and split points ...` (smoke tier, 0.27 s). Its hidden cases (print only,
run by tag) are `[.bank64-dump]` (registers per tick), `[.bank64-spread]` (the table under the open points), `[.bank64-tail]` (the tail table: 8.3 s), `[.bank64-timing]` (the in-time gate on the phrase for every drum,
three restart policies) and `[.bank64-legato]` (a legato note on the Solo leads; G2's frequency registers).

Time on this Mac (arm64 Release, `ctest -R "^bside: "`, `-j 1` for the smoke tier, `-j 8` for the slow tier):
the smoke tier 13.77 s before this step (two stale cases failed: the bank size) and 13.06 s and 14.30 s in two runs
after (and, after the independent review's fixes, `-LE slow -j 1` on `^bside: `: 13.58 s on this branch, 13.83 and 13.77 s in two further runs, against 13.26 and 13.19 s for `origin/main` (90 tests against 94): growth 0.6 s, far under the 10 s limit); the cases added to it total 0.7 s (bank test 0.15, hash 0.02, the G3 case 0.15, the synthetic case 0.01, and the
review case, now over 64 programs, 0.37). The slow tier 102 s of processor time before, 147 s after
(61 s of wall time with 8 jobs, against 21.6 s): the level test about 12 s to 51 s. `scripts/check-tiers.sh` passes
(after the review's fixes `BSideTests: slow catch2=73 ctest=73, serial 7=7`, all executables equal).

Each gate was shown to fail on a changed program or a broken check (all restored): C3 `mix.level` 2.2 to -1.0: level
deviation 3.17 dB; F4 2.4 to 5.0: +2.61 dB; H7's Upper (snare half) 0.9 to -2.5: +3.39 dB at the snare half only (the
half is judged on its own); E8 -1.5 to +1.5: RMS deviation +3.01 dB and the chord headroom (two failures); D6's table
release 6 back to `d`: last 100 ms -32.8 dBFS (and before the fix C5 -62.7, D6 -33.1: the check failed on the drafts);
A3 `mix.level` 2.2 to 2.3: the hash test fails; D3's name `Scoop Pulses`: the names test fails; H7's category: the
category check fails; D2 back to +6.0: the +5 dB cap fails; F5 with a silent row at the start of each wave lane (onset
20 ms late): the 2 ms bound between drums fails (mean onset 53 ms later); the in-time bounds narrowed to 0.1 ms and 0.5 dB
(broken checks): 15 failed assertions, among them B1, B2, B3, F3, F4 and F6; the step rule narrowed to 0.02: failures, the first at the apply from H8;
the state round-trip compared against the next slot's program: failures; G3's release 3 to 9: the AC tail check fails
(-30.9 dB against -60). Two mutations did not fail and were replaced: F5 with only oscillator 1's lane delayed (oscillator
2's lane starts the sound: onsets unchanged), and F3 and F5 with restart policy Authentic (no late start at this spacing).

After the independent review (2026-11-27) the same gates were shown to fail again where they changed: the in-time gate with restart
policy Precondition on every drum (19 failed assertions, listed under "Percussion in time"; B1, F3, F8 and G1 each fail on the onset
spread of the phrase, F8 33.08 ms and G1 25.10 ms, which the first integrated form let pass); the constants' tie to the first
16 programs' medians moved from 0.03 to 0.05 dB (measured medians -32.0246, -33.5100, -20.4716 dB against the constants -32.025,
-33.510, -20.472: deviations 0.0004, 0.00002 and 0.0004 dB).
