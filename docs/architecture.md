# Architecture contracts

The interfaces that let milestones be built in parallel. Each section is the contract for one work
stream: what it must provide, what it may touch, and the gates it must pass. The *reasons* for the
choices are in `docs/decisions.md`. Internals not specified here are the implementer's call.

Change a contract only in its own commit, and only when no agent is working against it.

## 1. Signal and event flow (target after M5)

```
host MIDI ─► EventParser ─► KeyRouter ─► [Arp/Seq] ─► Part "lower" ─┐ mono
 (raw bytes)  (NoteEvent)   (M3: whole/   (M4, per     Part "upper" ─┤ mono
                             dual/split)   part)                     ▼
                                                    PartMixer (level, balance, pan) ─► stereo bus
                                                    ─► Chorus ─► Delay ─► Reverb ─► master gain × trim
                                                    ─► NaN guard ─► soft limiter ─► clamp ─► host
```

- A **Part** is mono from its voices through its decimator (one decimator per part). Stereo starts at
  the PartMixer. Voices run at the oversampled rate; everything after the decimator runs at the host rate.
- FX add **no latency**. Reported latency stays decimator + BLEP delay.
- Everything in this diagram runs on the audio thread: all `CLAUDE.md` real-time rules apply.

## 2. Note events (introduced in M2)

`source/common/engine/NoteEvent.h`, JUCE-free, plain data:

```cpp
namespace vs
{
enum class EventType : std::uint8_t { NoteOn, NoteOff, PitchBend, ModWheel, SustainPedal,
                                      AllNotesOff, AllSoundOff, ResetControllers };

struct NoteEvent
{
    int offset;          // sample position inside the current render call, host rate, ascending
    EventType type;
    std::uint8_t note;   // NoteOn / NoteOff
    float value;         // NoteOn: velocity 0..1; PitchBend: -1..1; ModWheel: 0..1; SustainPedal: 0 or 1
};
}
```

- The processor parses raw MIDI bytes **once** per block into a preallocated `NoteEvent` buffer
  (never build a `juce::MidiMessage`). NoteOn with velocity 0 becomes NoteOff. Channel is ignored
  (omni) until M3 decides otherwise. Unknown messages are dropped.
- Buffer capacity is fixed at prepare time (2048 events per render call). On overflow the remaining
  events of that block are dropped and an `AllNotesOff` is appended at the last offset, so a note
  can never hang.
- **Panic semantics:** `AllNotesOff` (CC 123 and the overflow marker) releases all keys **and clears
  the sustain pedal**, so a held pedal can never keep notes hanging. `AllSoundOff` (CC 120) also
  silences the voices immediately. `ResetControllers` (CC 121) resets pitch bend, mod wheel and
  the sustain pedal (notes held only by the pedal are released).
- Malformed channel messages (too short, or a data byte with the high bit set) are dropped, not
  interpreted. Events positioned before the block are applied at offset 0; events at or after its
  end are applied after the last sample; a zero-length block still applies its events.
- `Part::render` takes `std::span<const NoteEvent>` instead of a `juce::MidiBuffer`. Events are applied
  sample-accurately by splitting the block, as today.
- The same type is the input and output of the arpeggiator/sequencer (section 6), which is why it
  must stay JUCE-free and trivially copyable.

## 3. M2 — polyphony (serial track)

### 3.1 Files

| File | Content |
|---|---|
| `engine/NoteEvent.h` (new) | Section 2 |
| `engine/VoiceAllocator.h` (new, JUCE-free) | Pure note → voice decision logic, no DSP, unit-testable without audio |
| `engine/Voice.*`, `engine/Part.*` | 16 voices, steal fade, portamento, velocity, optimisation |
| `PluginProcessor.*` | Event parsing, `Part::render` call |
| `params/PartParamList.h`, `Mappings.h`, `ParameterLayout.cpp` | New parameters (3.4) |
| `tests/dsp_unit/` | `VoiceAllocatorTests.cpp` (new), `PartTests.cpp` (extended) |

### 3.2 Behaviour

`kMaxVoices = 16` per part. Voice `i` of a part is seeded `partSeed + i` (deterministic renders).
One LFO per part, shared by all voices. The LFO delay restarts when a note starts with no other key held.

**Assign modes** (per part):

| Mode | Behaviour |
|---|---|
| Poly | One voice per note. Choice order for a new note: (1) a voice already sounding the same note (retrigger it), (2) the voice that has been idle longest, (3) steal. |
| Unison | Monophonic, last-note priority. `unison voices` (2/4/8/16) voices play the note, detuned symmetrically across `unison detune` (0–50 ct total spread). Output is scaled by 1/√n so loudness stays roughly constant. |
| Solo | One voice, last-note priority: a new note retriggers the envelopes; releasing a key while another is held returns to that note **without** retrigger (as in M1). |

Changing the assign mode or the unison voice count releases all sounding voices (no reset click).

**Stealing** (Poly, when all 16 are busy): steal the oldest voice in release; if none is in release,
the oldest held voice, but never the most recently started one. The stolen voice fades out over
**3 ms** (linear), is reset, and then starts the new note, so a stolen note starts 3 ms late.
No extra voices are allocated for the fade.

**Sustain pedal (CC 64):** key releases are deferred while the pedal is down and applied when it
comes up. In Solo/Unison the pedal holds the sounding note. Notes held only by the pedal count as
"a key held" for the LFO-delay restart, but not for Legato portamento.

**Unison** follows the Solo rules for retrigger and legato return. Its voices sit evenly across the
detune spread and start with a fixed phase pattern, so the level is the same on every note and
equal to one voice at any detune.

**Parameter names** in the host carry the part prefix ("Lower Portamento Time").

**Portamento** (per part): RC glide of the pitch (in semitones); `porta time` is the time to cover
99 % of the interval, 0 = off. Mode `Always` or `Legato` (glide only when a key is already held).
In Poly, a new voice glides from the pitch of the previously played note.

**Velocity** (per part):
- `vel → VCA`: gain = 1 − amount × (1 − velocity).
- `vel → VCF`: the VCF envelope-mod depth is scaled by 1 − amount × (1 − velocity).

**Pitch bend range** (per part): 0–12 semitones, default 2. **Mod wheel (CC 1)** adds vibrato: it
adds `wheel × mod wheel depth` to the VCO LFO mod amount (same taper and target switch as the slider).

### 3.3 Allocator requirements

- No allocation, no JUCE, no DSP state. It tracks key state, pedal state and voice ages, and emits
  actions for the Part to execute: *start(voice, note, velocity, glideFrom)*, *retarget(voice, note)*
  (legato pitch change), *release(voice)*, *steal(voice, note, velocity, glideFrom)*.
- The Part reports back when a voice has gone idle (ENV-2 finished).
- Deterministic: the same event sequence gives the same voice assignment.
- Exact signatures are the implementer's choice; the unit tests are written against behaviour in 3.2.

### 3.4 New parameters (all per part, appended to the lists in this order)

Float, appended to `VS_PART_FLOAT_PARAMS`:

| Member | ID suffix | Name | Range (default) | Mapping |
|---|---|---|---|---|
| `portaTime` | `porta.time` | Portamento Time | 0..1 (0) | 0 = off, else 5 s × v² |
| `unisonDetune` | `unison.detune` | Unison Detune | 0..1 (0.3) | 50 ct × v total spread |
| `velToVca` | `vel.vca` | Velocity → VCA | 0..1 (0.5) | linear amount |
| `velToVcf` | `vel.vcf` | Velocity → VCF | 0..1 (0) | linear amount |
| `modWheelDepth` | `mod.wheel_vco` | Mod Wheel Vibrato | 0..1 (0.3) | added to VCO LFO mod |

Choice, appended to `VS_PART_CHOICE_PARAMS`:

| Member | ID suffix | Name | Choices (default) |
|---|---|---|---|
| `assignMode` | `assign.mode` | Assign Mode | Poly, Unison, Solo (Poly) |
| `unisonVoices` | `assign.unison_voices` | Unison Voices | 2, 4, 8, 16 (4) |
| `portaMode` | `porta.mode` | Portamento Mode | Always, Legato (Always) |
| `bendRange` | `bend.range` | Bend Range | 0 … 12 semitones (2) |

Follow the `add-parameter` skill. `stateVersion` stays 1 (pre-release). The host parameter count
goes from 78 to 96; update `host_smoke` and `ProcessorTests`.

### 3.5 CPU optimisation (part of M2, done **before** the voice count goes up)

Budget: 32 voices at 2× oversampling, 48 kHz, under **15 % of one core** on the reference Mac,
*including* part overhead and leaving room for the effects (≤ 1.5 %, section 5).

Baseline (`voice_bench`, non-LTO, best of 3, 2026-11-12): **0.35 % per voice** at 2× with 32 voices
running, so 32 voices ≈ 11.2–11.5 %. Per-part overhead (smoothing, LFO, decimator) is about 0.04 %.
That fits, but M2 adds per-voice work (glide, velocity, steal fade, unison detune) and the effects
need their share. Target for M2: **≤ 0.30 % per voice** with all 32 running, measured the same way.
Where the time goes inside a voice has not been profiled yet; profile before optimising.

Permitted means (implementer's choice):
- Control-rate coefficient updates (pitch → phase increment, cutoff → `g`) with interpolation
  between updates. Audio-rate accuracy is required only where the modulator is audio-rate
  (cross-mod, sync).
- Parameter smoothing at control rate instead of 23 one-poles per oversampled sample.
- Voice-by-voice block rendering into an accumulation buffer; skip idle voices entirely.
- Bounded-error fast approximations of `exp2`/`tan`, with the error stated and tested.
- SIMD only as portable code (plain loops the compiler vectorises, or `juce::dsp::SIMDRegister`);
  no x86-only intrinsics without a NEON path.

Must stay true (existing tests, do not relax): alias ≤ −100 dB up to a 5 kHz fundamental; VCF
−12.04/−6.02 dB at fc; self-oscillation at fc ± 3 %; static pitch error ≤ 0.1 cent; envelope
timing; sample-accurate note-on; deterministic renders; no zipper noise on parameter moves
(add a test if smoothing changes). **Renders must not depend on the host block size or on where
events split the block, at any Vintage amount** (tested with Vintage at maximum). Approximations
return NaN for NaN input, so the processor's non-finite output guard still fires.

### 3.6 Gates for M2

1. All existing tests pass unchanged, except where the contract changes behaviour (state that per test).
2. New tests: allocator (every row of 3.2), 16-note chord renders 16 distinct pitches, 17th note
   steals without a click (bounded sample-to-sample step during the fade), sustain pedal, portamento
   timing, velocity scaling, bend range, mod wheel, unison detune spread and loudness, mode change
   without click, event-buffer overflow never hangs a note.
3. `voice_bench`: 16 and 32 voices inside the budget; per-voice target met or the gap explained.
4. pluginval strictness 10; `realtime-review` by a fresh reviewer; CI green on all three targets.
5. Audition render (`[.render]`) updated with a polyphonic demo for the owner's ear.

## 4. M3 — bi-timbral (serial track of Wave 2)

### 4.1 Structure
- Two `Part` instances, **Lower** and **Upper**, with different seeds, each fed by its own parameter
  binding (`lower.*`, `upper.*`; the parameters already exist). One LFO per part. Vintage is global.
- `engine/KeyRouter.h` (new, JUCE-free, no allocation): takes the parsed `NoteEvent`s of a render
  chunk and writes one event list per part.
- `engine/PartMixer.h` (new, JUCE-free): mono part outputs → stereo bus.
- The processor output becomes true stereo. With a mono output bus the result is (L + R) / 2.

### 4.2 Key modes (global choice parameter `key.mode`)
| Mode | Routing |
|---|---|
| Whole (default) | All notes to Lower. Upper is silent and costs no CPU. |
| Dual | All notes to both parts (up to 32 voices). |
| Split | Notes below the split point to Lower, notes at or above it to Upper. |

- Pitch bend, mod wheel, sustain pedal, All Notes Off, All Sound Off and Reset Controllers go to
  both parts in every mode. MIDI channel is ignored (omni).
- **A note-off always goes to the part(s) that received the note-on.** The router remembers the
  owner of each of the 128 keys, so moving the split point while keys are held can never hang a note.
- **Changing the key mode releases all voices of both parts** (as All Notes Off, without clearing
  controllers) and forgets held keys; no click.
- The split point (`key.split_point`, MIDI note 0–127, default 60, shown as a note name) only
  affects notes pressed after the change.

### 4.3 Mixer
- `mix.balance` (global, −1…+1, default 0) between Lower and Upper, and `mix.pan` (per part,
  −1…+1, default 0, appended to the per-part float list) use the same **no-boost law**: unity on
  both sides at centre; toward either side the near side stays at exactly unity and the far side
  falls (√2·cos θ, capped at 1) to exactly 0 at the extreme. Balance has no effect in Whole mode.
- All gains are smoothed (no zipper noise).
- **Latch after a key-mode change:** a part that is still sounding keeps its mixer gains until it
  starts its first new note or has gone silent, so release tails fade at the level they were heard at.
- Key mode and split point are read once per host block: a change takes effect at that block's
  first sample (accepted; automation of these two is block-accurate, not sample-accurate).

### 4.4 Oversampling by host rate (closes the open CPU item)
| Host rate | Real time | Offline render |
|---|---|---|
| below 44.1 kHz | 4× | 4× |
| 44.1 kHz to below 88.2 kHz | 2× | 4× |
| 88.2 kHz and above | 1× | 2× |

The internal rate is then at least 88.2 kHz at every host rate from 22.05 kHz up. Latency is the
measured delay of the decimator alone plus the BLEP delay, rounded to the nearest sample (6 at 2×,
5 at 4×, 8 at 1×). The alias gate's band is 0 to min(20 kHz, 20/48 × host rate). The alias gate (≤ −100 dB, 0–20 kHz) and all
existing DSP tests must pass in every configuration; `voice_bench 192000` must show 32 voices
inside the 15 % budget.

### 4.5 New parameters
Appended after all existing ones, in this order: per-part float `mix.pan` (at the end of
`VS_PART_FLOAT_PARAMS`, so it exists as `lower.mix.pan` and `upper.mix.pan`); then global
`key.mode` (Whole, Dual, Split), `key.split_point`, `mix.balance`. Host parameter count 96 → 101.
`stateVersion` stays 1 (pre-release). Follow the `add-parameter` skill.

### 4.6 Gates for M3
1. All existing tests pass; changed expectations are listed and justified (parameter count, stereo).
2. New tests: router (every row of 4.2, split-point moves with held keys, mode change, controllers
   to both parts, random event streams never hang a note); Dual = sum of both parts within float
   tolerance when rendered separately; Split boundaries; balance and pan laws (constant power
   ±0.1 dB); Whole mode: Upper costs no CPU and is silent; stereo output and mono fold-down;
   block-size independence with both parts sounding at full Vintage; oversampling table 4.4 incl.
   latency and the alias gate at a 96 kHz host rate; state round-trip of the new parameters.
3. `voice_bench`: Dual with 32 voices at 48 kHz and at 192 kHz inside the budget.
4. Sanitizer run, pluginval strictness 10, independent review, CI green on all four targets.
5. Audition render `m3_demo`: a Dual layer (two different patches), a Split (bass below, lead
   above), a split-point move and a mode change while playing.

## 5. M5 — effects (parallel track, new files only)

### 5.1 Common interface

Header-only, JUCE-free, in `source/common/fx/` (`Chorus.h`, `Delay.h`, `Reverb.h`), namespace `vs::fx`:

```cpp
struct XParams { /* plain floats/ints in physical units (Hz, seconds, 0..1) */ };

class X
{
public:
    void prepare (double sampleRate, int maxBlockSize);   // the only place that allocates
    void reset() noexcept;                                // clear all state, no allocation
    void setParams (const XParams&) noexcept;             // once per block; the block smooths internally
    void process (float* left, float* right, int numSamples) noexcept;  // in place, dry + wet
    static double tailSeconds (const XParams&) noexcept;  // pure function, callable from any thread
};
```

- Sample rates 44.1–192 kHz; `numSamples` from 1 to `maxBlockSize`; results must not depend on
  the block size (same output for 1-sample and 512-sample blocks, within float tolerance).
- No latency. No allocation, locks or exceptions after `prepare`. No denormal stalls with silent input.
- **Bounded work per call:** `process`, `setParams` and `reset` never clear or touch more memory
  than a small multiple of `numSamples` (no bulk clearing of delay lines on the audio thread; stale
  content is hidden by gating reads). `reset()` is therefore safe on the audio thread.
- A non-finite or absurdly large input sample is replaced by 0 at the effect's input, so one bad
  sample cannot poison a feedback path.
- `tailSeconds` is computed from the parameters only (no object state), so the processor can call
  it on the message thread. The reported tail is capped at 30 s.
- With the effect at level/mix 0 or mode Off the output equals the input **bit-exactly**, and
  switching it on or off never clicks (short crossfade).
- Own implementations only (AGPLv3). Published algorithms are fine; copied code needs a compatible
  licence and a note in `docs/decisions.md`.
- Parameter IDs, host mappings and wiring into the processor are **not** part of this track; they
  happen in the Wave 3 integration step. Do not touch `source/params/` or `PluginProcessor.*`.

### 5.2 The three effects

| Effect | Character and parameters | Must-pass tests |
|---|---|---|
| **Chorus** | Classic bucket-brigade style stereo chorus: mono sum in, L/R modulated in anti-phase, band-limited wet path, clean (no added noise). Params: `mode` (Off, I, II; I slow and deep, II faster), `mix` (full mix = wet about as loud as dry). | Mono-compatible at the default mix (worst dip of L+R below dry ≤ 6 dB for sines across 900–1100 Hz) and never a full cancellation at maximum mix, delay modulation stays inside the delay line, interpolation error ≤ −80 dB against the ideal delayed sine, mode switch click-free. |
| **Delay** | Stereo delay, `time` 1 ms–2 s, `feedback` 0–95 %, `damping` (low-pass in the feedback path), `pingPong` on/off, `level`. Time changes glide (no zipper, no clicks). | Echo spacing exact to ±1 sample, feedback decay per repeat matches the setting ±0.5 dB (also at fractional delay times), stable at max feedback for 60 s of noise, time sweep without discontinuities (tested at feedback 0, because repeats re-pitch during a glide). |
| **Reverb** | Algorithmic hall/plate (FDN or plate topology), lush and smooth to suit pads. Params: `decay` 0.3–20 s (RT60), `damping`, `preDelay` 0–200 ms, `level`. | RT60 at 1 kHz within ±15 % of the setting and independent of sample rate, bounded energy for any parameter combination, L/R tail correlation < 0.5, tail falls below −120 dBFS after silence, no metallic ringing: with impulse excitation, no tail-spectrum peak > 6 dB above the third-octave mean, 150 Hz–16 kHz, across decay, damping and sample-rate extremes. |

### 5.3 Gates for M5 blocks

- Tests in `tests/fx_unit/` (Catch2, added to `VintageSynthTests`).
- `tests/benchmarks/FxBench.cpp` (`fx_bench` target): all three effects together **≤ 1.5 % of one
  core** at 48 kHz stereo.
- A hidden `[.render]` test writes an audition WAV (dry pad phrase, then each effect, then all three).
- `realtime-review` by a fresh reviewer.

## 6. M4 — arpeggiator and sequencer (parallel track of Wave 2: module and tests only)

Pure, JUCE-free event transformers in `source/common/seq/`, tested on event lists. Host parameters and
wiring into the processor happen in Wave 3. One instance sits in front of a part.

```cpp
struct Transport { double sampleRate; double bpm; double ppqPosition; bool playing; };

// Returns the number of events written to `out` (ascending offsets). Never allocates.
int process (std::span<const NoteEvent> in, const Transport&, int numSamples,
             std::span<NoteEvent> out) noexcept;
```

### 6.1 Common rules
- **Clock:** when the host transport is playing, steps are locked to the host's musical position
  (`ppqPosition`, `bpm`), sample-accurately, including tempo changes, loop jumps and playback
  starting mid-bar. When the transport is stopped, an internal clock runs at the module's own tempo
  setting and starts on the first key.
- Rate as a note division: 1/4, 1/8, 1/8 triplet, 1/16, 1/16 triplet, 1/32. Swing 50–75 %
  (delays every second step). Gate length 5–100 % of the step.
- **Every note-on it emits gets a note-off**, also on bypass, mode or setting changes, All Notes
  Off, transport stop/start and reset. A random stream of events and setting changes must never
  leave a note sounding.
- Pitch bend, mod wheel and panic events pass through unchanged, in order. **While the module is
  on it consumes the sustain pedal** (it keeps released keys in the pattern) and does not pass it
  to the part; switching on or off hands the pedal state over.
- At 100 % gate, when the next note has a different pitch, its note-on comes before the previous
  note-off (legato: a Solo part can glide); same pitch: off, then on.
- A small deviation of the host position (up to about one step, e.g. during tempo ramps) is drift:
  re-anchor without cutting or repeating notes. Only a larger discontinuity or a transport
  start/stop releases and resynchronises. Swing and rate changes never repeat or skip a step.
- Output velocity: the pressed key's velocity (arp) or the step's velocity (sequencer).
- Deterministic: same input, transport and seed → same output, for any block size.
- When off, events pass through bit-exactly.
- Output capacity is fixed; on overflow it stops emitting new notes, and a note-off that does not
  fit stays owed and is retried, so no note can hang. `ArpSeq::minimumCapacity` gives the size at
  which nothing is ever dropped.

### 6.2 Arpeggiator
- Modes: Up, Down, Up & Down (end notes not repeated), Random (seeded), As Played.
- Octave range 1–4. Hold (latch): notes stay in the pattern after the keys are released; the next
  key pressed after all keys were up starts a new pattern.
- Keys added or released change the pattern from the next step. With the sustain pedal down,
  released keys stay in the pattern.

### 6.3 Step sequencer
- 1–16 steps. Each step: semitone offset (−24…+24), type (Note, Rest, Tie) and velocity.
  A Tie extends the previous note without retriggering.
- It plays while a key is held: the lowest held key sets the transposition (relative to C4) and
  the sequence restarts from step 1 when the first key is pressed. With Hold on it keeps playing
  after release, and a new key re-transposes without restarting.
- Step data is plain data in the module's settings struct (host parameters are defined in Wave 3).

### 6.4 Gates for M4
- Tests in `tests/seq_unit/`: every rule above; timing exact to the sample against an independently
  computed expectation at several tempi, rates, swing values, sample rates and block sizes
  (including 1-sample blocks and tempo changes mid-block); loop jumps; long random streams with the
  "no hanging note" and "note-offs match note-ons" invariants.
- No allocation (the existing allocation counter test pattern), sanitizer-clean, independent review.
- Does not touch `source/engine/`, `source/params/` or `PluginProcessor.*`.

## 6a. Wave 3 integration: effects and arpeggiator/sequencer in the plugin (serial track)

Wires the standalone modules of sections 5 and 6 into the processor and defines their host
parameters. No change to the modules' DSP or logic unless a defect is found (then fix it there,
with a test).

### 6a.1 Signal and event flow
```
host MIDI → EventParser → KeyRouter → ArpSeq (one per part) → Part lower / Part upper
          → PartMixer → Chorus → Delay → Reverb → master gain → non-finite guard + clamp → host
```
(Since Wave 4 the output stage is master gain × trim → non-finite guard → soft limiter → clamp; see 6c.)
- The effects run on the stereo bus at the host rate, add no latency, and are skipped bit-exactly
  when off (chorus mode Off, delay and reverb level 0).
- `getTailLengthSeconds()` is the largest of the effects' static `tailSeconds (params)` (each
  capped at 30 s), computed from the parameter values, callable from any thread.
- When the non-finite guard fires it resets both parts, both arp/seq instances and all three effects.
- `reset()` and `prepareToPlay` reset everything together (parts, router, arp/seq, effects).
- **Transport** comes from the host play head on the audio thread: tempo, musical position and the
  playing flag. If any of them is missing, the transport counts as stopped (internal clock). When
  the host block is larger than the prepared size and is rendered in chunks, the position for each
  chunk is advanced from the block's start position.
- Arp/seq settings are built from the parameter atomics once per host block on the audio thread.
- Event buffers behind each arp/seq are sized with `ArpSeq::minimumCapacity` for the prepared block.

### 6a.2 New host parameters (global; appended after all existing ones, in this order)
Effects:

| ID | Name | Range (default) | Mapping |
|---|---|---|---|
| `fx.chorus.mode` | Chorus | Off, I, II (Off) | |
| `fx.chorus.mix` | Chorus Mix | 0..1 (0.5) | the block's mix curve |
| `fx.delay.time` | Delay Time | 0..1 (700 ms) | 1 ms … 2 s, exponential |
| `fx.delay.feedback` | Delay Feedback | 0..1 (0.35) | 0 … 95 % |
| `fx.delay.damping` | Delay Damping | 0..1 (0.3) | |
| `fx.delay.ping_pong` | Delay Ping-Pong | Off, On (On) | |
| `fx.delay.level` | Delay Level | 0..1 (0) | |
| `fx.reverb.decay` | Reverb Decay | 0..1 (2.5 s) | 0.3 … 20 s, exponential |
| `fx.reverb.damping` | Reverb Damping | 0..1 (0.5) | |
| `fx.reverb.predelay` | Reverb Pre-Delay | 0..1 (20 ms) | 0 … 200 ms |
| `fx.reverb.level` | Reverb Level | 0..1 (0) | |

Arpeggiator and sequencer (one settings set; both instances use it):

| ID | Name | Range (default) |
|---|---|---|
| `arp.mode` | Arp/Seq Mode | Off, Arpeggiator, Sequencer (Off) |
| `arp.target` | Arp/Seq Part | Lower, Upper, Both (Both) |
| `arp.rate` | Arp/Seq Rate | 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 (1/16) |
| `arp.swing` | Arp/Seq Swing | 50 … 75 % (50) |
| `arp.gate` | Arp/Seq Gate | 5 … 100 % (50) |
| `arp.hold` | Arp/Seq Hold | Off, On (Off) |
| `arp.tempo` | Internal Tempo | 20 … 300 bpm (120) |
| `arp.pattern` | Arp Pattern | Up, Down, Up & Down, Random, As Played (Up) |
| `arp.octaves` | Arp Octaves | 1 … 4 (1) |
| `seq.length` | Seq Length | 1 … 16 (16) |
| `seq.stepNN.note` (NN = 01…16) | Seq Step NN Note | −24 … +24 semitones (0) |
| `seq.stepNN.type` | Seq Step NN Type | Note, Rest, Tie (Note) |
| `seq.stepNN.velocity` | Seq Step NN Velocity | 0..1 (0.8) |

The step parameters are appended step by step (note, type, velocity for step 01, then step 02, …).
69 new parameters: host parameter count 101 → 170. Display text and DSP share the mappings in
`params/Mappings.h`. Continuous effect parameters are smoothed by the blocks themselves; switches
are not smoothed. `stateVersion` stays 1 (pre-release). A part not selected by `arp.target` gets
its events unchanged. The random seed is fixed, so renders are reproducible.

### 6a.3 Gates
1. All existing tests pass; changed expectations (parameter count, tail length) are listed.
2. New tests: every parameter reaches its module with the documented mapping (display ↔ value
   round-trip); effects off = bit-identical to the M3 output; each effect audible and stereo when
   on; tail length matches the parameters; the guard resets effects and arp/seq; arp/seq through
   the real parts — pedal consumed while on, no pile-up; legato glide in Solo at 100 % gate;
   Off ↔ on with held keys; `arp.target` routing in Whole, Dual and Split; host transport
   (start, stop, loop, tempo change, missing play head) through the processor; chunked rendering
   keeps step timing; random streams never hang a note; block-size independence with arp and
   effects on; state round-trip of all 170 parameters (172 since Wave 4, section 6c); no allocation in `processBlock`.
3. `voice_bench`/`fx_bench`: Dual with 32 voices, arp on and all three effects on, inside 15 % of a
   core at 48 kHz, and reported at 192 kHz.
4. Golden scripts with effects and with the arpeggiator (host-synced).
5. Sanitizer run, pluginval strictness 10, VST3 validator and all targets in CI, independent review.
6. **Audition render `m5_demo` for the owner (the M5 audition gate):** pads with chorus I and II,
   a lead with the 700 ms ping-pong delay, the hall reverb at several decays, all three together,
   an arpeggiated chord over a Split bass, and a short step-sequencer line.

## 6b. M6 — presets and banks (after S0)

### 6b.1 Terms
- **Tone:** the sound of one part: all of that part's parameters (the `lower.*` or `upper.*` set).
- **Program:** the whole instrument: Lower tone, Upper tone and the global parameters (key mode,
  split point, balance, arp/seq incl. the 16 steps, effects, Vintage). Master volume and the output
  limiter (section 6c) are not part of a program. A program has a name, a category and an author.
- **Bank:** 64 programs in 8 groups of 8 (A1 … H8). One **factory bank** is compiled into the
  plugin and is read-only; **user banks** are files.

### 6b.2 File format
- One text file per program and one per bank, JSON, UTF-8, with a `format` version number.
  Parameters are stored **by ID with their plain value** (the value the parameter's range uses);
  a tone inside a program is stored without the part prefix, so a tone can be loaded into either part.
- Loading is tolerant: unknown IDs are ignored, missing IDs take the parameter's default, values
  are clamped to the range, non-finite values become the default. A malformed file is rejected as
  a whole with an error message; it never crashes and never half-applies.
- User files live in the platform's user documents area under `Exitium/Vintage Synth/`
  (`Programs/`, `Tones/`, `Banks/`). The plugin never writes anywhere else.
- Factory programs are authored as the same JSON files under `presets/factory/` in the repository
  and embedded at build time.

### 6b.3 Behaviour
- **Applying a program or tone** happens on the message thread: all sounding notes are released
  first (as a key-mode change does), then the parameters are set through the host-notifying API so
  hosts, automation and the editor follow. Nothing in the audio thread allocates, locks or parses.
- **MIDI Program Change** selects a program of the current bank: the audio thread only stores the
  requested index; the message thread applies it.
- **Host program list:** the 64 programs of the current bank, with their names.
- **Plugin state** (host session): all parameters as today, plus the current bank reference, the
  current program index and name, and a "modified" flag. Loading a session restores exactly the
  saved sound, whether or not the bank it came from still exists.
- `stateVersion` stays 1 before the first release; the migration hook and a test that loads a
  state saved by the previous milestone are part of M6.
- **Until the custom UI (M7):** a minimal preset bar above the generic editor (previous / next,
  program name, bank, load, save as, initialise) so presets are usable now.

### 6b.4 Factory bank
- 64 programs covering what this kind of instrument is known for: brass, strings and pads, basses,
  leads (incl. sync and unison leads), bells and plucks (cross-mod), organ and keys, effects and
  noises, arpeggiated and sequenced programs, Dual layers and Splits. Own names; no third-party
  names of any kind (the hygiene check covers `presets/`).
- **Level:** every program is trimmed (part VCA levels only) so that, measured with the output
  limiter off at the default master volume: a full-velocity eight-note chord stays below 0 dBFS and
  at most 3 dB above Init's (RMS and peak); and the category's standard phrase at velocity 100 is
  within ±2 dB (unweighted RMS) of the median of its level group (sustained, percussive, bass).
  With the limiter on at its defaults, no standard phrase reaches the limiter's knee. Phrases,
  groups and measurements: `docs/factory-sounds.md`. This is tested for every program.
- Programs are drafted by an agent from a written sound specification and **auditioned by the
  owner** (the M6 audition gate): one short rendered phrase per program, with a contact sheet
  (name, category, what to listen for).

### 6b.5 Gates
1. Tests: save → load round-trips of tones, programs and banks; tolerant loading (unknown,
   missing, out-of-range, non-finite, malformed, truncated, wrong `format`); a tone loaded into
   the other part sounds the same; every factory program loads, sounds, is finite, meets the level
   rule and survives a state round-trip; applying a program releases notes without a click and
   without audio-thread allocation; MIDI Program Change; host program list; a session saved by the
   previous milestone loads unchanged.
2. Golden renders: a fixed phrase for Init and seven designed factory programs (`ctest -L render`);
   the load, level and release tests cover all 64 (owner decision: eight references are enough).
3. `scripts/preflight.sh` passes; independent review; the owner's audition.

### 6b.6 Saving and the factory bank (contract, 2026-12-07; bugs B-2 and task T-12; owner decision F34)

**The rules R1 to R22 of `docs/ui/save-design.md` are this contract**, with the owner's choices
D1 "window", D2 "blank", D3 "show" and D4 "leave". Its texts (labels, the Save window, file dialog
titles, confirmations, help texts) are the texts to build; a wording change goes into that file
first. Where 6b.3, 9.3.7, 9.3.8 or 9.9.3.5 say something else about saving, bank copies, the name a
slot shows or a host's rename, this section wins. Both plugins; all logic is in `source/common`.

In short (the design note has the full statements):
- The factory bank never changes, in what it holds or in what it shows (R1). A grid cell, the
  program menu and the host's program list show what the bank holds, also for the current slot (R2).
- The current program is linked to a slot or to none (`--`): R3 to R10. A session of 0.9.0 or
  0.10.0 with a changed name in a factory slot restores to the same sound, in no slot (R9).
- Save writes in place only into a slot of the user's own bank; otherwise it opens the Save window,
  which never offers the factory bank (R11, R12). A slot is named before it is replaced (R14).
- Every successful save shows one sentence: what, where, what is current now (R13).
- "Save a copy of this bank" writes the file and changes nothing else (R15). A new bank file holds
  the saved program and 63 Init programs and becomes the bank shown (R16). Storing into another
  bank file of the user's shows that bank afterwards (R17).
- Suggested names, the warning outside `Banks/`, no host rename of factory programs, the refusal
  text: R18 to R21.
- **No change** to file formats, parameter IDs, `stateVersion` or the session's `Preset` child (R22).
- Added on 2026-12-07 (owner decision F35): Init is the button "New blank program" in its own
  Browser group "Start from scratch" (R23). It and every way of loading a bank file ask before
  they discard a changed program (R24; this closes bug B-4). The question is the editor's and
  never blocks the host; the manager and the host's calls are unchanged.
- Added on 2026-12-07 after the independent review of step 2: R25 to R30 of the design note (a
  window or question whose program was replaced closes without saving; a confirmation is never cut
  off; the save folders are created when a save starts; a missing bank is named "Factory"; a failed
  save keeps the window's choices; a program file's name is the file's name).
- Added on 2026-12-08 after the review of B-7 (bug B-8): R31. A save addresses the slot the current
  sound is linked to; a host's program request that is not applied yet does not count.
  `PresetManager::linkedIndex` is that slot, read after the program counter; it serves the save
  flow (Save in place, the Save window's slot and "will replace" text), "New blank program", next and
  previous and the editor's displays of the current program. `PresetManager::currentIndex` is the
  slot the host is told (`getCurrentProgram`); next and previous step from `linkedIndex` (R32). The session state records
  `linkedIndex`.
- Added on 2026-12-08 (bug B-10): R32. An action in the editor that replaces the program drops a
  host program request queued before it and a MIDI Program Change received and not yet applied,
  once, before the replacement starts (also before the bank switch it may begin with); next and previous step from `linkedIndex`. The request
  function a host calls stays one atomic store.
- Added on 2026-12-09 (bugs B-13, B-14): R34. An apply by slot number reads the program from
  the bank in force inside the scope that applies it (or checks the bank's generation there
  and reads again); the poll looks a pending session bank up before it applies a queued
  request or a MIDI Program Change and applies nothing while the bank is still pending; an
  idle poll takes no lock. No host notification (`updateHostDisplay`) and no change broadcast
  is made with `writer` or `lock` held (parameter writes notify under `writer`, as always);
  the request function a host calls stays one atomic store; the audio thread's side of the
  apply gate does not change.
- Added on 2026-12-09 (bug B-12): R35. Every replacement of the whole sound (a program
  apply, a session restore's parameter step) advances a serial under `writer`; the loop that
  writes an apply's parameters reads it after each write (and before writing, after the
  gesture's begin) and stops when it has moved; the apply then commits no table and links
  nothing, and a tone apply stopped this way marks nothing modified. The serial is guarded by `writer`
  alone (no atomic needed, no audio-thread access); the apply gate's holds nest as before.

**Steps** (each: implementer, independent reviewer with its own tests, fixes):
1. **Manager** (`source/common/presets/PresetManager.*`, the preset tests): R1 to R10, R15 to R17,
   R20, R21, with `saveBankCopy`, `createBankFile` and `storeInBankFile`. No editor work: a caller
   in `PresetActions.cpp` changes only where a manager function was renamed (the same choice, the
   new call), and a UI test changes only where it asserts manager behaviour that a rule changes.
   Wording, menus and the Save window are step 2. A program in no slot still reports slot 0 to the
   host (`currentIndex`, as today for a session whose bank is missing): the host's program list
   needs an index, and no rule changes that.
2. **Editor** (`PresetActions.*`, `PresetBar.*`, `BrowserPage.*`, the new `SaveWindow` and its
   JUCE-free model, `EditorFrame`'s timed message, both help text files): R11 to R14, R18, R19, R23,
   R24, the Current program line, labels and menus. Keyboard and screen-reader roles as in 9.2 and 9.6.

**Gates**
1. One test per rule that fails without it, as the design note's table "New tests" lists; R1 runs
   its scripted sequence for both plugins. The existing tests that assert the old behaviour are
   changed to the new rule, never deleted without a replacement.
2. R22: program, tone, bank and session files written by release 0.10.0 load as before, for both
   plugins; a saved session's `Preset` child has the same properties as before. The fixtures are
   written by the release's code: tag `v0.10.0` built with the dependencies pinned at that tag, by a
   generator that calls the same manager and processor functions as the editor and the host do
   (`tests/fixtures/release-0.10.0/`, with the generator's source and a note on how to rerun it).
   Each fixture comes with the values the release itself read back, so the test compares against
   the release, not against today's code.
3. No render golden changes. Layout snapshots and UI pictures change only on the Browser page and
   the new window.
4. `scripts/preflight.sh` in full; one dispatched CI run; **the owner tries the result in the
   editor** (wording and layout are the owner's to judge, T-12).

### 6b.7 The User bank (contract, 2027-01-01; feature F-12; owner decisions U1 to U6)

**The rules R38 to R50 of `docs/ui/user-bank-design.md` are this contract**, together with that
note's table "Changed rules of `save-design.md`" and the owner's choices U1 A, U2 A, U3 A, U4 A,
U5 A and U6 B (`docs/decisions.md`). Its texts (labels, the Save window's states, the sentences,
help texts) are the texts to build; a wording change goes into that file first. Where 6b.3, 6b.6,
9.3.7, 9.3.8 or 9.9.3.5 say something else about where Save goes, the Save window, the bank
chooser or what choosing a bank does, this section wins. Every rule of 6b.6 that the table does
not change stays in force (R1 to R5, R9, R10, R15, R19 to R23, R25, R27, R29 to R32, R34 to
R37). Both plugins; all logic is in `source/common`.

In short (the design note has the full statements):
- The bank chooser always offers Factory and User. User is an ordinary bank file of format 1,
  `Banks/User.vsbank` (B-Side: `User.bsbank`), created only by the first save or copy into it;
  without a file it shows 64 empty slots (R38). A slot is empty when it holds exactly the blank
  program (R39); the file carries no mark.
- Save on a program linked to a slot of User or of a bank file writes that slot at once, but
  only if the slot, read from the file at that moment, is empty or holds the version the
  program was loaded from or last saved as (R40, R41; U3). Every other program opens the Save
  window, which asks for the name and stores into the first empty User slot. Afterwards the
  program is linked to that slot and the Browser shows User with it selected (R42; U1).
- Every write to User or a bank file reads the file, checks the slot, replaces that one slot
  and writes atomically (R43). This closes B-25 (two instances that show one bank file undo
  each other's stores). A changed file replaces the bank in memory without touching the sound,
  the link, the name or the program counter (R44). A bank that cannot be read is never written,
  replaced or treated as empty, and "no file" is told apart from "cannot be read" (R45).
- Choosing a bank in the Browser changes what the grid shows and nothing else (R46). The
  host's program list and program changes address the bank of the current program (R47; U2).
- A full User bank asks which program to replace, nothing preselected (R48). Slot actions:
  R49. One "More..." menu holds every file action (R50).
- **No change** to file formats, parameter IDs, `stateVersion` or the session's `Preset` child
  (R22). A session with a User program stores `bankKind = user` and the file `User.vsbank`, as
  for any bank file. The files and songs of release 0.10.0 load as before
  (`Release0100FixtureTests.cpp` passes unchanged).
- **Threads:** nothing here runs on the audio thread; the function a host calls to request a
  program stays one atomic store; a program change reads the bank from memory, never from the
  disk; a refresh runs on the message thread, never from a host's call, and without an open
  editor only before a write (R44). A host's rename runs its read, check and write on the
  host's thread, as its write does today. A rename is refused when the slot read from the
  file is not the version in memory (R43); the bank just read is then taken into memory on
  the calling thread, also a host's (the one exception to R44's thread rule: no second read,
  `lock` only), and the host is told the real name with no lock held. The locking rules of 6b.6 (R34, R35) hold: no host
  notification and no change broadcast with `writer` or `lock` held.

**Steps** (each: implementer, independent reviewer with its own tests, fixes; the design
note's section 9 lists the files and functions per step):
1. **Save into User:** R38 to R45, R47, R48 and the changed R6, R7, R13, R18, R26, R28: the
   User bank and its states (absent, ready, unreadable), one-slot writes, the origin of a
   program, the new Save window, the "More..." menu of R50 without step 2's and 3's items,
   "User" as an entry of today's bank chooser. Until step 2 choosing a bank behaves as today.
   The Save window's places "a bank file of yours" and "a new bank file" move behind "More..."
   (U4) and stay until step 3.
2. **Look without loading:** R46, the changed R8 and R24, the bank switch (Factory, User, the
   files of the Banks folder), the refresh while an editor is open, "User programs" in the
   program menu, "Show my files".
3. **Slot actions and bundles** (after 0.10.3, U6): R49, "New empty bank file...", and the
   removal of the old bank-file saves (R16, R17).

**Gates**
1. One test per rule that fails without it, as the design note's table "New tests" lists, for
   both plugins where it says so. Existing tests that assert a changed rule are changed to the
   new rule, never deleted without a replacement; the tests of R25 to R37 stay.
2. R22: `Release0100FixtureTests.cpp` unchanged and passing; a saved session's `Preset` child
   has the same properties as before. A song and a bank file named "User" written by release
   0.10.2 open with their programs (fixtures made with the release's code, as in 6b.6).
3. No render golden changes. Layout snapshots and UI pictures change only on the Browser page,
   the top bar's labels and the Save window.
4. `scripts/preflight.sh` in full; one dispatched CI run; **the owner tries the result in the
   editor** (wording and layout are the owner's to judge).

## 6c. Wave 4 — output stage: headroom and soft limiter (owner decision, 2026-11-13)

### 6c.1 Signal path
```
… → Reverb → × master gain × kOutputTrim → non-finite guard → SoftLimiter (if on) → ±4.0 clamp → host
```
- **Trim:** `VintageSynthProcessor::kOutputTrim` = 0.5 (−6.02 dB), fixed, multiplied into the
  master gain. Per-voice, per-part and effect gains are unchanged, so relative program levels and
  the effect send balance stay as they were. A power of two: a render differs from the untrimmed
  one by exactly that factor (except values that become subnormal and are flushed to zero).
- **Limiter** (`common/fx/SoftLimiter.h`): stereo-linked, zero latency (the reported latency does
  not change), soft knee 3 dB below the ceiling, gain exactly 1 below the knee (samples untouched,
  bit-identical to limiter off), output never above the current (smoothed) ceiling (float
  rounding aside; the ceiling ramps over 20 ms), program-dependent release. Block-size
  independent, deterministic, allocation-free, denormal-safe.
- **Switch:** crossfaded over 5 ms (applied gain g^m, m ramping 0 ↔ 1, linear in dB), a deliberate
  exception to "never smooth switches" (docs/decisions.md). The detectors keep running during a
  fade-out; fully off, the limiter does nothing and costs nothing (bit-identical to the path ×
  trim); switched on from fully off it starts clean (detectors cleared). Below the knee the
  samples stay untouched, also during a fade. Reset with everything else (`reset()`, the
  non-finite guard, the end of a host bypass), at the current parameter values without a ramp.
- The clamp at ±4.0 (+12 dBFS) stays as a safety net behind the limiter.
- The limiter adds no tail: the reported tail length is unchanged.

### 6c.2 New host parameters (global; appended after `seq.step16.velocity`, in this order)

| ID | Name | Range (default) |
|---|---|---|
| `master.limiter` | Limiter | Off, On (On) |
| `master.limiter.ceiling` | Limiter Ceiling | −12 … 0 dB, continuous (−1 dB) |

Host parameter count 170 → **172**. Like `master.volume`, both are **session settings**: saved in
the host session, not part of a program, tone or bank; loading or initialising a program does not
change them and changing them does not mark the program modified. Non-finite host values become
the default (sanitised binding). The ceiling is smoothed (20 ms linear ramp in dB); the switch is
crossfaded (5 ms). The ceiling is shown in 0.1 dB steps ("0.0", never "-0.0").

**Sessions saved before a parameter existed:** every parameter missing from a loaded state is set
to its default (the processor adds an empty entry for it before the state is applied; JUCE 9.0.5
also does this by itself, the processor makes it explicit). A session saved before Wave 4 so loads
with the limiter on at −1 dB, and plays 6.02 dB quieter than before (the trim).

### 6c.3 Gates
1. Headroom: the 32-voice full-velocity Dual chord, dry, default master, limiter off, peaks at or
   below −1 dBFS.
2. Limiter block: below the knee bit-identical; the gain returns to exactly 1 after a burst; no
   sample above the ceiling on sustained material (+6/+12/+24 dB over) or a hard transient, at
   44.1/48/192 kHz; **bit-identical** for block sizes 1, 7, 61, 512 and 4096 with a moving (and
   NaN) ceiling; switching below the knee leaves the samples untouched; fully off does nothing.
3. Through the processor: ceiling held for the loudest chord dry and with extreme effects; limiter
   off = the plain path plus trim (bit-identical to the M3 reference at a level far above the
   ceiling); distortion of a chord 6 dB over the ceiling below −38 dB (20 ms fits); block-size
   independent with ceiling automation and switch changes (whole processor, blocks 512 / 61 / 7:
   difference **below −120 dB**, not bit-identical, as for the rest of the engine); a ceiling
   sweep in 0.5 dB steps changes the gain by less than 0.01 dB per sample (measured against the
   unswept render, so the detectors' own moves cancel); switching off or on while reducing the
   gain changes it by less than 0.1 dB per sample during the fade; non-finite values are safe;
   program loads leave both parameters alone; a session without the limiter entries loads them
   at their defaults.
4. Golden renders re-blessed only after showing old × 0.5 = new for every sample of the raw
   renders. Golden scene `limiter_drive` drives the limiter (master +6 dB, ceiling moves, switch
   off and on), so limiter changes show up in render regression.

## 7. Test and validation infrastructure (parallel track in Wave 1)

- **VST3 validator** wired into `ctest` and CI (macOS and Windows x64) next to pluginval.
- **Golden-render harness** (`tests/render_regression/`): renders a fixed event script offline through
  the processor and compares against a stored reference. The comparison must tolerate cross-platform
  float differences (arm64 / x64, clang / MSVC math libraries): compare perceptual features
  (band energies and envelope over time), not samples. Goldens themselves are created in M6.

### 7.1 Test tiers and parallel test runs (owner decision, 2026-11-26)

Why: in CI run 45706438078 the tests ran one at a time and took 20 to 28 minutes per target
(1,229 tests on Linux x86_64: 25 of them took 53 % of the time, 164 took 90 %, the other 1,063
took 2 minutes together). The owner wants feedback in minutes; the build job's 60-minute limit
is not raised.

#### 7.1.1 Two tiers

| Tier | What it is | Selected by |
|---|---|---|
| **smoke** | Every test that is not marked slow, plus `host_smoke`, `host_smoke_bside` and the validator tests. | `ctest -LE slow` |
| **full** | Every test. This is the gate; nothing is removed from it. | `ctest` |

- A test is slow when it took 1 s or longer on any target of the reference run (45706438078:
  Linux x86_64, Windows ARM64, the part of Windows x64 that ran). The mark is the Catch2 tag
  `[slow]` in the test's source, so it is visible where the test is written; ctest sees it as the
  label `slow`. The existing labels (`render`, `trace`, `bside`, `vst3`) keep selecting what they
  select today.
- Marking a test slow changes nothing in the test: no assertion, threshold, input set or
  iteration count changes in this step.
- The number of tests ctest knows per executable is the same before and after (hidden tests stay
  hidden). The full tier runs exactly the set that ran before.
- A new test that takes 1 s or longer in a Release build gets the tag when it is written.

#### 7.1.2 Parallel runs

- Every ctest invocation of the gates runs in parallel: the CI build rows, the CI sanitizer job,
  and the `mac`, `mac-sanitize`, `linux` and `linux-sanitize` steps of `scripts/preflight.sh`.
- The job count is the number of logical cores of the machine or container that runs the tests
  (4 on the CI runners, 18 on the owner's Mac). `VS_TEST_JOBS=<n>` overrides it everywhere; `1`
  gives the old serial run. The count used is printed before the tests start.
- **Every test passes at any job count and in any order.** A test that shares something with
  another test (a fixed file or folder name, a port, the display) is changed to use its own, or,
  where that is not possible, the two are kept apart with ctest's `RESOURCE_LOCK`.
- **The Linux display stays shared, and one X error is survived (T-27, 2026-12-13).** The Linux
  tests of one ctest call run on one virtual display. A plugin leaves the X error handler to its
  host, and a test process is the host: without a handler, Xlib ends the process on any X error.
  Every test process that opens a window therefore installs one
  (`tests/support/SharedDisplay.h`, called by both editor rigs). It ignores exactly one error:
  BadWindow on a window-tree query, which is what the toolkit gets when the focused window
  belongs to another test process and is destroyed while its parents are walked (the toolkit
  itself handles the failed walk). Every other X error goes to Xlib's default handler and ends
  the test, as before; the list of ignored errors is not extended to make a test pass.
- A test whose result depends on wall-clock time or on the scheduler (a time budget, a
  thread-interleaving check with a deadline) runs alone (`RUN_SERIAL`), marked by the Catch2 tag
  `[serial]`. Its threshold is not changed. The list of such tests is short and is reported.
- Benchmarks (`voice_bench`, `fx_bench`, `chip_bench`, `part_bench`) are not tests and still run
  alone at the orchestrator's gate.
- The steps of `scripts/preflight.sh` still run one after another. Whether steps may overlap is
  decided later from the measured step times.

#### 7.1.3 The local gate

- `scripts/preflight.sh` (default and `--full`): the full tier in every step that runs tests.
  This stays the hand-over gate.
- `scripts/preflight.sh --quick`: the smoke tier in its `mac` and `linux` steps.
  `--tests full` makes a quick run use the full tier; `--tests smoke` is refused for the default
  and `--full` runs (as a narrowed `VS_PREFLIGHT_PLUGINS` is).
- The summary names the tier and the job count that ran.

#### 7.1.4 CI (`build.yml`)

- A new input `tests`: `full` (the default) or `smoke`. Only a `full` run on the branch tip is
  the recorded confirmation for a merge. A release run needs `full`: the `plan` job refuses
  `release=true` with `tests=smoke`.
- Order in a build row: build, smoke tier, pluginval and the validator, artifact upload, then
  (only with `tests=full`) the slow tests (`ctest -L slow`). Each test step is parallel. The
  smoke tier and the slow tests together are exactly the full tier.
- The sanitizer job runs the tier the run asked for, in parallel. **It runs as two shards
  (T-31, 2026-12-29):** one job with a matrix of two rows, `linux-sanitizers (1/2)` and
  `(2/2)`, on two runners at the same time. Each shard configures and builds the same test
  binaries (same compiler cache key) and runs every second test of the selected tier: shard
  `k` of `n` runs the tests at positions `k, k+n, k+2n, ...` of the list ctest gives for the
  tier's selection (`scripts/ci/sanitizer-tests.sh <k> <n>`; without arguments it runs
  everything, as before). Nothing is removed: before running, each shard prints the number of
  tests it runs and the number in the whole selection, and the script's self-test in the
  local `docs` step shows for several list lengths and shard counts that the shards are
  disjoint and together are the whole list. A shard that would run no test fails. The job id
  stays `linux-sanitizers`, so the jobs that need it wait for both shards. The local gate's
  sanitizer steps are not sharded.
- The run summary states the tier. The `plan` job stays the one place that maps inputs to what
  runs, and `scripts/preflight/docs-check.sh` checks it for every value of `targets` and `tests`.
- `timeout-minutes` of the build job stays at 60. The sanitizer job's was 90 from 2026-12-10
  (the owner's decision, for release 0.10.1): in CI run 48521783923 it was cancelled at 60
  minutes with no test failed, after 52 minutes in the run before. With the two shards it is
  60 again, per shard (a cold build of about 22 minutes plus half of the tests). No workflow
  gains a trigger.
- **The bundle jobs check every plugin (T-19, 2026-12-29).** `scripts/ci/merge-bundles.sh`
  fails, naming the plugin and the folder, when either architecture folder of either plugin
  is missing after the merge (on Linux: holds no `.so`). Before, a missing first folder was
  noticed only for the last plugin. Its self-test runs in the local `docs` step.
- **Compiler cache.** A cache saved by a run on a feature branch cannot be read from another
  branch; every branch starts from the cache last saved on `main`. That cache goes stale when the
  runner image gets a new compiler (Windows x64, 2026-11: 0 % hits, a 31-minute build). So the
  orchestrator dispatches one run on `main` after a merge that changes many sources and whenever
  a row reports a hit rate under 50 %.

#### 7.1.5 Gates

1. Local, on the owner's Mac: the full tier of the `mac` step passes five times in a row at the
   default job count and once at `VS_TEST_JOBS=4`; the `mac-sanitize`, `linux` and
   `linux-sanitize` steps pass at their default job count. Raw output is reported.
2. `ctest -N` lists the same tests per executable as on `main`. The marks arrive in ctest: per
   test executable, the number of tests Catch2 itself lists for `[slow]` (hidden ones excluded)
   equals the number ctest labels `slow`, and likewise `[serial]` against `RUN_SERIAL`. A script
   checks this before every test run of the gates, locally and in CI (`scripts/check-tiers.sh`);
   it fails when a label is lost or split. (Comparing `-L slow` with `-LE slow` proves nothing:
   the two are complements by definition.) The local docs check also reads `build.yml` and the scripts it
   calls (`scripts/ci/`): each build row has one smoke-tier ctest call that always runs and one
   slow-test call that runs only with `tests=full`.
3. Step times before and after are reported for every step that runs tests.
4. `scripts/preflight.sh` passes in full.
5. One dispatched CI run with `tests=full` (orchestrator). Targets, with a warm cache: a smoke
   run within 10 minutes per row, a full run within 20. A cold build is outside these targets. (Owner,
   2026-11-27: the 20 minutes stay a target and are not chased further; the measured full run,
   Windows x64 23m49s and the sanitizer job 26m43s in run 45903351762, stands.)

Not in this step: making single slow tests cheaper, running the slow tests in a job of their own
beside the build row, overlapping the local gate's steps.

## 8. Second instrument: "B-Side" chip synth

A second plugin in this repository, **Exitium B-Side**: a polyphonic synthesizer modelled on a
classic three-voice sound chip of early-1980s home computers. Own name, panel, plugin identity,
parameter list and presets. **No third-party brand, company, chip, product, game, song or composer
names anywhere in the repository, briefs included** (the hashed name check covers every tracked
file). The chip is described functionally; its two revisions are **Model A** (early: warm,
distorting filter, large part-to-part variation) and **Model B** (later: clean filter). The
emulator used as a test oracle is "the reference emulator", never named.

Status (2026-11-27): S0 to S4 are done and merged (S4a: pull request 47; S4b: pull request 48).
Sections 8.1–8.10 are the contract S1–S4 were built against; where a later "as built" or
"Amendments" subsection (8.13 to 8.21) differs, the later one wins. What comes after S4 is outlined
in 8.11 and gets its own contract before it starts. Items marked **(Qn)** record an owner decision
of 8.12; all eight are answered.

| Term | Meaning |
|---|---|
| chip | one instance of the modelled sound chip: 3 oscillators, 3 envelope generators, 1 filter, mixer, volume |
| oscillator n | one of the chip's three voices, n = 1..3 ("voice" in this section always means a note voice of a part) |
| register | the chip's write and read registers (8.4.1) |
| cycle | one period of the chip clock (about 1 MHz) |
| tick | one step of the patch program (8.6.1), typically 50 or 60 per second |
| table | the patch program of one tone: lanes of rows (8.6) |
| Smooth / Authentic | the register-resolution setting (8.4.6) |

### 8.1 Repository and build structure

#### 8.1.1 Directories
```
source/common/shell/     (S1a) shared bi-timbral processor skeleton and editor (JUCE)
source/bside/
  PluginProcessor.*      BSideProcessor, built on common/shell
  PluginEditor.*         preset bar + generic editor (until S6)
  chip/                  JUCE-free: chip model (8.4): clock, oscillator, noise, envelope, waveform shapes, DAC, filter, mixer, Chip
  program/               JUCE-free: table text reader/writer, compiled program, lane runner, tick clock, restart (8.6)
  trace/                 JUCE-free: trace and reference file formats, replay driver, comparer (8.9)
  engine/                Part (note voices = chips, allocator, part filter, decimator), NoteVoice, ProgramSlots
  params/                PartParamList.h (X-macro), ParameterLayout.*, PartMappings.h, StateVersion.h
  presets/               BSidePresets.* (instrument identity, schema, factory bank)
presets/bside/factory/   factory programs (JSON, embedded at build time)
tests/bside/             unit/ (JUCE-free), integration/, trace/ (traces/, reference/), golden/ (write traces),
                         render/ (scripts/, golden/), benchmarks/
```
- `source/common` includes nothing from an instrument directory; `source/vintage` and
  `source/bside` never include each other. JUCE-free by design: `bside/chip`, `bside/program`,
  `bside/trace` (the docs check enforces all of this from S1b).
- Vintage's factory presets stay in `presets/factory/` (no move).
- Nothing from the reference emulator is ever stored in this repository (8.9.5).

#### 8.1.2 CMake
| Item | Contract |
|---|---|
| Option | `VS_BUILD_BSIDE`, default ON from S1b. OFF builds exactly what is built today. |
| Source lists | `BS_SOURCES` (the `.cpp` files of `source/bside/`), `BS_PLUGIN_SOURCES = VS_COMMON_SOURCES + BS_SOURCES`. No static library of our code shared between the plugins: JUCE modules are compiled into each plugin target and the `JucePlugin_*` definitions differ per plugin. |
| Plugin target | `juce_add_plugin (BSide …)`: `PRODUCT_NAME "Exitium B-Side"`, `COMPANY_NAME "Exitium"`, `BUNDLE_ID com.exitium.bside`, `PLUGIN_MANUFACTURER_CODE Exit`, `PLUGIN_CODE Bsy1`, `FORMATS VST3`, `IS_SYNTH TRUE`, `NEEDS_MIDI_INPUT TRUE`, `VST3_CATEGORIES Instrument Synth`, `HARDENED_RUNTIME_ENABLED TRUE`; same compile definitions, warnings as errors, plugin-only LTO and Linux static-runtime link options as `VintageSynth`. **Identity is a proposal (Q1); frozen at the first release.** |
| Factory data | `BSideFactoryData` (`juce_add_binary_data`, namespace `bs_factory`) from `presets/bside/factory/*.json`. |
| Test core | `bs_test_core`: `BS_PLUGIN_SOURCES` without LTO, include directories and definitions taken from `BSide` (the `vs_test_core` pattern). |
| Test executables | `bside_unit`: JUCE-free code only (chip, program, trace, common dsp/engine/seq); links Catch2, not JUCE, so it builds fast. `BSideTests`: links `bs_test_core` (processor, parameters, state, presets, integration). `bside_render`: render regression (ctest label `render`). `bside_trace`: trace replay (label `trace`). `chip_bench`: benchmark, not a test. |
| host_smoke | One executable, a profile argument (`vintage`, `bside`) selecting the expected name, parameter count and program names. Tests `host_smoke` (unchanged behaviour) and `host_smoke_bside`. |
| VST3 validator | `vst3_validator` and `vst3_validator_bside`, same pass expression. |
| Optional (S1b measures) | Compile the JUCE modules for both test cores once, in one static library, if that saves ≥ 20 % of a cold build and changes no test result. |

#### 8.1.3 Gates for two plugins
| Gate | Extension (S1b) |
|---|---|
| `preflight mac` | Builds both plugins; `lipo` check of both binaries; ctest runs everything; pluginval strictness 10 on each bundle, one after the other. |
| `validator` | Runs on each bundle the mac step built. |
| `mac-sanitize`, `linux`, `linux-sanitize` | Sanitizer target lists add `bside_unit BSideTests bside_render bside_trace`; `inner.sh` builds all. |
| `docs` | Include rule for both instruments, the three new JUCE-free directories; the name check already covers new files. |
| CI `build.yml` | Every row builds both; pluginval, validator and bundle merge (Windows, Linux) per bundle; one artifact per plugin. Confirmed by CI since the first dispatched runs (2026-11-20). |
| Iteration | `VS_PREFLIGHT_PLUGINS` = `vintage`, `bside` or `all` (default `all`) limits the mac step's pluginval/validator while iterating. The hand-over gate always runs `all`. |

S1b reports the gate time before and after (cold and warm). Target: the full default gate grows by
at most 50 % cold and 25 % warm; `bside_unit` does not link JUCE so its edit-build-test loop stays short.

### 8.2 S1a: shared processor skeleton (refactor, no behaviour change)

#### 8.2.1 What moves into `source/common/shell/`
From `source/vintage/PluginProcessor.*` (line references as of 5bc0710):

| Responsibility | Today | Shared as |
|---|---|---|
| Chunking at the prepared block size; MIDI parsed once per chunk; the exactly-once rule (negative offsets → 0, at/after the end → after the last sample, zero-length blocks); Program Change posted to the ApplyGate; player pedal tracking | `processInternal`, `parseChunk` | `BiTimbralProcessor::processInternal` |
| Key routing and the two arp/seq instances incl. pass-through detection, part selection, resync after a key-mode change, output capacities | `arpChunk`, `isPassThrough`, `partSelected`, `resyncArpAfterKeyModeChange`, `prepareToPlay` | same, unchanged logic |
| Host transport read per block and per chunk | `readTransport`, `transportAt` | same |
| Seqlock parameter read per block, held blocks, release request of a preset apply | `processInternal`, `releaseForPresetChange` | same; instrument part via hooks |
| Key-mode change: release, resync, mixer latch; Upper rendered only while needed (`kUpperIdleSamples`), resume from Whole | `processInternal`, `renderChunk` | same |
| Mixer with latch cuts, non-finite guard, chorus → delay → reverb, master gain × `kOutputTrim`, limiter, clamp, copy/fold to the host bus, guard reset | `renderChunk` | same |
| Host bypass (fade, panic, reset) | `processBlockBypassed` | same |
| Tail = synth tail (hook) + effect tails, capped | `getTailLengthSeconds` | same |
| Programs (host list), PresetManager ownership | header | same |
| State: tag, `stateVersion`, preset info child, migration hook, missing-parameter entries, writer lock | `get/setStateInformation`, `migrateState`, `addMissingParameters` | same; tag, version and migration from the instrument |
| Editor: preset bar above the generic editor | `PluginEditor.*` | `shell::InstrumentEditor` |
| Shared global parameters | `ParameterLayout.cpp`, `FxArpParams.*` | appenders in `common/params`: `addMasterVolume`, `addKeyMixParameters` (`key.mode`, `key.split_point`, `mix.balance`), `addFxParameters`, `addArpSeqParameters`, `addLimiterParameters`. Vintage calls them in today's order (master volume, parts, `global.vintage`, key/mix, effects, arp/seq, limiter), so its list is unchanged |
| Render-regression harness, `voice_bench` setup | `RenderHarness.cpp` (constructs `VintageSynthProcessor`) | harness takes a processor factory; Vintage scripts unchanged |

Instrument-specific (stays in each instrument): the `Part` type and its prepare/parameters, seeds,
the per-part parameter list and binding, instrument globals (Vintage amount), the synth tail, the
parameter layout, preset schema and factory bank, state tag and migrations, editor contents.

#### 8.2.2 Interface
```cpp
namespace vs::shell
{
/** What the skeleton needs from one part. Both instruments' parts satisfy it. */
template <class P>
concept PartEngine = requires (P& p, const P& c, float* out, int n, std::span<const NoteEvent> ev) {
    p.render (out, n, ev);        // host rate, mono, overwrites out[0..n); n == 0 applies the events only
    p.releaseAllNotes();          // key-mode change, preset apply, bypass: release, keep controllers
    p.reset();                    // silence now, forget everything
    p.resume();                   // Upper back from Whole: parameters at target, modulators restarted
    { c.isSounding() } -> std::same_as<bool>;
    { c.isSustainDown() } -> std::same_as<bool>;
    { c.getLatencySamples() } -> std::same_as<int>;
};

/** Every global the skeleton itself uses, read in the same seqlock read as the instrument's. */
struct SharedParams
{
    float masterDb, balance, limiterCeilingDb;
    bool limiterOn;
    KeyMode mode;
    int splitPoint;
    FxSettings fx;
    ArpSettings arp;
};

/** CRTP base. Derived provides (all noexcept except prepareParts):
      using Part = …;                                    // PartEngine
      using InstrumentParams = …;                        // trivially copyable: both parts' params + instrument globals
      static constexpr const char* kStateTag;  static constexpr int kStateVersion;
      static void migrateState (juce::ValueTree&);
      void readInstrumentParams (InstrumentParams&) const;   // atomic loads only
      void applyInstrumentParams (const InstrumentParams&);  // after a consistent read (setParams, setVintage, …)
      float partPan (const InstrumentParams&, int part) const;
      void prepareParts (double hostRate, int maxBlock, int osFactor, int realtimeOsFactor);  // may allocate
      double synthTailSeconds() const;                    // any thread, from parameter atomics
      Part& part (int p);  const Part& part (int p) const;  // 0 Lower, 1 Upper
*/
template <class Derived>
class BiTimbralProcessor : public juce::AudioProcessor { /* owns apvts, ApplyGate, EventParser, KeyRouter,
    2 × ArpSeq, PartMixer, Chorus, Delay, Reverb, SoftLimiter, master gain, bypass, transport, Upper activity,
    PresetManager; implements every AudioProcessor override listed in 8.2.1; keeps today's test hooks */ };
}
```
Hooks are called at most once per block or chunk, never per sample. `VintageSynthProcessor`
becomes `final : shell::BiTimbralProcessor<VintageSynthProcessor>` and keeps its public test API
(`getLowerPart`, `getBlockParams`, `kOutputTrim`, …) as thin forwards, so tests change at most in
includes and type names.

#### 8.2.3 Block algorithm (normative order; S1a may not reorder)
1. `ScopedNoDenormals`; back from bypass → `resetEngine`.
2. `blockStarted`; seqlock read of `SharedParams` + `InstrumentParams`; held → keep the previous set.
3. If consistent: `applyInstrumentParams`, master gain target, limiter ceiling and switch, effect
   settings, arp/seq settings per part (`partSelected`).
4. Transport for the block.
5. Release request of a preset apply → `releaseForPresetChange`, acknowledge.
6. Key-mode change → release both parts, resync both arp/seq, latch sounding parts; split point.
7. Upper resume rule; mixer targets.
8. Per chunk: parse, pedal tracking, route, arp/seq, render Lower (and Upper if active, else a
   zero-length render), mixer with latch cuts, input guard, chorus, delay, reverb, gain × trim with
   guard, limiter, clamp, copy or mono fold, guard reset, unlatch, Upper idle count.
9. (M7a) Publish the UI feed (9.1.4): reads only, after the last chunk of `processBlock` and at
   every exit of `processBlockBypassed` (peaks 0 there). Writes nothing the engine reads, so the
   audio is unchanged.

#### 8.2.4 Proof obligations (S1a gates)
1. **Bit-identical audio:** the raw `[.bitdump]` output of every render-regression script and the
   stress script, built before and after S1a on the same machine, at block sizes 512 and 61:
   identical bytes (`cmp`).
2. **Identical parameter list:** a dump of every parameter (index, ID, name, range, default, step
   count, display text at 0, 0.25, 0.5, 0.75, 1) before and after: identical text.
3. **Identical state and files:** `getStateInformation` for the defaults and for a seeded random
   parameter set: identical bytes; `tests/fixtures/state_m5.bin` loads to identical values; a
   program, tone and bank saved from a factory program: identical bytes.
4. All existing tests pass; edits to tests limited to includes and type names, listed per file;
   no test removed or weakened.
5. `host_smoke`, pluginval 10, VST3 validator, linux, both sanitizer runs; `voice_bench` and
   `fx_bench` within ±3 % of before (best of 3); identity, latency and tail unchanged.
6. Docs check: `source/common/shell` includes nothing from an instrument directory.

#### 8.2.5 As built (2026-11-14; where the code differs from 8.2.1–8.2.2, this subsection wins)
| Point | As built |
|---|---|
| Template | `shell::BiTimbralProcessor<Derived, PartT, InstrumentParamsT>` (the part and parameter types are template arguments: `Derived` is incomplete where the base declares its members) |
| Block parameters | `BlockParams : SharedParams, InstrumentParams`; an instrument's parameter struct must not reuse a shared field name (`masterDb`, `balance`, `limiterOn`, `limiterCeilingDb`, `mode`, `splitPoint`, `fx`, `arp`) |
| Construction | The base constructor takes the complete parameter layout, which **must** contain every shared parameter (master volume, key/mix, effects, arp/seq, limiter: use the shared appenders). `Derived` **must** call `initPresets (schema, bank, productFolder)` at the end of its constructor |
| Hooks in `Derived` (private, `friend Base`) | `kStateTag`, `kStateVersion`, `static migrateState`, `readInstrumentParams`, `applyInstrumentParams`, `partPan` (noexcept, once per block), `prepareParts (hostRate, maxBlock, osFactor, realtimeOsFactor)` (reads the parameters through `getBlockParams()`), `synthTailSeconds()`, `part (int)` |
| Editor | The base's `createEditor()` returns `shell::InstrumentEditor`; an instrument with its own editor overrides it (M7) |
| Render harness | Each render executable defines `makeDefaultInstance()`; `voice_bench` stays Vintage-specific |
| **Tightened in S1b (done)** | The plugin name comes from the instrument (`Derived::kName`). A missing shared parameter or a missing `initPresets` call throws `vs::ConfigError` naming what is missing, in every build type; the plugin entry point `shell::createPluginProcessor<T>()` reports it and aborts (a programmer error that fails on the first instantiation, so it cannot ship). The per-block hooks are `static_assert`ed `noexcept` |
| Build (S1b) | `VS_BUILD_BSIDE` (default ON); one function configures both plugin targets; the JUCE modules of both test cores are compiled once in `vs_juce_modules` with Vintage's definitions (a core that ever needs plugin-specific module behaviour must leave it); `scripts/sanitize-targets.sh` is the one list of sanitizer test targets, and a defined test target that is not listed fails the gate |

### 8.3 S1b: B-Side plugin shell
**As built later:** this is the shell as S1b built it. S4a replaced `TestTonePart` with the chip part
(8.21.1), B-Side has 204 parameters (8.7) and 16 factory programs (8.21.2). Read the figures below
as S1b's.

- `BSideProcessor : shell::BiTimbralProcessor<BSideProcessor>` with a placeholder part
  `TestTonePart`: one sine per note (VoiceAllocator, Poly, 16 voices), 5 ms linear attack and
  release, host rate, latency 0. Replaced in S2/S4; it exists so the whole chain (router, arp/seq,
  effects, limiter, presets, state) is tested from the first day.
- Parameters: the shared globals only, in this order: `master.volume`, `key.mode`,
  `key.split_point`, `mix.balance`, the 11 effect parameters, the 58 arp/seq parameters,
  `master.limiter`, `master.limiter.ceiling`. Same IDs, ranges and defaults as Vintage. **75 parameters.**
- Presets: instrument id `b-side`, 8 × 8 slots, extensions `.bsprog`, `.bstone`, `.bsbank`, user
  folder `Exitium/B-Side/`, master volume and limiter excluded from programs; factory bank: A1
  "Init" (`presets/bside/factory/A1-init.json`), every other slot Init.
- State tag `BSideState`, `stateVersion` 1.
- Gates: everything in 8.1.3 green; `host_smoke_bside` checks name, vendor, instrument flag, 75
  parameters, 64 programs, a rendered note; pluginval 10 and the VST3 validator on the B-Side
  bundle; `BSideTests`: state round-trip, bypass, guard, arp through the test tone, no allocation in
  `processBlock`; Vintage gates unchanged; gate time reported.

### 8.4 Chip model (contract for S2 and S3)

#### 8.4.1 Registers
| Address | Bits | Meaning |
|---|---|---|
| 0x00 + 7(n−1) | 8 | oscillator n frequency, low byte |
| 0x01 + 7(n−1) | 8 | frequency, high byte (16-bit value F) |
| 0x02 + 7(n−1) | 8 | pulse width, low byte |
| 0x03 + 7(n−1) | 4 (low) | pulse width, high bits (12-bit value PW) |
| 0x04 + 7(n−1) | 8 | control: bit 0 gate, 1 sync, 2 ring, 3 test, 4 triangle, 5 saw, 6 pulse, 7 noise |
| 0x05 + 7(n−1) | 8 | attack (high nibble), decay (low nibble) |
| 0x06 + 7(n−1) | 8 | sustain (high nibble), release (low nibble) |
| 0x15 | 3 (low) | cutoff, low bits (11-bit value FC) |
| 0x16 | 8 | cutoff, high bits |
| 0x17 | 8 | resonance (high nibble); bits 0–2: oscillator 1–3 through the filter; bit 3: external input (not modelled, 0) |
| 0x18 | 8 | bit 7: oscillator 3 off; bits 6/5/4: high-/band-/low-pass; low nibble: volume |
| 0x1B (read) | 8 | oscillator 3 waveform output, bits 11..4 |
| 0x1C (read) | 8 | oscillator 3 envelope counter |

The two analog input registers (0x19, 0x1A) are not modelled.

#### 8.4.2 Clocks, time and latency
| Clock | Value | Use |
|---|---|---|
| Chip clock (`chip.clock`, global) | 985 248 Hz ("50 Hz system") or 1 022 727 Hz ("60 Hz system") | oscillators, noise, envelopes |
| Frame | 19 656 or 17 095 cycles (50.1245 / 59.8261 Hz) | tick rate `Frame` |
| Internal rate | host rate × the oversampling factor of 4.4 (unchanged) | waveform rendering, filter, mixer |
| Tick | an integer number of cycles (8.6.1) | program engine |

- **Chip time is an integer.** Each part keeps a 64-bit cycle counter with a 32-bit fraction; per
  internal sample it advances by `round (clock × 2^32 / internal rate)`, computed once at prepare.
  No floating-point time in the digital path. A host-sample position (note-on, tick, block split)
  maps to the cycle at that sample. So the digital state and the ticks never depend on the block
  size, and the digital state at a given cycle never depends on the oversampling factor.
- **Closed form, not per cycle.** Per internal sample the digital state is advanced over the whole
  cycles that sample covers (about 10 at 96 kHz), computing in closed form every event inside the
  span (accumulator wrap, rising edges of the accumulator's top bit and bit 19, sync resets,
  envelope steps) and its exact cycle. Writes split spans at their cycle.
- **Latency:** the chip adds none. The voice path's latency is decimator + BLEP delay, measured as
  for Vintage (4.4). Look-ahead restart (S5) adds its own, reported.

#### 8.4.3 Digital state and the bit-exact rule
State per oscillator: 24-bit accumulator; 23-bit noise shift register; the edge-detection bits;
8-bit envelope counter; envelope phase (attack, decay/sustain, release); 15-bit rate counter;
exponential divider counter and period; written register values. Per chip: the two read registers.

- **Bit-exact rule:** fed the same register writes at the same cycles, the digital state at every
  cycle equals the reference emulator's, for both models, including the documented delays with
  which a write takes effect. A deviation is allowed only when listed in `docs/decisions.md` with
  the owner's approval.
- In musical use the same machinery runs on continuous inputs (Smooth: a frequency with a fraction
  below the accumulator's last bit, pulse width and cutoff as floats; the integer part follows the same
  rules). Nothing is compared to the chip then. With Authentic resolution
  every input is register-exact and the rule applies; this is proven by replaying the program
  engine's own register trace (8.9).

Reference behaviours (unit gates, from public technical documentation; where a detail is marked
"confirm", S2 takes it from the reference emulator and records it in `docs/decisions.md`):

| # | Behaviour |
|---|---|
| 1 | Accumulator: + F every cycle, wraps at 2^24. Output frequency = F × clock / 2^24. |
| 2 | Saw output = accumulator bits 23..12. |
| 3 | Triangle output = bits 22..11 of (accumulator XOR (top bit ? all ones : 0)). With ring on, the top bit used for the fold is the own top bit XOR the ring source's top bit. Superseded by 8.15 (8.15.2 (c): XOR NOT the source's top bit). |
| 4 | Pulse output = 0xFFF when accumulator bits 23..12 ≥ PW, else 0. The test bit forces it high (confirm). |
| 5 | Noise: 23-bit shift register clocked on every rising edge of accumulator bit 19; new bit 0 = bit 22 XOR bit 17; output bits 11..4 = register bits 20, 18, 14, 11, 9, 5, 2, 0; output bits 3..0 = 0. Timing (shift 2 cycles after the rise) and feedback: superseded by 8.15 (8.15.2 (a), 8.15.3). |
| 6 | Sync: a rising edge of the source's top bit resets the target's accumulator to 0 in the same cycle. Sources (also for ring): 1 ← 3, 2 ← 1, 3 ← 2. Chains (a source reset in the same cycle): confirm. Superseded by 8.15 (8.15.2 (d)). |
| 7 | Test bit: accumulator held at 0 while set; the noise register is reset (value and timing: confirm). Superseded by 8.15 (8.15.2 (a), 8.15.5: the register is not reset; it fills). |
| 8 | Combined waveforms (several waveform bits): the chip's combined output per model (8.4.5). A combination with noise also writes the combined output back into the noise register's output bits, so noise can lock up (silent) until the test bit resets it. |
| 9 | Envelope rate periods in cycles, nibble 0..15: 9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251. At about 1 MHz: attack 2 ms … 8 s; decay and release 3 × those. |
| 10 | Attack: counter + 1 per period up to 0xFF, then decay. Decay and release: − 1 per (period × divider); divider 1 above 0x5D, 2 from 0x5D, 4 from 0x36, 8 from 0x1A, 16 from 0x0E, 30 from 0x06 (exact threshold timing: confirm; the divider period is a state: superseded by 8.15.4); the counter stops at 0 and does not wrap. Sustain level = nibble × 0x11; lowering it during sustain lets the counter decay to the new level, raising it does not raise the counter. |
| 11 | Rate counter: 15 bits, compared for equality with the period and reset on a match. After a change to a period below the current count the envelope waits until the counter wraps (up to 32 768 cycles, about 33 ms): the **envelope delay quirk**. Superseded by 8.15.4 (32 767 states). |
| 12 | Gate: a rising edge starts attack, a falling edge starts release, from the current counter. |
| 13 | Read registers: 0x1B = oscillator 3 output bits 11..4; 0x1C = oscillator 3 envelope counter. Timing and the Model B latch: superseded by 8.15 (8.15.2 (c), 8.15.4). |
| 14 | Oscillator 3 off: oscillator 3 is not mixed to the output unless it is routed through the filter. |

#### 8.4.4 Output path (modelled, compared within tolerances)
```
oscillator output → waveform DAC → × envelope (envelope DAC) → filter or direct (routing bits)
→ mixer (+ voice DC) → × volume → board filter → note gain (velocity, unison) → part sum → decimator
```
| Stage | Model A | Model B |
|---|---|---|
| Waveform and envelope DACs | non-ideal bit weights (an unterminated ladder with a ratio of about 2.2): the converter kinks | near-ideal |
| Voice DC (output level at envelope 0) | large: a volume write steps the output (4-bit sample playback works) | small |
| Filter | 2-pole state-variable; non-linear integrators (distortion, stronger with several signals summed); cutoff curve non-linear in FC, shifted by `chip.variation` | 2-pole state-variable, cutoff close to linear in FC; clean |
| Resonance | 16 steps, per-model damping law | same |
| No waveform selected | the DAC input holds its last value and fades (the reference emulator's model) | same |
| Board filter | 1-pole high-pass about 16 Hz and 1-pole low-pass about 16 kHz (typical coupling and output network of a host board); superseded by 8.15.7 | same |

- `chip.volume_dc` Off: the voice DC is removed before the volume stage (volume writes do not
  click). On: as modelled. Never affects the digital state.
- All analog constants are fitted to the reference emulator's output (8.9), not copied from its
  source code (Q5).

#### 8.4.5 Waveform rendering and alias budgets
- Rendered at the internal rate as the band-limited form of the chip's analog waveform. Permitted
  means: BLEP/BLAMP from `common/dsp/BlepTable.h` at edges and resets; mip-mapped band-limited
  tables (one per octave, built at prepare time from the 4096-entry shape after the DAC) for
  shapes the DAC bends and for combined waveforms; closed-form integration.
- The 12-bit amplitude staircase is not rendered: its steps lie above 20 kHz for every frequency
  register value above about 50 (about 3 Hz).
- Discontinuities caused by writes (waveform switch, test bit, sync reset) are placed at their exact
  cycle as a sub-sample position and band-limited.
- Envelope steps are applied per internal sample and not band-limited: 8-bit steps at up to about
  110 kHz are the chip's own content (the attack snap). Exempt.
- Combined waveform shapes come from a parametric model per chip model, fitted to the reference
  emulator (Q5).

**Alias budgets** (they redefine the alias gate for B-Side only; Vintage's gate is unchanged;
owner approval Q6). Aliasing is measured as for Vintage: non-harmonic energy relative to the
fundamental, band 0 to min(20 kHz, 20/48 × host rate), every rate configuration of 4.4.

| Signal | Budget |
|---|---|
| Triangle, saw, pulse, incl. sync and ring, Model B DAC | ≤ −100 dB up to a 3.85 kHz fundamental (the register maximum at 985 248 Hz) |
| Model A DAC, combined waveforms | ≤ −96 dB up to 2 kHz, ≤ −80 dB up to 3.85 kHz |
| Write discontinuities (a waveform switched every tick, a test-bit reset every tick) | ≤ −90 dB up to 2 kHz |
| Noise | no alias gate; third-octave spectrum within ±1.5 dB of the reference emulator's, 50 Hz–16 kHz, at 8 frequency settings |
| Envelope steps | exempt (8.4.5) |

Configurations the gate does not measure must be listed in the S2 report (engineering rule).

#### 8.4.6 Resolution (`chip.resolution`, per part)
| Input | Smooth (default) | Authentic |
|---|---|---|
| Pitch | continuous (accumulator with fraction); up to 12 kHz fundamental (alias budgets measured to 3.85 kHz) | 16-bit register `round (f × 2^24 / clock)`, clamped to 1 … 65 535 (notes above the maximum play at it) |
| Pulse width | continuous 0 … 4095 | integer |
| Cutoff | continuous 0 … 2047 | integer |
| Host modulation (bend, vibrato, glide, automation, macros) | smooth | smooth, then rounded to the register |

Program-driven values step at the tick in both modes (8.6).

#### 8.4.7 Interfaces (built in S2; names may differ, semantics may not)
```cpp
namespace vs::bside::chip
{
enum class Model : std::uint8_t { A, B };

struct Config
{
    Model model = Model::B;
    std::uint32_t clockHz = 985248;
    double internalRate = 96000.0;
    float variation = 0.5f;      // Model A filter curve offset, 0..1
    bool volumeDc = false;
    bool authentic = false;      // register resolution
};

/** One oscillator's input as the program engine sets it. Authentic: integer values only. */
struct OscInput { double frequency; float pulseWidth; std::uint8_t control, attackDecay, sustainRelease; };
struct FilterInput { float cutoff; std::uint8_t resonance, routing, modeVolume; };

struct DigitalState { /* 8.4.3; operator== compares every field */ };

class Chip   // JUCE-free; allocates only in prepare
{
public:
    void prepare (const Config&);
    void reset() noexcept;                                          // power-on state, cycle 0
    void write (std::uint8_t reg, std::uint8_t value) noexcept;     // at the current cycle (trace replay)
    void setOscillator (int n, const OscInput&) noexcept;           // at the current cycle (program engine)
    void setFilter (const FilterInput&) noexcept;
    std::uint8_t read (std::uint8_t reg) const noexcept;            // 0x1B, 0x1C
    void advanceCycles (std::uint64_t cycles) noexcept;             // digital state only (tests)
    void render (float* out, int numInternalSamples) noexcept;      // adds the output after volume, before the board filter
    DigitalState state() const noexcept;
    std::uint64_t cycle() const noexcept;
};
}
```
The filter object is a separate class (`chip/Filter.h`) that the chip uses by reference, so a
`Part` can own the filter instances and lend one to several chips (shared topology, 8.5).

### 8.5 Polyphony mapping
- **One note = one chip** (default layout): each note voice of a part owns a whole chip. Its three
  oscillators are set by the tone's oscillator parameters and lanes (8.6), so one note can be three
  layered, synced or ring-modulated oscillators through one filter. 16 note voices per part
  (`kMaxVoices`): up to 16 chips per part, 32 in Dual.
- **Allocation:** `common/engine/VoiceAllocator` as is: Poly, Unison, Solo, pedal, 3 ms steal fade,
  idle-longest. Unison: n chips run the same program with the detune spread, 1/√n level, and the
  phase pattern of 3.2 applied as accumulator start offsets (both resolutions).
- **Idle:** a note voice is idle when, after its note-off, all three envelope counters are 0 in
  release and no wave lane can gate again (every wave lane ended); or 30 s after its note-off
  (then faded out over 3 ms). Then the allocator gets `voiceIdle`. Idle voices and oscillators
  with waveform Off, envelope 0 and no lane activity cost no CPU.
- **Filter topology** (`filter.topology`, S3): Per Note (default): each chip's own filter. Shared:
  one filter per part; every note's filter-routed signal is summed into it (Model A's summed
  distortion); cutoff, resonance and mode come from the most recently started note's lanes plus the
  host parameters; direct signals and volume stay per note. `Part` owns the filters from S2 on.
- **Velocity:** a per-note gain after the chip, 1 − amount × (1 − velocity) (`vel.volume`),
  smoothed over 5 ms on a retrigger; `vel.cutoff` lowers the cutoff by
  amount × (1 − velocity) × 1024 register units.
- **Pitch of oscillator n** = note + glide + bend + vibrato + `oscN.coarse`/`oscN.fine` + unison
  detune + the wave lane's relative pitch; an absolute lane pitch (8.6.3) replaces all of these.
- **CPU (S4 gate):** 16 note voices, all three oscillators sounding (pulse, saw, a combined
  waveform), filter on, Model A, 48 kHz (2×): **≤ 5 % of one core**; 32 (Dual) ≤ 10 %; with the
  effects ≤ 15 %; at 192 kHz (1×) within 15 %. `chip_bench`, non-LTO, best of 3.
  **Superseded by 8.21 (owner decision O11, 2026-11-24):** these figures are Model B's; Model A
  has its own.
- S5 adds the hardware layouts (8.11): Shared Chip and chord-into-one-voice.

### 8.6 Patch program engine

#### 8.6.1 Tick clock
| `tick.rate` | Tick period P in cycles (integer) |
|---|---|
| Frame (default) | round (frame cycles / `tick.mult`); frame = 19 656 or 17 095 by `chip.clock` |
| Free | round (clock / (`tick.free_hz` × `tick.mult`)) |
| Tempo | round (clock × 60 / (bpm × `tick.sync` × `tick.mult`)); host tempo, or `arp.tempo` when the transport is stopped |

- P ≥ 256 cycles (rates above about 3.8 kHz are clamped).
- Every note voice has its own tick clock: tick 0 at its note-on cycle (after the steal fade for a
  stolen voice), each following tick P cycles later. P is read at block start; a change applies
  from each voice's next tick.
- Ticks split rendering at their exact cycle like MIDI events: output never depends on block size.

#### 8.6.2 Lanes and rows
| Lane | Count | Writes |
|---|---|---|
| `wave1`–`wave3` | one per oscillator | control bits, pitch, envelope registers |
| `pulse1`–`pulse3` | one per oscillator | pulse width |
| `filter` | one | cutoff, resonance, mode, routing, volume |

- A lane is up to **64 rows**. A row is one or more commands and a delay (ticks before the next row,
  0–255, default 1). At each tick a lane executes rows from its position until it has executed a
  row with delay ≥ 1, a `sweep`, a `pingpong` or an `end`. A lane executes at most 64 rows in one
  tick: the reader rejects zero-delay loops, and the runtime cap stops the lane as a backstop.
- Order within a tick: restart writes, `wave1`–`wave3`, `pulse1`–`pulse3`, `filter`. All writes of
  a tick are applied at the tick's cycle in that order (a register trace lists them with equal
  cycles, in that order).
- **Ownership:** a register a lane has not written for this note follows the host parameters
  (smoothly). After a lane writes it, the lane's value holds for the rest of the note; the macros
  (8.7) still apply on top.
- **Note-off:** at the note-off sample (not the next tick), each lane with a `release` label jumps
  there and executes its rows. An oscillator whose wave lane has no `release` label has its gate
  cleared at that sample. Ticks continue during the release.
- No table, or an empty lane: the note follows the host parameters (gate on at note-on for each
  oscillator whose `oscN.wave` is not Off, off at note-off).
- Program values step at the tick, unsmoothed; in Authentic they are register values.
- Deterministic: no randomness in lanes; same events, parameters and tables → same output.

#### 8.6.3 Commands
| Lane | Command | Effect |
|---|---|---|
| wave | `wave <bits> [<pitch>]` | sets the control register (gate only if `gate` is in `<bits>`) and optionally the pitch |
| wave | `pitch <pitch>` | sets the pitch, control bits unchanged |
| wave | `gate on` / `gate off` | sets or clears the gate bit only |
| wave | `adsr <a> <d> <s> <r>` | four hex digits 0–f: the envelope registers |
| pulse | `set <0..4095 or n%>` | pulse width |
| pulse | `sweep <±d> x<n>` | n ticks (1–255), adds d at each (the first at the row's own tick), clamped 0–4095 |
| pulse | `pingpong <lo> <hi> <d>` | moves by d per tick between lo and hi, reversing at the limits, until a release jump |
| filter | `cutoff <0..2047>`, `sweep <±d> x<n>` | cutoff; sweep as above, clamped 0–2047 |
| filter | `res <0..15>`, `volume <0..15>` | resonance, volume |
| filter | `mode <m>` | filter mode bits; m = `off`, `lp`, `bp`, `hp`, `lp+bp`, `bp+hp`, `lp+hp`, `lp+bp+hp` |
| filter | `route <r>` | oscillators through the filter; r = `none` or digits 1–3, e.g. `route 13` |
| all | `<label>:` | names the next row; `release` is the note-off entry |
| all | `jump <label>` | continues at the label (same tick) |
| all | `repeat <label> <n>` | jumps to the label n times (1–255), then falls through; the count restarts after falling through |
| all | `end` | the lane stops; its last values hold |

- `<bits>`: `none`, or tokens joined by `+`: `tri`, `saw`, `pulse`, `noise`, `gate`, `sync`, `ring`, `test`.
- `<pitch>`: relative semitones with up to two decimals (`+7`, `-12`, `+0.15`); absolute `=<note>`
  (`=C#6`, `=61`; ignores key, glide, bend, coarse/fine and unison detune); `~` (unchanged);
  `key1`–`key3` (the held keys, lowest first; S5, rejected before).
- Several commands in one row are separated by `,` and execute in order; a flow command (`jump`,
  `repeat`, `end`), `sweep` or `pingpong` must be the last in its row; `sweep` and `pingpong` rows
  take no `ticks`.

#### 8.6.4 Hard restart
`[restart]` section keys: `mode off|classic|phase` (default off), `lead <1–8>` ticks (default 2),
`ad <hh>`, `sr <hh>` (hex, default 00 00), `gateoff <1–8>` ticks (default = lead), `firstwave <bits>` (optional).

- **Restart writes:** gate off and envelope registers := `ad`/`sr` on all three oscillators
  (`phase`: test bit set as well). At the note's tick 0: if `firstwave` is set, control :=
  `firstwave` plus gate, the tone's own envelope values, and each wave lane's row 0 runs at tick 1;
  otherwise the envelope values and row 0 at tick 0. `phase` clears the test bit at tick 0, so
  accumulators and noise start from their reset state.
- **Policies** (`restart.policy`, per part):

| Policy | Behaviour |
|---|---|
| Clean (default) | As Precondition; and at every note start the rate counter and divider of all three oscillators are set to 0 directly (not a chip operation), before tick 0's writes: the envelope never waits (8.21.2). |
| Precondition | An idle voice gets the restart writes as soon as it is idle and stays in that state; a note on it then starts normally. A voice re-used sooner may show the envelope delay quirk. |
| Authentic | No preconditioning and no reset: only what the table's rows do. |
| Look-ahead (S5) | Notes are delayed by `gateoff` ticks so the restart runs before each note; the latency is reported. |

- A stolen voice is faded over 3 ms (3.2), then: Clean and Precondition reset the chip to its
  power-on state and apply the restart writes; Authentic does not reset it.

#### 8.6.5 Text format
A table is UTF-8 text (as a file: extension `.bstable`; in presets: one JSON string per line, 8.8).
```
table     = header *line
header    = "bside-table 1" EOL                       ; first line that is not blank or a comment
line      = [ws] [statement] [ws] [comment] EOL
comment   = "#" *(any character except EOL)
statement = section / setting / label / row
section   = "[" ("wave1" / "wave2" / "wave3" / "pulse1" / "pulse2" / "pulse3" / "filter" / "restart") "]"
setting   = key ws value                               ; only inside [restart]
label     = name ":"                                   ; name = [a-z][a-z0-9_]{0,15}; "release" is reserved
row       = command *([ws] "," [ws] command) [ws "ticks" ws 1*3DIGIT]
```
- Keywords are lower case; note names are case-insensitive (`c#6`, `Db4`, middle C = C4 = 60).
  Numbers are decimal, or hex where stated (`adsr`, `ad`, `sr`).
- **Limits** (the reader is a bounded parser of untrusted input, like the strict preset reader):
  text ≤ 32 KB, ≤ 1024 lines, ≤ 200 bytes per line, ≤ 64 rows and ≤ 16 labels per lane, each
  section at most once, every number within its stated range (out of range is an error, not
  clamped), linear time, no recursion.
- **Errors:** the table is rejected as a whole; up to 8 messages are reported, each
  `line L, column C: <what> (expected <what>)`, then "and N more". Checked: syntax, unknown
  command or command in the wrong lane, ranges, undefined or duplicate label, a jump target in
  another lane, a loop of rows that all have delay 0, a command after a flow command in one row.
- **Writer:** canonical form (fixed spacing, lower case, `ticks` only when ≠ 1, hex digits lower
  case, comments not kept). `write (read (t))` reads back to the same compiled program, and writing
  twice gives the same text.

#### 8.6.6 Example tables
Snare (oscillator 1; envelope set by the table):
```
bside-table 1
[restart]
mode classic
lead 2
[wave1]
    adsr 0 9 0 9, wave noise+gate =C#7
    wave pulse+gate =A3
    wave pulse+gate =F3
    wave noise+gate =D6 ticks 4
    wave noise =D6        # gate off: the release rings out
    end
[pulse1]
    set 2048
```
Arpeggiated chord in one oscillator (major triad, one note per tick; keeps cycling in the release):
```
bside-table 1
[wave1]
    wave pulse+gate +0 ticks 0
loop:
    pitch +0
    pitch +4
    pitch +7
    jump loop
release:
    gate off ticks 0
    jump loop
[pulse1]
    set 25%
```
Pulse-width lead (ping-pong width, stepped vibrato after 12 ticks; oscillator 2 from the host
parameters, e.g. a detuned saw):
```
bside-table 1
[restart]
mode phase
lead 2
[wave1]
    wave pulse+gate +0 ticks 12
vib:
    pitch +0.12 ticks 2
    pitch -0.12 ticks 2
    jump vib
[pulse1]
    set 512
    pingpong 512 3584 48
```
Filter bass (saw through the low-pass, resonant sweep down per tick):
```
bside-table 1
[restart]
mode phase
lead 2
ad 00
sr 00
[wave1]
    adsr 0 9 a 9, wave saw+gate +0
    end
[filter]
    route 1, mode lp, res 12, volume 15, cutoff 1800
    sweep -96 x16
    end
```

#### 8.6.7 Real time and threads
- Reading and compiling run on the message thread or the host's state thread, never on the audio
  thread. The compiled program is a fixed-size, trivially copyable struct of at most 8 KB (rows
  pre-resolved: jump targets as indices, numbers in register units).
- Per part, three program buffers. The writer fills a buffer that is neither the published one nor
  the one the audio thread reports in use (an atomic it stores at block start), then publishes its
  index **inside the ApplyGate hold**, so a block reads parameters and table as one consistent set
  (the seqlock read includes the index).
- At note-on a voice copies the program into its own storage (≤ 8 KB memcpy), so a later apply never
  changes a sounding note and no lifetime tracking is needed.
- Lane state per voice is plain data (row index, delay counter, repeat counters, sweep and
  ping-pong state). Per tick the work is bounded by the row cap. No allocation, locks or I/O.

### 8.7 Parameters
Per-part parameters exist as `lower.<suffix>` and `upper.<suffix>`; they are added in one serial
step at the start of S2, after the 75 globals of S1b, in this order: all of `lower.*`, all of
`upper.*`, then `chip.clock`. Behaviour not yet built in S2 is inert until its milestone
(listed). Display text and DSP share `bside/params/PartMappings.h`. Continuous parameters are
smoothed; switches are not.

Per part (63), N = 1, 2, 3, the three `oscN.*` blocks in order:

| ID suffix | Name | Range (default) | Built in |
|---|---|---|---|
| `oscN.wave` | Osc N Wave | Off, Triangle, Saw, Pulse, Noise, Tri+Saw, Tri+Pulse, Saw+Pulse, Tri+Saw+Pulse (osc 1 Pulse, osc 2–3 Off) | S2 |
| `oscN.coarse` | Osc N Coarse | −24 … +24 st (0) | S2 |
| `oscN.fine` | Osc N Fine | −100 … +100 ct, continuous (0) | S2 |
| `oscN.pw` | Osc N Pulse Width | 0 … 100 % → 0 … 4095 (50 %) | S2 |
| `oscN.attack` | Osc N Attack | 0 … 15, shown as the nominal time (0) | S2 |
| `oscN.decay` | Osc N Decay | 0 … 15 (0) | S2 |
| `oscN.sustain` | Osc N Sustain | 0 … 15 (15) | S2 |
| `oscN.release` | Osc N Release | 0 … 15 (6) | S2 |
| `oscN.sync` | Osc N Sync | Off, On (Off) | S2 |
| `oscN.ring` | Osc N Ring Mod | Off, On (Off) | S2 |
| `oscN.filter` | Osc N Filter | Off, On (On) | S3 |
| `osc3.mute` | Osc 3 Mute | Off, On (Off) | S3 |
| `filter.cutoff` | Filter Cutoff | 0 … 2047 register units, continuous (1024) | S3 |
| `filter.resonance` | Filter Resonance | 0 … 15 (0) | S3 |
| `filter.mode` | Filter Mode | Off, Low, Band, High, Low+Band, Band+High, Low+High, All (Low) | S3 |
| `filter.key_follow` | Filter Key Follow | 0 … 100 % (0) | S3 |
| `filter.topology` | Filter Topology | Per Note, Shared (Per Note) | S3 |
| `chip.model` | Chip Model | Model A, Model B (Model B; Q3) | S2 (digital), S3 (analog) |
| `chip.variation` | Chip Variation | 0 … 100 % (50 %); Model A filter curve | S3 |
| `chip.volume` | Chip Volume | 0 … 15 (15) | S3 |
| `chip.resolution` | Resolution | Smooth, Authentic (Smooth) | S2 |
| `chip.volume_dc` | Volume DC | Off, On (Off) | S3 |
| `restart.policy` | Restart Policy | Clean, Precondition, Authentic (Clean) | S2 |
| `tick.rate` | Tick Rate | Frame, Free, Tempo (Frame) | S2 |
| `tick.free_hz` | Tick Free Rate | 10 … 400 Hz, exponential (50) | S2 |
| `tick.mult` | Tick Multiplier | 1 … 8 (1) | S2 |
| `tick.sync` | Tick Sync | 6, 12, 24, 48 per beat (24) | S2 |
| `macro.pw_offset` | PW Offset | −50 … +50 % → ±2048 (0) | S4 |
| `macro.cutoff_offset` | Cutoff Offset | −100 … +100 % → ±2047 (0) | S4 |
| `macro.sweep_depth` | Sweep Depth | 0 … 200 % (100 %) | S4 |
| `vel.volume` | Velocity → Volume | 0 … 1 (0.5) | S4 |
| `vel.cutoff` | Velocity → Cutoff | 0 … 1 (0) | S4 |
| `vibrato.rate` | Vibrato Rate | 0.5 … 12 Hz (5.5) | S4 |
| `mod.wheel_vibrato` | Mod Wheel Vibrato | 0 … 1 → 0 … 100 ct (0.3) | S4 |
| `assign.mode` | Assign Mode | Poly, Unison, Solo (Poly) | S4 |
| `assign.unison_voices` | Unison Voices | 2, 4, 8, 16 (4) | S4 |
| `unison.detune` | Unison Detune | 0 … 1 → 0 … 50 ct (0.3) | S4 |
| `porta.time` | Portamento Time | 0 … 1 (0), as Vintage | S4 |
| `porta.mode` | Portamento Mode | Always, Legato (Always) | S4 |
| `bend.range` | Bend Range | 0 … 12 st (2) | S4 |
| `mix.pan` | Pan | −1 … +1 (0), as Vintage | S4 |

Global, appended last: `chip.clock` (Chip Clock: 50 Hz system, 60 Hz system; default 50 Hz system), S2.

**Host parameter count after S2: 75 + 2 × 63 + 1 = 202.**
**After S4b: 75 + 2 × 64 + 1 = 204** (`mix.level` appended per part, 8.21.2).

- **Automatable:** every host parameter. **Macros over table data:** `tick.*` (speed of every
  lane), `macro.pw_offset`, `macro.cutoff_offset` (added after the lane value, smoothed),
  `macro.sweep_depth` (scales every `sweep` and `pingpong` step), `restart.policy` (how the table's
  restart section is used).
- **Patch data, not automatable:** the table (lanes and restart section). Saved in the state and
  in presets (8.8).
- Envelope displays: attack 2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800 ms, 1, 3, 5, 8 s;
  decay and release 3 × those. Cutoff is displayed in register units until S6 shows Hz (superseded: Hz followed by the register value, 9.9.5).
- Before v1.0 `stateVersion` stays 1; follow the `add-parameter` skill.

### 8.8 Presets and state
- **Program file:** as 6b.2, plus `"tables": { "lower": [ "<line>", … ], "upper": [ … ] }`. **Tone
  file:** plus `"table": [ … ]`. Missing or empty → no table. A table that fails the reader rejects
  the whole file, with the table's message prefixed by part and program name.
- **Common change (S1c):** `presets::Tone` gets `std::vector<std::string> data` (lines) and
  `Program` one such vector per tone; `Instrument` gets an optional validator
  (`std::function<juce::String (const std::vector<std::string>&)>`) and the file/JSON limits.
  Vintage sets none: its files stay byte-identical (tested).
- **Limits:** the instrument's file cap and JSON value cap are set so the largest legitimate bank
  (64 programs, two maximal tables each) fits; tested like Vintage's "largest legitimate bank".
- **Session state:** the parameters plus a child `Tables` with text properties `lower` and `upper`
  (canonical form). Read in `setStateInformation` without file I/O; a malformed table gives that
  part an empty table and an error the editor shows; never a crash.
- Applying a program or tone publishes its tables inside the same ApplyGate hold as its parameters.
  A table counts as program content (editing it marks the program modified, S6).

### 8.9 Tests and authenticity

#### 8.9.1 Layers
| Layer | What | Needs reference data |
|---|---|---|
| Digital unit gates | every row of 8.4.3; closed form = a naive **per-cycle stepper** written by the test agent from 8.4.3 alone (superseded by 8.15: from 8.4.3 and 8.15), for 10^8 random cycles with random writes, both models | no |
| Program engine | every command and rule of 8.6; tick timing exact to the cycle; golden write traces (8.9.6) | no |
| Trace replay | our chip against the reference emulator: digital state exact at checkpoints, read registers exact, output within 8.9.4 | yes |
| Analog | filter curves, resonance, Model A distortion, DAC kinks, voice DC, noise spectrum | yes |
| Alias | budgets of 8.4.5 | no |
| Golden renders | render-regression features for B-Side scripts (shared harness) | no |
| Robustness | block sizes 1/7/61/512 (digital state and ticks exact, audio difference below −120 dB), determinism, no allocation, sanitizers, state round-trip, table reader fuzz (10^6 mutated tables: no crash, bounded time) | no |
| CPU | `chip_bench` (8.5) | no |
| By ear | the owner, against public recordings of the original hardware (never downloaded into the repository) | — |

#### 8.9.2 Trace file (`.bstrace`)
```
bside-trace 1
clock 985248                # chip clock, Hz
model A                     # A or B
check 4096                  # optional: compare the state every N cycles (and always after each write)
# <cycle> <register hex> <value hex>; cycles ascending, equal cycles apply in file order
0 18 0f
0 05 09
40 04 11
end 2000000                 # last cycle simulated
```
Bounded reader: ≤ 16 MB, ≤ 10^6 writes, ≤ 2^40 cycles, ≤ 64 bytes per line, strict syntax.

#### 8.9.3 Reference files
`.bsref` (text): the trace's SHA-256, the generator's identity as commit hashes only (adapter,
reference emulator), then one line per checkpoint:
```
state <cycle> <acc1> <acc2> <acc3> <noise1> <noise2> <noise3> <env1> <env2> <env3>
      <phase1> <phase2> <phase3> <rate1> <rate2> <rate3> <div1> <div2> <div3> <rd1B> <rd1C>
```
(hex; one line in the file; field meanings and power-on values: 8.15.1). `.bsspec`: the trace's
output at 48 kHz reduced to the render-regression feature format, plus a 1/12-octave averaged
spectrum per marked segment for the analog measurements. Never audio.

#### 8.9.4 Replay and tolerances
The driver resets our chip (model and clock from the trace), advances to each write's cycle,
writes, and compares the state at every checkpoint. For audio it renders at 192 kHz internal,
decimates to 48 kHz, estimates one constant delay against the reference by cross-correlation
(within ±256 samples), then measures both signals the same way.

| Quantity | Tolerance |
|---|---|
| Digital state, read registers | exact |
| Filter −3 dB point at 16 cutoff values, resonance 0 | ±5 % (Model A at the reference's default curve) |
| Resonance peak height, resonance 0–15 | ±1 dB |
| Model A distortion: harmonics 2–5 at three drive levels | ±3 dB |
| Voice DC step on a volume write (Model A) | ±1 dB |
| Noise third-octave spectrum | ±1.5 dB |
| Scripted traces: band energy per third-octave per 25 ms frame | ±3 dB per cell with ≤ 5 % outliers, mean deviation ≤ 1 dB; level ±0.5 dB (quiet cells and band 22: superseded by 8.15.7) |

#### 8.9.5 Reference emulator (oracle) workflow — needs owner approval (Q4)
- Never linked into, vendored in or shipped with the plugin; no CMake target of this repository
  builds or downloads it.
- A small **adapter** program (reads `.bstrace`, drives the reference emulator cycle by cycle,
  writes `.bsref` and `.bsspec`) lives outside this repository, under the reference emulator's
  licence. This repository holds only the neutral formats, our replay driver and comparer, and the
  generated reference data.
- Generation is a deliberate developer step on the development Mac (a dispatch-only CI workflow
  can come later): the reference emulator pinned by commit and archive SHA-256, the adapter by
  commit; `tests/bside/reference/MANIFEST` records hashes only (no names, no URLs). The location
  is configured outside the repository (`BS_ORACLE` = path to the built adapter).
- Regenerating is reviewed like a golden re-bless. `bside_trace` uses committed data only; a test
  without data reports itself skipped, never passed.

#### 8.9.6 Golden write traces
The program engine's register trace (Authentic, 50 Hz system) for canonical tables — snare, kick,
hi-hat, three-note chip arpeggio, pulse ping-pong, filter sweep, each restart mode under each
policy — at `tick.mult` 1, 2 and 4, compared as exact text (`tests/bside/golden/*.bstrace`). The
same traces are replay inputs, which proves the program engine and the chip together.

### 8.10 Milestones S1–S4
| Step | Scope | Acceptance gates | Agents (model) | Depends on |
|---|---|---|---|---|
| **S1a** | Shared skeleton `common/shell/` (8.2); Vintage on it; render harness and `voice_bench` take a processor factory | 8.2.4 in full; `realtime-review` | implementer **opus**; proof scripts and verifier **sonnet**; fresh reviewer **opus** | no other agent editing Vintage's processor or editor |
| **S1b** | B-Side plugin shell (8.1, 8.3); gates and CI for two plugins | 8.3 gates; 8.1.3; gate time reported | implementer **sonnet**; reviewer **sonnet** | S1a |
| **S1c** | Table reader/writer and compiler (8.6.5, without runtime), trace/reference formats and comparer (8.9.2–8.9.4) against a stub chip, preset model extension (8.8), docs of the adapter interface | reader spec tests incl. every error class and the 4 examples; 10^6-case fuzz under sanitizers; round-trip; Vintage preset files byte-identical; trace reader bounds; reviewer's fuzz ported in | implementer **sonnet**; spec test agent **sonnet**; reviewer **opus** (untrusted input) | JUCE-free parts: none (parallel to S1a). Preset extension: after S1a |
| **S2** | Parameter step (8.7); chip digital core (8.4.2–8.4.3); band-limited waveforms (8.4.5); tick clock, lanes, restart and policies (8.6); Authentic resolution; replay of golden write traces | 8.4.3 rows and stepper equivalence; trace replay digital = exact (when Q4 data exists); alias budgets; golden write traces; block-size/oversampling independence of the digital state; no allocation; `realtime-review` | S2a digital core **opus**; S2b waveform rendering **opus**; S2c program engine **sonnet** + review **opus**; stepper and spec tests **sonnet** (not the implementers); parameter step **sonnet** | S1b, S1c. S2a ∥ S2c (S2c writes to a recording chip stub); S2b after S2a's interface |
| **S3** | Model B filter, then Model A with variation; DACs, voice DC, mixer, volume, board filter; filter topology | 8.9.4 analog tolerances; filter stable at every setting and rate; block-size independent below −120 dB | filters **opus**; output stage **sonnet** | S2a (Model B filter can start alone, parallel to S2) |
| **S4** | Polyphony with the allocator (8.5); macros; effects/arp from the shell; 10–20 reference patches (drums, chip arpeggio, pulse lead, filter bass, sync/ring leads, Model A pads); factory level rule as 6b.4; audition render with a contact sheet | `chip_bench` budget; render-regression goldens for 6 patches; level rule; pluginval, validator, sanitizers, linux; **owner audition** | integration **sonnet**, patch drafting **sonnet**, review **opus** | S2, S3 |

- Owner points: Q1–Q8 before S1b/S2 (8.12); Q4 before any reference data exists; an **optional
  first listen at the end of S2** (raw chip, no filter: does it sound like the chip?); a listen to
  Model A and B filter sweeps at the end of S3; the S4 audition gate; UI direction before S6.
- At most one agent edits a given processor; the parameter step is one serial step.

### 8.11 Later: S5 and S6 (outline; own contract before they start)
| Step | Scope |
|---|---|
| S5 | Shared Chip layout (one chip per part, up to three notes, one per oscillator, shared filter; an allocator voice limit ≤ 16); chord-into-one-voice (`key1`–`key3`); Look-ahead restart (latency = `gateoff` ticks, changed only at prepare); kit mode (key ranges → sub-tables); optional global tick phase |
| S6 | Table editor UI, Hz display of the cutoff, presets and factory bank, release together with Exitium Vintage Synth's M7–M8 (**superseded for the editor and the Hz display by 9.9**, 2026-11-30; the graphical table editor stays later, 9.9.11) |

**Owner decisions of 2026-11-27 (`docs/decisions.md`, "B-Side's first release", F1 to F5; these win
over the table above):** B-Side's first release comes **before S5**. It contains B-Side's own editor
(the pages are still open; wireframes first), the cutoff shown in Hz, a factory bank of 64 programs,
and the packaging of B-Side, and it is released together with Exitium Vintage Synth as version
0.10.0 (Vintage's M7 and M8 are done; 0.9.0 shipped without B-Side). S5 follows that release. Each
step gets its own contract before it starts.

### 8.12 Owner decisions (2026-11-14)
| Q | Decision |
|---|---|
| Q1 | Plugin identity: code `Bsy1`, bundle ID `com.exitium.bside` — approved |
| Q2 | Two parts (Lower/Upper, Whole/Dual/Split) like Vintage |
| Q3 | Default chip model for Init: Model B |
| Q4 | Reference emulator approved as a developer tool: downloaded and built outside the repository, never linked or shipped; the adapter lives outside the repository; generated reference data (state checkpoints and spectral features, no audio) may be committed. **Choose the one regarded as the most faithful replica of the chip.** |
| Q5 | Analog constants and combined waveforms fitted by our own model, never copied |
| Q6 | B-Side alias budgets of 8.4.5 approved, with the instruction to mimic the original chip as closely as possible: authenticity outranks cleanliness wherever the two conflict in Authentic settings |
| Q7 | Note-off handled at its sample |
| Q8 | Default restart policy: Clean |


### 8.13 Amendments from S1c (as built, 2026-11-14; these win over 8.6.5 and 8.9.2–8.9.4 where they differ)
| Section | Amendment |
|---|---|
| 8.6.5 | A row ending in `jump` or `repeat` costs no tick (default delay 0; `ticks N` allowed). **No cycle of delay-0 rows is accepted, `repeat` edges included.** Guarantee: an accepted table, and any `Program` that `validate()` accepts, runs **at most 64 rows per tick per lane** from any start row and any repeat-counter state. A note-off on the same sample as a tick can run two such bursts back to back, so the runtime budgets 2 × 64 rows; its own cap stays as a backstop |
| 8.6.5 | At most 512 commands per table. **The canonical text of everything accepted must itself be acceptable:** the reader rejects a row whose canonical form exceeds 200 bytes and a table whose canonical text exceeds 32 768 bytes; `validate()` enforces the same plus at most 16 jump targets and `release` per lane. Property under test: accept ⇒ write ⇒ read ⇒ identical program bytes |
| 8.6.5 | Text rules: UTF-8 only; C0 and C1 control characters and a byte order mark are rejected with their own messages; `#` belongs to a note name only directly after `=` and a note letter, otherwise it starts a comment; leading zeros do not count toward digit limits (`ticks` keeps 1–3 digits). The compiled program stores no label names: the writer generates them, so an editor must keep the user's own text |
| 8.9.2 | Trace limits: **at most 100 000 writes and 49 999 periodic checkpoints** (150 000 checkpoints in all), replacing "10^6 writes". 64 bytes per statement (the bytes before `#`), 256 per line including a comment. Header: `clock` 1 000–100 000 000 Hz; `model` exactly `A` or `B`; header words in any order before the first write, each at most once; `end` last. Register and value are exactly two hex digits; writable registers 0x00–0x18; cycles decimal, non-decreasing, ≤ 2^40 |
| 8.9.3 | The reference and spec grammars are those of `source/bside/trace/ReferenceFormat.h` (20 state fields with ranges; hashes of 64 hex digits for the trace and 40 or 64 for commits; `frame` and `segment` lines; 16 MB file limit). **Every writer refuses output its reader would reject** |
| 8.9.4 | Checkpoint order: after every write; periodic checkpoints strictly before `end`, taken before the writes of that cycle; one at `end`. "Level ±0.5 dB" is the overall level of the render. The replay driver verifies the trace's SHA-256 and the schedule. Delay estimation is a helper for the side that holds audio (the repository holds none) |

### 8.14 Amendments from S1d (as built, 2026-11-14; these win over 8.6.7 and 8.8 where they differ)
| Section | Amendment |
|---|---|
| 8.6.7 | Per part, **four** program buffers (published, committed, candidate, one free), not three; three cannot give a wait-free reader that keeps its table after a failed read (model-checked). The audio thread claims the published buffer as a candidate inside the seqlock window, re-checks that it is still published, and commits the claim only after `endRead` succeeds; the writer reads the claim before the committed index. Unchanged table: one atomic load per block. With two parts in one window: commit both or abort both (`source/bside/program/ProgramHandover.h`). |
| 8.8 | **Tables are stored as the user wrote them** (owner-facing decision by the orchestrator, 2026-11-14): the manager, program, tone and bank files and the session's `Tables` child keep the validated lines verbatim (comments, spacing, label names). The canonical form is used only to compare tables (the modified marker) and to compile. A text change with the same canonical form tells the host that the state changed but does not mark the program modified. |
| 8.8 | `Instrument` also carries an optional canonicaliser and the limits `maxTableLines`, `maxTableBytes`, `maxFileBytes`, `maxJsonValues` (0 = the common default). A table line holds no LF, CR or NUL. The manager owns a table sink: `prepareTable` (before the hold; may allocate or fail, a failure is treated like an invalid table), `publishTable` and `emptyTable` (inside the hold; copy or swap only, `noexcept`). |
| 8.8 | B-Side limits: 1024 lines and 32 768 bytes per table, file cap 12 MiB, 160 000 JSON values. The worst legitimate bank (64 programs, two maximal tables, every byte costing two written bytes) is 9.9 MB and 136 327 values. The cap is checked before parsing, and **no save function writes a file its reader would refuse**. |
| 8.8 | Session: of several `Tables` (or `Preset`) children the first is used and all are removed. A malformed table gives that part an empty table and an error available from `PresetManager::tableError(part)` until the next apply or `setTable` for that part. `setTable` is the editor's entry point (message thread; tells the host that non-parameter state changed). |

### 8.15 Amendments from the reference data
Reference behaviour of the digital core, measured from the reference emulator through the trace
interface (`tests/bside/reference/`). **These rules win over 8.4.3, 8.4.4, 8.9.3 and 8.9.4 where
they differ.** Values marked † are constants of the reference, tuned to one chip revision per
model: approximate on real hardware, exact for the bit-exact rule. Validated by an independent
per-cycle model written from this text: 0 mismatches at every checkpoint of every committed `d_*`
trace (both models); the `c_*` traces agree wherever no combined-waveform shape enters (8.15.8).

#### 8.15.1 Time, fields, power-on
- The state at cycle c is the state after c steps. A write at cycle c applies between step c and
  step c+1; writes with equal cycles apply in file order. A periodic checkpoint at c is taken before
  that cycle's writes; an after-write checkpoint is taken right after its write, with no step in
  between.
- Fields (reference conventions):
  - `acc`: 24-bit accumulator.
  - `noise`: 23-bit register, bit k as in 8.4.3 row 5.
  - `env`: counter.
  - `phase`: 0 attack, 1 decay/sustain, 2 release.
  - `rate`: position 0 … 32 766 of the rate counter (one to one).
  - `div`: divider counter in bits 0–6, pending rate reset in bit 7.
  - `rd1B`: oscillator 3's read value, bits 11..4.
  - `rd1C`: oscillator 3's envelope sample.
- Power-on, which is also `reset()`:
  - Oscillators: accumulators 0x555555; noise register 0x7ffffe; noise latch = register;
    first-shift flag set; noise pipeline 0; rise flags clear; fill and fade timers stopped; output
    and read value 0; pulse comparison high; Model B triangle/saw latch 0x555. Noise output = the
    output of the power-on register (0xfe0); unproven by data (no trace selects noise before the
    first shift; wanted at the next regeneration).
  - Registers: F, PW and control all 0.
  - Envelopes: counter 0xaa; phase release; target phase release; all pipelines 0; position 0 with
    a reset pending; divider counter 0, period 1, no period change pending; not frozen; gate 0;
    attack, decay, sustain and release all 0; read sample 0.
  - Analog states 0.

#### 8.15.2 One step
One step runs these four parts in order: (a) oscillator advance for 1, 2, 3; (b) envelope step for
1, 2, 3; (c) outputs for 1, then 2, then 3; (d) sync for 1, 2, 3.

**(a) Oscillator advance**
- If the test bit is set:
  - If the fill timer is running, decrement it. When it reaches 0: register := register OR
    (register << 1) OR 1 (23 bits); latch := register; update the noise output; if the register is
    not all ones, restart the timer with the fill interval †.
  - Set the first-shift flag. The pulse comparison reads high.
  - The accumulator, rise flag and noise pipeline do not change. Our chip clears the rise flag
    here; see the artefact in 8.15.6.
- Otherwise:
  - acc := (acc + F) mod 2^24.
  - The rise flag := bit 23 went from 0 to 1 in this addition.
  - If bit 19 went from 0 to 1: noise pipeline := 2. Otherwise, if the noise pipeline is above 0,
    decrement it:
    - reaching 1 (phase 1): latch := register; clear the first-shift flag;
    - reaching 0 (phase 2): a noise shift (8.15.3), with old waveform = new waveform = the current
      one.

**(b) Envelope step:** 8.15.4.

**(c) Output of oscillator n** (source s = 3, 1, 2 for n = 1, 2, 3)
- If any waveform bit is set:
  1. Index := acc bits 23..12. If ring = 1 and saw = 0, index bit 11 := acc bit 23 XOR NOT (source
     acc bit 23). The source's accumulator is read as it is at this point of the step, so for n = 1
     it comes before oscillator 3's output (and any pull-down), and for n = 2 and 3 after their
     sources' outputs.
  2. Shape: triangle = (index < 0x800 ? index : index XOR 0xfff) << 1 (12 bits); saw = index; pulse
     or noise alone = 0xfff. A combined-waveform table (per model; our own fits, 8.15.8) is used
     when at least two of triangle, saw and pulse are selected, or pulse together with noise.
     Noise with only triangle or only saw uses no table: the shape is that of the triangle or saw
     (the traces `c_9_*` and `c_a_*` replay exactly this way).
     **Pulse together with noise and neither triangle nor saw** (S2b, measured): the shape is not
     indexed by the accumulator: shape := Tpn(noise output bits 11..4), a per-model table of the
     8 noise output bits (our own fit, the same network form with the noise output driving the
     bit lines in place of a waveform). Step 3's AND with the noise output still applies.
     **Structural rules of our tables.** For all 12 bits: a bit is set only on a line where the
     selected triangle or saw input is high (it holds in every measured sample and is part of
     the fitted model, not only a cosmetic rule). Bits 3..0 cannot be observed through the
     read-back; they are set only as the continuation of a run of set bits from bit 4 down (so
     no entry has low bits alone). A reader of a shape must go through the chip's shape function:
     the table row for pulse + noise is unused.
  3. out := shape AND (pulse selected ? the pulse comparison of the previous step, high under
     test : 0xfff) AND (noise selected ? noise output : 0xfff).
  4. Model A, saw bit set: if out bit 11 is 0, clear acc bit 23 and the rise flag.
  5. Read value. Model A: out. Model B with a triangle or saw bit set: read value := latch AND
     this step's pulse mask AND noise mask, where the latch is the step-2 shape (after any
     combined table) of the previous step that had a triangle or saw bit set; then latch := this
     step's shape. The latch is updated only in such steps. Model B otherwise: out. (To confirm
     with the fitted tables in S2b: latching the index and applying the current table instead
     differs only when the waveform bits change.)
     **Measured in S2b (`s_latch_b`, 40 switches per case; `s_latch_pn_b`):** the steady state
     follows this rule. A pulse-only step reads 0xff itself and leaves the latch (40 of 40);
     pulse + noise steps leave it too (60 of 60). In the first step after the waveform bits
     change, the reference reads the latched shape in 30 of 40 switches from triangle+saw to
     saw+pulse (1 fits the latched index, 9 fit neither) and in 30 of 40 returns after a
     pulse-only step; a switch from triangle+saw to saw alone reads
     saw(index) AND (saw(index) << 1) in all 40 cases, which neither reading gives. The rule
     above stays for now (the chip latches the shape); **the first step after a change of the
     waveform bits on Model B is not proven.** Tests pin how many of these reads the chip
     reproduces (29, 40, 31 and 5 of 40). Candidate for the next chip step (S2b review, measured
     at 29 indices per transition, exact for all eight switches to a single waveform): the latch
     holds the previous step's selected triangle/saw lines before the combining network
     (triangle+saw: x AND (x << 1); saw: x; triangle: tri(x)), and each read passes them through
     the combining stage of the current waveform bits, then the masks. Only the Model B read
     value is affected, not the output.
  6. Noise and another waveform bit together (write-back): if the noise pipeline is not 1 and the
     test bit is clear, the register's bits 20, 18, 14, 11, 9, 5, 2, 0 are ANDed with out bits
     11..4, and noise output := noise output AND out. Otherwise (in this case only), noise
     output := out. With noise alone or no noise bit, the noise output is not changed here.
- If no waveform bit is set: out and the read value hold. If the fade timer is running, decrement
  it. When it reaches 0: out := out AND (out >> 1); read value := out; if out is not 0, restart the
  timer with the fade interval †.
- Last, in either case: pulse comparison := (acc bits 23..12 ≥ PW). It is used in the next step.

**(d) Sync**, for n = 1, 2, 3 in turn:
- If n's rise flag is set (as it stands after part (c)), n's target (2, 3, 1) has its sync bit
  set, and NOT (n has its own sync bit set AND n's source's rise flag is set), then target
  acc := 0.
- So on Model A a top bit pulled down in (c) never syncs. If a source is itself reset by its own
  source in the same cycle its top bit rises, its target is not reset.

#### 8.15.3 Noise register
- Output: noise output bits 11..4 = register bits 20, 18, 14, 11, 9, 5, 2, 0; bits 3..0 = 0. It is
  recomputed at every shift and every fill, and changed by write-back as in (c) step 6.
- Shift, from the latch: if write-back applies for the pair (old, new), first the latch's tap bits
  (20, 18, 14, 11, 9, 5, 2, 0) are replaced by out bits 11..4. Then register := ((latch << 1) AND
  0x7fffff) OR ((latch bit 22 OR first-shift flag) XOR latch bit 17).
- Write-back applies unless any of these holds:
  - old ≤ 8;
  - new < 8;
  - new = 8 and old ≠ 0xf;
  - Model A, and (old AND 3, new AND 3) is (1, 2) or (2, 1);
  - old = 0xc or new = 0xc.

  These are bits 7..4 of the control register, as hex. Combined cases only; reference behaviour,
  followed (8.15.8).

#### 8.15.4 Envelope (identical for both models)
- Rate match positions (= the periods of 8.4.3 row 9 minus 1), rates 0–15: 8, 31, 62, 94, 148,
  219, 266, 312, 391, 976, 1953, 3125, 3906, 11719, 19531, 31250.
- Per step:
  1. The read sample := counter (0x1C shows oscillator 3's).
  2. If a period change is pending, apply it.
  3. If the phase pipeline is above 0, decrement it. Then by target phase:
     - attack: on reaching 1, the compare position := the decay rate's; on reaching 0,
       phase := attack, compare := attack rate, the counter is unfrozen;
     - decay/sustain: on reaching 0, phase := decay/sustain, compare := decay rate;
     - release: if (phase is attack and the pipeline reached 0) or (phase is decay/sustain and it
       reached 1), phase := release, compare := release rate. Otherwise nothing.
  4. Counter step. If the step pipeline is above 0, decrement it. If it reaches 0, this cycle is a
     counter step (skip 5 and 6). Unless frozen:
     - In the current phase (not the one it was scheduled in): attack: counter := counter + 1
       mod 256; if it becomes 0xff, target := decay/sustain and the phase pipeline := 3. This
       replaces any pending release, so a gate-off can be lost.
     - Decay/sustain or release: counter := (counter − 1) mod 256; if it becomes 0, frozen. (A
       step at 0 is possible after an attack cleared the freeze and wraps to 0xff: `d_env_cases_b`,
       envelope 3 at cycle 407 985.)
     - Then, if the counter is now 0xff or 0x00, 0x5d, 0x36, 0x1a, 0x0e or 0x06, a period change
       to 1, 1, 2, 4, 8, 16 or 30 is pending for the next step.
  5. Divider pipeline. Otherwise, if the divider pipeline is above 0, decrement it. If it reaches
     0: divider counter := 0; if (phase is decay/sustain and counter ≠ sustain level) or phase is
     release, the step pipeline := 1. Skip 6.
  6. Rate reset. Otherwise, if a rate reset is pending: position := 0; clear the pending flag. If
     the phase is attack: divider counter := 0 and step pipeline := 2. Otherwise, unless frozen:
     divider counter + 1; if it equals the period, divider pipeline := 2 (1 when the period is 1).
  7. If position ≠ the compare position: position := (position + 1) mod 32 767. Otherwise set the
     pending flag; the position stays.
- Precedence: at most one of counter step, end of the divider pipeline, or rate reset happens per
  cycle, in that order; a pending reset waits (informative: this cannot occur, because every
  pipeline completes within 4 cycles of a reset or gate write, while a match needs position ≥ 8).
  Pipelines that were decremented without completing
  do not use up the cycle.
- Writes:
  - Gate 0→1: target := attack, phase pipeline := 2. If a reset is pending or the divider pipeline
    is 2: step pipeline := 2 when (the period is 1 or the divider pipeline is 2), else 4.
    Otherwise, if the divider pipeline is 1: phase pipeline := 3.
  - Gate 1→0: target := release; phase pipeline := 3 if the step pipeline is above 0, else 2.
  - Attack/decay write: store both nibbles; in attack, compare := attack rate; in decay/sustain,
    compare := decay rate.
  - Sustain/release write: sustain level := nibble × 0x11; in release, compare := release rate.
  - Other edges and equal values do nothing.
- Consequences (informative):
  - A gate-on takes effect 2 cycles later (3 if the divider pipeline is in its last cycle).
  - A gate-off takes effect 1 cycle later from decay/sustain and 2 from attack, plus 1 with a step
    pending.
  - A pipelined step acts in the phase current when it executes, not the one it was scheduled in
    (`d_env_lost_gate_off_b`); a gate-off can be lost when the pending attack step reaches 0xff
    (same trace).
  - Steps come 2 cycles after a reset in attack, and 2 (divider period 1) or 3 cycles otherwise.
  - Raising the sustain level above the counter during decay lets it decay to 0.
  - The delay quirk waits up to 32 767 cycles.
  - The counter can wrap from 0xff to 0x00 in attack.

#### 8.15.5 Writes to oscillator registers
- F and PW apply from the next step.
- Control:
  - Waveform bits change: if the new value is 0, start the fade timer with the hold time †.
  - Test 0→1: acc := 0; noise pipeline := 0; latch := register; start the fill timer with the hold
    time †.
  - Test 1→0: a noise shift at once, with old = the previous waveform and new = the written one.
    The first-shift flag is set if any step ran under the test bit.
  - The read value changes only in the next step.
- Constants †: test hold time 50 000 (A) / 986 000 (B) and fill interval 15 000 / 314 300; fade
  hold time 54 000 / 800 000 and fade interval 1 400 / 50 000.

#### 8.15.6 Known reference artefacts (not reproduced; traces must avoid them)
- Writing the test bit in the cycle an oscillator's top bit rises leaves the reference's rise flag
  set while the bit is held, and the held oscillator then resets its sync target. The adapter's
  regeneration must reject traces that do this (it does: exit 3; no committed trace reaches it).
- The board high-pass dead band: −50.8 / −46.4 dBFS residual (Model A / B) after a DC step.
- The reference's filter scales with the clock (8.15.7).

#### 8.15.7 Analog reference conventions
- Output: board-filter output × 3/2 (A) or 5/2 (B) / 32 768.
- Resampler: input sample k = the output of step k+1; positions before 0 take step 1's value; flat
  to 20 kHz, ≥ 120 dB down from 24 kHz.
- n = ceil(end × 48 000 / clock) output samples. The chip runs, with no writes, up to q + half + 2
  samples: half = 962 (985 248 Hz) or 998 (1 022 727 Hz), q = floor((n−1) × clock / 48 000), which
  is 943–963 or 979–999 cycles past `end`.
- Board filters: high-pass ≈ 1.2 Hz, low-pass ≈ 15.4 kHz at 985 248 Hz †.
- Analog references exist, and are valid, at 985 248 Hz only; our filter is clock-independent.
- Measurements use `AnalogMeasure.h` only.
- Per-frame comparison: band 0 and the frame level are ignored where both sides are below
  −40 dBFS. Band 22 is compared up to 20 kHz on both sides, through one shared function
  (`SpecAnalysis`, `kSpecBandLimitHz`).
- The voice-DC gate uses the first frame after each volume write.

#### 8.15.8 Owner decision (2026-11-14): follow, own tables
- **The digital core follows the reference emulator's per-cycle behaviour** as specified in 8.15.1–
  8.15.5 (written from the reference data, with the emulator's source open). Its † timing
  constants are followed as stated.
- **Combined-waveform shapes** (the per-model tables of 8.15.2 (c) steps 2 and 5) **and all analog
  constants** (8.4.4, 8.15.7) are our own fits to generated data, never copied from the emulator's
  tables or source (Q5 stands for them).
- **Licence consequence (accepted by the owner):** B-Side is tied to GPL-compatible licensing for
  good (the reference is GPL-2.0-or-later; this project is AGPLv3, which is compatible).
- **The bit-exact rule (8.4.3) with our own tables (amended after the S2a review):** a field is
  *shape-dependent* from the step in which a combined-waveform table value (8.15.2 (c) step 2)
  first reaches it: through the output, the read value or the Model B latch; on Model A through
  the pull-down of the oscillator's own accumulator bit 23 and rise flag; through a sync or ring
  that reads such an accumulator; or through a noise write-back. It stays so until the reached
  state is overwritten by a value that does not depend on it: for an accumulator a test-bit reset
  or a sync reset from a source whose rise is not shape-dependent; for the noise register a fill
  to all ones; for the read value the next exact output. Exempt fields are `accN`, `noiseN` and
  `rd1B` only; envelope fields are never exempt. Shape-dependent fields are **exempt** from the
  exact comparison at those checkpoints; every other field at every checkpoint stays exact. The
  replay marks them from the trace's writes and the chip's events, reports per trace and field
  how many checkpoints were exempt and how many of those differ, and fails any `d_*`, `a_*`,
  `c_9_*` or `c_a_*` trace with an exemption (they use no table).
- **Exemption budget (S2b):** with our own tables the replay also pins, per trace and field, the
  number of exempt checkpoints that differ from the reference (`tests/bside/trace/
  exemption-budget.txt`, regenerated with each refit like a golden) and fails on any change: an
  increase is a regression, a decrease asks for the budget to be regenerated; unknown or
  duplicate entries fail. As fitted: 81 of 6850, all in `rd1B` of 12 `c_*` traces (one of them
  in a noise-combination trace, `c_b_b`); every `acc*` and `noise*` field is at 0, so those are
  effectively exact.
- **What the exemption leaves unproven (S2a review):** within the `c_*` traces an exempt field can
  also hide an oscillator-path error that is not a shape error (`rd1B` is the only oscillator
  field those traces observe). Until our own tables exist, the `c_*` family proves envelopes and
  whatever lies outside a table; the oscillator-path rules are proven by the `d_*` traces, the
  unit tests and the independent model (`tests/bside/unit/IndependentModel.h`, written from this
  section alone; never edited by whoever edits `source/bside/chip/`). With the tables (S2b) the
  combined-waveform outputs are compared with the reference per waveform, model and pulse width
  within the fit tolerance, and by the audio comparisons of 8.9.4. Wanted at the next
  regeneration: a trace with a full noise fill after a combined waveform (an exemption that ends
  inside a trace) and one that selects noise before the first shift.

### 8.16 Amendments from S2b and S2c (as built, 2026-11-15; these win over 8.4.7 and 8.6 where they differ)
The full list of readings, with reasons, is `docs/decisions.md` "B-Side S2c" (rows 1–16) and
"S2b-1"; the rules below are the ones another work stream can depend on.
- **Chip entry points for the engine (8.4.7):** `powerOnKeepingTime()` gives the power-on state
  while `cycle()` keeps running (a stolen voice); `clearEnvelopeCounters (n)` sets exactly
  envelope n's rate counter position and divider to 0 (the Clean policy's direct operation,
  8.6.4). `Config::shapes` selects the table set (fitted by default).
- **The engine** (`source/bside/engine/ProgramEngine.*`) is one note voice driven like the chip:
  render to `nextTickCycle()`, then run the tick. Tick 0 runs at the note-on cycle; the next
  tick's cycle is fixed when a tick runs, so a period change applies from the tick after the one
  already scheduled. Output goes through `ProgramSink` (the real chip or a recorder). A program
  given to the engine must have passed `validate()`.
- **Ownership and order inside a tick:** restart writes; the three wave lanes' rows; the
  host-driven registers of oscillators 1–3; then pulse lanes and the filter lane, each followed
  by its host-driven registers. Within an oscillator: frequency, envelope, control. A lane
  command always writes; a register no lane has written for this note follows the host and is
  written only when its value changes. An oscillator the host leaves off still gets its
  frequency when it is the sync or ring source of an active one.
- **Note-off:** a tick on the same cycle runs first; a lane with a `release` label jumps there; a
  wave lane without one clears its gate. **After note-off no table write can raise the gate**
  (the gate bit of every later control write is cleared; the other control bits still apply).
- **Restart section and policies (8.6.4):** Authentic applies no part of the restart section
  (no idle writes, no tick-0 writes, no `firstwave`, no reset on a steal, no direct clear).
  Precondition and Clean write the restart state when the voice goes idle, and at tick 0 on a
  retrigger that was not preconditioned; Clean also clears the envelope counters directly at
  every note start (8.21.2). A stolen voice is reset (keeping time) and then gets the
  restart writes. Without a restart section, Precondition and Clean clear a still-high gate
  before a retrigger (owner to confirm). `firstwave` applies per active oscillator and ends at
  the table's first control write, at tick 1 or at note-off, whichever comes first.
- **Values:** register frequency = 440 × 2^((m − 69)/12) × 2^24 / clock (A4 = 440 Hz, equal
  temperament), Authentic rounds half up; macros are added after the lane or host value and
  clamped; ping-pong turns at a limit before the step and stops exactly on a limit.
- **Goldens (8.9.6):** `tests/bside/golden/` (72 traces; four hand-derived from this contract,
  the rest derived by `tools/model.py`, which follows the same readings and is therefore not an
  independent proof of them).

### 8.17 Amendments from S2b-2: waveform rendering (as built, 2026-11-16; these win over 8.4.5 and 8.4.7 where they differ)
The full list of readings, with reasons and measured figures, is `docs/decisions.md` "B-Side
S2b-2" (rows 1–27); the rules below are the ones another work stream can depend on.
- **Interface:** `Chip::render (out, n)` adds the sum of the three oscillators after their
  envelopes and converters, before routing, filter, volume and the board filters (those are S3).
  `renderUntil (out, max, untilCycle)` stops inside a sample so that a write lands at its exact
  cycle. Rendering never changes the digital state: after any sequence of renders and writes
  `DigitalState` equals pure stepping, and the output is bit-identical for any block split. A
  `Chip` must be constructed and prepared off the audio thread (tables are built and the BLEP
  tables fetched there); `render` allocates nothing.
- **Latency:** `Chip::kLatencySamples` = 8 internal samples (both kernels have 8 zero crossings).
- **What is rendered:** each oscillator as a continuous line through the digital accumulator,
  every discontinuity as a band-limited step or ramp at its exact sub-sample time. Triangle and
  saw in closed form (Model A: each converter bit as its own square wave, with hysteresis where a
  bit becomes too fast); pulse edges one cycle after the line crosses the width; combined
  waveforms as exact band-limited staircases of the fitted shapes (not mip tables); noise as
  sample-and-hold per noise clock; noise combined with another waveform, and no waveform, cycle
  by cycle from the digital output. The line leads the chip's own 1 MHz output by 0–1 cycle, sync
  resets are placed at the source's crossing, and Model A's one-cycle pull-down glitch is not
  rendered except where oscillator 1 sees it through ring.
- **Kernels** (`common/dsp/BlepTable.h` is `BasicBlepTable<zero crossings, β × 10, sample type>`;
  Vintage's `BlepTable` is the unchanged 8 / 8.0 / float instance): pulse edges, combined-waveform
  steps and the writes entering or leaving them use 8 zero crossings, Kaiser β 12, double
  precision, read with a second-order correction of the table interpolation; everything else the
  8 / 8.0 kernel. An 8 / 8.0 kernel attenuates at most about 85 dB of what folds into the band.
- **Alias budgets of 8.4.5:** met with at least 3 dB to spare in every gated row at every
  internal rate (the closest: Model B pulse width 4095 at 3.85 kHz, 88.2 kHz, 5.3 dB inside),
  measured at the internal rate by two methods. **S4 must gate after its decimator**, which has to
  attenuate 24–44 kHz by about 85 dB or more. No budget exists above 3.85 kHz.
- **Predictions and their guard:** sync resets, ring flips and Model A pull-downs are predicted
  from the lines and confirmed by the digital core; a prediction the core does not confirm is
  corrected band-limited and counted (`renderCorrections()`; above 1e-4 of a period:
  `renderLargeCorrections()`). Guaranteed by tests: no large correction and no mismatch between
  the renderer's gate and ring state and the chip's (`renderCheckStates`) over random patches and
  random write schedules without sync chains (50 000 patches and 3000 schedules in the hidden
  long runs). Sync chains (a synced oscillator that itself syncs another) are the documented
  exception: self-healing, counted, not gated.
- **Known defects left by the fourth review (to fix in the cost step, which reworks this code):**
  a synced pulse at frequency 0 keeps the wrong gate (reachable only by raw writes or trace
  replay; the program engine never writes frequency 0, and the state check skips a line frozen at
  a boundary); with the placeholder shapes only, a ring target can stay inverted for up to one
  source period after a width write in the step before the source's rise; a large frequency drop
  on a sync source between its rendered crossing and its digital rise leaves a timed-out
  prediction (a glitch of a few cycles, 4 of 3000 timings tried). Sync chains are not compared
  with the chip's output at all.
- **Known limits:** at exact power-of-two periods the chip visits only every N-th table cell and
  differs from the continuous line; sync on combined-waveform targets changes single harmonics
  against the chip's own output (the 0–1 cycle lead); the reference shows a second harmonic on
  the triangle that a converter linear in its bits cannot produce (a nonlinearity after the
  converters: S3). **Cost is open:** about 56 ns per internal sample per chip for a light Model B
  patch at 96 kHz, about 200 ns on Model A, several thousand for three combined waveforms at
  12 kHz, against about 31 ns per chip including the filter at S4 (8.5): a cost step comes before
  S4 (decisions row 14 lists the candidates).

### 8.18 Render cost step (contract, 2026-11-18; before S3 and S4)
Goal: bring `Chip::render` to a cost that lets S4 meet 8.5 (about 31 ns per chip per internal
sample at 96 kHz, filter included), and fix the three known defects of 8.17. No change of sound
is intended: what 8.17 guarantees stays guaranteed.

- **Unchanged (gates):** the interface and latency of 8.17 (`kLatencySamples` = 8); the digital
  state (bit-exact rule 8.4.3: every committed trace, the independent model, pure stepping equal
  to rendering, any block split bit-identical); every alias budget of 8.4.5, by both measurements,
  at every internal rate, with **at least 3 dB to spare** as today; no large correction and no
  state mismatch in `[schedule]`, `[corrections]` and the two hidden long runs; the reference
  comparisons (`bside_trace`); real-time rules (no allocation in `render`, bounded loops). No
  existing threshold is relaxed and no test is removed or weakened; a test whose expectation must
  change (a golden figure of the old code path) is listed with its reason.
- **Output may differ from today's** within those gates (another table resolution, another order
  of float operations). Where it differs, the step reports the largest difference against the
  renderer of `main` over the random patches (expected: below −100 dB of full scale).
- **Cost targets** (`chip_bench`, this Mac, non-LTO, best of 5, nothing else running; ns per
  internal sample per chip at 96 kHz; the 48 and 192 kHz columns are reported and must not be
  worse than today's):

  | Case | Today | Target |
  |---|---|---|
  | `silent` (nothing selected) | 60 | ≤ 3 (8.5: idle costs no CPU) |
  | `typical` (Model B) | 56 | ≤ 20 |
  | `typicalA`, `sawsA` (Model A) | 200, 263 | ≤ 24 |
  | new `s4gate` (Model A: pulse with a width write every tick, saw, one combined waveform, about A3–A4; the patch of the S4 gate, 8.5) | not measured | ≤ 24 |
  | `combined` (Model A, three combined waveforms) | 364 | ≤ 60 |
  | `comb12kA`, `comb12kB` | 4922, 4215 | ≤ 150 |
  | `worst`, `noise`, `noisesrc`, `landA` | 753, 166, 316, 640 | not slower; reported |

  The targets leave about 7 ns of the 31 for S3's filter (an estimate). A target that is not
  reached after a real attempt is reported with a per-stage breakdown (digital core, line
  simulation, sweeps, kernel reads, ring buffers) and what would be needed; the orchestrator then
  decides (accept, another round, or an owner question about the S4 budget).
- **Above 3.85 kHz** (Smooth allows 12 kHz; no alias budget exists there): combined waveforms may
  be rendered by a cheaper method (band-limited tables or a cap on the steps rendered per
  sample). The switch between methods must not click (hysteresis, as for the Model A converter
  bits), and the measured aliasing above 3.85 kHz is reported; at and below 3.85 kHz nothing
  changes.
- **The three defects of 8.17** (a synced pulse at frequency 0; the placeholder-shapes ring
  target after a width write in the step before the source's rise; a large frequency drop on a
  sync source between its rendered crossing and its digital rise) are each fixed with a
  regression test that fails on today's code. The state check no longer skips a line frozen at a
  boundary unless a reason is given.
- **The digital core** (`Chip.h`, `Chip.cpp`) may be made faster under the bit-exact gates.
  `tests/bside/unit/IndependentModel.h` is not edited by whoever edits `source/bside/chip/`.

#### 8.18.1 As built (2026-11-19; these win over the targets above and over 8.17 where they differ)
Full record: `docs/decisions.md` "B-Side render cost step" (rows 1-24). Reviewed independently
three times.
- **Cost reached** (`chip_bench`, this Mac, alone, ns per internal sample per chip at 96 kHz):
  `silent` 2.0, `typical` 13.4, `typicalA` 35.5, `sawsA` 41.9, `s4gate` 30.7, `combined` 92.2,
  `comb12kA` / `comb12kB` 183 / 160, `worst` 330, `noise` 166, `noisesrc` 182, `landA` 196.
  **Not met:** `typicalA`, `sawsA`, `s4gate` (target 24) and `combined` (target 60). Every
  further saving found for the Model A converter bits changed the 0-20 kHz band (measured -55
  to -63 dB re 1), so none was taken. **S4 consequence:** the gate patch of 8.5 costs about as
  much as the whole budget of 8.5 before the filter; S3 and S4 must either find a cheaper
  batched sample loop or put the Model A budget to the owner.
- **`comb12k` target raised to 200 ns** (orchestrator, 2026-11-18) to pay for the alias limit
  of the next point.
- **Above 3.85 kHz** a combined waveform keeps its exact staircase; the steps of one stretch
  (half a sample) are emitted as one step with time moments up to the fourth. At and below the
  register's top the output is bit-identical with the method off. **New limit (orchestrator;
  extends the combined-waveform row of 8.4.5 upwards):** aliasing in 0-20 kHz at most -80 dB re
  the strongest line up to 12 kHz, for shapes whose strongest line is above -50 dB re 1,
  measured not bin-centred, synced targets at a non-integer ratio. Measured worst -81.5 dB over
  1209 rows; 12 quieter rows are recorded (worst -76.1 dB).
- **Any split, now also at stops that are not writes:** a piece of the line simulation runs
  from a sample's start or a write to the sample's end; a `renderUntil` stop inside it only
  advances the digital core (hidden `[.render-split-long]`; older code differed by up to 0.396).
- **The three defects of 8.17 are fixed**, and two siblings on frozen lines (frequency 0).
- **Known defects left open, all older than this step** (reports only, no gate):
  1. Model B pulse widths 1 and 4095 miss -100 dB by up to 2.6 dB at frequencies with a
     small-denominator ratio to the internal rate (`[.render-exact]`).
  2. A synced target at an exact integer frequency ratio to its source carries a spurious line
     at half the source rate (-43.8 dB for a Model B saw at 3 kHz, where the chip's own output
     is at -89.8 dB); no gate measures an exact ratio (`[.render-sync-integer]`; which ratios
     are affected is not settled).
  3. A width write moves the rendered pulse edge two cycles ahead of the chip (8.17 says 0-1).
  4. A frozen line and one crawling below one accumulator step render up to 0.05 apart for one
     sample in a few cases; which is right is not settled (`[.render-frozen-crawl]`).
  Items 1 and 2 are the **alias follow-up step** (owner decision 2026-11-18: fix, no exemption).
- **Sanitizers are part of this code's gate:** the frequency-0 division of the first round
  passed every Release test on arm64 and would have crashed x86-64 hosts.

### 8.19 S3 in two parts (contract, 2026-11-19; refines the S3 row of 8.10)
S3 is split so that its first part can run beside the alias follow-up step (8.20), which owns the
renderer. 8.4.4, 8.9.4 and 8.15.7 stay the specification; this section says who builds what.

#### 8.19.1 S3a: filter and output stage as their own classes (new files only)
- **Files:** new `source/bside/chip/Filter.*` and `source/bside/chip/OutputStage.*` (JUCE-free,
  allocation only in `prepare`), their tests, new `chip_bench` cases, the source lists. **Not
  touched:** `ChipRender.cpp`, `RenderTables.*`, `Chip.h`, `Chip.cpp`, `ChipClock.h`,
  `tests/bside/unit/IndependentModel.h`, the existing renderer tests.
- **`Filter`** (one class, both models; 8.4.4): 2-pole state-variable, low-, band- and high-pass
  outputs summed by the mode bits; cutoff as a continuous register value 0 ... 2047, resonance
  0 ... 15; Model A with its non-linear integrators, its non-linear cutoff curve and
  `variation`; Model B clean and close to linear in the register. Clock-independent (8.15.7).
  Input: the sum of the oscillators routed to it, in the units `Chip::render` produces.
  Sample by sample at the internal rate; a `Part` can own it and lend it to several chips (8.5).
- **`OutputStage`** (per chip): filter output + direct sum → mixer with the voice DC → volume
  (4 bits; `volumeDc` off removes the voice DC before the volume) → board filters (8.15.7) →
  the reference's output scale (8.15.7). The nonlinearity after the converters (a second
  harmonic on the triangle at -34 / -40 dB, decisions "B-Side S2b-2" row 5) is located and
  modelled here or in the filter input, wherever the reference data puts it.
- **All constants are our own fits to generated data** (Q5, 8.15.8). The built adapter may be
  run on new traces for fitting, with outputs outside the repository; the emulator's source and
  tables are never opened. Committed reference data is not regenerated in this part: a trace
  that a gate still needs is proposed in the report.
- **Until S3b** the renderer gives one sum of the three oscillators, so the tests of this part
  drive the chain from that sum for traces whose sounding oscillators share one routing, and
  take register writes 0x15-0x18 from the trace. The traces that need separate buses
  (`a_routing_*`, any scripted trace with mixed routing) stay skipped and are listed.
- **Gates:** the analog rows of 8.9.4 for both models (corner at 16 cutoffs ±5 %, resonance peak
  ±1 dB at 0 ... 15, Model A harmonics 2-5 at three drive levels ±3 dB, voice DC step ±1 dB),
  measured with `AnalogMeasure.h` only, against the committed `a_*` data; the three modes and
  their sums (`a_modes_*`) within the scripted-trace tolerance; **stability:** every cutoff,
  resonance, mode and `variation` at every internal rate of 4.4, with full-scale noise, a cutoff
  or mode write every sample, and silence after a loud input: finite, bounded output and decay
  to below -120 dB with no input (no limit cycle, no denormal cost); block-size independent
  (bit-identical for any split); no allocation; sanitizers; the full `scripts/preflight.sh`.
- **Cost** (`chip_bench`, as 8.18): filter and output stage together **at most 7 ns per internal
  sample at 96 kHz on Model B**; Model A is reported with a per-stage breakdown (the Model A
  budget is the owner's question at S4, decided with these numbers).
- **Review:** independent (opus) with its own measurement of the same reference data and the
  skill `realtime-review`.

#### 8.19.2 S3b: the renderer's two buses and the whole chain (after 8.20 has merged)
`Chip::render` gets the meaning of 8.4.7, with its two buses in double precision (8.20.1): each
oscillator goes to the filter bus or the direct bus by its routing bit (oscillator 3 off as 8.4.3 row 14), a routing or volume write lands at
its cycle and meets the write-discontinuity budget of 8.4.5; "no waveform selected" fades as
8.4.4; the filter topology of 8.5; the remaining traces of 8.9.4 (routing, scripted traces);
the triangle segment of `a_dac_*`; filter sweeps of both models rendered for the owner (8.10).
**Refined by 8.19.4, which wins where they differ.**

#### 8.19.3 S3a closing step (contract, 2026-11-23; owner decisions O1 and O2 of 2026-11-22)
What S3a still owes before it merges, after the second independent review and the escalated
attempt on Model A's filter. These win over 8.19.1 where they differ.
- **Model A's filter dynamics stay open.** `Filter::process` keeps the fixed form of round 2 for
  Model A: it meets the committed `a_*` gates of 8.19.1, and its corners and peaks on the
  `a_s3a_*` traces and `a_routing_a` stay reported, outside tolerance (the level and DC of what
  is routed into the filter move the reference's corner; decisions "B-Side S3a round 2" R12).
  The signal-dependent form of the escalated attempt is not part of S3a: it stays on its own
  branch until the owner has judged the deviation by ear (O1). Nothing in S3b or S4 may depend
  on Model A's corners being within 5 % away from the committed `a_filter_a` settings.
- **Rate dependence** (both models; O2: a correction that costs nothing per sample). The
  coefficients are mapped so that the discrete filter has the analog prototype's poles (matched
  poles) and an output row fitted to its magnitude, instead of the plain trapezoidal mapping.
  **Gate:** for every internal rate of 8.4.4, every mode and mode sum, resonance 0 ... 15 and
  cutoffs over the whole register range, the magnitude of `Filter`'s linear response (Model B;
  Model A's linear part) differs from the analog prototype with the same corner and Q by at
  most 0.5 dB at every frequency from 20 Hz to 20 kHz where the prototype is above -20 dB of
  its largest value. A setting that cannot meet 0.5 dB at no per-sample cost is reported with
  its figure and gated at that figure plus 0.1 dB, and goes to the S4 budget decision (O2); the
  per-sample cost budget of 8.19.1 is not raised. The committed gates of 8.19.1 keep passing
  at 192 kHz, and the board low-pass (0.48 dB at 88.2 kHz by itself) is measured and reported
  separately. `processWithCutoff` may use an approximation of the mapping; its error against
  `setCutoff` + `process` is gated at 0.1 dB over the same set.
- **Model A `processWithCutoff`** uses the damping, the band-pass weights and the `variation` of
  the cutoff it is given, not of the stored one (gate: equal to `setCutoff` + `process` within
  the approximation above, at cutoffs away from the stored one and at `variation` 0, 0.5, 1).
- **Shared topology** (8.5): its DC is defined, not only its AC. With `volumeDc` on, n chips on
  one shared filter give the output DC of n Per Note chips within 0.5 dB on a volume step with
  held routed voices, for n = 1 ... 16, or the difference is a documented property with its
  measured size in the header and a test that pins it; the header claims nothing it does not
  test.
- **Tests that can fail:** the board low-pass corner is pinned (a 15.4 -> 20 kHz change fails);
  the `volumeDc`-off test writes a volume other than 0 (a volume applied before the board
  high-pass, or twice, fails); a test named after "every law" pins every law it names or is
  renamed. All test sources build with GCC 13 as well as GCC 11 (no `-Wdangling-reference`).
- **Model B high-pass and band-pass stop band** (held-out traces: the floor is about 10 dB too
  low at mid and full level): the cause is located if a fit to newly generated traces finds it
  within this step; otherwise it is recorded as a known deviation with its figures, and a gate
  trace for it is proposed for the next reference regeneration.
- **After the third review (2026-11-23; these two points win over the ones above):**
  - **Phase.** The output row keeps the prototype's zeros on their side of the unit circle (a
    zero of cL + cB s + cH s² in the right half-plane maps outside the circle; the numerator is
    not made minimum-phase). **Gate:** over the set and band of the rate gate, the phase of
    `Filter`'s linear response differs from the prototype's by at most 30 degrees; a setting
    that cannot meet it at no per-sample cost is reported and gated at its figure plus 2
    degrees. The magnitude gate is unchanged.
  - **Model B stop band: not located; the second-order term is removed.** A term 0.10 b² on the
    band- and high-pass part reproduces the floor of noise through the high-pass (held-out mean
    error 7.3 -> 0.2 dB) and the high-pass triangle's second harmonic, but on the reviewer's
    tone traces it puts harmonics on band-pass and pulse tones that the reference does not have
    (second harmonic 6 to 12 dB too high), aliases at -36 dB against the fundamental at 88.2 kHz
    (budget -100 dB) and breaks the Shared claim (n times too large on the summed signal). So
    Model B's filter stays linear in S3a; the stop-band floor is a recorded known deviation with
    both sets of figures, and the gate trace of decisions row C10 stays proposed. A later attempt
    must fit tones and noise together and meet the alias budget.
- **Not in this step, moved to S3b (8.19.2):** the aliasing of the static curves (mixer curves,
  Model A's voice bend and filter output function), which need their own contract with the
  renderer's interface.
- **Model A's cutoff curve at the converter's boundaries (2026-11-23; owner decision O8 "jumps"):**
  the owner heard jumps in a cutoff sweep on Model A that the reference does not have. Found:
  the cutoff converter's ladder falls back at its bit boundaries, and the fixed form maps the
  converter's value through a logarithmic curve, which turns the fall-back into corner drops of
  8.4 % at code 383 -> 384 and 17.4 % at 511 -> 512 (heard as -1.5 and -2.3 dB in the 2 to 5 kHz
  band of a 110 Hz sawtooth). The reference steps at 511 -> 512 only, by less (-1.2 to -1.8 dB).
  - **Files:** `source/bside/chip/Filter.*` (Model A's cutoff mapping and its table for
    `processWithCutoff` only), tests, generated reference data. Model B is not touched, nor
    the filter's structure, the output stage or the signal-dependent form (parked, O8).
  - **Reference data:** a committed trace that walks the cutoff register one code at a time
    across every boundary of the ladder that lies in the audible range (and a stretch on each
    side), at a low level, one voice, resonance 0, measured as the corner per code.
  - **Gate:** at every code step of that trace, the relative step of our corner is within
    2 percentage points of the reference's; in the owner's one-voice sweep (110 Hz sawtooth,
    cutoff 200 to 1900 and back) no band-level step (2 to 5 kHz and 0.8 to 2 kHz, one waveform
    period after the write against the one before, the sweep's trend removed) exceeds the
    reference's largest by more than 0.5 dB. The mapping stays monotonic wherever the
    reference's is.
  - **Unchanged:** every committed gate (`a_filter_a` corners, `a_modes_a`, the rate gate, the
    phase gate, `processWithCutoff` against `setCutoff` within 0.05 dB and 1 degree, the
    reported `a_s3a_*` lines no worse by more than 0.1 dB at rest), stability, any split
    bit-identical, no allocation; `cutA` within 1 ns of its figure, `setCutoff` no slower than
    it is. If the corners of `a_filter_a` and the new trace cannot both be met by one curve,
    the conflict is reported with both figures; neither gate is loosened.
  - **Listening:** the one-voice and the resonant sweep rendered before and after, outside the
    repository, for the owner.
- **After the independent review of the cutoff steps (2026-11-23; these win over the bullet above):**
  - **Found:** the gates above were too weak where the owner heard the jump. The noise walk
    cannot resolve the reference's corner below code 446 (10 to 25 % scatter per window in the
    reference itself), so the knee near 384 was ungated; the sweep gate compared with the
    reference's largest step anywhere, so the old step at 384 passed it, and a step spread
    over neighbouring writes passes any per-write measure. As built, the curve near 384 was
    shaped by hand: nearly flat over codes 376 to 392, then rising 33 % to 408; on a held
    sawtooth at full level the 2 to 5 kHz level leaves a straight line by +2.0 and -1.35 dB
    there (reference within 0.34 dB, the old curve 1.08 dB), and it adds steps at 352, 416
    and 448 that the reference does not have.
  - **Reference data, added:** a walk with a **held sawtooth at full level** (the owner's
    signal: 110 Hz, sustain 15, low-pass, resonance 0), one code at a time over every code
    the owner's sweep crosses (200 to 1900), measured as the level per band (0.8 to 2 kHz and
    2 to 5 kHz) per code. It is deterministic (up and down passes agree within 0.01 dB). The
    noise walk is kept only where it carries a gate (codes 446 to 1600).
  - **Gates on the sawtooth walk (both bands, every code from 200 up to where the band is
    fully open):** (1) per code step, our level step is within 0.35 dB of the reference's;
    (2) shape: our level minus the reference's, less its mean over the 32 codes on either
    side, stays within 0.5 dB (no stall or surge the reference lacks); (3) the mapping rises
    where the reference's level rises by more than 0.1 dB over a code and falls where it
    falls by more than 0.1 dB.
  - **The sweep gate, restated:** at every cutoff write of the owner's one-voice sweep the
    band-level step is within 0.5 dB of the reference's step at the same write, and the sum
    over any four consecutive writes within 0.7 dB of the reference's sum over the same
    writes. The resonant sweep (82 Hz pulse, resonance 13, cutoff 250 to 1600 and back) is
    measured the same way and reported; the fixed form's resonance is not this step's.
  - **Level:** the fixed mapping has no level dependence and the reference's steps have. The
    mapping's steps follow the owner's case (sawtooth, full level); its absolute corners stay
    on the committed `a_filter_a` data. Where one curve cannot meet both (the review: holding
    the `a_filter_a` corner at code 408 forces the surge at 392 to 408), the conflict is
    reported with both figures and the owner decides; no constant is set to make a gate pass
    against what the reference shows (the pin at code 612 is checked against the reference's
    own corner there, and removed if it disagrees).
  - **Reported lines:** every `a_s3a_*` corner line that moves by more than 1 percentage point
    is listed in the records, better or worse.
- **Scope of the cutoff-step fix (2026-11-23; owner decision O9 "512"; this bullet wins over the two above):**
  - **Found in the fix round:** between codes 200 and 520 the reference's corner depends on
    level (a sawtooth at full level: corners about twice those of the noise at medium level
    that `a_filter_a` is built on; 1210 Hz against 345 Hz at code 306), and at full level it
    moves in single-code steps that no sum of weights per bit reproduces. One level-free curve
    cannot follow both; two joint fits missed the sawtooth gates of the bullet above (0.81 and
    0.64 dB steps against 0.35). That region is the level dependence of Model A's filter,
    which is parked (O8).
  - **What is built:** only the jump at code 512 and the boundaries above it. **For every
    code below 480 the corner is bit-identical to the form in `main`** (commit `44bc753`), on
    `setCutoff` and on `processWithCutoff`. From code 480 up the mapping follows the reference
    (the first round's result there, which the review confirmed on held-out data), joined at
    479 -> 480 without a step the reference lacks.
  - **Gates:** (1) codes 0 to 479: bit-identical to the pinned old law (a test that fails on
    any change there); (2) the noise walk per code, every step from 479 -> 480 up to 1600:
    our relative corner step within 2 percentage points of the reference's; (3) the owner's
    one-voice sweep, every cutoff write whose codes are both 480 or above: the band-level
    step (2 to 5 kHz and 0.8 to 2 kHz) within 0.5 dB of the reference's step at the same
    write, and the sum over any four consecutive such writes within 0.7 dB of the
    reference's; (4) every committed gate unchanged (`a_filter_a`, `a_modes_a`, rate, phase,
    `processWithCutoff` against `setCutoff`, Model B bit-identical, cost). The sawtooth-walk
    gates of the bullet above are not built; no sawtooth walk is committed.
  - **Constraint, stated:** the curve from 480 up is fitted under the condition that the
    committed gates hold. Where that condition binds (found: at code 612 the unconstrained fit
    is 0.9 % higher, nearer the reference's own corner there, and takes `a_modes_a` from 4.93
    to 5.01 % against 5 %), the value that keeps the committed gate is used and the place is
    named in the records. If gate (3) cannot be met at a write, it is reported with figures;
    it is not met by reshaping below 480.
  - **Recorded as open with Model A's dynamics (O8):** below code 480 the sweep keeps the
    steps of `main` (383 -> 384: -1.42 dB against the reference's -0.49 dB in 2 to 5 kHz at
    full level), and the reference's steps at 255 -> 256 and 319 -> 320 stay missing.
  - **Committed data:** the noise walk only where it carries gate (2); the sweep's trace.
- **After the review of scope "512" (2026-11-23; orchestrator, review; wins over the bullet above where they differ):**
  - **The fall at 511 -> 512 follows the reference, not the sweep gate.** As built it was set
    to -13.1 % so that the lower band of the sweep passed (0.48 dB against 0.5), below every
    noise measurement of the reference (-15.0 % in the committed walk; -15.5, -17.7 and
    -17.9 % on held-out walks at three levels), and it fails gate (2) on held-out data (+2.5
    points). It is put on the refitted curve (about -15.4 %).
  - **One named exception to gate (3):** the write 510 -> 515 (and 515 -> 510) in the 0.8 to
    2 kHz band, where the reference does not move (+0.07 dB) and ours does (about -0.46 dB,
    a miss of about 0.53 dB) for any fall between -11 and -15 %. The cause is the level
    dependence of Model A's corner (at full level the reference's corner at 511 is about 40 %
    above ours, so that band lies below it), parked with O8. The write is gated at its
    measured miss + 0.05 dB in that band, named in the test and in the records; every other
    write keeps 0.5 dB, and the four-write sums containing it keep 0.7 dB if they meet it and
    are otherwise named the same way.
  - **"Below 480" means register values up to and including 479.0;** between 479 and 480 the
    corner is interpolated between the two parts (at most 0.31 % from `main`'s).
  - **Tests:** bit-identity below 480 at arbitrary fractional register values and variations,
    not only quarter steps; the slope over the join (codes 480 to 511) is checked against the
    committed walk's two ends (479 -> 480 and 510 -> 511 steps and the rise between them
    within the range the reference shows across levels: +18 to +43 %).

#### 8.19.4 S3b in two steps (contract, 2026-11-23; refines 8.19.2; owner decision O3 of 2026-11-22)
S3b is stacked on the S3a branch until S3a has merged (O3). It is split so that the renderer's
interface is settled before the alias work builds on it. Each step is its own pull request.
Model A's filter stays the fixed form of 8.19.3: nothing here depends on its corners away from
the committed `a_filter_a` settings, and no gate of this section is set on them.

**S3b-1: two buses and the whole chain.**
- **Files:** `source/bside/chip/` (the renderer, `Chip.*`, `OutputStage.*`; `Filter.*` only where
  the chain needs an entry point, not its laws), a new JUCE-free `ChipVoice` (or the name the
  code suggests) that owns one `Chip` and one `OutputStage` and borrows a `Filter`; the trace
  driver and tests; `chip_bench`. Not `tests/bside/unit/IndependentModel.h`; not the plugin
  (`source/bside/` outside `chip/`): wiring into `Part` is S4.
- **Renderer interface:** `Chip::render` delivers, per internal sample and in double precision
  (8.20.1), the **filter bus** and the **direct bus**: each oscillator after its envelope and
  converter goes to one of them by its routing bit at that cycle (oscillator 3 muted on the
  direct bus as 8.4.3 row 14), plus what `OutputStage` needs and cannot derive (the envelope sums
  per bus for the voice DC; counts). The single-sum output of 8.17 stays available for the
  existing renderer tests, and equals the sum of the two buses to rounding. Latency
  (`kLatencySamples`), the digital state rules, any-split bit-identity and every alias gate of
  8.4.5, 8.18.1 and 8.20.1 hold on each bus and on their sum.
- **Writes:** a routing write moves an oscillator between the buses at its exact cycle as a
  band-limited step on both buses; a volume write and a mode write land at their cycle. All
  three meet the write-discontinuity budget of 8.4.5 (at most -90 dB up to 2 kHz, a write every
  tick), measured on the chain's output before the board filters. A volume write with
  `volumeDc` on is the chip's own step (sample playback) and is rendered as a band-limited step
  of the right size, not smoothed away.
- **"No waveform selected"** holds and fades as 8.4.4 on whichever bus the oscillator is routed
  to; the constants are fitted to generated data.
- **The chain** (`ChipVoice::render`): buses -> `Filter` (cutoff per sample where it moves,
  `processWithCutoff`) -> `OutputStage` -> one shaped conversion to float (8.20.1) where a float
  is needed; in double up to there. **Shared topology** (8.5): the owner sums the filter buses of
  n chips into one `Filter` and hands each stage its share (`OutputStage::sharedFilterShare`);
  tested with 1, 2 and 16 chips against Per Note for Model B (equal) and against the pinned
  figures of `OutputStage.h` for Model A.
- **Gates:** the traces S3a had to skip (`a_routing_*`, every scripted trace with mixed routing)
  within the tolerances of 8.9.4; the triangle segment of `a_dac_*`; every S3a gate still
  passing through the real chain instead of the test-side sum; Model A's `a_s3a_*` lines stay
  reported, not gated (8.19.3). Bit-identical for any block split through the whole chain; no
  allocation; sanitizers; stability as 8.19.1 through the chain.
- **Cost** (`chip_bench`, as 8.18): the two buses cost at most 1 ns per internal sample over
  8.18.1's figures per case; chain cases for the S4 gate patch on both models are added and
  reported with a per-stage breakdown.
- **Listening:** filter sweeps of both models rendered through the chain for the owner (8.10),
  outside the repository.

- **After the independent review (2026-11-23; these win over the points above):**
  - **Shared is exact per sample.** The static output the stages need is taken per internal
    sample, not per block of the owner: Shared with one chip equals Per Note bit for bit, and
    Shared output is identical for any block length of the owner, also across routing and mute
    writes and with `volumeDc` off (tested with n = 1 and 2, two block lengths, routing writes).
    "Model B Shared equals Per Note" is claimed for identical voices only: with different notes
    each chip's mixer curve sees its share of the summed filter output, a property of the
    topology (measured -39 to -30 dB rms against Per Note); the header says so with the figure.
  - **Write timing follows the reference:** a routing, mute, volume or mode write takes effect
    at the cycle the reference shows (the first build was about one cycle late), checked on
    isolated steps against generated traces to a quarter of a cycle.
  - **The single sum** equals the sum of the two buses plus a muted oscillator 3, which is on
    neither bus.
  - **Latency is a run-time value** (`latencySamples()` of the chain, fixed at `prepare`), so
    S3b-2's rate-dependent pre-filters need no further interface change.
  - **Cost:** the 1 ns allowance is for the buses without Model A's per-voice bend (the bend is
    the output stage's work moved into the renderer; it is reported with the chain). A Model B
    case over 1 ns after one more attempt is reported with its figure, not hidden.
  - **Tests that can fail:** the volume with `volumeDc` off, `processWithCutoff` while the
    cutoff moves, the cycle of a cutoff or resonance write and the static DC following the voice
    counts are each pinned by a test shown to fail on a mutation.
**S3b-2: aliasing of the static curves** (after S3b-1; design study of 2026-11-23, prototypes in
the developer cache). The static curves run on full-band signals at the internal rate and fold
(measured as built: Model B mixer -67 dB, Model A voice bend and mixer -53 dB for a 3.85 kHz
sawtooth at 88.2 kHz). They are part of the output path, so the budgets of 8.4.5 apply to the
chain's output.
- **Model B mixer curve:** a linear-phase half-band FIR on the mixer sum before the curve, the
  curve at the internal rate. Pass band to 20 kHz within 0.01 dB; stop band from
  max (rate / 2 - (pass edge), (rate - 20 kHz) / 3) with at least 40 dB. Its delay is added to
  the chip's latency and to the plugin's reported latency (S4).
- **Model A voice bend:** folded into the renderer: the naive value of each voice becomes f (w)
  of the waveform before the envelope, every rendered step becomes f (w+) - f (w-) and every
  slope change f' (w+) s+ - f' (w-) s-. No added latency; `shapeVoice` leaves `OutputStage`.
  A cheaper form (the slope term only at wraps) may be used if it meets the gate with 3 dB to
  spare on the real deviation tables.
- **Model A filter output function and mixer curve:** the same pre-filter on both buses, the
  filter at the internal rate, then the output function, gain and mixer curve at twice the
  rate between two short half-band filters. In Shared the 2x part runs per chip on its share.
- **Gate (both models, every internal rate of 4.4; on the chain's output before the board
  filters):** signals: one voice, sawtooth and square at 3.85 kHz, sawtooth at 2 kHz and 1 kHz;
  two voices, sawtooth + sawtooth (3:2) and sawtooth + square (5:4) at 3.85 kHz and at 2 kHz;
  three voices at 3.85 kHz and 2 kHz; full envelope; routings all direct, voice 1 through the
  filter, all through the filter (low-pass, band-pass and high-pass, cutoff 2047 and 1024,
  resonance 0 and 15). Measurement: 2^18 samples, 7-term Blackman-Harris window, 20 Hz - 20 kHz,
  lines of the common fundamental excluded (+-10 bins), relative to the first voice's
  fundamental, not bin-centred. **Limits: Model B at most -103 dB; Model A at most -99 dB up to
  2 kHz and -83 dB up to 3.85 kHz** (the budgets of 8.4.5 with 3 dB to spare).
- **The wanted signal:** pass band within +-0.05 dB from 20 Hz to 20 kHz; a 6.6 kHz sine and a
  sine pair: the curves' products within 0.5 dB of the exact curve; sawtooth and square
  harmonics above -40 dB within 0.5 dB of the exact curve on band-limited voices. **Accepted
  (orchestrator, review):** weaker in-band products of bright tones (40 to 55 dB below the
  tone's own harmonics) may move by several dB against the as-built curves; no affordable
  method keeps them, and the as-built design is itself 3 to 16 dB from the reference there.
  The committed `a_*` gates keep passing.
- **Cost:** Model B filter + output stage stay within 7 ns per internal sample at 96 kHz
  (8.19.1); a rate whose pre-filter cannot fit is reported with its figure (the study: 88.2 kHz
  needs 51 taps). Model A's added cost (study: about 7.5 ns for the 2x part, 2.5 to 5 ns per
  bent voice) is reported per stage and goes to the owner's S4 budget question.
- **Unchanged:** any split bit-identical; silence in gives exact zeros out after the filters'
  length; no allocation; a routing or volume write enters before the pre-filter or is ramped
  over its length, and still meets the write budget of S3b-1.
- **After the independent review of S3b-2 (2026-11-23; these win over the S3b-2 points above):**
  - **The alias gate, restated.** As first written (every row at an absolute limit relative to
    the first voice's fundamental at the output) it cannot be met on band-pass, high-pass and
    high-resonance rows by any treatment of the curves: the filter cuts the reference
    fundamental by up to 46 dB, or lifts the renderer's own components (inside their budget of
    8.4.5 on the buses) near its corner. Measured: 467 real-chip rows over the limit with the
    curves' aliasing at zero. The gate is now three statements, all asserted:
    (a) **ideal band-limited voices fed into the chain's buses:** the absolute limits (Model B
    at most -103 dB; Model A at most -99 dB up to 2 kHz and -83 dB up to 3.85 kHz) on every
    row of the set; (b) **real chips:** the same absolute limits on the all-direct rows and
    the low-pass rows at resonance 0; (c) **real chips, every other row:** within 1 dB of the
    same chain with its curves evaluated at four times the rate through filters of at least
    120 dB (a test-side reference; the excess over it is the curves' aliasing, the only thing
    this step can change). Measurement and signal set are unchanged.
  - **No conditional pass.** A test may not pass because its failing rows belong to a class.
    The default run holds a reduced set (88.2 and 96 kHz) that asserts (a), (b) and (c)
    outright; the full set is run by tag before every hand-over and its figures are recorded.
  - **Model A's mixer past the end of its curve.** The curve was clamped flat there, with a
    jump in curvature; two or three full-level voices at resonance 15 reach it and fold at
    twice the rate (9 rows, up to 14 dB over). **The continuation is made smooth** (value,
    slope and curvature continuous at the join, monotonic, bounded), at no cost per sample.
    The fitted range is not changed: the gated `a_*` traces do not reach the region (their
    minimum is above it) and keep passing unchanged; the reported `a_s3a_*` lines are
    compared before and after and may not get worse by more than 0.1 dB. Four times the rate
    for Model A's curves is not taken (cost; the owner's S4 question). If the smooth
    continuation does not bring all 9 rows inside the limit, the rows are reported with their
    figures and the owner decides.
  - **Pre-filter and 2x half-bands:** the length is designed per rate to the smallest that
    meets the pass band (0.01 dB to 20 kHz) and the stop band (for a half-band the two are
    one condition: about 59 dB), instead of one window shape with pairs only added. Model B's
    budget of 7 ns per internal sample at 96 kHz (filter + output stage + pre-filter) stays.
  - **Timing of everything that changes with a write:** the output function's coefficients,
    the gain and the voice counts are delayed exactly with the signal they act on, to the
    half sample at twice the rate (the interpolated sample takes the interpolated
    coefficients). A mode, resonance, routing or volume write lands within 0.02 internal
    samples (centroid of the step) of where `latencySamples ()` says, on both models, Per
    Note and Shared; tested per write type. Found by the review: Model A's coefficients half a
    2x sample early (mode writes 0.31 samples early); voice counts not delayed.
  - **Shared:** `ChipVoice.h` states for the owner that the shared filter's cutoff, resonance
    and mode take effect `filterLagSamples ()` after the write, and a Shared mode write is
    tested against Per Note.
  - **Tests that must exist and fail on their mutation:** a Model A pitch glide and converter
    switch with the bend on (the slope term); sync and ring with a bent sawtooth; the write
    timing per type above; the chain's output after the filter with a moving cutoff (the
    S3b-1 test compared the whole chain; its replacement covers the filter only).
- **After the fix round of S3b-2 (2026-11-23; owner decision O6 "pin"; these win over the bullet above):**
  - **Statement (c) corrected (orchestrator, review):** a real-chip row passes when it is
    inside the absolute limit of its model, **or** within 1 dB of the 4x reference. A row that
    already meets the budget does not also have to match the reference (found: rows at -111
    to -144 dB up to 0.7 dB above it).
  - **Model A with the mixer overdriven: a known deviation, pinned (owner, O6).** Rows of the
    set in which Model A's mixer input leaves the range its curve was fitted on (two or three
    full-level voices through the filter at resonance 15) and that miss (a) or (c) after the
    smooth continuation are listed by name in the test with their measured figure, and each is
    gated at that figure + 1 dB: it fails when it gets worse. The list is closed: a row not on
    it gets the full limits, and a listed row that comes inside the limits must be taken off
    the list (the test fails on a stale entry). Measured at the pin: (a) four rows at 88.2 and
    96 kHz, -93.4 to -96.7 dB against -99 dB; (c) up to 18 dB above the 4x reference at 88.2
    to 192 kHz. Model B has no pinned row. Four times the rate for Model A's curves is not
    taken. **Open, to revisit with the Model A filter form (O4, O5) and the S4 budget:** both
    change the level that reaches the mixer.
  - **Two bend mutations stay reported, not tested (orchestrator, review):** the slope term at
    a converter switch (no output changes; if the site is unreachable for a bent sawtooth it is
    removed or marked as such in the code) and the cell update of the derivative at an event
    (at most 2.5e-5).
- **After the second independent review of S3b-2 (2026-11-23; these win over the two bullets above):**
  - **The overdriven deviation is a class, measured over phases.** The pinned figures of the
    first closing round held for one constellation of voice phases only: with other phases the
    pinned rows are up to 6 dB worse, and rows outside the list fail (three voices at 3.85 kHz
    at 88.2 and 96 kHz: -79.0 and -80.4 dB against -83; three voices at 2 kHz at 128 kHz).
    The gate therefore runs every multi-voice row over a fixed set of phase constellations
    that includes all voices at phase 0 (a common reset) and the first round's set, and takes
    the worst. A row is in the overdriven class when Model A's mixer input leaves the fitted
    range in that constellation (checked by the test, as before). Rows of the class that miss
    (a) or (c) are listed with their worst figure over the constellations and gated at that
    figure + 1 dB; **two-sided:** a listed row that measures more than 2 dB better than its
    figure, or comes inside the limits, fails as stale. Every row outside the class meets the
    full limits in every constellation. The records state the real extent: the excess over
    the limit reaches about 10 dB, at 88.2, 96 and 128 kHz, at 2 kHz and 3.85 kHz.
  - **Shared, mode and resonance writes:** the 0.02-sample timing is Per Note's. In Shared the
    owner of the shared filter applies the write; an owner that switches at one sample is up
    to one sample late as built (measured +1.06). For S3b-2: the documented rule becomes the
    nearest sample (within 0.5 samples, tested at every rate and several write positions,
    mode and resonance, both models), and `ChipVoice.h` states what an owner must do to reach
    0.02 (the write's band-limited weights from `Chip::renderEventTime` / `unitStepTaps`, two
    filters over the window, a blend of their linear outputs, shapes and low-pass value).
    **S4 obligation:** the plugin's shared-filter owner does that blend, or records the
    half-sample deviation.
  - **Routing write that changes Model A's voice counts:** held to 0.1 samples, not 0.02: the
    gain step (counts delayed, not filtered) times the smoothed signal step centres 0.06 to
    0.07 samples late with the timing exact (confirmed by the review at the buses: 0.0000).
    Model B is held to 0.02 in the same case.
  - **Bit-identity and contraction of multiply-add:** the option that keeps GCC from fusing
    across statements applies to the chip sources wherever they are compiled, the B-Side
    plugin target included, from this step on (one place in the build, not a note for later).
  - **The reported `a_s3a_voices_a` worst peak** moves from 3.50 to 3.72 dB because one segment
    became measurable under the smooth continuation; accepted against the 0.1 dB rule above
    (orchestrator, review): no gated line and no previously measured line moves by more than
    0.02 dB.
  - **Also required:** resonance writes in the write-budget test; a unit test of the mixer
    continuation (continuity of value, slope and curvature at the joins, monotonic, bounded,
    bit-identical between the joins to the fitted curve); the cost of the continuation outside
    the joins is stated (about 1 ns per call there, none inside).
- **After the round over phases (2026-11-23; orchestrator, review; these win over the bullet above where they differ):**
  - **The overdriven class as measured over five constellations:** 16 listed rows; the excess
    over the full limit reaches 12.4 dB at 88.2 kHz and 11.1 dB at 96 kHz (three voices at
    2 kHz), 0.2 dB at 128 kHz, none above. Owner decision O8: the pin stands.
  - **Model B rows outside the class that miss (c)** (found: two rows through the band-pass at
    resonance 15, 0.5 and 0.9 dB over the reference + 1 dB, one constellation each) are not
    pinned and not accepted: one bounded attempt to bring them inside by the design of Model
    B's stages within the 7 ns budget, after establishing by measurement what produces the
    excess. If it fails, the rows are reported and the owner decides.
  - **Shared, mode write on Model A:** the switch is within 0.5 samples; the output step may
    reach 0.6 samples, because the 2x part interpolates the output function across the step.
  - **Resonance writes and the write budget:** a resonance write changes the filter itself, so
    part of what follows it is the filter's own answer to the change, not a discontinuity.
    The budget of 8.4.5 applies to the excess over the same write rendered ideally (the chain
    at eight times the rate or more, band-limited): at most -90 dB up to 2 kHz for that
    excess, a write every tick, resonance 0 <-> 15 and 4 <-> 12, low-pass and band-pass, both
    models. A row whose excess is over -90 dB is a defect to fix, not to report.
  - **Run time:** the alias gate's part of the default run stays under 45 s on the development
    machine (it also runs under the sanitizers, whose CI job has a time limit, 7.1); it holds
    every listed row in its worst constellation and in the common reset. The full set over
    all constellations runs by tag before every hand-over.
- **After the third independent review of S3b-2 (2026-11-23; these win over the bullets above):**
  - **Writes that change the filter's dynamics, in any combination.** The placement of a
    resonance write between two samples held for a resonance write on its own only. Found: a
    volume or mode write whose window opens inside it ended the placement early (excess back
    at -78.7 dB on Model A with a volume write 10 cycles after the resonance write, the usual
    order of a player routine); a cutoff write inside it did not reach the two copies (the
    cutoff up to 8 samples late, the output off by up to -12 dB relative to peak for about 300
    samples); switching to Shared (`setFilter (nullptr)`) inside it crashed. The rule: every
    write lands where the contract says **whatever other writes are pending**: cutoff from its
    own sample on in every copy; resonance and mode dynamics at the write's place; a volume,
    mode, routing or cutoff write never moves another write. `setFilter` is safe at any time.
  - **Gates:** the excess over the ideal render at most -90 dB up to 2 kHz for a write every
    tick, for resonance alone and for resonance followed by a volume write, a mode write and a
    cutoff write at 1, 10, 40 and 200 cycles, and in the reverse order, both models, 88.2, 96
    and 192 kHz. The ideal render is the same chain (Model B's pre-filter included) at a rate
    whose own placement error is at least 6 dB below the gate on every gated row (16 times or
    more where 8 times is not), and a row whose ideal cannot get there is reported, not gated.
    **The place of the dynamics is tested by itself:** a change of the place by one sample
    fails a test (the off-line measure cannot see an error that repeats at every write).
  - **Simpler if possible:** if these cannot all hold with the two-copy mixture, the mechanism
    is replaced by one rule for all dynamics changes rather than patched case by case; the
    cost of a write is reported, the cost per sample with no writes stays as it is (Model B
    filter + stage + pre-filter within 7 ns at 96 kHz).
  - **The reduced alias gate** holds every listed row so that removing any single entry fails
    the default run (found: three of sixteen escaped it).

### 8.20 Alias follow-up step (contract, 2026-11-19; owner decision 2026-11-18: fix, no exemption)
Fixes known defects 1 and 2 of 8.18.1 in the renderer. Runs beside S3a.

- **Files:** `source/bside/chip/` except the new `Filter.*` and `OutputStage.*`; the renderer
  tests; `chip_bench`. Not `tests/bside/unit/IndependentModel.h`.
- **Narrow pulses (defect 1):** Model B pulses of every width, 1 and 4095 included, meet -100 dB
  (8.4.5) at every internal rate **by the exact measurement** (a rectangular transform over
  whole signal periods), at frequencies with a small-denominator ratio to the internal rate as
  well as at bin-centred ones. `[.render-exact]` becomes a gate: a fast subset in the normal
  run, the full scan hidden. Aim for the 3 dB margin of 8.17; the margin reached is reported.
- **Integer-ratio sync (defect 2):** first settle, by a measurement stated in the report, which
  source-to-target ratios are affected (the two earlier findings disagree on ratios 2 and 4)
  and what the chip itself puts there (its per-cycle output through an ideal band limit).
  Then: a synced target at exact integer and small-rational ratios meets the sync budgets of
  8.4.5, measured not bin-centred; a line the chip's own output carries may stay at the chip's
  level + 1 dB. Exact ratios join the sync gate (`[.render-sync-integer]` becomes a gate).
- **Unchanged (gates):** everything 8.18 lists as unchanged and what 8.18.1 added (any split
  bit-identical, the -80 dB limit above 3.85 kHz, sanitizers). No threshold relaxed, no test
  removed or weakened. **Cost:** no `chip_bench` case more than 5 % above its figure in 8.18.1;
  every target met there stays met.
- **Output may change** where the two fixes need it; the largest difference against `main`
  over the random patches is reported, separately for patches without sync and without pulses
  (expected: none).
- **Optional, if the same code is open anyway:** defects 3 and 4 of 8.18.1. Otherwise they stay
  recorded.

#### 8.20.1 As built (2026-11-19; these win over 8.17 and 8.18.1 where they differ)
Full record: `docs/decisions.md` "B-Side alias follow-up step" (rows 1-13). Reviewed independently
(its own exact transform and sync model; no contract defect, three test gaps closed).
- **Narrow pulses (defect 1):** the cause was the conversion of the output to float, not the
  rendering. A narrow pulse sits half a converter range off zero; for a signal periodic in q
  samples the rounding errors repeat and gather on a few lines (the sum in double aliases at
  -115.6 dB at worst). `render` sums in double and converts through `render::OutputRounding`
  (`RenderTables.h`): the rounding error is noise-shaped, NTF (1 - 1.75 z^-1 + z^-2)
  (1 - 0.5 z^-1 + z^-2), at least 8.16 dB lower in 0-20 kHz at every internal rate and up to
  19.4 dB higher above the band (the decimator's range); the output stays within 4.75 float
  steps of the sum. After 128 equal values the conversion is plain and its state cleared, so a
  held or silent output is constant. Exact measurement, 6760 rows: worst -113.4 dB (96 kHz), a
  margin of at least 13.4 dB at every rate.
- **The shaping survives no later float addition (binding for S3b and S4).** Rendering into a
  non-zero float buffer or summing chips in float rounds again, unshaped: measured -96.5 dB
  into a buffer holding -0.75, and 0.86 dB of margin for two chips summed in float. So the
  buses of 8.19.2 are delivered in double precision, everything up to and including the sum
  of a part's chips stays in double, and the one conversion to float after that sum is shaped
  the same way. S4's alias gate after the decimator includes the exact measurement of narrow
  pulses on that whole path, with 1 and with 16 chips.
- **Exact ratios (defect 2):** the value and slope before a digital event at the sweep position
  come from the line's tracked cell. A reset on the same instant as the target's own wrap, fold
  or cell change used to lose its step every second source period: a saw at odd ratios, a
  triangle at odd and half-integer ratios, combined waveforms at every integer ratio (this
  settles the two earlier findings: both were right for the waveforms they measured). Exact
  ratios 1-8 and 1/4-7/2, all rates, 11 970 rows: worst -108.4 dB against -100 dB; no line
  needs the allowance for the chip's own level.
- **Gates:** `[render][alias][exact]` (also on the general sample path), `[render][alias]
  [sync-exact]` and `[render][rounding]` in the normal run; the hidden `[.render-exact]` and
  `[.render-sync-integer]` now assert.
- **Output and cost:** at most 4.8e-7 (-126 dB re 1) from the 8.18.1 renderer where no exact
  ratio is involved (the shaped rounding; no patch is bit-identical). Cost: 8.18.1's figures
  within 5 %; the conversion costs about 1 ns per sample on a moving output.
- **Compilers:** the shaping expression may be contracted into fused multiply-adds by one
  compiler and not another, so low output bits can differ between builds; no test compares
  output bits across builds.
- **Still open:** defects 3 and 4 of 8.18.1.

### 8.21 S4 in two steps (contract, 2026-11-24; refines 8.5 and the S4 row of 8.10; owner decision O11)
S4 turns the chip chain into the instrument. Two steps, each its own pull request: **S4a**, the
part and its wiring into the plugin; **S4b**, the factory patches, the level rule, the render
goldens and the owner's audition. Both are merged (S4a: pull request 47, 2026-11-24; S4b: pull request 48, 2026-11-27); the
detail of S4b (8.21.2) was completed here before it started. The orchestrator's readings are
`docs/decisions.md`, "B-Side S4 contract", rows 1 to 9 (confirmed by the owner, 2026-11-24).

**CPU gates (O11; these win over 8.5).** Host rate 48 kHz (2×) unless stated, the gate patch of
8.5 (all three oscillators sounding: pulse with a width write every tick, sawtooth, a combined
waveform; oscillators through the filter, low-pass), every voice held, non-LTO, best of 3, with no
other build running. Share of one core:

| Case | Model B | Model A |
|---|---|---|
| 16 note voices, one part, through the part's `render` | ≤ 5 % | ≤ 11 % |
| 32 note voices (Dual), both parts | ≤ 10 % | ≤ 22 % |
| 32 note voices with chorus, delay and reverb on, through `processBlock` | ≤ 15 % | ≤ 27 % |
| 16 note voices at a 192 kHz host (1×) | ≤ 15 % | ≤ 30 % |
| 16 idle voices, one part | ≤ 0.1 % | ≤ 0.1 % |

Also gated, so that the part cannot hide a slower chain: `chip_bench` `chainB` ≤ 32 ns and
`chainA` ≤ 67 ns per internal sample at 96 kHz, and `s3bB` ≤ 7 ns (unchanged). A figure over its
gate is reported with its output and goes to the owner; no gate is widened and nothing audible is
traded for it. If Model B misses 5 %, the first candidates are the two avoidable cutoff-table
rebuilds per resonance write (`ChipVoice.h`, "RESONANCE") and the part's own overhead.
(The two rebuilds are gone since T-10, 2026-12-29: a resonance write with the cutoff moving
builds the table once and the step copy and the filter take it, `Filter::adoptCutTable`; the
output is bit for bit the same. A mode write in the same window still builds up to two more.)

#### 8.21.1 S4a: the part and its wiring
- **Files.** New: the part and its note voice in `source/bside/engine/` (`Part.*`, `NoteVoice.*`,
  or the names the code suggests). Changed: `source/bside/PluginProcessor.*` (the part type,
  `BSideParams`, the hooks), `engine/ChipProgramSink.h` (see "Sink"), `bside/params/PartMappings.h`
  (conversions only), the source lists, the tests and the benchmark. `TestTonePart` and its test
  file are removed; every other test that ran through it runs through the real part with the
  same assertions (listed per file in the report; none removed or weakened).
  `source/bside/chip/`: only entry points the wiring needs (a start offset for an accumulator, a
  cheap setter where `prepare` is the only way today, the avoidable table rebuilds), every chip
  gate passing unchanged, and not by the agent that touches `tests/bside/unit/IndependentModel.h`
  (nobody needs to). `source/common/`: untouched, unless the part needs the block's tempo from
  the shell: then one `noexcept` hook, with Vintage's raw render dumps identical before and after
  (8.2.4, item 1). **No parameter is added, renamed or reordered; `stateVersion` stays 1.**
- **The chain of one part** (everything in double precision up to the conversion, 8.20.1):
  per note voice `ProgramEngine` → sink → `ChipVoice` (its own `Filter` Per Note) → × note gain →
  the part's sum → the latency pad → × `kChipGain` → **one** conversion to float through
  `render::OutputRounding` → the decimator (factors of 4.4) → `out`, mono, at the host rate. The
  part satisfies `shell::PartEngine`. `kChipGain` is one constant for both models, set so that one
  note of the Init program at velocity 1 peaks at -12 dBFS ± 0.5 dB at the part's output on
  Model B; S4b's level rule may move it once.
- **Sink.** The engine's writes go to `ChipVoice` (`write`, `setOscillator`, `setFilterInput`,
  `powerOnKeepingTime`), not to the `Chip` inside it: only the voice lands filter and stage writes
  at their place in the delayed signal. `ChipProgramSink` is changed or given a sibling;
  `ProgramEngineChipTests` keep proving the engine and the chip together.
- **Time.** As 8.4.2: chip time is an integer and no decision depends on the host's block length.
  An event at host sample k of a block acts at internal sample k × factor. A note's tick 0 runs at
  its note-on cycle, later ticks at `nextTickCycle ()`; a voice renders up to the next tick, the
  next control point or the next event, whichever comes first. **An idle voice's chip time keeps
  running:** when a note starts, the chip's digital state is what it would be had the chip run
  through the idle time (the restart policies of 8.6.4 depend on the lead), without rendering
  audio for it. The cost at a note start is bounded and reported.
- **Control interval (review).** N = round (internal rate / 1000) internal samples, counted on the
  part's own sample count from prepare and reset. At each control point, in this order: the
  smoothed parameters, glide and the vibrato oscillator advance; every sounding voice gets its
  host inputs (`setHost`) and a `sync` at its current cycle. A tick on the same cycle runs first.
  Continuous parameters (the F entries of `PartParamList.h` that reach the chip or the gain) are
  smoothed over 5 ms and are at their target after a reset, a resume and the first block;
  switches and integers are never smoothed. Both resolutions (8.4.6).
- **Host parameters to chip values** (conversions in `PartMappings.h`, shared with the display):

  | Parameters | Chip value |
  |---|---|
  | `oscN.wave` | Off: the oscillator is not enabled; else control bits 4 to 7 |
  | `oscN.sync`, `oscN.ring`, `oscN.attack` … `oscN.release` | control bits 1 and 2; the two envelope registers |
  | `oscN.pw` + `macro.pw_offset` | 0 … 4095, the offset added after the lane value (8.16), clamped |
  | `oscN.filter`, `osc3.mute`, `filter.resonance`, `chip.volume` | routing bits, bit 7 of 0x18, the two nibbles |
  | `filter.mode` | Off 0, Low 1, Band 2, High 4, Low+Band 3, Band+High 6, Low+High 5, All 7 (bits 4 to 6 of 0x18) |
  | `filter.cutoff` + key follow + velocity + `macro.cutoff_offset` | 0 … 2047: cutoff + `filter.key_follow` × 16 × (note − 60) − `vel.cutoff` × (1 − velocity) × 1024, then the macro offset, clamped (key follow: review) |
  | `macro.sweep_depth` | `HostMacros::sweepDepth` (1 at 100 %) |
  | `chip.variation` | `Filter::setVariation` on Model A voices, smoothed, at control points while it moves; its cost while moving is reported |
- **Pitch** as 8.5: note + glide + bend × `bend.range` + vibrato + coarse + fine + unison detune,
  per oscillator, as `HostOscillator::semitones`. Glide: `porta.time` and `porta.mode` with
  Vintage's time mapping and Legato rule. Vibrato (review): one sine oscillator per part at
  `vibrato.rate`, free-running from prepare and reset, depth = mod wheel × `mod.wheel_vibrato`
  (0 … 100 ct). Unison: n chips with the detune spread and the phase pattern of 3.2 as accumulator
  start offsets, each at 1/√n level.
- **Allocation, velocity, pan.** `common/engine/VoiceAllocator` as it is (`assign.mode`,
  `assign.unison_voices`, pedal, Solo's legato return, the 3 ms steal fade). Note gain =
  1 − `vel.volume` × (1 − velocity), smoothed over 5 ms on a retrigger, times the unison level.
  `mix.pan` through `partPan`. A note starts with the part's committed table (8.14), copied into
  the voice; no table means host parameters only.
- **Ticks.** `tickPeriodCycles` from `tick.rate`, `tick.free_hz`, `tick.mult`, `tick.sync` and
  `chip.clock`, given to every engine once per block (it applies from the tick after the one
  already scheduled, 8.16). Tempo: the host's tempo while the host gives one, else `arp.tempo`.
- **Idle (8.5; the last step is review).** A voice is idle when, after its note-off, all three
  envelope counters are 0 in release and no wave lane can gate again, or 30 s after its
  note-off. It then gets `enterIdle`, renders on until its output has stayed below -120 dB re
  full scale for one control interval (at most 500 ms, then a 3 ms fade), and leaves the sum; the
  allocator gets `voiceIdle`. **A voice that starts from idle starts settled** on the chip's
  static level: with Volume DC on, a Model A note with attack 15 holds nothing above -80 dB re
  one full-level voice in its first 50 ms beyond its own envelope.
- **Structural switches (review).** A change of `chip.model`, `filter.topology`, `chip.clock`,
  `chip.resolution` or `chip.volume_dc` fades the part's sounding voices over 3 ms, resets them
  and continues in the new configuration; held keys do not retrigger; the other part is not
  touched. **Nothing on the audio thread runs the design work of `ChipVoice::prepare` or
  `Filter::prepare`** (0.5 to 8 ms): whatever a switch can select is built in `prepareParts`.
  The switch itself costs at most 50 µs per voice, measured and reported, as is the memory per
  part.
- **Shared topology (8.5, 8.19.4).** The part owns the shared filter, sums `filterInputAc` of its
  chips and one chip's `staticFilterBusDc` into it per bus sample, and hands each voice its share
  (`finishShared`). Cutoff, resonance and mode come from the most recently started note's engine;
  a cutoff write takes effect `filterLagSamples ()` after its sample, a mode or resonance write at
  `sharedSwitchSample ()` (review: the nearest sample, within 0.5 samples, 0.6 on Model A's
  output; the blend of `ChipVoice.h` is not built and the deviation is recorded). One voice in
  Shared equals Per Note bit for bit at the part's output.
- **Latency (review).** One figure for both models and both parts, fixed in `prepareParts`:
  the longest `ChipVoice::latencySamples ()` of the two models at the internal rate, a shorter
  chain padded to it by a whole-sample delay, plus the decimator's measured delay, rounded to
  the nearest host sample. `getLatencySamples ()` returns it and the shell reports it. Tested: the
  first edge of a directly routed pulse note (attack 0) started at host sample n appears at
  n + latency within 1 host sample, on both models within 0.5 samples of each other, Per Note and
  Shared, at every factor of 4.4.
- **Tail.** `synthTailSeconds` from the parameter atomics: the longest release among the enabled
  oscillators of the parts that can sound (3 × the nominal time of 8.7), capped by the shell.
- **Alias gate after the decimator (8.17, 8.20.1).** At the part's output, every rate
  configuration of 4.4, the band of 8.4.5: single notes at 1, 2 and 3.85 kHz, sawtooth and pulse,
  all direct and through the low-pass at resonance 0, within the budgets of 8.4.5 on both models;
  the exact measurement of narrow Model B pulses (widths 1 and 4095 included) through the whole
  path with 1 chip and with 16 chips in unison, within -100 dB. The decimator must not be what
  limits it (the conversion's shaped rounding noise lies above the band, 8.20.1): if the shared
  decimator of `common/engine/Oversampler.h` does, B-Side gets its own; Vintage's is not changed.
  Model A's pinned overdriven rows (8.19.4) stay a gate of the chain, not of the part.
- **Behaviour gates** (each test shown to fail on a mutation of what it guards):
  1. every parameter of 8.7 marked S3 or S4 changes the output as this section says (one test
     per parameter or mapping row); the parameter dump is identical to `main`'s;
  2. block lengths 1, 7, 61 and 512: digital state and ticks exact, audio within -120 dB;
     two instances given the same input are bit-identical;
  3. no allocation, lock or system call in `processBlock` with notes, steals, unison, a table
     applied while playing, and every structural switch (the existing allocation test's method);
  4. random event streams (notes, pedal, mode and switch changes, program applies) never hang a
     note; after all notes off the part reaches silence and every voice goes idle;
  5. Whole mode: Upper costs nothing and is silent; Dual equals the sum of both parts rendered
     apart within float tolerance; a structural switch on Lower leaves Upper's output
     bit-identical;
  6. latency, idle, settled start, Shared and the alias gate as above; the CPU gates;
  7. state and preset round-trip unchanged (`state` and files saved from `main` load to the same
     values); `host_smoke_bside` updated for the latency and a rendered chip note.
- **Unchanged, all green:** every existing gate of both plugins; Vintage's sources and outputs
  (no file of `source/vintage/` changes); `scripts/preflight.sh` in full; pluginval strictness 10
  and the VST3 validator on both bundles; both sanitizer runs; the Linux ARM64 container; the
  skill `realtime-review` on everything reachable from `processBlock`. The default test run of
  the sanitizer job stays inside its time (8.19.4, "Run time"): long scans are hidden by tag and
  run before hand-over.
- **Order of work:** build, then an independent review with its own harness (given this section
  and the code, never the author's conclusions), fixes, the orchestrator's full gate and one
  dispatched CI run for Windows and Linux x86_64.

- **After the independent review (2026-11-24; these win over the points above; all review):**
  - **Shared, a voice's own output.** In Shared a chip's output carries its share of the shared
    filter's output, which holds the other notes. The quiet criterion of the idle rule is
    therefore judged on the voice's **own** contribution: its static and direct output and its
    own input to the shared filter, not its share of the filter's output. An idle voice in
    Shared leaves within the same times as in Per Note and stops costing CPU.
  - **Shared, membership changes are silent.** When a chip joins or leaves the shared sum, the
    filter's output heard through the remaining chips does not step: the shares move to their
    new values over the 3 ms fade (the weights always sum to 1), and a leaving chip's weight
    reaches 0 before it leaves. Gate: a held note with a second note played, released and gone
    idle differs from the same render without the second note's leave by no more after the
    leave than before it (both models, the reviewer's test); the same when a note joins, beyond
    the new note's own sound. One voice in Shared still equals Per Note bit for bit.
  - **Shared, levels (second review, 2026-11-24).** "Does not step" means no discontinuity. The
    level may move: each chip's share of the filter's output is heard at that chip's own note
    gain (8.5: volume stays per note), so the filtered sum is heard at the share-weighted mean
    of the note gains, and a note of another velocity that joins or leaves moves that level
    smoothly over the 3 ms fade (measured: a held note at velocity 1 with `vel.volume` at
    100 % falls by 5.9 dB on Model B and 7.2 dB on Model A when a note at velocity 0.01 joins;
    at equal velocities nothing on Model B and 1.2 dB on Model A, where each chip's output
    curve sees its share, 8.19.4). This is a property of the topology, stated in `Part.h` and
    pinned by a test (the part of the change that comes from the gains is the mean gain's
    within 0.5 dB, and the move has no step). During a steal the weights' arithmetic lets the
    filtered sound heard through the other chips dip smoothly by t(1 − t)/(n − t) of it (0.26
    of the stolen chip's weight with 16 carriers, 0.34 with 2). Measured at the part's output
    with 16 voices the dip is 0.30 of the weight (0.0185 of the chord), which holds more than
    the weights (the stages and the measure against a reference); the steal test's bound stays
    at 0.4 of the weight and is not tightened to a figure the measurement does not meet.
  - **All Sound Off keeps the part's clock.** A voice stopped by All Sound Off (or by any other
    path that suspends a chain) is at the part's cycle afterwards, like a voice that went idle:
    every chip of the part is at the same cycle after every block, in both topologies, whatever
    happened to it. In Shared a lockstep segment never reads bus samples it did not render:
    a chip that returns fewer samples than the segment asks for is a defect caught in every
    build type, not only by a debug assertion. Gate: the second reviewer's three tests
    (chips at the part's cycle after All Sound Off; a note on a stopped chip does not depend
    on the host's blocks; the random Shared streams with All Sound Off).
  - **A structural switch ends without a step.** The 3 ms fade reaches the part's output in
    full: nothing after the fade (the latency pad) is cleared while it still holds faded
    samples. Gate: the output divided by a no-switch reference never steps by more than 3/288
    of the signal at the fade's end, from either model, for every structural switch.
  - **A note keeps its length across a delayed start.** A note whose start was delayed (by a
    steal's fade or a switch's fade) is released as much later as it started, not a fixed fade
    length later; a delay flag does not outlive its note. Gate: played length equals sounded
    length within 1 internal sample for a note-on anywhere inside a switch's fade.
  - **Latency includes every delay of the chain**, the board filters' measured delay too (the
    formula above gains that term; without it the edge is 1.39 host samples late at 192 kHz
    without oversampling). The latency test compares the two models in Per Note as well.
  - **The pad covers every host rate the shell accepts.** The ring holds the largest difference
    between the two chains with margin at every rate from 8 kHz up; the assertion checks what
    the pad needs (the difference), and a test prepares at 8, 11.025 and 16 kHz.
  - **Tempo:** the host's tempo while the host plays and gives a tempo and a position (the
    shell's arpeggiator rule), else `arp.tempo`. This replaces "while the host gives one".
  - **`chip.clock` is global:** switching it switches both parts. "The other part is not
    touched" holds for the four per-part switches.
  - **Tests the review found missing or weak** are added or tightened: `restart.policy` changes
    the output; the switch test measures the step at the fade's end against a reference; the
    Shared test covers releases and leaves in any order. The reviewer's tests join the suite
    unchanged and pass.
  - **CPU.** The gates above stand. Measured at the orchestrator's bench (2026-11-24): 16 voices
    on Model B 5.15 to 5.22 % (gate 5 %), Dual 10.34 to 10.51 % (gate 10 %); Model A 10.97 to
    11.00 % and 21.89 to 22.10 %, at its gates with no margin; `chainB` 31.6 to 31.8 ns
    against 30.6 to 30.9 ns on `main`. One more cost round, by a stronger model: first whether
    the chain itself got slower with the new entry points (the settle checks in the per-sample
    path) and what the part adds around it (per-voice buffer passes, the up-sampling of a
    silent block, the per-interval host inputs). The gate is read as the best of three runs
    inside one invocation, passing in three invocations in a row.

#### 8.21.2 S4b: factory sounds, level rule, goldens, audition (contract, 2026-11-24)

Built on the branch `bside/s4b-sounds` (deleted after the merge), one pull request, merged after the
owner's audition. Readings
marked (review) are the orchestrator's and are logged in `docs/decisions.md`.

- **One new parameter, first and alone (skill `add-parameter`; serial step).** `mix.level`
  ("Level") per part, -24 to +6 dB, default 0 dB, appended to `PartParamList.h`; a smoothed
  gain on the part's sum before the one conversion to float. As built (review): the gain ramps
  linearly per sample over 5 ms from a target latched at the block's start (steps at the 1 ms
  control points would be up to 19 % of the signal); within 0.001 dB of 0 dB the gain is
  exactly 1, because a host's normalised round trip of 0 dB reads back as 3.6e-7 dB.
  At 0 dB the output is bit-identical to before (pinned by a fingerprint on macOS arm64). It is the only thing the level rule trims
  (review: the chip's volume register has 16 steps and moves Model A's DC, so it cannot trim).
  B-Side has had no release: appending is free; `stateVersion` stays 1; state and programs
  saved before load with 0 dB (tested). The parameter count becomes 204 and the gate "the
  parameter dump is identical to `main`'s" of 8.21.1 becomes "identical except the two
  appended IDs".
- **The bank: 16 programs, A1 to B8,** in `presets/bside/factory/`, each with its tables in the
  text format of 8.6.5 as amended (8.13 to 8.16). A1 stays Init. Own names of the kind Vintage's
  bank uses (two or three plain words); no third-party names of any kind, no names of tunes,
  games, composers or machines. Slot, category, what it must be, and what the owner listens for:

  | Slot | Category | Sound specification |
  |---|---|---|
  | A1 | Init | as it is |
  | A2 | Lead | pulse lead, Model B: pulse-width sweep from the pulse lane, delayed vibrato from the frequency lane, Solo with glide |
  | A3 | Lead | hard-sync lead, Model B: oscillator 2 synced to 1, the sweep macro moving the synced pitch |
  | A4 | Lead | ring-modulated lead, Model B: triangle ring-modulated by oscillator 3, bell-like attack falling to a plain tone |
  | A5 | Bass | filter bass, Model B: sawtooth and pulse through the low-pass, a table sweep closing the cutoff, velocity to cutoff |
  | A6 | Bass | pulse bass, Model B: a one-tick octave-up blip at the start from the wave lane, then a narrow pulse; no filter |
  | A7 | Arpeggio | chip arpeggio, Model B: a major chord arpeggiated by the wave lane at the tick rate (one key plays the chord), tick synced to tempo |
  | A8 | Arpeggio | minor counterpart with a faster tick multiplier and a pulse-width step per tick |
  | B1 | Percussion | kick: a triangle falling in pitch by table within a few ticks, noise tick at the start |
  | B2 | Percussion | snare: noise and pulse alternating by table (the form of 8.6.6's example, our own values) |
  | B3 | Percussion | hat: short high noise, decay only; a longer open variant on velocity above 100 is not required |
  | B4 | Pad | Model A pad: three detuned sawtooths through the low-pass with resonance, slow attack, Per Note |
  | B5 | Pad | Model A Shared pad: chords into one filter (the summed distortion), Shared topology, moderate resonance |
  | B6 | Sound FX | noise sweep: noise through the band-pass, cutoff swept by the filter lane, long release |
  | B7 | Dual | layer: Lower a Model B pulse lead, Upper a Model A pad, panned apart |
  | B8 | Split | split: a bass (the kind of A5) below the split point, a lead (the kind of A2) above |

  Every program sounds on its first key without touching a control, uses only parameters and
  table commands that exist, loads through the real preset path and survives a state
  round-trip. Effects and the arpeggiator of the shell may be used (A7 and A8 use the table,
  not the shell's arpeggiator, so that they show the chip technique).
- **Level rule (6b.4, restated; tested for every program).** Measured through the real preset
  path at 48 kHz, velocity 100, default master volume, output limiter off, with the phrase of
  the program's category as `docs/factory-sounds.md` defines them (Percussion uses eight hits
  0.25 s apart; Arpeggio a held C4 for 4 s, since one key plays the chord; Init the Chord
  phrase): a full-velocity eight-note chord stays below 0 dBFS and at most 3 dB above Init's
  (RMS and peak); each phrase is within 2 dB (unweighted RMS) of the median of its level group
  (sustained, percussive, bass); with the limiter on at its defaults no phrase reaches its
  knee. Programs are trimmed with `mix.level` only. Phrases, groups and measured figures go
  into a new `docs/bside-factory-sounds.md`.
- **After the drafting (2026-11-24; these win over the points above; all review):**
  - **Level groups.** The table arpeggios (A7, A8) are one held voice and belong to the
    **sustained** group, not the percussive one. **Percussion is judged by its peak:** a drum
    hit's phrase peak is within 2 dB of the median phrase peak of the sustained group, so a
    drum sits as loud as a lead note. For percussion the eight-note chord check is only
    "below 0 dBFS with two keys down": eight identical fixed-pitch hits summing in phase is
    not a playing situation and must not set the level (the draft had the drums and
    arpeggios 13 dB below the leads for that reason). A program that cannot reach its level
    inside `mix.level`'s range is raised in its content (chip volume, sustain), not by
    widening the range.
  - **Applying a program is silent.** A program applied while notes sound fades the part's
    sounding voices over 3 ms and makes them idle, as a structural switch does, **before**
    the new program's parameters and table take effect; held keys do not retrigger. Gate:
    Vintage's step rule (the largest step after the apply is at most 3 times the largest
    before it plus 0.002) for all 16 programs applied over three held keys, in both
    directions; the drafting's hidden known-defect test becomes this default test, split so
    that its other half stays documented: **a waveform parameter changed on a held note is a
    register write and steps the output, as on the chip;** that is a property, stated in
    `docs/bside-factory-sounds.md`, not a defect.
  - **An apply that changes only the table (review finding D1).** When the new program's
    parameters equal the ones in force, nothing is faded: the shell releases the held notes
    as for any preset change, they end in the old table's release, and the new table plays
    from the next note. The step rule holds for it as well (tested). The fade above is for
    applies whose parameters differ.
  - **A3** steps oscillator 2's pitch row by row in its wave lane; no macro moves a lane's
    pitch (a wave-lane pitch sweep scaled by `macro.sweep_depth` does not exist and is not
    added in S4).
  - **Assertions the gain moved by definition:** the Shared idle-leave bound (+5 to +8 ms: the
    quiet level is a fixed -120 dB at the part's output) and the random-parameter peak bound
    (4.0 to 5.3, the gain's factor).
- **After the owner's audition (2026-11-25; owner decisions; these win over the points above):**
  - **Kept as drafted:** A1, A3, A4, A5, A7, A8, B2, B5, B6, B7, B8. **The steal** stays as it
    is under Clean and under Authentic (no softening). **`kChipGain`** stays at its new value.
  - **A2 Moving Pulse:** the vibrato starts earlier and is slower. **A6 Blip Bass:** the blip
    at the note's start is a little longer; nothing else changes. Each change is stated with
    its measured figure before and after in `docs/bside-factory-sounds.md`.
  - **Level offsets.** A program may carry an offset from its group's target, set by the
    owner's ear and listed per program in `docs/bside-factory-sounds.md`; the level test holds
    each program within 2 dB of its group's target plus its offset, and a group's median is
    taken over the programs with offset 0. First offsets: **B1 Short Kick +3 dB** (and deeper:
    more of its energy below 125 Hz, measured), **B3 Tick Hat +5 dB, B4 Slow Saw Pad +3 dB.**
    The headroom checks hold unchanged. Whatever `mix.level` cannot give is raised in content.
  - **Percussion is in time (new gate, B1 to B3).** Over the eight hits of the percussion
    phrase, the onset of every hit (the first sample above -30 dB of that hit's peak) comes
    the same time after its note-on within 1 ms, every hit's peak is within 1 dB of the
    others', and the three drums' onset delays agree within 2 ms, so a kit plays together.
    The delay itself is as short as the program's restart allows and is reported.
  - The six goldens are regenerated once after these changes; the changed programs go to the
    owner as a second, short audition before the merge.
  - **Second audition (2026-11-25, owner):** A6, B1, B3 and B4 are right as changed. **A2:**
    the glide to the played note is faster (its time about 40 % shorter, measured), so the
    target note sounds longer. **Kit balance** (the three drums played together): the offsets
    become **B1 +4.5 dB, B2 +1.5 dB, B3 +3.5 dB.** Goldens that move are regenerated.
    **Third audition (same day):** A2 is right; the hat goes down another 1.5 dB
    (**B3 +2.0 dB**), and with that the owner accepts the kit and the bank.
  - **Clean never waits (engine defect found by the timing gate; this wins over 8.6.4 and
    8.16).** With `[restart] mode classic, lead 2`, a note on a voice that had its full lead
    could still start 33 ms late (about 32 770 cycles: the idle rate counter keeps looping, and in one phase of ten the
    gate write's one-step decay compare lets it step past the attack match), on B3 at every second hit and on B2 at wider spacings. Under **Clean** the
    envelope counters of all three oscillators are cleared directly at **every** note start
    (tick 0, before the tick's writes), whether or not the voice had its full lead. Precondition
    and Authentic are unchanged. Gate: for restart modes off, classic and phase, leads 1 to 8,
    hit spacings 0.125 to 1.0 s and both models, every hit's onset is within 1 ms of the
    first hit's under Clean; the hidden known-defect test becomes a default test. B2 goes back
    to its drafted restart section (the owner kept it as drafted); B3 keeps `mode off`.
    Goldens and reference data that move are regenerated and listed with the reason.
- **`kChipGain` moves once (review).** Its calibration changes from "the Init note's onset peak
  at -12 dBFS" (8.21.1) to: **Init's Chord phrase measures within 1 dB (unweighted RMS) of
  Exitium Vintage Synth's Init on the same phrase,** measured the same way, so the two
  instruments sit at the same loudness in a session. The eight-note chord headroom above
  still holds; if both cannot hold, the headroom wins and the difference is reported. The
  level test of 8.21.1 is rewritten to this rule in the same commit, and `host_smoke`'s note
  window follows.
- **`bside_render`: render-regression goldens for 6 programs** (A2, A5, A7, B2, B4, B7) through
  the shared harness (`tests/render_regression/RenderHarness`) with a B-Side instance: scripts
  in `tests/bside/render/scripts`, references in `tests/bside/render/golden`, the same
  features and tolerances as Vintage's, `-DUPDATE_GOLDENS=ON` as there; ctest label `render`.
  It moves from `SAN_FUTURE_TARGETS` to the required sanitizer targets. Each golden is shown
  to fail on a changed parameter of its program. The goldens are regenerated once after the
  owner's audition if sounds change.
- **Gates:** every program loads, sounds, is finite, meets the level rule and survives a state
  round-trip (one test over the bank); the hygiene check passes on `presets/`; the CPU gates
  of 8.21 still pass (`mix.level` costs nothing measurable); every gate of 8.21.1 still green;
  `scripts/preflight.sh` in full; one dispatched CI run. The default test run stays inside the
  time the Windows x64 job needs (it was cancelled by its 60-minute limit on S4a's run): new
  default tests add at most 20 s on this Mac, and the step reports where the Windows test time
  goes.
- **Audition (owner gate; outside the repository,** under the developer folder of
  `docs/bside-oracle-adapter.md`**).** One rendered phrase per program (WAV, 48 kHz, 24 bit)
  and a contact sheet (slot, name, category, what to listen for). With them the three points
  S4a left for the owner's ear, each as a pair to compare: (1) a steal with 16 held notes
  against the same phrase without the stealing note, under Clean and under Authentic; (2) a
  soft note joining a held loud note in Shared against Per Note, on both models; (3) Init's
  note before and after the `kChipGain` move. The owner's verdict on each is recorded as an
  owner decision; a change that follows is its own step.
- **Order and routing:** the parameter step (**sonnet**); the sound drafting with the level
  test and the document (**sonnet**, from the table above; never by ear claims: every
  description it writes is backed by a measurement or left out); `bside_render` (**sonnet**);
  an independent review of the tables and tests (**opus**: does each program do what its row
  says, measured; can each test fail); the orchestrator's gate; the audition render; the
  owner. Serial throughout: every step touches the bank or the part.

### 8.22 The bank of 64 (contract, 2026-11-27; extends 8.21.2; owner decisions F3, F6 and F7)

The factory bank grows from 16 to 64 programs for B-Side's first release (owner decision F3).
Built on the branch `bside/bank64`, one pull request, merged after the owner's audition. Where
this section is silent, 8.21.2 holds for the new programs as it does for the first 16. The
orchestrator's readings are marked (review) and logged in `docs/decisions.md`.

- **Where the 48 come from.** A developer-only survey of sound types (outside the repository,
  see `docs/bside-oracle-adapter.md` for the folder) counted how often each type of sound occurs
  in a large sample of chip music, from register data. The repository receives **our own
  recipes for a type of sound** and nothing else: no data from any piece of music, no title, no
  name of a composer, game or machine, and no instrument copied from a piece (decision 1 of
  2026-11-27). The owner approved the 48 names and types below ("go", 2026-11-27; F6).
- **A1 to B8 do not change:** not their files, their levels, their offsets or their six goldens.
  A test pins the 16 files by content hash.
- **The 48 programs, C1 to H8,** in `presets/bside/factory/`, in the bank's order (leads, basses,
  arpeggios, percussion, pads, sound effects, Dual, Split). Whole key mode unless the row says
  otherwise; tick rate Frame, multiplier 1 and restart policy Clean unless the row says otherwise.
  "Fixed" marks a compromise that a later engine step may lift (see the last point).

  | Slot | Name | Category | Model | Sound specification |
  |---|---|---|---|---|
  | C1 | Noise Edge Lead | Lead | A | tonal lead whose first tick is noise, then the tone |
  | C2 | Warm Saw Lead | Lead | A | sawtooth lead through the low-pass, delayed vibrato from the wave lane |
  | C3 | Hollow Triangle | Lead | B | triangle lead with an organ-type envelope (full sustain, short release) |
  | C4 | Short Pluck | Lead | A | pulse with a decay-only envelope: a plucked note |
  | C5 | Bright Filter Lead | Lead | A | lead with a filter sweep from the filter lane at every note |
  | C6 | Mixed Wave Lead | Lead | B | combined waveform, triangle and pulse on one oscillator |
  | C7 | Ring Sync Lead | Lead | A | triangle with hard sync and ring modulation, the source at a fixed interval that falls during the attack (Fixed) |
  | C8 | Flicker Octave | Lead | A | pitch alternating between the key and its octave every tick |
  | D1 | Ring Square Lead | Lead | B | combined triangle and pulse with ring modulation, the source at a fixed interval (Fixed) |
  | D2 | Narrow Band Lead | Lead | B | lead through the band-pass |
  | D3 | Scoop Pulse | Lead | A | pulse that slides up into the note, with a noise tick at the start |
  | D4 | Thump Bass | Bass | A | a triangle tick, a noise tick, then a pulse |
  | D5 | Sweep Pulse Bass | Bass | A | pulse bass with a width sweep that restarts at every note (Fixed: a sweep that runs on across notes does not exist) |
  | D6 | Rubber Bass | Bass | A | resonant low-pass that opens and then closes within the note |
  | D7 | Octave Hop Bass | Bass | A | bass alternating between the key and its octave |
  | D8 | Round Saw Bass | Bass | A | sawtooth through a static low-pass |
  | E1 | Sync Growl Bass | Bass | A | hard-sync bass, the source at a fixed interval (Fixed) |
  | E2 | Ring Bass | Bass | B | combined triangle and pulse with ring modulation through the low-pass (Fixed) |
  | E3 | Sub Triangle Bass | Bass | B | sustained triangle with a noise tick at the start |
  | E4 | Open Major Steps | Arpeggio | B | table arpeggio +0 +5 +9 (a major chord in second inversion), sawtooth (Fixed: the shape does not follow the held keys) |
  | E5 | Minor Seventh Steps | Arpeggio | A | +0 +3 +7 +10, pulse with a width sweep (Fixed) |
  | E6 | Filtered Chord | Arpeggio | A | major chord steps with a filter sweep at every note (Fixed) |
  | E7 | Fifth Stab | Arpeggio | A | +0 +7 steps with a noise tick at the start |
  | E8 | Shifting Chord | Arpeggio | A | minor chord steps whose waveform alternates between sawtooth and pulse (Fixed) |
  | F1 | Suspended Steps | Arpeggio | B | +0 +5 +7 (Fixed) |
  | F2 | Major Seventh Steps | Arpeggio | B | +0 +4 +7 +11 (Fixed) |
  | F3 | Square Kick | Percussion | A | kick: a pulse falling in pitch by table |
  | F4 | Falling Noise Snare | Percussion | A | snare: noise whose pitch falls |
  | F5 | Body Snare | Percussion | A | snare: a triangle tick, noise and pulse alternating, a triangle tail |
  | F6 | Key Tom | Percussion | A | tom at the played key's pitch (relative pitches), falling |
  | F7 | Open Hat | Percussion | B | long high noise |
  | F8 | Rattle Snare | Percussion | A | noise and pulse alternating every tick |
  | G1 | Swept Snare | Percussion | A | mixed snare with a filter sweep |
  | G2 | Shimmer Cymbal | Percussion | B | noise whose pitch steps by table |
  | G3 | Rim Click | Percussion | B | a short click with a tone |
  | G4 | Slow Pulse Pad | Pad | B | pad with a slow width sweep |
  | G5 | Filter Swell Pad | Pad | A | pad whose low-pass opens slowly |
  | G6 | Soft Triangle Pad | Pad | B | plain triangle pad |
  | G7 | Mixed Wave Pad | Pad | B | combined sawtooth and pulse |
  | G8 | Zap Down | Sound FX | B | a wide downward slide |
  | H1 | Siren Loop | Sound FX | B | a pitch sweep that repeats while the key is held |
  | H2 | Wind Gust | Sound FX | A | noise with a looping filter sweep |
  | H3 | Data Chatter | Sound FX | B | wide pitch steps every tick |
  | H4 | Low Blast | Sound FX | A | noise falling in pitch: an explosion type |
  | H5 | Octave Stack | Dual | A + B | Lower a Model A sawtooth lead an octave down, Upper a Model B width-swept pulse lead |
  | H6 | Chord Shimmer | Dual | B + B | Lower a plain pad, Upper an octave-flicker lead |
  | H7 | Kick And Snare | Split | A + A | a kick below the split point, a mixed snare above (Fixed: a full kit needs kit mode) |
  | H8 | Bass And Chords | Split | A + A | a tick bass below the split point, filtered chord steps above |

  Drums use absolute pitches (every key plays the same drum), except F6. As in 8.21.2 every
  program sounds on its first key, uses only parameters and table commands that exist, loads
  through the real preset path, survives a state round-trip, and leaves the shell's arpeggiator,
  step sequencer and effects off.
- **The drafts are a start, not the specification.** The survey left one draft table per program
  in the developer folder. A draft is checked only for syntax. The implementer makes each
  program do what its row says, shown by a measurement (the register probe or the render), and
  may change any value of a draft. Where a row cannot be met, the program is not bent quietly:
  the difference is reported and listed in `docs/bside-factory-sounds.md`.
- **Arpeggio tick (review until the owner's audition).** E4 to F2 and H8's Upper run at the
  frame rate, one step per tick (20 ms), where the steps blur into one chord-like tone; A7 and
  A8 stay on the tempo tick, where the steps are heard as a rhythm. The audition gives E4 in
  both forms; the owner's choice then holds for all eight.
- **Models (review until the owner's audition).** The Model column is the survey's proposal;
  the owner's ear settles it per program at the audition.
- **Level rule.** 8.21.2's rule as amended holds for all 64, measured the same way. The table
  arpeggios E4 to F2 belong to the sustained group. **The targets do not move:** each group's
  target is fixed at the median that the first 16 give today (a constant per group in
  `BankSound.h`, with the measured figure in the document), so adding programs cannot shift the
  levels the owner accepted (review). New programs start with offset 0; the owner's ear sets
  offsets at the audition. The eight-note chord headroom, the two-key rule for percussion and
  the limiter rule hold for every program.
- **Percussion is in time.** The gate of 8.21.2 holds for F3 to G3 and for both halves of H7
  (each played in its own key range): onsets within 1 ms over the eight hits, peaks within
  1 dB, and the onset delays of all percussion programs of the bank, B1 to B3 included, within
  2 ms of each other. F6 is measured at C3.
- **Applying a program is silent:** the step rule for all 64, in both directions.
- **Goldens.** `bside_render` gains six programs, one per new kind of content: C5, D6, E6, F5,
  G5 and H8, with the features and tolerances of the first six. Each is shown to fail on a
  changed parameter of its program. They are generated once after the owner's audition.
- **The document.** `docs/bside-factory-sounds.md` covers all 64: layout, the program table
  with what each does and what to listen for, the measured figures, the coverage table, and
  every difference from this section. Nothing in it is a claim by ear.
- **Test time.** The smoke tier (`ctest -LE slow`) grows by at most 10 s on this Mac; anything
  slower over 64 programs is tagged `[slow]` and `scripts/check-tiers.sh` still passes. The
  figures before and after are reported.
- **Gates:** every program loads, sounds, is finite, meets the level rule and survives a state
  round-trip (one test over the bank); the bank test names all 64 in slot order; the hygiene
  check passes on `presets/`; the CPU gates of 8.21 still pass; every gate of 8.21.1 and 8.21.2
  still green; `scripts/preflight.sh` in full; one dispatched CI run.
- **Audition (owner gate; outside the repository).** One rendered phrase per new program (WAV,
  48 kHz, 24 bit) and a contact sheet (slot, name, category, what to listen for); the
  percussion also as a kit together with B1 to B3; E4 at the frame rate and on the tempo tick
  as a pair. The owner's verdicts are recorded as owner decisions; changes that follow are
  their own step, and the goldens come after them.
- **Order and routing.** (1) Three drafting agents in parallel (**sonnet**), each writing only
  its own program files and measuring them with the hidden render from a folder
  (`VS_BANK_DIR`): leads and basses (C1 to E3); arpeggios, pads, sound effects, Dual and Split
  (E4 to F2, G4 to H8 without H7); percussion and H7 (F3 to G3, H7). (2) One integrating agent
  (**sonnet**, serial: `BankSound.h`, `BankTests.cpp`, the document): fixed targets, the level
  rule and the other gates over 64, the trims. (3) Independent review (**opus**): does each
  program do what its row says, measured with its own harness; can each test fail. (4) The
  orchestrator's gate. (5) The audition render; the owner. (6) Goldens, the gate again, CI.
- **After the drafting (2026-11-27; these win over the points above; all review):**
  - **H7 is judged as percussion.** Every key of H7 plays a drum, so the Split phrase and the
    eight-note chord would sum identical hits in phase and set the level by a situation nobody
    plays (the reason 8.21.2 gives for percussion). Each half is measured with the percussion
    phrase in its own key range and trimmed to the percussion target; the two-key headroom
    rule holds for two keys of one half and for one key of each half. H7's category stays
    Split in the file and the browser.
  - **The three fixed targets** are the figures `docs/bside-factory-sounds.md` gives for the
    first 16: the median phrase RMS of the sustained group, of the bass group, and the median
    phrase peak of the sustained group (the percussion target).
  - **Model A percussion: the envelope's DC (diagnosed 2026-11-27; a property, not a defect).**
    On Model A every voice adds a DC in proportion to its envelope (8.4.4), and the board's
    high-pass of about 1.2 Hz (8.15.7) answers each hit with an undershoot that lasts longer
    than the gap to the next hit. Hits 2 to 8 of the percussion phrase start on that
    undershoot and peak 1.1 to 1.4 dB below the first on the drafted drums (measured; 0.00 dB
    with the hits 1.5 s apart, with the board's filters off, or on Model B). Tonal notes do
    the same (2.5 dB on Init with Model A) and no gate compares them. Each piece is modelled
    on purpose; the behaviour with repeated gates has not been compared with the reference
    (not verified). Nothing in the engine changes, and the gate is not loosened or measured
    differently. **A Model A percussion program keeps the envelope's DC away from the board:**
    its oscillators go through the chip's filter in high-pass or band-pass (measured on F5:
    spread 0.00 dB at cutoff 100, peak 0.6 dB lower), or its envelope is short with sustain 0.
    The drafts stay on Model B for the bank; for the audition the seven programs whose row
    says Model A (F3, F4, F5, F6, F8, G1, and H7's halves) are also rendered on Model A under
    this rule, as pairs, and the owner chooses the model per program. The diagnostic test
    (`ModelAFirstHitTests.cpp`, hidden) stays as the record.
  - **Readings of rows.** D7 hops to the octave below the key (C8 hops above). C4, C8 and D1
    are Solo: their eight-note chords exceed the headroom otherwise. H3 plays the same pattern
    on every key (absolute pitches). The arpeggios use the parameter envelope, not a table
    envelope row, so their first step lasts one tick like the others.
  - **A program at the end of the trim range is raised in content,** as 8.21.2 says: no new
    program ships with `mix.level` above +5 dB (D2 and G6 are the cases today).
- **After the independent review (2026-11-27; these win over the points above; all review):**
  - **The in-time gate is measured on the phrase, always.** Onsets are read on the eight hits
    of the percussion phrase (0.25 s apart) for every drum. Where the previous hit still
    sounds above -33 dB of the next hit's peak at its note-on, the onset of hit h is read
    from a difference render: the phrase up to hit h minus the phrase up to hit h-1 (renders
    are deterministic, so the difference is hit h alone in the state the phrase left). A
    check on hits 1.0 s apart may be added; it replaces nothing. The integration's first
    form (hits 1.0 s apart instead of the phrase for nine drums) let a start 25 to 34 ms
    late pass on F8 and G1 (shown with restart policy Precondition) and is withdrawn.
  - **Noise drums differ from hit to hit: a property (this corrects 8.6.4's sentence on
    `phase`).** A repeated note re-uses its voice, and the noise register carries on from
    the previous hit: a restart lead of a few ticks latches the register and does not reset
    it (8.15.5). The peaks of B3, F4, F7 and G2 therefore differ by up to 2.4 dB between
    hits, depending on the spacing (measured, 0.125 to 0.7 s); only a voice taken fresh
    gives identical hits. The "peaks within 1 dB" gate holds on the contract's phrase and is
    not a statement about other spacings; the document says so with the figures. Whether
    Clean should also set the noise register to a fixed state at a note start is an owner
    question for the audition, and would be its own step (it moves B2, B3 and their golden).
  - **The reported tail leaves out a table's envelope release: a defect of 8.21.1's rule, its
    own step before the release.** `synthTailSeconds` is computed from the release
    parameters only; 12 new programs still sound (above -80 dB) 0.02 to 0.27 s after it,
    and A6 and A7 of the first 16 by 0.38 and 0.27 s. The bank's tail check (silence 0.75 s after the reported tail) stays as the
    guard in this step; the rule and a strict check ("below -80 dBFS when the reported tail
    ends") come with the fix.
  - **A test holds each of the 48 rows** (`tests/bside/review/Bank64ReviewTests.cpp`, the
    reviewer's harness: wave lanes, filters, models, from the registers per tick).
  - **The fixed targets are constants with three decimals,** and the assertion that ties
    them to the first 16 allows 0.05 dB, so another platform's floating point cannot fail it.
- **After the owner's audition (2026-11-28; owner decisions F9 to F12; these win over the
  points above):** all 48 programs are accepted as rendered; the kit balance is right, so
  every new program keeps offset 0; **all percussion programs stay on Model B** (the Model
  column of F3, F4, F5, F6, F8, G1 and H7 above reads B; the Model A variants are dropped);
  noise drums keep differing from hit to hit, and Clean is not changed. What remains of this
  section: the six goldens, the gate, one CI run, the merge.
- **Fixed today, open to a later engine step (none is part of this section):** a chord shape
  that follows the held keys, a kit of several drums in one program, a sync or ring source that
  follows a second key, and width or filter lanes that run on across notes. Programs marked
  Fixed may be replaced after such a step; the slots are filled now (owner decision F7).

### 8.23 The reported tail covers what sounds (contract, 2026-11-28; amends "Tail" of 8.21.1; owner decision F13)

Its own pull request, branch `bside/tail` (based on `bside/bank64`, merged after it).

- **The defect.** `synthTailSeconds` is 3 × the nominal time of the longest release
  parameter among the enabled oscillators. Fourteen factory programs still sound above
  -80 dBFS after the reported tail has ended (one key held 1 s, measured from the note-off,
  10 ms windows with their mean removed): A6 by 0.38 s; A7, E5, E6, E7, E8 and F1 by 0.27 s;
  C7 0.19 s; D2 0.14 s; C2 and D1 0.05 s; D3, D5 and H5 0.02 s. A host that trusts the tail
  cuts them off at the end of a render.
- **Diagnose first.** Not every case has a table envelope row (the arpeggios use the
  parameter envelope), so "table releases are not counted" is at most one cause. The step
  starts with a measurement that names the cause of each of the fourteen (candidates, none
  verified: a table `adsr` row's release; the wait until the table's `release:` section
  acts; the envelope's real time to -80 dB against 3 × the nominal time; the filter's
  ringing; the board's filters; the part's idle fade). The rule below is then completed in
  this section, in its own commit, before the code.
- **The rule (outcome).** For every factory program and for any program a user can build,
  the reported tail is not shorter than the time the part still sounds: after the last
  note-off, the output is below -80 dBFS (mean removed) from the moment the reported tail
  ends. It is an upper estimate from the parameters and the committed tables, not a
  measurement, and it must not grow needlessly: no factory program's reported tail exceeds
  its measured time to -80 dBFS by more than 1 s or by a factor of 2, whichever is larger
  (review).
- **After the diagnosis (2026-11-28; this completes the rule and wins over the points above;
  review).** Measured causes (hidden test `TailDiagnosisTests.cpp`):
  1. **No gate survives a note-off** (the engine computes the gate as "held and ..."), so a
     release section, a slow tick or a loop cannot hold or raise a gate after it.
  2. **The envelope's release from full level takes 756 rate periods** (the nominal time),
     plus up to one turn of the rate counter (32 768 cycles, 33 ms) at every change of
     rate. 3 × nominal covers that except for release 0.
  3. **A table `adsr` row's release can be longer than the parameter's** (C2, C7, D1, D2,
     D3, D5, H5), and a table can enable an oscillator whose parameter says Off.
  4. **After the envelopes reach 0 the voice still carries the DC the note left in the
     board's high-pass.** A voice whose wave lanes have ended goes idle and leaves by the
     500 ms rule; the 3 ms fade of the remaining DC is the last sound, about 0.5 s after
     the envelope ended (A6, A7, E5 to E8, F1, C7). **A voice whose wave lanes loop never
     goes idle before the 30 s rule:** it holds its voice long after it is silent, and its
     DC keeps moving for up to 0.81 s.
  - **The idle rule changes (the one audio-thread change of this step; it amends 8.21.1's
    idle rule).** Once a voice's note is off, the voice is idle when its envelopes are at 0
    **and** either its wave lanes have ended or 0.3 s have passed since the note-off. By
    point 1 no lane can sound again, so a lane is not waited for without limit; this frees
    the voices that looping tables held for up to 30 s. It is reviewed with the skill
    `realtime-review`.
    **Why the lanes are still given 0.3 s (found while building it, 2026-11-28).** The
    first form ("whether or not its wave lanes have ended") stopped F4's wave lanes before
    their last pitch writes and moved its restart writes, so the noise register each hit
    starts from changed and F4's peak spread went from 0.68 to 1.31 dB: an accepted sound
    moved and the in-time gate failed. A lane's writes after the envelope has ended are
    silent in themselves but are part of the state the next note starts from. **0.3 s is a
    chosen bound, not a cover** (corrected after measuring, 2026-11-28): the lanes of B1
    run up to 2.6 s after a note-off (a row that holds one pitch for 255 ticks), and those
    of G8 and H4 up to 0.42 s and 0.32 s after a very short note; every other factory
    table's lanes end within 0.28 s (G2; F4 and E1 0.26 s). The bound cuts B1's holding row
    and the last silent steps of G8 and H4 on very short notes, and any user table whose
    lanes run longer. With it the 14 drums' onsets and peaks on the phrase and all twelve
    goldens are unchanged (measured). What it can move is the state a later note starts
    from when it comes more than 0.3 s after the note-off on a table that was cut: the
    step measures B1 at hit spacings from 0.5 to 3 s on the old and the new engine and
    reports the figures; the document states them.
  - **The rule.** `tail = max(E, 0.3 s) + 0.516 s`, E's maximum taken over the parts that can sound (both
    parts outside Whole) and their oscillators that can sound (the parameter's waveform is
    not Off, or the oscillator's wave lane writes a waveform):
    `E = (756 × (P[R] + 1) + 32 768 × (1 + A)) / clock`, where R is the largest of the
    release parameter and every `adsr` release in that oscillator's wave lane, P the chip's
    rate periods, A the number of `adsr` writes that can run after the note-off, and clock
    the chip clock in Hz. If a lane can write two different rates in a loop after the
    note-off, E is `756 × (P[R] + 1 + 32 768) / clock` (about 26 s; no proof of a smaller
    bound exists and no factory table does this). 0.516 s is the leave: the 500 ms rule,
    the 3 ms fade, one control interval, the latency and one 10 ms measuring window.
    The shell's cap applies as before.
  - **Per table, computed once.** A function in `source/bside/program/` (no JUCE, no
    allocation, bounded work with cycle detection; tested in `bside_unit`) gives, per wave
    lane: the largest `adsr` release, the `adsr` writes after the note-off, "rates recur",
    and "writes a waveform". It runs where a table is prepared (off the audio thread) and
    is published with the table as one atomic word per part. `synthTailSeconds()` reads
    the parameter atomics and those two words.
  - **Accepted sounds do not move, or the step stops.** Voices become free sooner, so the
    voice a later note lands on can change. All twelve goldens must pass unchanged, and no
    program file changes; the level rule, the in-time gate and the reviewer's row tests
    pass as they are. If one of them fails, nothing is regenerated or retrimmed: the
    failure is reported to the orchestrator with figures.
  - **Not covered, stated in the document:** a table replaced while notes sound (the old
    voices keep the old table; the tail follows the new one); a switch to Whole while the
    Upper part still sounds.
- **After the independent review (2026-11-28; these win over the points above; review).**
  The review reproduced four ways in which the tail was still shorter than what sounds:
  1. **Repeat counters are carried into the release section.** A note-off jumps to the
     release row and keeps the lane's repeat counters, so the rows reachable after a
     note-off depend on where the note-off came. The per-table analysis covers every
     repeat-counter state a lane can be in at a note-off (exactly, if that is bounded and
     cheap; otherwise by treating the lane as "rates recur" whenever a repeat row is
     reachable from the release label). Shown wrong by a fuzz against the real engine
     (686 of 12 306 tables) and a table that reported 2.08 s and sounded 30 s.
  2. **An oscillator counts when its wave lane has rows,** as in the engine's own "active"
     rule: a lane can raise a gate without writing a waveform, and the envelope then
     moves the held output (reported 0.82 s, sounded 3.0 s).
  3. **"Rates recur" reports the shell's cap.** The formula given above for that case is
     withdrawn: a loop that writes two release rates at certain tick periods keeps the
     rate counter from ever matching, so the envelope stalls until the 30 s rule (measured:
     more than 60 s at chip level, 30.5 s through the processor). For such a table the
     synth's tail is the 30 s rule plus E at the largest release, and the shell caps it.
  4. **`firstwave` tables:** row 0 runs at tick 1, so its writes can come after the
     note-off of a very short note; the analysis counts the first tick's burst.
  5. **A count above 255 is "rates recur"** (second review). The analysis stores at most
     255 changes of rate per lane; a finite table with more (nested repeats: 51 712 in the
     reviewer's case) was reported as 255 and sounded 30 s against 10.5 s reported. A lane
     whose count exceeds what the word can hold is treated as "rates recur".
  - **Tests that could not fail are replaced or completed:** processor-level tests for
    each of the four cases and for the recurring branch; the 30 s backstop (an envelope
    still above 0 at 30 s) has its own test again; `TableTailTests` covers carried
    counters and `firstwave`; the reviewer's fuzz against the real engine becomes a
    `[slow]` test with a fixed seed (the analysis is never below the engine's count). The
    bank's tail check keeps **both** forms: the absolute peak of the last 100 ms below
    -80 dBFS (as before this step) and the mean-removed check from the end of the tail.
  - **What moved, accepted (the owner is told).** 58 of the 64 programs render bit-identical
    to before. On B1, C2, C3, C6, C8 and D7 (the tables the 0.3 s bound cuts) later notes
    land on voices that became free earlier and start from another state: per-note RMS
    within 0.3 dB, per-note peaks within 1.1 dB, the same registers and timbre; C3 already
    on its category phrase (notes 6 to 8). A 16-note chord replayed after 0.4 s no longer
    has to steal 16 voices. The document lists all six with the figures.
- **Constraints.** `synthTailSeconds()` stays callable from any thread and `noexcept`,
  reads atomics only, never allocates, locks or walks a table. Apart from the idle rule
  above, nothing on the audio thread changes. No parameter, no state change; the shell's
  cap and the effects' tails are untouched; Vintage is untouched.
- **Gates.** A strict tail test over all 64 programs replaces the "silence 0.75 s after the
  tail" check of the bank test: below -80 dBFS (mean removed) from the end of the reported
  tail, for the category phrase and for one key held 1 s; and the upper bound above. A test
  with user-built tables (a long table release, a looping table, a release section, each
  with short release parameters) holds the rule outside the bank. Each test is shown to
  fail on the code as it is today. C5 and D6 keep their shortened releases (the bank is
  accepted). pluginval and the validator still pass (they read the tail);
  `scripts/preflight.sh` in full; one CI run.
- **Routing.** Diagnosis and fix: **opus** (`source/bside/PluginProcessor.*` is a serial
  file). Independent review: **opus**, with the skill `realtime-review` for the claim that
  the audio thread is untouched.

## 9. M7 — custom editor

The custom editor of Exitium Vintage Synth, replacing the preset bar + generic editor. Built on a
component library that the second instrument (section 8, S6) reuses.

| Input | Where |
|---|---|
| Owner decisions (tabbed workspace, sliders not knobs, graphs, part tint, hover help, live automation, own layout) | `docs/decisions.md`, "M7 UI direction" (2026-11-12 and 2026-11-14) |
| Approved wireframes, round 3: **the direction, not a pixel specification** (their overlaps, percent captions and side notes are not requirements) | `docs/ui/wireframes/*.png` |
| Help texts: single source, one per parameter | `docs/ui/help-texts.md` |
| Judgement calls of this contract, marked (review) | `docs/decisions.md`, "M7 editor contract" |

Items marked **(Un)** depend on an open owner question (9.8); until it is answered, build the
recommended option.

| Term | Meaning |
|---|---|
| edited part | Lower or Upper: what the part pages edit (UI state, not a parameter) |
| part page | Sound, Envelopes, LFO: shows `<p>.*` parameters of the edited part (`<p>` = `lower` or `upper`) |
| global page | Play, Arp + Seq, Effects, Browser: shows global parameters and both parts side by side |
| primary control | the one control that places a parameter (9.3.10 counts these) |
| secondary binding | a graph handle or shortcut that writes a parameter whose primary control is on the same page or frame |
| tick | one pass of the parameter mirror (9.1.5), at most 60 per second |

### 9.1 Architecture

#### 9.1.1 Files
```
source/common/ui/            vs::ui, JUCE (juce_gui_basics only); shared with B-Side; includes nothing from an instrument
  Theme.*                    tokens (9.2.3), fonts, LookAndFeel
  ParamMirror.*, ParamHandle.h   automation-follow and gestures (9.1.5)
  models/                    JUCE-free interaction logic of every control and graph (value <-> position, drag, wheel, keys)
  controls/                  Slider, SegmentedSwitch, Toggle, StepTypeToggle, ValueEntry
  graphs/                    GraphView (base), ResponseCurveView, EnvelopeView, LfoView, PianoRollView, ScopeView
  KeyboardStrip.*, StepGrid.*
  frame/                     EditorFrame, TopBar, PartSwitch, PageRail, HelpLine, HelpBubble, OutputMeter, OutputPopover
  HelpTexts.*, ControlRegistry.*
source/common/engine/UiFeed.h      JUCE-free: audio thread -> editor data (9.1.4)
source/common/shell/EditorState.h  JUCE-free: non-parameter UI state saved with the session (9.1.3)
source/common/presets/PresetActions.*  the file dialogs and save/load flows, moved out of PresetBar (PresetBar keeps using them)
source/vintage/ui/           VintageEditor (createEditor), one file per page, page registry, display models
source/vintage/dsp/FilterResponse.h   JUCE-free small-signal response of the voice filter (9.4)
```
- New `.cpp` files: `common/ui` → `VS_COMMON_SOURCES`, `vintage/ui` → `VS_VINTAGE_SOURCES`.
- Binary data target `VintageUiData`: `docs/ui/help-texts.md` and the font files (U2).
- `shell::InstrumentEditor` (S1a: preset bar + generic editor) stays as the fallback B-Side uses
  until S6. Vintage's `createEditor` returns `ui::VintageEditor`.
- Docs check (S1b extends it): `common/ui/models`, `UiFeed.h`, `EditorState.h` include no JUCE header.

#### 9.1.2 Editor ↔ processor boundary
| Data | Path | Thread |
|---|---|---|
| Parameter values (read) | `ParamMirror` polls `RangedAudioParameter::getValue()` of every parameter (9.1.5) | message |
| Parameter values (write) | `ParamHandle`: `beginChangeGesture` → `setValueNotifyingHost` … → `endChangeGesture` | message |
| Display text, parsing, default | the parameter's own `getCurrentValueAsText`, `getText`, `getValueForText`, `getDefaultValue`, `getLabel` (`ParamFactory.cpp` text functions): **never a second mapping** | message |
| Programs, banks, tones, files | `PresetManager` + `PresetActions`; change notifications through `PresetManager::changes()` | message |
| UI state (page, edited part, …) | `EditorState` owned by the processor (9.1.3) | message (editor), any (state save/restore) |
| Meters, held/sounding keys, sequencer step, host tempo | `UiFeed` owned by the processor (9.1.4) | audio writes, message reads |
| Host context menu of a parameter | `getHostContext()->getContextMenuForParameter` (where the host provides one) | message |

Rules:
1. The editor registers **no** parameter, APVTS or processor listeners. (Listener callbacks run on
   whatever thread changes a parameter, often the audio thread; polling keeps the audio thread free
   of editor work.)
2. The editor never calls the processor's test hooks or "read between blocks" accessors
   (`getLowerPart`, `getBlockParams`, `getLimiter`, `getArpSeq`, …) and never touches an engine object.
3. The processor never calls the editor. Nothing the audio thread does depends on whether an
   editor exists.
4. The editor takes no lock the audio thread takes (the audio thread takes none). It may take
   `PresetManager`'s locks through its public API, as the preset bar does.
5. Everything the editor owns stops in its destructor before members are destroyed: vblank/timer,
   open gestures (ended), file choosers (SafePointer pattern of `PresetBar`), popovers.

#### 9.1.3 Non-parameter UI state (`shell::EditorState`)
"Panel Mode is UI state" generalised: what the editor shows is saved with the session, is not a
parameter, not automatable, not part of a program, tone or bank, and never marks the program modified.

```cpp
namespace vs::shell
{
struct EditorState // all members std::atomic, relaxed; any thread
{
    std::atomic<int> page { 0 };        // index into the instrument's page list (Vintage: 0 Sound … 6 Browser)
    std::atomic<int> part { 0 };        // edited part: 0 Lower, 1 Upper
    std::atomic<int> arpView { 0 };     // view shown while arp.mode is Off: 0 Arpeggiator, 1 Sequencer
    std::atomic<int> sizePercent { 0 }; // 75 … 200; 0 = not chosen yet (fit to screen, 9.2.4)
    std::atomic<float> fxLastLevel[2] { 0.35f, 0.35f }; // delay, reverb level restored by the power switch (9.3.6)
};
}
```
- Saved by `getStateInformation` as a child `<UiState page="sound" part="lower" arpView="arp"
  size="100" delayLast="0.35" reverbLast="0.35"/>` of the state tree (page and view by name, so
  reordering pages never breaks a session). Read by `setStateInformation` into the atomics; an
  unknown or invalid attribute takes its default; a missing child (any session before M7) means all
  defaults. `stateVersion` stays 1 (pre-release). The editor reads `EditorState` when it opens and
  writes it on every change.
- Not saved: the browser's selection and search text, popover open/closed, scroll positions.
- This is the only change to the saved state in M7. S1a's identical-state proof (8.2.4 item 3) is
  S1a's; M7a lists the added child and adds a test that the Wave 4 fixture loads with defaults.

#### 9.1.4 Audio → editor feed (`UiFeed`)
```cpp
namespace vs
{
/** Written by the audio thread once per host block, read by the editor. Owned by the processor
    (lives as long as it). Every member is lock-free (static_asserted). Relaxed order except the
    held-order seqlock. JUCE-free: source/common/engine/UiFeed.h */
struct UiFeed
{
    // Output after the limiter and clamp, peak |x| per channel since the editor last took it.
    std::atomic<float> peak[2] { 0.0f, 0.0f };
    // Smallest limiter gain since the editor last took it (1 = no reduction).
    std::atomic<float> limiterGainMin { 1.0f };
    std::atomic<std::uint32_t> blockCount { 0 };   // +1 per processed block (bypassed blocks too)
    std::atomic<float> internalRate { 96000.0f };  // real-time voice rate (host rate x real-time os factor); set in prepareToPlay
    std::atomic<float> hostBpm { 120.0f };         // tempo the arp/seq used in the last block
    std::atomic<bool> hostPlaying { false };

    struct Part
    {
        std::atomic<std::uint64_t> held[2] { 0, 0 };     // keys the player holds that route to this part (bit n%64 of word n/64)
        std::atomic<std::uint64_t> sounding[2] { 0, 0 }; // notes of this part's sounding voices (after the arp/seq)
        std::atomic<std::int32_t> seqStep { -1 };        // 0..15: step that fired last while mode is Sequencer; -1 otherwise
        std::atomic<std::uint32_t> stepCount { 0 };      // steps fired by this part's arp/seq since reset
        // Held-key order for the arpeggiator preview (seqlock; up to 16 keys in press order).
        std::atomic<std::uint32_t> orderSeq { 0 };       // odd while being written
        std::atomic<std::uint64_t> order[2] { ~0ull, ~0ull }; // byte i = i-th key in press order, 0xFF = none
        std::atomic<float> liveCutoffLog2 { NAN };       // (U4 only) newest sounding voice's cutoff, log2 Hz
    } part[2];
};
}
```
| Item | Writer (audio thread, end of `processBlock` / `processBlockBypassed`) | Reader (editor) |
|---|---|---|
| `peak[c]` | block peak `p`; `if (p > peak.load()) peak.store (p)` | `exchange (0)` at most 30 times per second; a lost update can only hide a peak not larger than one already shown |
| `limiterGainMin` | block minimum `g`; `if (g < cur) store (g)` | `exchange (1)` |
| `held`, `sounding` | built from the router's key owners and the part's voices (128 + 16 checks per part), two relaxed stores per mask | relaxed loads; a mask may mix two blocks (display only) |
| `seqStep`, `stepCount` | from `ArpSeq` accessors (below) | relaxed |
| `order` | only when the held order changed: `orderSeq` +1 (odd), release fence, store words, `orderSeq` +1 (even, release) | acquire `s1`; if odd retry; load words; acquire fence; `s2`; use if `s1 == s2`, else retry up to 3 times, then keep the previous order |
| `internalRate` | `prepareToPlay` | relaxed |

- Write cost: about 30 atomic operations and 300 simple checks per block, no allocation, no
  system call. `voice_bench`/`fx_bench` within ±1 %; render regression and every audio test unchanged
  (the feed is write-only for the engine).
- Placement: M7a adds "9. publish the UI feed (reads only)" after step 8 of 8.2.3, in its own
  contract commit once S1a has merged (8.2 is S1a's contract while S1a runs). In the bypassed path
  peaks are 0 and `seqStep` −1.
- Additive JUCE-free accessors in `common/seq/ArpSeq.h` (M7d): `int lastSeqStep() const noexcept`
  (index of the Sequencer step that fired last, −1 when not in Sequencer mode or nothing fired since a
  restart) and `const KeyState& keys() const noexcept`. No behaviour change.
- `liveCutoffLog2` exists only if the owner chooses live markers (U4): each voice keeps the last
  sample's `log2Fc` (one store per sub-block, outside the per-sample loop; benchmark it, see
  engineering notes M6b).

#### 9.1.5 The live-automation rule
**Every slider, switch, graph handle and derived picture shows the parameter's current value within
one tick, whatever changed it, and is drawn from that same value.**

| Change source | Path to the screen |
|---|---|
| Host automation, host MIDI-learn, host-side parameter edits | parameter atomic → mirror tick |
| MIDI Program Change, host program list, preset bar/browser, Init, tone loads | `PresetManager` writes with `setValueNotifyingHost` on the message thread → mirror tick; name and modified dot via `changes()` and the existing 30 ms poll |
| Session restore (`setStateInformation`, any thread) | parameter atomics → mirror tick; `EditorState` re-read on `PresetManager::sessionRestored` |
| This editor (another control of the same parameter) | the writing control updates at once; every other binding at the next tick |

`ParamMirror` (one per editor):
- One entry per host parameter of the instrument (172), built once: parameter pointer, last value,
  gesture depth, time of the last external change, and a fixed list of subscribers (the components
  bound to it; registered at construction, never during a tick).
- `tick()`: for each entry load `getValue()` (normalised); if it differs bitwise from the last value,
  store it and notify the subscribers, which update their prepared drawing data and call `repaint()`.
  A burst of changes between two ticks is coalesced into one notification with the latest value;
  every subscriber of a program change is notified within the same tick, so JUCE paints the result
  as one frame.
- Driven by a `juce::VBlankAttachment` on the editor, at most one tick per 15 ms (≤ 66 Hz). If no
  vblank arrived for 100 ms while the editor is showing, a 30 Hz `juce::Timer` drives it instead
  (hosts and window systems that throttle vblank). Hidden or minimised: no ticks, nothing runs.
- Tests call `tick()` directly; nothing else is needed to bring the screen up to date.
- Cost: ≤ 50 µs per tick with all 172 parameters changed (measured in the UI bench).

Gestures (`ParamHandle`; hosts record automation only between begin and end):
| Interaction | Begin | Values | End |
|---|---|---|---|
| Drag (slider, handle, step bar) | mouse-down | each drag move | mouse-up |
| Click on a segment, toggle, track position | mouse-down | once | mouse-up |
| Double-click / menu "Reset to default" | before | default value | after |
| Typed value | on Enter | parsed value (`getValueForText`; unreadable text changes nothing) | after |
| Wheel, arrow keys | first notch / key | per notch / key | 300 ms after the last one |
| Multi-parameter drag (cutoff + resonance, painting steps) | each parameter when first touched | per move | all at mouse-up |

- Never a value without a gesture; never two begins without an end (depth counter, asserted); the
  editor's destructor ends any open gesture.
- **User drags while the host plays automation of the same parameter:** during the gesture the
  control shows the user's value. If the parameter takes another value (a host in Read mode keeps
  writing), the control shows the external-change marker. At mouse-up nothing is written; the next
  tick shows whatever value the parameter then has. (Hosts in Touch/Latch mode stop reading during
  the gesture; that is the host's job.)
- **External-change marker** (the wireframes' "automated" badge): VST3 does not tell a plugin which
  parameters have automation, so the marker means "changed by something other than this editor in
  the last 1.5 s" (host automation, MIDI control). A tick in which more than 8 parameters change
  (program load, session restore, Init) sets no markers. Shown as a ring on the thumb or handle and
  a small "AUTO" badge, fading out over 0.5 s.

#### 9.1.6 Threading summary
| Thread | Allowed in M7 code |
|---|---|
| audio | writing `UiFeed` (9.1.4) only. Nothing else in M7 runs on it. |
| message | everything in the editor: mirror ticks, gestures, painting, previews (9.4), `PresetManager` calls, file dialogs (async) |
| any (host) | `get/setStateInformation` touching `EditorState` atomics |
| other threads | none: the editor starts no threads |

### 9.2 Component library (`source/common/ui`)

#### 9.2.1 Interaction rules shared by every control
| Rule | Specification |
|---|---|
| Logic in models | every control's value ↔ position, drag, wheel, key and hit-test logic is a JUCE-free model class (`models/`); the component forwards events and paints. Tests drive the models (no display, no mouse) |
| Value text | `param.getCurrentValueAsText()`, then `" " + getLabel()` if the label is not empty. Panel parameters therefore show 0.0–10.0 (the wireframes' percent captions are illustrations) |
| Drag | relative; full track length = full range. Fine: Shift, or Cmd (macOS) / Ctrl (Windows, Linux): ×0.1. Click on the track jumps there |
| Wheel | over the control only (never scrolls a page): 1 % of the range per notch, 0.1 % fine; discrete parameters one step per notch |
| Double-click | reset to `getDefaultValue()` (also context menu "Reset to default") |
| Typed entry | click on the value text, or Enter when focused: a text field; Enter applies through `getValueForText`, Esc cancels |
| Context menu (right-click / Ctrl-click) | the host's menu for the parameter where provided, plus "Reset to default" and "Type a value…" |
| Keys (focused) | arrows ±1 % (fine ±0.1 %) or ±1 step; Page Up/Down ±10 %; Home/End min/max; Delete/Backspace default; Enter typed entry |
| Inactive | (9.3.9) dimmed (`text.disabled`, track at 40 %), still editable; accessibility description ends "(no effect in this mode)" |
| Hover | after 600 ms a help bubble (9.2.2); the help line updates at once on hover and focus |
| External change | marker of 9.1.5 |

#### 9.2.2 Components
| Component | Binds | Behaviour | Accessibility (`juce::AccessibilityHandler`) |
|---|---|---|---|
| `Slider` (horizontal, vertical; unipolar or bipolar from centre) | 1 float or integer parameter | label, value text, track and thumb in the part accent; bipolar for pan, balance, fine tune | role slider; name = label; value interface reads/sets text through the parameter |
| `SegmentedSwitch` | 1 choice or stepped integer (≤ 16 steps) | one segment per value; captions = choice labels unless the page lists aliases (alias count must equal the choice count; test); optional icons (arp pattern cards); arrow keys | role group of radio buttons, each with the full choice text |
| `Toggle` | 1 Off/On choice | latching button | role toggle button |
| `StepTypeToggle` | 1 Note/Rest/Tie choice | two latching buttons R and T; pressing the lit one returns to Note | two toggle buttons "Rest", "Tie" |
| `GraphView` (base) | handles with an x and/or y parameter each | axes, cached background grid (per size and scale), handles with 10 px hit radius, hover, drag with the fine modifier, double-click resets the handle's parameters, Tab moves focus between handles, arrows move them | role group; each handle its own child handler, role slider, named ("Filter cutoff") |
| `ResponseCurveView` | via page | log-frequency axis 20 Hz–20 kHz, dB axis −48…+24 dB; curve from a magnitude function (9.4) | — |
| `EnvelopeView` | via page | ADSR with handles (9.3.2) | — |
| `LfoView` | via page | waveform on a time axis, delay and cycle handles (9.3.3) | — |
| `PianoRollView` | display only | note bars over beats (9.3.5) | role image with a text summary ("C4 E4 G4 C5, 16 steps") |
| `ScopeView` | display only | one or two cycles of a waveform (9.4) | role image, text = waveform name |
| `KeyboardStrip` | `key.split_point` handle | keys coloured by owning part, split marker, held/sounding dots from the feed | split marker = slider with the note name as value |
| `StepGrid` | 16 × 3 step parameters + `seq.length` | pitch bars, velocity bars, R/T toggles, length flag, playing-step highlight (9.3.5) | each bar a slider ("Step 6 pitch"), toggles as above |
| `PageRail` | `EditorState::page` | icon + text buttons, current page lit | role radio group; Ctrl/Cmd+1…7 select pages |
| `PartSwitch` | `EditorState::part` | LOWER / UPPER segments, "Editing: LOWER" text beside it | radio group; name "Edited part" |
| `TopBar` | `master.volume` | part switch (part pages) or "Showing: whole instrument" (global pages), preset `<` name `>` with modified dot, Save, output meter, Master slider, LIMIT chip | — |
| `OutputMeter` | feed | two peak bars, −48…0 dBFS, peak hold 1 s, fall 20 dB/s, red above −0.1 dBFS | role progress bar, value "−12 dB" |
| `OutputPopover` | `master.limiter`, `master.limiter.ceiling` | opened by the LIMIT chip or the chevron; Off/On switch, ceiling slider, reduction meter 0–12 dB (feed); closes on Esc or click outside | role dialog |
| `HelpLine` | help texts | bottom row: "Label: text" of the hovered or focused control, else the page's one-line hint | live region (announced on focus change) |
| `HelpBubble` | help texts | after 600 ms hover, beside the control, max 320 px wide; hidden while dragging | not focusable; same text is the control's accessibility description |

#### 9.2.3 Theme tokens (dark; U3)
| Token | Value | Use | Contrast (WCAG 2) |
|---|---|---|---|
| `bg.window` | `#16181C` | window, rail | — |
| `bg.panel` | `#23262C` | panels | — |
| `bg.track` | `#3A3F48` | slider tracks, empty segments | — |
| `tint.lower` / `tint.upper` | `#3A3024` / `#1F3438` | panel headers and frame line of a part page | text on them 10.7 / 10.9 |
| `text.primary` | `#E8EAED` | labels, values | 12.6 on panel, 14.8 on window |
| `text.secondary` | `#A9AFB8` | captions, axis labels | 6.9 on panel |
| `text.disabled` | `#737985` | inactive (exempt from 4.5:1) | 3.5 on panel |
| `accent.lower` | `#F2A23A` (orange) | Lower: thumbs, fills, selected segments | 7.2 on panel, 5.0 on track |
| `accent.upper` | `#3FB8C9` (teal) | Upper | 6.4 on panel, 4.5 on track |
| `accent.global` | `#C9D1DB` | global pages' selections | 9.8 on panel |
| `text.onAccent` | `#16181C` | text on a lit segment | 8.5 / 7.5 / 11.5 on the three accents |
| `focus` | `#FFFFFF` 2 px ring + 1 px `bg.window` outer ring | keyboard focus | 15.2 on panel |
| `warn` | `#FF6B57` | clip mark, errors | 5.4 on panel |
| `cat.0` … `cat.11` | a 12-colour categorical set (M7f picks it; each ≥ 3:1 on `bg.panel`) | program categories | — |

- **Part identity never rests on colour alone:** the words "Editing: LOWER/UPPER", the lit
  segment text, the panel header text "LOWER PART"/"UPPER PART" on Play, and the part name in every
  accessibility name. Orange and teal stay distinct (yellow vs blue) for red-green colour vision
  deficiencies but have almost the same lightness (simulated contrast 1.1–1.3), so no information
  depends on telling them apart in greyscale. Categories likewise show their name (filter chips,
  detail panel, accessibility).
- Typography (logical px): 11 axis and small captions; 13 labels and values (tabular figures);
  15 panel headers (caps, letter spacing 0.04 em); 18 "Editing: …"; 22 the Arp + Seq mode switch.
  Minimum 11 at 100 % (never below 8.25 px at 75 %). Font: U2.
- Spacing: 4 px base grid; gutters 12, panel padding 12, control row height 32, segment height 28,
  slider track 6, thumb 14 × 20, panel corner radius 6.

#### 9.2.4 Size and scaling
| Item | Rule |
|---|---|
| Design size | 1360 × 784 logical px at 100 %: top bar 48, help line 24, page rail 112, content area 1248 × 712 |
| Resizing (U1) | fixed aspect ratio; 75–200 % (1020 × 588 … 2720 × 1568); corner resizer plus a "Size" menu (75, 90, 100, 125, 150, 175, 200 %); the size is UI state (9.1.3) |
| First open | the saved size; else 100 % if it fits in 90 % of the display's user area, else the largest menu size that fits |
| Layout | computed from the grid only, never from measured text (labels are truncated with an ellipsis), so it is identical on every platform and testable (9.6) |
| Drawing | vector only; no bitmaps except background grids cached per size and scale; no OpenGL |
| HiDPI | macOS: backing scale is automatic. Windows and Linux: the host's VST3 content scale (`setScaleFactor`) multiplies our size; per-monitor DPI changes repaint at the new scale |
| Host refuses a size | accept the size the host sets (`checkSizeConstraint` keeps the aspect); the Size menu is the dependable path in hosts without resizable plugin windows |
| Linux / X11 | DPI from the host's scale or `Xft.dpi`, often absent: default 100 %, the Size menu fixes it; resizing through the embedding varies by host; tests run under xvfb; Wayland-only sessions run the host under XWayland |

#### 9.2.5 Keyboard focus and accessibility
- Tab order: page rail → top bar (part switch, preset, Save, output, Master) → page content in
  reading order (panel by panel, left to right, top to bottom; inside a graph its handles) →
  output popover when open. Shift+Tab reverses. Esc closes a popover or text field.
- Every control has an accessibility handler with role, name ("Lower VCF cutoff" style: part + label),
  value text from the parameter and description = its help text. Page changes announce the page name.
- The whole editor is usable with keyboard alone (9.6 manual check with the platform screen reader).
- **The space bar belongs to the host (T-28, 2026-12-30; both editors).** A host starts and stops
  its transport with it. It types a space while a text field has the keyboard focus (the Save
  window's name field, the Browser's search, a typed value, B-Side's table text). Otherwise a
  user who has only used the mouse or a touch never reaches a state in which the editor uses a
  space key press: no component consumes it, no parameter and nothing visible changes. So a
  press on a control that uses the space bar gives that control no keyboard focus (the focus
  goes to the editor, the output popover or the Save window around it, so an open text field
  still ends and Esc still closes what is open), and where the focus moves by itself (a page or
  part change, something closing or hiding, a window opened by a press, the plugin window
  getting the system's focus back) it does not land on such a control. A control that a
  keyboard user reached with Tab is activated by space, as before; a window opened from the
  keyboard focuses its first control, as before. Esc closes the Save window whenever it is
  open and the plugin window has the system's focus. Tested through the real editors with
  JUCE's own focus, mouse and key code (`tests/ui/SpaceBarTests.cpp`,
  `tests/bside/ui/SpaceBarTests.cpp`). Not in this rule: an open popup menu, which chooses its
  highlighted item with space.

### 9.3 Pages
Columns: **ID** (`<p>` = edited part), **Control** (9.2.2), **Captions** (only where they differ
from the choice labels), **Graph** (secondary bindings). All value text from the parameter (9.2.1).

#### 9.3.1 Sound (part page; 15 per part)
| Panel | Label | ID | Control | Captions / notes |
|---|---|---|---|---|
| Oscillator 1 | Octave (feet) | `<p>.vco1.range` | segmented | |
| | Waveform | `<p>.vco1.waveform` | segmented | scope above (9.4) |
| Link | Sync | `<p>.vco2.sync` | toggle | label "Sync", arrow text "2 → 1" (oscillator 2 restarts oscillator 1) |
| | Cross mod | `<p>.vco1.cross_mod` | vertical slider | "2 → 1" |
| Oscillator 2 | Octave (feet) | `<p>.vco2.range` | segmented | |
| | Pitch mode | `<p>.vco2.mode` | segmented | "Normal", "Low freq" |
| | Fine tune | `<p>.vco2.fine_tune` | bipolar slider | |
| | Waveform | `<p>.vco2.waveform` | segmented | scope above |
| Mix | Osc 1 ↔ Osc 2 | `<p>.mixer.source_mix` | slider | |
| High-pass + filter | Steepness | `<p>.vcf.slope` | segmented | |
| | Cutoff | `<p>.vcf.cutoff` | slider | graph handle A x |
| | Resonance | `<p>.vcf.resonance` | slider | graph handle A y |
| | High-pass | `<p>.hpf.cutoff` | slider | graph handle B x |
| | Key follow | `<p>.vcf.key_follow` | slider | |
| Amp | Level | `<p>.vca.level` | vertical slider | beside it a static signal-path list; its "Effects" item opens the Effects page |

Filter graph (`ResponseCurveView`): curve = `FilterResponse` (9.4) of the current values at middle C
without modulation; a dashed grey curve shows the other slope.
| Handle | Drag x | Drag y | Notes |
|---|---|---|---|
| A (on the curve at the cutoff) | `vcf.cutoff` = `map::cutoffFromHz (hzAtX)` | `vcf.resonance`: up = more, 200 px = full range | fine modifier on both |
| B (high-pass corner) | `hpf.cutoff` = `map::hpfFromHz (hzAtX)`, clamped 5 Hz–2.56 kHz | — | |

#### 9.3.2 Envelopes (part page; 16 per part)
Envelope 1 panel title is derived: "Envelope 1 (filter, pitch)" when `vcf.env_source` = ENV-1, else
"Envelope 1 (pitch)". Envelope 2: "Envelope 2 (loudness, filter)" or "Envelope 2 (loudness)".
| Panel | Label | ID | Control | Captions / graph |
|---|---|---|---|---|
| Envelope 1 | Attack, Decay, Sustain, Release | `<p>.env1.attack` `.decay` `.sustain` `.release` | 4 sliders | handles below |
| | Key follow | `<p>.env1.key_follow` | toggle | |
| | Direction | `<p>.env1.polarity` | segmented | "Normal", "Inverted"; when Inverted a mirrored ghost of the shape is drawn under the axis |
| What the envelopes do | Opens the filter by | `<p>.vcf.env_mod` | slider | |
| | Filter is moved by | `<p>.vcf.env_source` | segmented | "Envelope 1", "Envelope 2" |
| | Bends the pitch by | `<p>.vcomod.env_mod` | slider | note "Envelope 1 · oscillators: see LFO page, Pitch goes to" |
| | Playing softer closes the filter by | `<p>.vel.vcf` | slider | |
| Envelope 2 | Attack, Decay, Sustain, Release | `<p>.env2.attack` `.decay` `.sustain` `.release` | 4 sliders | handles below |
| | Key follow | `<p>.env2.key_follow` | toggle | |
| | Playing softer makes it quieter by | `<p>.vel.vca` | slider | |

(The code drives the pitch with Envelope 1 only, through its polarity; the filter with ENV-1 incl.
polarity or ENV-2; the VCA always with ENV-2. The wireframe's "Envelope 1 opens the filter" title
was only true for `env_source` = ENV-1, hence the derived titles.)

`EnvelopeView` per envelope; the x axis is the sliders' own scale (logarithmic time), not seconds:
slot width `S = 0.8 W / 3`; attack, decay, release each span `S × (0.1 + 0.9 v)` (`v` = normalised
parameter); the sustain plateau is fixed at `0.2 W`; y is level 0…1 (linear, as `sustain`).
| Handle | Drag x | Drag y |
|---|---|---|
| Peak (end of attack) | `envN.attack`: `v = ((x − x0) / S − 0.1) / 0.9` | — |
| Sustain start (end of decay) | `envN.decay` (x relative to the peak) | `envN.sustain` |
| Sustain end | — | `envN.sustain` |
| Release end | `envN.release` (x relative to the plateau end) | — |
Time labels under the handles are the parameters' text.

#### 9.3.3 LFO (part page; 9 per part)
| Panel | Label | ID | Control | Captions / graph |
|---|---|---|---|---|
| LFO | Waveform | `<p>.lfo.waveform` | segmented | |
| | Rate | `<p>.lfo.rate` | slider | cycle handle x |
| | Delay until full strength | `<p>.lfo.delay` | slider | delay handle x |
| The pitch (vibrato) | Amount | `<p>.vcomod.lfo_mod` | slider | |
| | Pitch goes to | `<p>.vcomod.target` | segmented | "Osc 1", "Both", "Osc 2"; note "also for the Envelope 1 pitch amount" |
| The pulse width | Amount | `<p>.vcomod.pwm` | slider | |
| | Driven by | `<p>.vcomod.pwm_source` | segmented | "LFO", "Manual", "Env 1" |
| The filter (wah) | Amount | `<p>.vcf.lfo_mod` | slider | |
| The volume (tremolo) | Amount | `<p>.vca.lfo_mod` | segmented | 0, 1, 2, 3 |

`LfoView`: linear time axis; window = one of 0.5, 1, 2, 5, 10, 20, 50 s. Outside a drag the window
always holds the delay and the first whole cycle, so no handle is ever clamped; the smallest window
that holds the delay plus two cycles is preferred while the first cycle ends within 80 % of it. The
window is kept during a drag, and after release as long as the delay handle is at most 90 % along
and the cycle handle between 10 % and 90 %; otherwise it is chosen again at release (amended after
the M7b review: handles jumped by up to 500 px at mouse-up).
The engine is silent for the first half of the delay and then fades in linearly, reaching full
strength at the delay time (`dsp::Lfo`): the picture shows a faint "starts" marker at delay / 2 and a
fade wedge that ends at the delay handle, captioned "Full strength after ...". Random and Noise are
previewed after two pre-roll cycles (the real LFO is free-running) with the caption "Example:
different every time".
| Handle | Drag x |
|---|---|
| Delay (end of the fade-in) | `lfo.delay` = `map::lfoDelayFromSec (t)`, 0–5 s |
| Cycle (right end of the first whole cycle after the delay) | `lfo.rate` = `map::lfoRateFromHz (1 / cycleSec)`, 0.05–40 Hz |
The mod wheel's vibrato amount is on Play (`mod.wheel_vco`).

#### 9.3.4 Play (global page; 4 global + 8 per part, both parts side by side)
| Panel | Label | ID | Control | Captions / graph |
|---|---|---|---|---|
| Keyboard layout | Whole / Dual / Split | `key.mode` | segmented | with a sentence explaining the chosen mode |
| | Split key | `key.split_point` | `KeyboardStrip` marker | value = note name; drag snaps to keys |
| | Balance Lower ↔ Upper | `mix.balance` | bipolar slider | |
| Character | Vintage | `global.vintage` | slider | |
| Lower part / Upper part (once each) | Voices | `<p>.assign.mode` | segmented | |
| | Unison voices | `<p>.assign.unison_voices` | segmented | |
| | Unison detune | `<p>.unison.detune` | slider | |
| | Glide time | `<p>.porta.time` | slider | |
| | Glide | `<p>.porta.mode` | segmented | "Always", "Legato only" |
| | Pitch bend range | `<p>.bend.range` | slider (stepped) | |
| | Mod wheel vibrato | `<p>.mod.wheel_vco` | slider | |
| | Pan | `<p>.mix.pan` | bipolar slider | |

`KeyboardStrip`: shows C1–C7 (MIDI 24–96, `noteName`, middle C = C4); shifts by octaves so the split
key is always visible with one octave to spare. Whole: all keys Lower; Dual: two stacked bars over
every key; Split: keys `< split_point` Lower, the rest Upper (the `KeyRouter` rule). **Held and sounding keys
(owner, 2026-11-15; replaces the earlier dots and rings, which read as buttons):** a key in
`UiFeed::part[p].held` is tinted with that part's accent colour (held by both parts: Lower in the
upper half, Upper in the lower half); a note in `.sounding` shows a small bar in the part's colour
with an outline in the window colour, on white keys in a row of its own just above the
octave-name row, on black keys at the foot (Lower left of Upper when both sound). The mark never
overlaps an octave name, at any scale. A pressed key is announced to assistive technology on the
press and where a glide ends.

**Playing the keys (owner, 2026-11-15).** Pressing a key on the strip plays that note; the split
marker moves only by its pill (drag, arrows, wheel, double-click), no longer by a press on the keys.
- Press = note on; release = note off; dragging onto another key releases the old note and plays
  the new one (one note at a time per mouse). Velocity follows the vertical position in the key:
  top = 40, bottom = 127, linear, fixed for that note. A press outside the keys plays nothing.
- The note is released when the mouse is released, the strip is hidden or destroyed (page change,
  editor closed), the editor stops showing (checked by its timer), or `cancelInteraction()` runs; a
  press ended that way plays nothing more until the next press. No note may hang.
- Path (`common/engine/UiNotes.h`, JUCE-free, owned by the processor like `UiFeed`): a fixed-size
  wait-free single-writer/single-reader queue of `{note, velocity}` (velocity 0 = off; capacity 64;
  ons and offs travel in the one queue, in order; a note on is accepted only while the queue has
  room for it and for the off of every note then on, so an off always fits behind its own on and
  can neither be lost nor overtake a later on; a note on that does not fit is dropped and its off
  is then never sent; at most 32 notes can be on at once). Dragging off the keys
  releases the note until the pointer is on a key again. In bypassed blocks the editor's notes are
  drained and dropped, like the host's MIDI. The message thread writes; the audio thread drains it at the start
  of every block (bypassed blocks too) and adds the notes as channel-1 note messages at offset 0 to
  the same event list as the host's MIDI, before that block's host events. From there they are
  ordinary notes: key mode, split, arp/seq, hold pedal and the `held`/`sounding` dots apply.
- `prepareToPlay` and `reset` empty the queue and release every editor-held note. With an empty
  queue the block is bit-identical to before (render regression unchanged); the drain costs one
  acquire load. No allocation, lock or system call on either side.
- Tests (9.6): press, drag across three keys and release produce exactly the expected on/off
  sequence in the processor's output (a sounding block, then silence after the release tail); the
  velocity rule; hiding the page mid-press sends the off; a 1000-press burst with a stalled audio
  thread leaves no note sounding once it drains; the split pill still works and a press on the keys
  no longer moves the split.

#### 9.3.5 Arp + Seq (global page; 58)
| Panel | Label | ID | Control | Captions / graph |
|---|---|---|---|---|
| Top | Off / Arpeggiator / Sequencer | `arp.mode` | segmented (large) | sentence for the mode |
| | Plays through | `arp.target` | segmented | Lower and Upper segments in their accents, Both split in two colours |
| 1 Pick a pattern (Arp view) | Pattern | `arp.pattern` | segmented, icon cards | "Up", "Down", "Up + Down", "Random", "As played" |
| | Octaves | `arp.octaves` | segmented | 1–4 |
| 2 Timing and feel (one panel, shown in both views) | Rate | `arp.rate` | segmented | "1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32" |
| | Gate | `arp.gate` | slider | |
| | Swing | `arp.swing` | slider | |
| | Hold | `arp.hold` | toggle | "Hold (keep playing)" |
| | Tempo when the host is stopped | `arp.tempo` | slider | while the host plays: inactive, caption "host: 128 bpm" (feed) |
| Steps (Seq view) | Length | `seq.length` | slider | `StepGrid` length flag (x, snaps to steps) |
| | Step NN pitch | `seq.stepNN.note` | `StepGrid` pitch bar | drag y, 3 px per semitone, Shift snaps to octaves; double-click 0 |
| | Step NN type | `seq.stepNN.type` | `StepTypeToggle` | |
| | Step NN velocity | `seq.stepNN.velocity` | `StepGrid` velocity bar | click/drag y sets the value at the pointer |

- View: Arpeggiator or Sequencer follows `arp.mode`; while it is Off the view is
  `EditorState::arpView` (the last non-Off mode), dimmed, with "Off: choose Arpeggiator or Sequencer
  to hear it".
- **Painting steps:** a drag that crosses columns sets each crossed step's bar to the pointer's
  value (gestures per 9.1.5). Steps beyond `seq.length` are dimmed and editable.
- **Playing step:** the column `UiFeed::part[t].seqStep` is highlighted while `arp.mode` is
  Sequencer and `blockCount` advanced in the last 200 ms (`t` = target part; for Both, Lower,
  or Upper if Lower is silent). Updated at the tick rate.
- **Arpeggiator preview** (`PianoRollView`, 9.4): what the engine will play for the notes the player
  holds on a target part (from `UiFeed` held order, if any key is held now or was within 2 s) or
  else an example chord C4 E4 G4 pressed in that order, velocity 0.8. Shown over
  `max (4 beats, 8 steps)`; for Both in Dual or Split, Lower's and Upper's notes in their colours.
  The roll states its source ("example chord C E G" / "your keys").

#### 9.3.6 Effects (global page; 11)
| Panel | Label | ID | Control | Captions / graph |
|---|---|---|---|---|
| Chorus | Mode | `fx.chorus.mode` | segmented | "Off", "I", "II" |
| | Mix | `fx.chorus.mix` | slider | inactive while Off |
| Delay | Ping-pong | `fx.delay.ping_pong` | toggle (Off/On segments) | |
| | Time | `fx.delay.time` | slider | picture handle x (first echo) |
| | Repeats (feedback) | `fx.delay.feedback` | slider | picture handle y (second echo's height) |
| | Darkening (damping) | `fx.delay.damping` | slider | |
| | Level (0 = off) | `fx.delay.level` | slider | power switch (below) |
| Reverb | Pre-delay | `fx.reverb.predelay` | slider | picture handle x (start of the tail) |
| | Decay time | `fx.reverb.decay` | slider | picture handle x (RT60 point) |
| | Darkening (damping) | `fx.reverb.damping` | slider | |
| | Level (0 = off) | `fx.reverb.level` | slider | power switch |

**Delay and reverb on/off without new parameters (U5):** the engine already treats level 0 as off
(bit-exact bypass). Each panel header has a power switch, a secondary binding of the level: it is lit
while the level is above 0; switching off stores the level in `EditorState::fxLastLevel` and sets 0;
switching on sets the stored level (0.35 if none). While off, the header says OFF and the picture is
grey. Chorus needs no switch (its mode has Off).

#### 9.3.7 Browser (global page; no parameters)
| Element | Behaviour | API |
|---|---|---|
| Bank chooser | "Factory (read-only)", the current user bank, "Load bank file…"; Missing/Pending bank shown as in the preset bar | `bankName`, `bankStatus`, `PresetActions` |
| Grid 8 × 8 (A–H × 1–8) | name, slot, category stripe; click selects, double-click or Enter loads, arrows move the selection; current program outlined, modified dot on it | new `Meta slotMeta (int slot) const` (copy, any thread) and `std::uint32_t bankGeneration() const` (bumped by every bank change: the grid refreshes when it changes) |
| Categories | chips "All" + the distinct `category` values of the current bank, in order of first appearance (empty → "Uncategorised"); colour `cat.(index mod 12)`; one chip active at a time | from `slotMeta` |
| Search | case-insensitive substring of name or category; non-matching cells dimmed to 30 % (positions never move) | — |
| "Program and bank" panel (titled "Selected program" up to 0.10.1; B-24: its Save buttons act on the current program, not on the selected cell, and the title no longer suggests otherwise) | name, slot, category (text + colour), author; Load program; tone loading (below); Save, Save as…, Init; Import… / Export bank… | `selectProgram`, `initialise`, `PresetActions` |
| **Load tone** | segmented "Take its: Lower tone \| Upper tone" (`ui.tone_source`; default Lower; when the selected program's `key.mode` is Whole its Upper tone is marked "(not heard in this program)"), then "→ Lower" / "→ Upper" | new `juce::String applyToneFromSlot (int slot, int sourceTone, int targetPart)` = `applyTone (toneOf (schema, program, sourceTone), targetPart)` |
| Save | user bank and a slot: `storeInBank (currentIndex)`; factory bank or detached: opens "Save as…" (program file or a user bank slot) | existing |
| Tone files | "Save tone…" / "Load tone file…" for the edited part | existing `saveToneFile` / `loadToneFile` |
- The top bar's `<` `>`, name and Save are the same flows on every page.
- From F-12 on (6b.7): the chooser offers Factory and User in every state; Save, "Save as new..." and
  "More..." replace the panel's save and file buttons; choosing a bank changes the grid only (step 2).
  Where this table says otherwise, 6b.7 wins.
- As built in M7e: a fourth accessor `float slotValue (int slot, int paramIndex) const` (copy of one
  stored value, any thread) serves the "(not heard in this program)" mark; choosing a bank in the
  chooser shows it and loads its first program only when the current program is not modified.
- `PresetActions` takes over `PresetBar`'s menus and async file choosers unchanged; `PresetBar` calls
  it and keeps its tests (it is still B-Side's bar until S6).

#### 9.3.8 Frame, top bar, output popover and help (3 parameters)
| Element | ID | Control |
|---|---|---|
| Master | `master.volume` | slider in the top bar (value text "−6.0 dB") |
| Limiter Off / On | `master.limiter` | segmented, in the output popover (the LIMIT chip shows the state and opens the popover; it writes nothing) |
| Ceiling | `master.limiter.ceiling` | slider in the output popover; inactive while the limiter is Off |

- **Top bar as built in M7e (Vintage):** `<` `>`, slot, bank name, the program name button (236 px
  at 100 %: a 20-character name fits), Load..., Save. There is no Init button in the Vintage top bar
  (Init is on the Browser page); B-Side's bar keeps its buttons. Save is the Browser's Save (9.3.7).
  A menu choice that names a slot is refused with a message when `bankGeneration()` changed while
  the menu was open.
- **Program menu (owner, 2026-11-14; built in M7e):** clicking the program name in the top bar
  opens a menu of the current bank's 64 programs, grouped by `category` in order of first
  appearance (empty → "Uncategorised"), one submenu per category when the bank has more than one
  category, each entry "A3  Name", the current program ticked. Choosing an entry is
  `selectProgram (slot)`, the same flow as `<` `>` and the Browser's Load. The menu is built from
  `slotMeta` when it opens (never cached across `bankGeneration` changes); a Missing or Pending
  bank shows one disabled entry with the bank status. Below a separator: "Open Browser" (switches
  the page). Keyboard: Enter or Space on the focused name opens the menu. Test (9.6, M7e): the
  menu model (groups, order, tick) is a JUCE-free function tested against the factory bank and a
  bank with empty and duplicate categories.
- Part pages: frame line, panel headers and accents in the edited part's tint; "Editing: LOWER" in
  18 px beside the part switch. Global pages: neutral tint, "Showing: whole instrument" and both part
  colour chips. Editing Upper while `key.mode` is Whole shows a banner "Upper is not heard in Whole
  mode — switch to Dual or Split on the Play page".
- **Product name (owner, 2026-11-27): every editor window shows which plugin it is.**
  - *Custom frame (`EditorFrame`):* a name block at the bottom of the page rail, below the last
    page button, on every page and at every size: the company name "EXITIUM" in the small
    label style, the product name without the company ("Vintage Synth", "B-Side") below it in
    the bold style, and the version ("0.9.0") below that in the small label style. Company and
    version use the secondary text colour (`text.secondary`), never the disabled one: they are
    information, not an inactive control. The block is
    painted text, not a control: it takes no focus, writes nothing, and has no help text. It
    is laid out from the grid like the rest of the frame (112 px rail, 12 px gutters); a
    product name that does not fit the width at the bold size is a build-time concern of the
    caller, not something the frame measures while painting. `paint()` still allocates
    nothing (9.5): the strings and fonts are made once.
  - *Placeholder editor (`shell::InstrumentEditor`, B-Side until it has its own editor):* the
    full name ("Exitium B-Side") and the version on one line above the preset bar.
  - *Where the text comes from:* the full name is `AudioProcessor::getName()` (the plugin's
    `PRODUCT_NAME`); the company is its first word and the product the rest; the version is
    the build's project version. Words are split at any white space and joined with one
    space; an empty name gives no text and no announcement. The skeleton's default
    `createEditor()` passes the version too, so an instrument that does not override it still
    shows it. Shared code holds no product name as a literal, so the two
    plugins can never show each other's name.
  - *Accessibility:* the name is announced once as static text ("Exitium Vintage Synth,
    version 0.9.0"); the editor's accessibility inventory test lists it.
  - *Tests:* for each plugin, the editor made by `createEditor()` reports a name text equal to
    `getName()` and the project version; in the custom frame the block lies inside the rail,
    below the last page button and above the help line, at 75 %, 100 % and 200 %; the
    whole-editor paint test still finds no allocation.
- Help texts: `HelpTexts` parses the embedded `docs/ui/help-texts.md` (lines starting with
  ``- `id`: ``; `<part>.` → both prefixes; `NN` → 01–16 with the step number substituted into the
  text). The help line shows "Label: text"; for steps "Step 6 type: …".

#### 9.3.9 Inactive rules (display only; values stay editable)
| Control(s) | Inactive when |
|---|---|
| `<p>.assign.unison_voices`, `<p>.unison.detune` | `<p>.assign.mode` ≠ Unison |
| `<p>.porta.mode` | `<p>.porta.time` = 0 (Off) |
| `<p>.vcomod.pwm`, `<p>.vcomod.pwm_source` | neither oscillator's waveform is Pulse |
| `<p>.vco1.cross_mod` slider | never (but the Link panel notes "no effect while 0") |
| `key.split_point` | `key.mode` ≠ Split |
| `mix.balance` | `key.mode` = Whole |
| `fx.chorus.mix` | `fx.chorus.mode` = Off |
| delay / reverb controls except Level and the power switch | the level is 0 |
| `master.limiter.ceiling` | `master.limiter` = Off |
| `arp.tempo` | the host transport plays (`UiFeed::hostPlaying`) |
| every Arp + Seq control except `arp.mode` | `arp.mode` = Off |
| part pages for Upper | `key.mode` = Whole (banner, controls stay normal) |

#### 9.3.10 Completeness (172 of 172)
| Where | Scope | Primary controls | Count |
|---|---|---|---|
| Sound | per part, × 2 | 9.3.1 | 15 × 2 = 30 |
| Envelopes | per part, × 2 | 9.3.2 | 16 × 2 = 32 |
| LFO | per part, × 2 | 9.3.3 | 9 × 2 = 18 |
| Play | global + both parts | 9.3.4 | 4 + 8 × 2 = 20 |
| Arp + Seq | global | 9.3.5: 9 `arp.*`, `seq.length`, 16 × 3 steps | 58 |
| Effects | global | 9.3.6 | 11 |
| Top bar | global | `master.volume` | 1 |
| Output popover | global | `master.limiter`, `master.limiter.ceiling` | 2 |
| **Total** | | per-part 48 × 2 = 96, global 76 | **172** |
Every per-part suffix appears on exactly one of Sound, Envelopes, LFO, Play (15 + 16 + 9 + 8 = 48).
Enforced by the registry test (9.6); a new parameter without a primary control or help text fails it.

### 9.4 Derived pictures (the picture cannot disagree with the sound)
Every picture is computed on the message thread, only when one of its inputs changed (mirror tick),
by the engine's own JUCE-free code with the parameters' own mappings.
| Picture | Computed by | Inputs | Test (9.6) |
|---|---|---|---|
| Filter curve | new `dsp::FilterResponse::magnitudeDb (hz, …)` in `vintage/dsp/FilterResponse.h`: the exact small-signal (tanh ≈ identity) transfer of `OtaLadder` and `OnePoleHighPass` at `z = e^{jω}` at `UiFeed::internalRate`: per stage `H1 = g (1 + z⁻¹) / ((1 + g) − (1 − g) z⁻¹)` with `g = tan (π fc / fs)`, `LP = H1^n / (1 + k H1⁴)` (n = 4 or 2), × `comp = 1 + 0.5 k`, × the HPF's TPT response | `fc = map::cutoffHz (cutoff)` clamped like `Voice` (`2^3` Hz … `0.42 fs`), `k = map::resonanceK`, slope, `map::hpfHz`; middle C, no modulation | magnitude vs the real filter driven at −60 dBFS (linear region), 30 Hz … fs/4, 3 cutoffs × 3 resonances (k < 3.8) × 2 slopes × HPF off/on: within 0.2 dB |
| Oscillator scopes | `dsp::Oscillator` instances run offline (VCO-2 first, VCO-1 synced to its wrap exactly as `Voice::renderSample`), two cycles of VCO-2 at a display rate, after `kLatency` warm-up | waveforms, ranges (octave ratio), sync, Manual pulse width `0.5 − 0.45 × pwm` | scope samples equal a direct run of the same objects |
| Envelope shapes | `dsp::Envelope` run per segment at a display rate of 256 samples per segment, sustain from the parameter | the four times via `map::envTimeSec` | the drawn level at each segment end equals an `Envelope` rendered at 48 kHz at the same instants (± 0.5 %) |
| LFO waveform | `dsp::Lfo` (fixed preview seed) at 1000 points over the window, `trigger()` at 0 | `map::lfoRateHz`, `map::lfoDelaySec`, waveform | drawn points equal a direct `Lfo` run |
| Arp preview | two `seq::ArpSeq` instances (one per target part) run offline: settings from `ArpParamBinding::read`, transport playing at 120 bpm from ppq 0, 48 kHz, the preview notes as note-ons at offset 0, chunks of 4096 into a preallocated output (`kRecommendedCapacity`) | every `arp.*`/`seq.*` parameter; held order from the feed | the preview's notes, step positions and lengths equal the events the **processor** delivers to the part for the same chord and settings (rendered offline) |
| Delay picture | echoes at `n × map::delayTimeSec`, heights `map::delayFeedback^(n−1)` (the first echo has the height of the input; as the engine), alternating L/R with ping-pong | delay parameters | value checks |
| Reverb picture | pre-delay gap `map::reverbPreDelaySec`, then a −60 dB line at `map::reverbDecaySec` | reverb parameters | value checks |
| Live cutoff marker (U4) | `UiFeed::part[p].liveCutoffLog2` drawn on the frequency axis | feed | marker equals the stored value |

### 9.5 Performance and safety budgets
| Budget | Limit | Measured by |
|---|---|---|
| Mirror tick, all 172 changed | ≤ 50 µs | UI bench (hidden test `[.uibench]`) |
| Full page paint at 100 % / 200 % | ≤ 4 ms / ≤ 10 ms (reference Mac) | UI bench, software renderer |
| Repaint rate | parameters: once per changed tick (≤ 66 Hz); meters ≤ 30 Hz and only when a bar moves ≥ 0.5 dB; nothing repaints at rest | review + bench counter |
| Editor CPU, idle (no changes, no audio) | ≤ 0.5 % of a core | manual (Activity Monitor), checklist |
| Editor CPU, 16 parameters automated + arp + meters | ≤ 3 % of a core at 100 %, ≤ 6 % at 200 % | manual, checklist |
| Editor open | ≤ 250 ms to first paint | UI bench |
| Memory per open editor | ≤ 30 MB (grid caches) | manual |
| Audio thread | feed only (9.1.4): `voice_bench`/`fx_bench` ±1 %, no allocation (existing `processBlock` allocation test) | existing gates |
| Paint | our code allocates nothing in `paint()`: strings, paths and preview data are prepared on value change; painted through a no-op graphics context (so renderer-internal allocations do not count) our paint code makes a fixed number of allocations per page, 0 wherever no text is laid out in paint, and the same for every repeated paint (amended after the M7b–M7e reviews: the software renderer alone allocates hundreds of times per component, so "≤ 8 per component" could not be measured) | allocation test with `tests/seq_unit/AllocationCounter.h` |
| Open/close | 200 editor open/close cycles: no leak (JUCE leak detector in debug, ASan on Linux), no growth of processor-side state | test |
| Multiple instances | no static mutable state in `common/ui` except an immutable shared font holder (`juce::SharedResourcePointer`); two processors with two open editors stay independent | test |

### 9.6 Testing
| Test | What it proves | Runs |
|---|---|---|
| Help texts | parser rules; every one of the 172 IDs resolves to exactly one text; no text names an unknown ID; ≤ 2 sentences, ≤ 170 characters | all five targets |
| Registry completeness | an editor (not on screen) for Lower and for Upper: the primary placements equal the parameter list, each exactly once (9.3.10); every secondary binding's parameter has its primary on the same page or frame; segment alias counts equal choice counts | all five (Linux under xvfb) |
| Automation follow | for every parameter: set min, default and a random value from a background thread (`setValue`, as host automation does), `tick()`, then every binding of it shows `getValue()` and `getCurrentValueAsText()`; graph handles sit where the page mapping puts that value; derived pictures were recomputed; the same after `selectProgram`, `initialise`, tone loads and `setStateInformation` | all five |
| Gestures | through the models: begin before the first value, end after the last, counts balanced, for every interaction row of 9.1.5; multi-parameter drags; editor destroyed mid-drag ends the gesture; contested drag (host keeps writing) shows the marker and writes nothing at mouse-up | all five |
| Models | value ↔ position mappings, fine drag, wheel, keys, snapping, envelope/LFO/step-grid handle maths | all five (JUCE-free) |
| UiFeed | peak and gain-min protocols; seqlock under a writer thread for 10⁶ iterations with a checksum invariant; `seqStep` equals the sequencer's step; held/sounding masks for Whole/Dual/Split; audio unchanged (render regression, block-size tests) | all five, plus both sanitizer runs |
| UI state | round trip; defaults for a missing or garbled child; the Wave 4 fixture loads; UI state never marks modified, is not in programs | all five |
| Derived pictures | the 9.4 column "Test" | all five |
| Layout snapshot | per page × part × scale (100 %, 150 %): the component bounds tree as text equals a golden file in `tests/ui/golden/` exactly (layout never depends on text metrics, 9.2.4) | all five |
| Paint allocations, open/close, two instances | 9.5 | all five; open/close also under Linux ASan/UBSan (the editor tests are skipped only under **macOS** ASan, where CoreGraphics reports, as today) |
| `host_smoke` | additionally opens the plugin's own view through the VST3 host, resizes to 75 % and 200 %, closes | all five |
| pluginval strictness 10 | its editor tests (open, close, parameter changes with the editor open) | macOS locally; Windows and Linux x86_64 in CI (Linux: drop `--skip-gui-tests` and run under xvfb when CI returns) |

- **Image snapshot tests: no.** Glyph rasterisation (CoreText, DirectWrite, FreeType), antialiasing
  and the renderers differ per platform and per OS update; a tolerance loose enough to pass
  everywhere would miss real regressions, a strict one would fail on every machine. The layout
  snapshot (exact, text-free) and the binding tests cover what can break silently. A hidden test
  `[.uishots]` writes every page × part at 100 % and 200 % to PNG for human review (macOS), never compared.
- Manual: `docs/ui-test-checklist.md` "Custom editor" (owner, in hosts).

### 9.7 Milestones
M7 code starts only after **S1a has merged** (both touch the editor and the processor's block).
| Step | Scope | Acceptance gates | Agents (model) | Depends on |
|---|---|---|---|---|
| **M7a** | 9.1 (feed + step 9 contract commit, `EditorState`, mirror, gestures), `Theme`, models, Slider, SegmentedSwitch, Toggle, GraphView, ResponseCurveView, ScopeView, frame (top bar, rail, part switch, help line/bubble, meter, popover), `HelpTexts`, `ControlRegistry`, `FilterResponse`, **Sound page**, Size menu; other pages are placeholders that list their parameters with plain sliders so all 172 are reachable from day one | 9.6 rows: help texts, registry (complete via placeholders), automation follow, gestures, models, feed, UI state, filter curve, layout snapshot for Sound; 9.5 tick and paint budgets; `realtime-review` of the feed; preflight full | implementer **opus**; test agent **sonnet** (writes 9.6 tests from this contract, not from the code); fresh reviewer **opus** | S1a merged |
| **M7b** | Envelopes + LFO pages, EnvelopeView, LfoView | their rows of 9.6 and 9.4 | implementer **sonnet**; reviewer **sonnet** | M7a |
| **M7c** | Play + Effects pages, KeyboardStrip, effect pictures, power switches | their rows | implementer **sonnet**; reviewer **sonnet** | M7a |
| **M7d** | Arp + Seq page, StepGrid, StepTypeToggle, PianoRollView, ArpSeq accessors | preview == processor test; seqStep feed; gestures of painting; `realtime-review` of the accessors | implementer **sonnet**; reviewer **opus** (preview equivalence, feed) | M7a |
| **M7e** | Browser, `PresetActions` extraction, `slotMeta`/`bankGeneration`/`applyToneFromSlot` | preset tests unchanged + new API tests; tone-source flows; save flows from the browser and top bar | implementer **sonnet**; reviewer **opus** (files are untrusted input) | M7a |
| **M7f** | Polish: font (U2), final colours incl. `cat.*`, theme (U3), live markers (U4) if chosen, accessibility pass, HiDPI and Linux checks, budgets 9.5 measured, placeholder pages removed, docs (README, checklist, CHANGELOG) | all of 9.6 green; budgets met; manual checklist run by the orchestrator where possible | implementer **sonnet**; independent reviewer **opus** | M7b–M7e |
- M7b, M7c, M7d and M7e run **in parallel** after M7a: each adds new files only. A change to an
  M7a file (e.g. a new `GraphView` hook) is requested from the orchestrator and made in one serial
  step, so no two agents edit the same file.
- **Owner review points:** (1) end of M7a: the first clickable build (Sound page, frame, live
  automation, size); (2) end of M7b–M7e: all pages; (3) end of M7f: visual polish and hands-on in DAWs.
  The owner's answers to 9.8 are needed before M7f, U1 and U2 ideally before M7a.

### 9.8 Owner decisions (2026-11-14)
**The owner approved the round-3 wireframes and chose the recommended option in every row below.**

| Q | Question | Options | Recommendation |
|---|---|---|---|
| U1 | Window size and resizing | (a) fixed aspect, 75–200 % by corner and Size menu; (b) a few fixed sizes only; (c) free aspect (layout reflows) | **(a)**: one layout to test, works in every host, crisp at any size |
| U2 | Font (embedded, so text looks the same everywhere; licence must allow bundling with an AGPLv3 binary) | Inter (SIL OFL 1.1); Atkinson Hyperlegible (SIL OFL 1.1, designed for low vision); Noto Sans (SIL OFL 1.1); DejaVu Sans (permissive Bitstream Vera licence); Roboto (Apache 2.0); or the system font (no file, looks different per platform) | **Inter** (OFL 1.1): clear at small sizes, tabular figures for values. OFL fonts may be bundled with any software, including AGPLv3; the font keeps its own licence file in the repository. Nothing is downloaded until you choose |
| U3 | Theme | dark only; dark + light | **dark only** for v1.0 (tokens make light possible later) |
| U4 | Graphs and modulation | (a) static setting only; (b) static plus a live marker where the sound is now (filter cutoff of the newest note, playing step, keys); (c) fully animated curves | **(b)**: the picture stays readable and draggable, and you still see the sound move; (c) costs CPU and makes handles move under the mouse |
| U5 | Delay and reverb on/off | (a) power switch that sets the level to 0 and back (no new parameters, 9.3.6); (b) new parameters `fx.delay.on`, `fx.reverb.on` (174 parameters; programs without them load as On) | **(a)**: the engine already treats level 0 as off; no state or program change |
| U6 | Value display of 0–10 panel parameters | (a) as the host shows them today, 0.0–10.0; (b) percent (changes the parameters' text in hosts too) | **(a)**: one text everywhere |
| U7 | Help bubbles | (a) on, after 600 ms hover, plus the help line; (b) help line only; (c) a switch | **(a)** for now; add a switch if it gets in the way |

### 9.9 B-Side editor (contract, 2026-11-30, amended after the independent review; owner decisions F15 to F22)

The custom editor of Exitium B-Side, built on the component library of 9.2 and the frame of 9.3.8.
Approved design: `docs/ui/bside-editor-design.md` and the wireframes `docs/ui/wireframes/bside/*.png`
(round 1, "pictures OK", F15): **the direction, not a pixel specification.** Help texts: the single
source `docs/ui/bside-help-texts.md`. Judgement calls: `docs/decisions.md`, "B-Side editor contract"
and "B-Side editor contract after the independent review", marked (review). Items marked "(owner:
pending, Fnn)" are open owner questions; until they are answered the option written here is built.

**This subsection wins over:** the S6 row of 8.11 (the table editor and the Hz display are here; S6's
graphical table editor stays later, 9.9.11); "Cutoff is displayed in register units until S6 shows Hz"
in 8.7 (9.9.5); "`shell::InstrumentEditor` stays as the fallback B-Side uses until S6" in 9.1.1 (B-Side
gets its own editor in E1c); 9.6's `host_smoke` row (9.9.10); 9.1.1's "`source/common/ui` …
`juce_gui_basics` only", which was never exact (`ParamMirror.h` includes `juce_audio_processors`) and
reads from now on "`source/common/ui` uses JUCE's GUI modules and the processor's parameter classes,
nothing from an instrument". 9.1 to 9.6 hold for B-Side wherever this subsection is silent: the
editor-processor boundary (9.1.2), `EditorState` (9.1.3), `UiFeed` (9.1.4), the live-automation rule
and gestures (9.1.5), threading (9.1.6), interaction rules, components, theme, size and accessibility
(9.2), inactive display (9.3.9), derived pictures (9.4), budgets (9.5), tests (9.6). Read "172" there as
"204" for B-Side.

| Term | Meaning |
|---|---|
| edited part, part page, global page, primary control, secondary binding, tick | as 9 (part pages here: Oscillators, Filter + Chip, Table) |
| applied table | the part's table the sound uses: `PresetManager::currentTable (part)` |
| draft | the table text in the editor, split into lines; **edited** means the draft differs from the applied table's lines (9.9.6) |
| compiled table | `program::readTable` of the applied table's lines joined with LF (`ok` true); none for an empty table |
| at rest | a held note 60 at velocity 1 with no bend, wheel 0, no glide, no unison detune and every smoothed value at its target |
| display run | a `ProgramEngine` run on the message thread for a picture (9.9.4) |

#### 9.9.1 Files, source lists, shared changes, the Vintage-unchanged rule

```
source/bside/ui/                    bs::ui, JUCE: BSideEditor (createEditor), PageList.h, OscillatorsPage, FilterChipPage,
                                    TablePage, PlayPartPanels, SharedPageHooks (the Arp + Seq note, the Browser line),
                                    TableTextEditor, TableTokeniser, RoutingView, FilterModeToggles, TableTimelineView
source/bside/ui/models/             JUCE-free: ChipScopeModel, ChipEnvelopeModel, ChipFilterResponse, TableTimelineModel,
                                    TableDraftModel, StepSpeedText, FilterModeBits.h
source/bside/ui/TableDrafts.h       JUCE-free, owned by the processor, message thread only (9.9.6)
source/bside/program/TableMarks.*   JUCE-free: what a compiled table writes (9.9.7)
source/bside/engine/HostMapping.h   JUCE-free: the parameter-to-engine mapping of Part::hostFor (9.9.4.0)
source/bside/params/CutoffText.*    the cutoff parameter class and its text functions (9.9.5)
source/common/ui/pages/             moved from source/vintage/ui: ArpSeqPage, EffectsPage, BrowserPage, and
                                    KeyboardPanel (the "Keyboard layout" panel of PlayPage)
tests/support/ui/                   moved from tests/ui: NullGraphicsContext.h and the instrument-free walk logic of EditorWalk.h
tests/bside/ui/                     B-Side's editor rig and UI tests; golden/ its layout goldens
```
- New `.cpp` files: `source/bside/**` → `BS_SOURCES`; `source/common/ui/pages` → `VS_COMMON_SOURCES`
  (and out of `VS_VINTAGE_SOURCES`). B-Side's UI tests join `BSideTests`; a new test executable, if any,
  joins `scripts/sanitize-targets.sh`. The docs check adds `source/bside/ui/models`,
  `source/bside/ui/TableDrafts.h` and `source/bside/engine/HostMapping.h` to its JUCE-free paths
  (`source/bside/program/*` is JUCE-free already).
- Binary data target `BSideUiData` (namespace `bs_ui`): `docs/ui/bside-help-texts.md` and the two Inter
  font files (as `VintageUiData`); linked to `BSide` and `bs_test_core`.
- `BSideProcessor` overrides `createEditor()` with `bs::ui::BSideEditor`, owns `TableDrafts` (accessor
  `getTableDrafts()`, message thread only), binds the cutoff text (9.9.5) and calls `setUiPageNames
  (kBSidePageNames)`, so B-Side sessions gain the `UiState` child of 9.1.3; before 1.0 `stateVersion`
  stays 1 and a session without the child opens with the defaults. `source/bside/PluginEditor.h` is
  removed; `shell::InstrumentEditor` stays in `source/common/shell` (the skeleton's default).
- **Text component:** `juce::CodeEditorComponent` on `juce::CodeDocument` (9.9.6), used as JUCE's own
  widget, never subclassed. `juce_gui_extra` is already compiled and linked into both plugins:
  `vs_configure_plugin` links `juce::juce_audio_utils` (`CMakeLists.txt`), which depends on
  `juce_audio_processors`, which depends on `juce_gui_extra` (`external/JUCE/modules/.../juce_audio_processors.h`,
  "dependencies"). No new module, licence or library.

**Shared changes** (E1a makes them all; no later step changes a shared file). Each default leaves Vintage
exactly as it is, and **no component is created while a hook is unset** (Vintage's goldens list every
component).
| Shared change | Default for Vintage |
|---|---|
| `ArpSeqPage`, `EffectsPage`, `BrowserPage` move to `source/common/ui/pages` unchanged | identical |
| `KeyboardPanel` is the "Keyboard layout" `Panel` itself (a subclass of `Panel`, not a wrapper), moved out of `PlayPage`, with the mode sentence and the strip caption that `PlayPage::paintOverChildren` draws today; an optional caption text hook | Vintage's caption; `PlayPage` keeps `getStrip`, `getModeSwitch`, `getBalance`, `modeSentence`, `sentenceFor` and stays in `source/vintage/ui` |
| `ArpSeqPage`: an optional note line under the top panel (text, target page) | unset: no component |
| `BrowserPage`: an optional extra line in the selected-program panel (a function of the slot giving the text) | unset: no component |
| `BoundComponent::setOverrideMark (caption)`: a display-only mark with a caption | never set: nothing painted |
| `BoundComponent::addTextDependency (int paramIndex)`: also refresh the value text when that parameter changes | none |
| `SegmentedSwitch`: an optional layout in rows (segments per row) | one row |
| `PresetManager::tableGeneration (int part) const` (an atomic, any thread), bumped whenever that part's table is replaced (program, tone, `setTable`, Init, session restore) | always 0 (no tables) |
| `PresetManager::currentTable (int part, std::uint32_t& generation) const`: the table and its generation read together under the manager's lock (a host may restore state on another thread) | unused |
| `PresetManager::slotHasTable (int slot, int tone) const` (any thread, under the lock): whether the stored program in the shown bank has a table for that tone | unused (false) |

**Vintage-unchanged rule.** No step of 9.9 may change what Vintage's editor shows, does or sounds like.
Gate of every E step (the step's preflight report shows each):
1. `git diff --exit-code origin/main -- tests/ui/golden` (Vintage's layout goldens byte-identical) and
   every Vintage test passing.
2. **Edits to existing tests are limited to `#include` lines** of `tests/ui/ArpSeqPageTests.cpp`,
   `BrowserPageTests.cpp`, `PlayEffectsTests.cpp` (the effects page) and the tests that use
   `NullGraphicsContext.h` or `EditorWalk.h`, plus the rewrite of the B-Side identity test
   `tests/bside/integration/ShellContractTests.cpp` "Product name: B-Side's placeholder editor …"
   (it asserts `shell::InstrumentEditor`; it becomes the 9.3.8 test of B-Side's own frame), and the E2
   lines of 9.9.5. Each edit is listed in the PR (as 8.2.4 item 4); no test is removed or weakened.
3. **Vintage's pictures:** `VintageSynthTests "[.uishots]"` before and after, same machine and build
   type: every PNG byte-identical (`cmp`). (9.6's objection to image snapshots is variance between
   machines; one machine has none.)
4. **Vintage's sound:** `render_regression "[.bitdump]"` before and after (8.2.4 item 1): identical bytes;
   Vintage's parameter dump and state bytes identical (8.2.4 items 2 and 3).
5. **B-Side's sound:** `bside_render "[.bside-bitdump]"` before and after: identical bytes. E1b adds
   this hidden case (the raw float output of every `tests/bside/render/scripts` script at block sizes
   512 and 61, written to `$VS_DUMP_DIR`, as Vintage's `BitDump.cpp`); from E1b on every step runs it.

A step that would change a Vintage golden, picture or dump stops and asks the orchestrator.

#### 9.9.2 Frame
| Item | Rule |
|---|---|
| Pages, rail order | 0 Oscillators, 1 Filter + Chip, 2 Table (part pages); 3 Play, 4 Arp + Seq, 5 Effects, 6 Browser (global pages). `kBSidePageNames` = `oscillators`, `filter`, `table`, `play`, `arpseq`, `effects`, `browser` (saved by name, 9.1.3). Ctrl/Cmd+1 … 7 select them |
| Part pages | part switch, "Editing: LOWER/UPPER", frame line, panel headers and accents in the part's tint (9.2.3); Upper while `key.mode` is Whole shows the banner of 9.3.8 |
| Global pages | neutral tint, "Showing: whole instrument" and both part chips |
| Top bar, output popover, help line and bubbles, Size menu | as Vintage as built (9.3.8): `<` `>`, slot, bank, program name menu, Load..., Save..., meter, Master (`master.volume`), LIMIT chip and popover (`master.limiter`, `master.limiter.ceiling`), Size |
| Product name | 9.3.8's block at the foot of the rail ("EXITIUM", "B-Side", the build's version, from `getName()`) |
| Size | 1360 × 784 at 100 %, 75–200 %, fixed aspect (9.2.4) |
| Page hints | the "Page hints" list of `docs/ui/bside-help-texts.md`, kept in the page list |

#### 9.9.3 Pages
Columns as 9.3. `<p>` = edited part; N = 1, 2, 3; M = the source of N (3 for 1, 1 for 2, 2 for 3:
`chip::detail::syncSource`). Value text is the parameter's own (9.2.1).

**9.9.3.1 Oscillators (part page; 30 per part).** Three identical strips.
| Panel | Label | ID | Control | Captions / graph / inactive |
|---|---|---|---|---|
| Oscillator N | (header note) | | text | "goes through the filter" / "goes direct (not filtered)" from `<p>.oscN.filter` (display) |
| | (picture) | | `ScopeView` fed by `ChipScopeModel` (9.9.4.1) | caption: wave name and, for waves with Pulse, the effective width; Off: "Off: silent (its pitch can still drive sync or ring)" |
| | Waveform | `<p>.oscN.wave` | segmented, rows 5 + 4 | the choice labels |
| | Coarse tune (semitones) | `<p>.oscN.coarse` | bipolar slider, stepped | |
| | Fine tune | `<p>.oscN.fine` | bipolar slider | |
| | Pulse width | `<p>.oscN.pw` | slider | inactive unless the wave contains Pulse (Pulse, Tri+Pulse, Saw+Pulse, Tri+Saw+Pulse), or the table's wave lane writes a wave with Pulse (9.9.7) |
| | Sync to Osc M | `<p>.oscN.sync` | toggle | |
| | Ring by Osc M | `<p>.oscN.ring` | toggle | inactive unless the wave contains Triangle (Triangle, Tri+Saw, Tri+Pulse, Tri+Saw+Pulse), or the table's wave lane writes a wave with Triangle (9.9.7) |
| Loudness envelope | Attack, Decay, Sustain, Release | `<p>.oscN.attack` `.decay` `.sustain` `.release` | 4 stepped sliders | `EnvelopeView` with `ChipEnvelopeModel` (9.9.4.2); all inactive while the wave is Off and the compiled table's `lanes[N-1].numRows` is 0 |

Envelope handles (secondary bindings, 9.3.2's geometry): Peak x = attack; Sustain start x = decay, y =
sustain; Sustain end y = sustain; Release end x = release. `EnvelopeView` moves its handles smoothly;
the stepped parameter takes the nearest setting and the next tick redraws the handle there (no
change to the shared view).

**9.9.3.2 Filter + Chip (part page; 15 per part).**
| Panel | Label | ID | Control | Captions / graph / inactive |
|---|---|---|---|---|
| Filter | Passes: Low, Band, High | `<p>.filter.mode` | `FilterModeToggles` (9.9.4.6) | three toggles = the three bits |
| | (picture) | | `ResponseCurveView` with `ChipFilterResponse` (9.9.4.3) | dashed: the other model; handle below |
| | Cutoff | `<p>.filter.cutoff` | slider | text 9.9.5; `addTextDependency` on `<p>.chip.model` and `<p>.chip.variation` |
| | Resonance | `<p>.filter.resonance` | slider, stepped | |
| | Key follow | `<p>.filter.key_follow` | slider | |
| | Playing softer closes the filter by | `<p>.vel.cutoff` | slider | |
| | Filter for | `<p>.filter.topology` | segmented | "Per note", "Shared" |
| What goes through the filter | Osc 1, Osc 2, Osc 3 | `<p>.osc1.filter` `.osc2.filter` `.osc3.filter` | segmented each, in `RoutingView` | "Direct", "Filter" |
| | Osc 3 when direct | `<p>.osc3.mute` | segmented | "Heard", "Silent"; inactive while `<p>.osc3.filter` is On |
| Chip | Model | `<p>.chip.model` | segmented | sentence per model |
| | Chip variation (Model A only) | `<p>.chip.variation` | slider | inactive on Model B |
| | Chip volume | `<p>.chip.volume` | slider, stepped | |
| | Volume click | `<p>.chip.volume_dc` | segmented | |
| | Resolution | `<p>.chip.resolution` | segmented | |

Inactive: Passes, Cutoff, Resonance, Key follow and Playing softer while no oscillator goes through the
filter (all three `oscN.filter` Off and the compiled table has no `route` command, `TableMarks`).
**Filter handle** (secondary bindings): x → cutoff = `cutoffRegisterForHz (model, variation, hz at the
pointer)` (9.9.5: the lowest register reaching that frequency, so the handle never jumps between
distant registers on Model A), the handle drawn at the parameter's own frequency and clamped to the
plot (the axis ends at 20 kHz, `ResponseCurveView::kAxisHighHz`; Model A reaches about 21 kHz at 2047);
y → resonance, up = more, 200 px = full range; fine modifier on both. A note under the Chip panel:
Model, Filter for, Resolution and Volume click fade the part's notes for 3 ms (8.21.1).

**9.9.3.3 Table (part page; 8 per part + `chip.clock`).**
| Panel | Label | ID | Control | Captions / graph / inactive |
|---|---|---|---|---|
| Step speed | (mode) | `<p>.tick.rate` | segmented, 22 px text | **"Fixed rate", "Free rate", "Follow tempo"** (aliases of Frame, Free, Tempo: F18); sentence 9.9.8 |
| | Fixed rate (chip clock, both parts) | `chip.clock` | segmented | "50 per second", "60 per second"; never inactive |
| | Steps per beat | `<p>.tick.sync` | segmented | "6", "12", "24", "48"; inactive unless Tempo |
| | Free rate (steps per second) | `<p>.tick.free_hz` | slider | inactive unless Free |
| | Speed multiplier (all three modes) | `<p>.tick.mult` | segmented | "x1" … "x8" |
| Shape the table | Pulse width offset | `<p>.macro.pw_offset` | bipolar slider | |
| | Cutoff offset | `<p>.macro.cutoff_offset` | bipolar slider | |
| | Sweep depth | `<p>.macro.sweep_depth` | slider | inactive while the part has no table or the table has no `sweep` or `pingpong` (`TableMarks`) |
| | How each note starts | `<p>.restart.policy` | segmented | sentence per policy |
| What the table plays | (picture) | | `TableTimelineView` (9.9.4.4) | |
| Table text | (text) | | `TableTextEditor` (9.9.6) | |

`tick.*` are inactive while the part has no table; the offsets and the note start stay active (they act
on the controls' own values and on every note, `ProgramEngine::effPulse`, `effCutoff`). The layout is
the same in the three modes. Step speed is the page's first control in reading order (F17).

**9.9.3.4 Play (global page; 3 + 11 per part).** `KeyboardPanel` (9.3.4: `key.mode`, `key.split_point`,
`mix.balance`; the keys play notes) with B-Side's caption "Whole = one sound on all keys (Lower). Dual =
both sounds on every key."; no Character panel. `PlayPartPanels`, once per part:
| Label | ID | Control | Notes |
|---|---|---|---|
| Voices | `<p>.assign.mode` | segmented | |
| Unison voices | `<p>.assign.unison_voices` | segmented | inactive unless Unison |
| Unison detune | `<p>.unison.detune` | slider | inactive unless Unison |
| Glide time | `<p>.porta.time` | slider | |
| Glide | `<p>.porta.mode` | segmented | "Always", "Legato only"; inactive while Glide time is 0 |
| Pitch bend range | `<p>.bend.range` | slider (stepped) | |
| Mod wheel vibrato | `<p>.mod.wheel_vibrato` | slider | |
| Vibrato speed | `<p>.vibrato.rate` | slider | |
| Playing softer makes it quieter by | `<p>.vel.volume` | slider | |
| Pan L ↔ R | `<p>.mix.pan` | bipolar slider | |
| Level | `<p>.mix.level` | slider | |
| Table steps | | display line + link (F17) | 9.9.8 |

**9.9.3.5 Arp + Seq, Effects, Browser (global pages).** 9.3.5, 9.3.6 and 9.3.7 unchanged, plus two
hooks set by `SharedPageHooks`: the Arp + Seq note "Arpeggios inside a sound (its table) are timed on
the Table page >" (help `ui.table_arp_note`; a click opens the Table page for the arpeggiator's target
part, Lower for Both); the Browser's line "Step speed (table)" for the selected stored program (help
`ui.browser_steps`), per tone shown (Lower; Upper too when its `key.mode` is not Whole):
"No table" when `slotHasTable` is false; else from `slotValue` of `tick.rate`, `tick.free_hz`,
`tick.mult`, `tick.sync` and `chip.clock`: "Fixed rate, 50.1 per second", "Free rate, 30.0 per second"
or "Follow tempo, 12 per beat" — **no figures for Follow tempo** (the tempo of a stored program is not
defined).

**9.9.3.6 Completeness (204 of 204).**
| Where | Primary controls | Count |
|---|---|---|
| Oscillators | `oscN.wave`, `.coarse`, `.fine`, `.pw`, `.sync`, `.ring`, `.attack`, `.decay`, `.sustain`, `.release` | 30 × 2 = 60 |
| Filter + Chip | `filter.mode`, `.cutoff`, `.resonance`, `.key_follow`, `.topology`, `vel.cutoff`, `oscN.filter` (3), `osc3.mute`, `chip.model`, `.variation`, `.volume`, `.volume_dc`, `.resolution` | 15 × 2 = 30 |
| Table | `tick.rate`, `.sync`, `.free_hz`, `.mult`, `macro.pw_offset`, `.cutoff_offset`, `.sweep_depth`, `restart.policy`; `chip.clock` | 8 × 2 + 1 = 17 |
| Play | `key.mode`, `key.split_point`, `mix.balance`; `assign.mode`, `.unison_voices`, `unison.detune`, `porta.time`, `.mode`, `bend.range`, `mod.wheel_vibrato`, `vibrato.rate`, `vel.volume`, `mix.pan`, `mix.level` | 3 + 11 × 2 = 25 |
| Arp + Seq | 9.3.5 | 58 |
| Effects | 9.3.6 | 11 |
| Top bar, output popover | `master.volume`; `master.limiter`, `master.limiter.ceiling` | 3 |
| **Total** | per part 64 × 2 = 128, global 76 | **204** |
Every per-part suffix has its primary control on exactly one of Oscillators, Filter + Chip, Table,
Play (30 + 15 + 8 + 11 = 64).

#### 9.9.4 New components and derived pictures

Every component splits as 9.2.1: a JUCE-free model (values, geometry, interaction logic; tested
without a display) and a component that forwards events and paints. Every picture follows 9.4:
computed on the message thread, only when an input changed (mirror tick, `tableGeneration`,
`UiFeed::internalRate`, `UiFeed::hostBpm`), through **the sound's own path**; nothing is read from or
added to the audio thread; `paint()` allocates nothing. **Every "picture equals the sound" test must be
able to fail:** it compares against a path the picture does not use (the processor's own voice, or an
independent formula) and names the mutation it catches; E8's reviewer checks each by breaking the
model once.

**9.9.4.0 Host mapping (`HostMapping.h`, E1b).** The mapping `Part::hostFor` applies, as a pure
function that keeps `hostFor`'s exact order of operations, so the voice's values stay bit-identical:
```cpp
namespace vs::bside::engine
{
struct ContinuousValues { std::array<double, 17> v; };   // Part's smoothed values, in Part::Smoothed order sFine1 … sUnisonDetune
HostInputs hostInputs (const PartParams& p, const ContinuousValues& c, double pitchBase, int note, double velocity) noexcept;
ContinuousValues continuousAtTarget (const PartParams& p) noexcept;  // float -> double exactly as Part::followParams builds its goals
HostInputs hostInputsAtRest (const PartParams& p, int note, double velocity) noexcept
    { return hostInputs (p, continuousAtTarget (p), static_cast<double> (note), note, velocity); }
}
```
- `pitchBase` is everything added to the note before coarse and fine; `Part::hostFor` passes
  `note + glide + bend + vibrato + detune + testDetune` computed as today, then `hostInputs` adds
  coarse and fine in today's order (`base + coarse + fine`). The integer and choice fields come from
  `p` (today `applied`), the continuous ones from `c` (today `c.v[...]`). `kWaveBits` and `kModeBits` move
  with it.
- Test seam: `Part::hostInputsForVoice (int i) const` next to the existing test aids of `Part.h`.
- Gates (E1b): `bside_render "[.bside-bitdump]"` identical before and after; `hostInputsAtRest` equals
  `hostInputsForVoice` bitwise in every field for a voice at rest over 1000 random parameter sets;
  skill `realtime-review`; `part_bench` best of 3 within ±1 % of before.

**9.9.4.1 Oscillator scope (`ChipScopeModel` → `ScopeView`).** Two cycles of oscillator N's digital
output, 512 points, through the engine path:
- A `chip::Chip` (`prepare (Config { model = <p>.chip.model, clockHz = Part::kClockHz[chip.clock],
  authentic = Authentic })`, again only when one of these changes; message thread, because the first
  `prepare` builds the process-wide tables), a `ChipProgramSink` on it, and a `ProgramEngine`
  (`prepare ({clockHz, authentic})`, `setHost (hostInputsAtRest (params, 60, 1.0))`, `noteOn (cycle,
  emptyProgram(), Clean, false, sink)`). The registers are then the engine's own (frequency register
  with its rounding and limits, pulse width with the PW offset, control, envelope).
- After a settling time of 4 periods of the slowest active oscillator, 512 reads of
  `chip.output (N - 1)` (the 12-bit output the chip computed for that oscillator, 8.15.2 (c): combined
  waves from the model's tables, pulse, noise, ring, sync and Model A's pull-down in the chip's own
  order), one every `2 × period / 512` cycles with `advanceCycles` between, `period = 2^24 /
  increment` of oscillator N. No rotation; nothing read from `0x1B`.
- Noise: its output from the register's state after reset (the same picture every time).
- Inputs: the 6 wave and pitch parameters of all three oscillators (sources), `macro.pw_offset`,
  `chip.model`, `chip.clock`, `chip.resolution`. Cost ≤ 1 ms per strip.
- Tests (E3): (a) the scope chip's registers after the note-on (frequency, pulse width, control,
  envelope bytes) equal those of the processor's voice at rest for the same parameters
  (`Part::getVoice (i)` → its `ChipVoice::chip()`), for every wave and both resolutions — catches a
  wrong mapping, a missing offset or wrong rounding; (b) for Triangle, Saw and Pulse without sync or
  ring, the samples equal `wave::triangle`, `wave::saw` and the pulse rule applied to an accumulator
  computed in closed form from the register (`acc = (acc0 + F × t) mod 2^24`) — catches wrong sampling
  or period; (c) combined waves equal `wave::shape (combined::fittedTables (model), bits, index)` at
  the same accumulators.

**9.9.4.2 Loudness envelope (`ChipEnvelopeModel` → `EnvelopeView`).** `EnvelopeView` (9.2.2) with a
`ShapeFn` from this model; geometry as 9.3.2 with `v = setting / 15`. The curve is the chip's envelope:
the scope's engine path (envelope bytes from the engine, so the table-free host values, or the
values the voice really gets), gate on at the note-on, `advanceCycles` in steps, `chip.envelope (N -
1)` read 256 times per segment; the gate cleared when the decay has reached the sustain level or after
24 s of chip time. The shape as a fraction of each segment does not depend on `chip.clock` (it scales
time only, and the view's x axis is the sliders' scale), so the clock is not an input. Handle labels
are the parameters' text (the nominal times of 8.7). Cost ≤ 2 ms per envelope at the longest settings
(to confirm in E3 with the UI bench).
Tests (E3): the drawn level at each segment end equals `envelope (n)` of the processor's voice at the
same time after the note-on (via `Part::getVoice`), and each segment's chip duration lies within the
chip's known spread of `map::envNominalMs` (catches a wrong clock or wrong bytes).

**9.9.4.3 Filter curve (`ChipFilterResponse` → `ResponseCurveView`).** One `chip::Filter` per model:
`prepare (model, rate, variation)` with `rate = UiFeed::internalRate` (the shell writes it in
`prepareToPlay`; the response does not depend on the rate within 0.5 dB, `Filter.h` "RATE") when the page
is built and when the rate changes, never per tick. Per update: `setVariation (variation / 100)`,
`setCutoff (cutoff)`, `setResonance (resonance)`, `setMode (bits << 4)` (bits 1 low, 2 band, 4 high, as
`kModeBits`); then the linear part once (Model B: `Filter::linearPart()`; Model A, main or dashed:
`Filter::linearPartAt (op)`, below) and `|Filter::response (linear, hz, rate)|` in dB at each of
`ResponseCurveView`'s 321 points.
- **cutoff = the engine's `effCutoff` at rest:** `hostInputsAtRest (params, 60, 1.0).filter.cutoff` plus
  the cutoff offset (`macro.cutoff_offset` through `map::cutoffOffsetRegister`), clamped 0 … 2047, rounded
  half up in Authentic (`ProgramEngine::effCutoff`); the handle shows the parameter's own position. The
  table's filter lane is not drawn (it changes over time: the timeline shows it).
- Dashed: the other model's filter at the same cutoff, resonance and mode (variation 50 % for Model A).
- **Model A's operating point** (after the review of E4: the slope at 0 was 2.5 to 6 dB off the sound in
  the band, high and combined modes) `op` = the filter input's static level of one note held at rest: from
  `hostInputsAtRest (params, 60, 1.0)`, `OutputStage::voiceDc (A)` per routed oscillator plus
  `OutputStage::envelopeDc (A)` × `render::tablesFor (A, …).envelope[sustain × 0x11]` for each routed
  oscillator whose wave is not Off. `linearPartAt` (read-only, off the audio path) counts Model A's static
  output functions with their slope at `op`. Inputs of the picture therefore also: `osc1..3.filter`, `.wave`,
  `.sustain`; it recomputes only when `op` or another input changes.
- Not drawn, because one curve cannot show them: the signal's own level (a resonant low-pass at full
  level, several loud oscillators), several notes in Shared, the table's lanes.
- Model A's distortion is not drawn (small-signal, as 9.4). Mode Off: the curve at the bottom of the
  axis and the note "Nothing passes".
- Tests (E4): magnitude against `Filter::process` driven by a sine at −60 dBFS (a path the picture does
  not use), 30 Hz … rate / 4, 3 cutoffs × 3 resonances × both models × Low, Band, High, within 0.2 dB
  for the filter alone; **against the processor's sound** (harmonics of a saw, the frequency-flat offset
  removed): Model B within 0.6 dB (measured worst 0.49), Model A within 0.8 dB where the curve is above
  −20 dB (measured worst 0.73; the slope at 0 fails this in every mode but Low); the curve's cutoff input equals the cutoff the
  processor's voice filter gets at rest (`Part::getVoice`) with a non-zero cutoff offset (catches a
  missing offset).

**9.9.4.4 Table timeline (`TableTimelineModel` → `TableTimelineView`).** What the applied table plays
for one held note and after its release, one column per step.
- **Run seam:** `TableTimelineModel::run (const Program&, const HostInputs&, const TimelineRun&)` with
  `TimelineRun { std::uint32_t period; std::uint32_t noteOffTick; RestartPolicy policy; std::uint32_t clockHz;
  bool authentic; bool idleFirst; std::uint32_t ticks; }`, writing into a fixed-capacity `ProgramSink` of the
  model (no allocation per run). The page passes `hostInputsAtRest (params, 60, 1.0)`, `period =
  engine::tickPeriodCycles (…)`, `idleFirst = true`.
- **Order:** `prepare`, `setTickPeriod (period)`, `setHost`; when `idleFirst`, `enterIdle (0, restart,
  policy, sink)` (a voice that has been idle, as every voice under Clean and Precondition) and the note-on
  one period later; `noteOn`, `runTick` until `noteOffTick`, `noteOff`, `runTick` until `ticks`.
- **Window:** `ticks = clamp (round (2 s / step), 32, 256)`, `noteOffTick = floor (0.75 × ticks)`.
- **Drawn per lane:** Osc 1–3: a block per step at the relative pitch (semitones from note 60, from the
  frequency register and the clock; an absolute pitch shows its note name), filled while the gate is on,
  grey after; the wave name where it changes; the pulse width as a line when the pulse lane writes.
  Filter: the cutoff line, resonance and mode where they change. A lane the table does not use (its
  `numRows` is 0) says "not used by the table: follows the Oscillators page" (or Filter + Chip).
- **Beats:** lines at multiples of `60 / bpm` s with `bpm = UiFeed::hostBpm` (the shell publishes the
  host tempo while it plays with a tempo and a position, else `arp.tempo`; the part's tick clock uses the
  same rule, `BSideProcessor::hostOrArpTempo`). Solid for Follow tempo, dashed otherwise; the note starts
  on beat 1.
- Without a table: "This sound has no table: every note follows the Oscillators and Filter + Chip
  pages." Display only (role image, accessibility text "Osc 1: +0 +5 +9 repeating; released at step
  36"). Cost ≤ 5 ms at 256 ticks.
- Tests (E5): every scenario of `tests/bside/unit/ProgramEngineGoldenTests.cpp` replayed through `run`
  with that scenario's host inputs, note-off tick, policy and idle event: the recorded writes equal the
  golden write traces (`tests/bside/golden/`) tick by tick (catches a wrong order, a missing
  `enterIdle` or a wrong period); the window rules; the page's run uses `hostInputsAtRest`.

**9.9.4.5 Routing view (`RoutingView`).** Three oscillator boxes with their `oscN.filter` switches,
lines into the Filter box or around it, the Volume box, `osc3.mute` below. A line is grey when its
oscillator's wave is Off and its lane has no rows. The table's `route`, if any, gives the mark of 9.9.7.

**9.9.4.6 Filter mode toggles (`FilterModeToggles`, model `FilterModeBits.h`).** Three latching
toggles bound to `<p>.filter.mode`: toggle k flips bit k of the choice's bits (Off 0, Low 1, Band 2,
High 4, Low+Band 3, Band+High 6, Low+High 5, All 7, 8.21.1) and writes the resulting choice in one
gesture. Tested over all 8 × 3 flips. Accessibility: three toggle buttons ("Lower filter passes low",
…) with the parameter's text as value.

#### 9.9.5 Cutoff in Hz (F19): the parameter's text functions

The text of `lower.filter.cutoff` and `upper.filter.cutoff` changes for the host and the editor alike.
**Unchanged:** the ID, the name, the range 0 … 2047, the default 1024, the linear normalised mapping,
continuous steps, the value the engine reads, every stored value (sessions, programs, tones, banks,
automation: hosts store normalised values, not this text), `stateVersion`, the count and the order.
Skill `add-parameter`: step 3 (text functions) and step 8 (`validate-plugin`) apply, step 7 in part
(the editor's control, 9.9.3.2); steps 1, 2 and 4 to 6 do not (nothing is added, renamed, stored or
read differently).

| Item | Rule |
|---|---|
| Class | `CutoffParameter final : juce::AudioParameterFloat` (`source/bside/params/CutoffText.*`) overriding `getText` and `getValueForText`. It holds `std::atomic<const std::atomic<float>*>` for its own part's `chip.model` and `chip.variation` raw values; `BSideProcessor`'s constructor binds them (E1c). **Per instance, never static.** Unbound (tests, a processor before binding): Model B, 50 % |
| Model and variation | relaxed loads at the moment of the call, any thread |
| Value → text | `hz = Filter::cutoffCurveHz (model, v, variation / 100)` (the cutoff at resonance 0). **The unit is chosen after rounding:** round to whole Hz; below 1000 → "460 Hz"; else round to kHz with two decimals; below 10.00 → "2.41 kHz"; else one decimal "14.6 kHz" (999.6 Hz → "1.00 kHz", 9.996 kHz → "10.0 kHz"). Then a space and the register value rounded to an integer in parentheses: "2.41 kHz (1100)" |
| Text → value, in order | (1) a number inside parentheses: that register value (the host's own text reads back to the register); (2) a number followed by "khz" or "k" (any case, spaces allowed): kHz; by "hz": Hz; then `cutoffRegisterForHz`; (3) a bare number: a register value; (4) no number: the default; then the existing limits (`finiteOr`, clamped 0 … 2047; NaN and infinities give the default, `docs/decisions.md` "M8 release hardening: typed parameter text") |
| `cutoffRegisterForHz (model, variation, hz)` | JUCE-free, `PartMappings.h` (E1c, with its tests). **The curve is not monotonic** (Model A falls back at code multiples of 32 from 480 on and at 383 → 384, `Filter.h` "MODEL A"; Model B is clamped at its bottom; Model A plateaus where its converter value clamps). Rule: **the lowest register value v in 0 … 2047 with `cutoffCurveHz (v) >= hz`**: scan the 2048 integer codes for the first at or above the target, then bisect between it and the code before (where the curve is linear in the converter value); below the curve's value at 0 → 0; above every code → 2047 (owner decision F23) |

- "2400" is a register value (clamped to 2047); "2400 Hz" and "2.4 kHz" are frequencies: a frequency
  needs its unit. A bare number keeps its old meaning.
- The same stored value shows another text after a change of model or variation. The editor refreshes
  (`addTextDependency`, 9.9.3.2). **Hosts** may show the previous Hz until they redraw, and an automation
  lane shows every point with the current model's Hz; the plugin does not notify hosts of a text change
  (owner decision F24). The help text and the README say so, and that on Model A the Hz can fall while
  the number rises (the chip's steps).
- **Tests (E2):** value → text against `cutoffCurveHz` for both models and variations 0, 50, 100 % at 9
  register values, plus the unit boundaries 999.5 Hz and 9.995 kHz; text → value → text returns the same
  text for every integer register value, both models, 3 variations; "2.4 kHz", "2400 Hz", "2.4k", "2400",
  "(1100)", "1100", "", "abc", "nan", "1e999" give the documented values; `cutoffRegisterForHz`: non-decreasing
  in hz, `cutoffCurveHz (cutoffRegisterForHz (hz))` within 0.1 % of hz wherever hz is reached,
  `cutoffRegisterForHz (cutoffCurveHz (v)) <= v` for every integer v (E1c); two processors with different
  models give different texts for the same value (no static state); reading the text from another thread
  while the model changes stays finite; the parameter dump differs from `main` only in this parameter's
  text column; state and preset bytes identical; pluginval 10 and the validator on B-Side. **Changed
  existing tests:** `tests/bside/integration/ParamTests.cpp` lines checking `"1024"` and `"2047"` for
  `lower.filter.cutoff`, and its header comment; its typed-text round trip (`"5000"` → 2047) stays.

#### 9.9.6 The table text editor (F20)

**Component.** `TableTextEditor` (our `juce::Component`) **contains** a plain `juce::CodeEditorComponent`
(JUCE's widget, exempt from our paint-allocation rule as 9.5's test exempts JUCE classes by type name;
never subclassed) and our overlay component that draws the mistake marks (an underline from the
mistake's character to the end of its token, a red line number), allocating nothing in `paint()`. The
two `juce::CodeDocument`s (one per part) are members of `TableTextEditor` declared before the code
component (it keeps a reference); `setNewLineCharacters ("\n")`; `TableTokeniser` colours section headers,
labels, comments, the `bside-table 1` header and numbers. Font: the platform's monospaced face
(`juce::Font::getDefaultMonospacedFontName`; Inter has no monospaced cut). Toolbar: status chip, Apply,
Revert, Clear; under the text the mistakes and "L lines, B bytes (at most 1024 lines and 32 768
bytes)", B counting **UTF-8 bytes**: the sum of the line lengths plus one per line, as
`presets::checkTableShape`.

**Text to lines.** The document's text is normalised (CR LF and a lone CR become LF: pasted text keeps
whatever the clipboard had) and split with `presets::splitTableText` (one empty line after the final
LF is not a line); lines go back into a document with `presets::joinTableLines`. **An empty text means
no table:** valid, and the reader is not run.

**Where the text lives.** The applied table lives in `PresetManager` (saved, verbatim, 8.14). The
draft's lines are written to `TableDrafts` (owned by the processor, message thread only) on every
change, with the generation they started from. **A draft is never saved** (not in the session, a
program, a tone or the host's undo) and never reaches the audio thread. The documents and their undo
histories belong to the editor: **closing the window loses the undo history, not the draft.** The
model `TableDraftModel` is JUCE-free; the check is injected: `std::function<std::string (const
std::vector<std::string>&)>` (the editor passes `presets::validateTableLines` for the shape and the
instrument's validator) plus `program::readTable` (JUCE-free) for the structured messages.

| Event | Not edited | Edited |
|---|---|---|
| Editor opens, or the part switch shows a part | text = `currentTable (part, gen)` | text = the draft; status "Edited, not applied"; if `gen` moved on since the draft started: the new-table bar |
| Window closes and reopens | — | the draft is kept; undo history lost |
| A new generation arrives (program, tone, Init, session restore, a host program change) with **different** lines | text replaced at once | the draft is kept; bar "This part got a new table. Show the new table / Keep my edits": Show replaces the draft, Keep closes the bar (Apply then applies the draft over the new table) |
| A new generation with **the same** lines (the same program reselected) | nothing visible | the generation is adopted; no bar |
| **Our own Apply** succeeded | the editor adopts the new generation without replacing the text (caret, scroll and undo stay) | — |
| Revert or Clear while the bar shows | — | the bar closes once the text equals the applied table (Revert) or after Apply (Clear) |
| Session error (`tableError (part)` not empty) | text empty; red bar "The table saved in this session could not be read: <message>. This part plays without a table." until the next apply or `setTable` | the red bar wins over the new-table bar; the draft is kept |
| The plugin instance is destroyed, the project reloaded | — | the draft is lost |
Each part keeps its own document, bar, check and status.

**Checking.** 150 ms after the last change, on the message thread: the injected check, then
`program::readTable` for the structured messages (`text::Error`: line, column, what, expected; at most 8
stored, then "and N more", 8.6.5). Reader columns are 1-based **byte** offsets (`TextScanner.h`); the
editor converts them to character indices for the mark and the jump. A click on a message moves the
caret there. Cost ≤ 2 ms for 32 768 bytes.

| Action | Rule |
|---|---|
| Apply (button, Cmd+Enter / Ctrl+Enter) | only when the last check found nothing (the empty text included): `PresetManager::setTable (part, lines)` on the message thread. "" → the draft is cleared, status "Applied: this is what you hear", the own-Apply row above, the program counts as modified unless the canonical form is the same (8.14; the top bar's dot follows through `changes()`). A message → listed, the draft stays, nothing changed |
| Revert | the text becomes `currentTable (part)`, as one undoable edit |
| Clear | the text becomes empty, as one undoable edit; Apply then removes the table |
| Undo, Redo | `CodeDocument`'s undo, per part (Cmd+Z / Ctrl+Z; Shift+Cmd+Z / Ctrl+Y); cleared when a new table replaces the text |
| Status chip | "Applied: this is what you hear" (green `#8FD18A`), "Edited, not applied" (accent), "Not applied: N mistakes" (`warn`) |

**A failed Apply never changes the sound:** Apply is unavailable while the draft has mistakes, and
`setTable` checks again and changes nothing on failure (8.14). Test: `tableGeneration`, the state bytes,
the modified flag and the rendered output are the same before and after a refused Apply.

**Keyboard inside the plugin window.** Clicking the text gives it the focus. `TableTextEditor` is a
`juce::KeyListener` of the code component (key listeners are asked before the component,
`ComponentPeer::handleKeyPress`) and takes: **Esc** (focus to the panel, so Tab moves the focus again,
9.2.5; JUCE's own Esc would only start an undo transaction), **Cmd+Return / Ctrl+Return** (Apply) and
**Cmd/Ctrl+1 … 7** (the page rail's action; otherwise they could be typed as text). Every other key goes
to the code component, which uses letters, digits, space, Return, Delete, arrows, Home, End, Page Up/Down
and the editing shortcuts. **Tab** is JUCE's: spaces up to the next multiple of four (after first moving
over white space to a word break, `CodeEditorComponent::insertTabAtCaret`). Both plugins build with
`EDITOR_WANTS_KEYBOARD_FOCUS FALSE` and Vintage's text fields receive keys today; whether every host of
`docs/ui-test-checklist.md` passes the space bar, Return and the arrows to a focused plugin text field is
to confirm in E6 (manual; if a host keeps a key, the checklist notes it and the orchestrator decides on
the flag).

#### 9.9.7 "Set by table" marks (F21)

**Summary per table (`program::TableMarks tableMarks (const Program&)`, JUCE-free, allocation-free, one
pass over each lane's commands, the pattern of `TableTail`).** Per lane, which command kinds it contains,
and whether a `wave` or `pitch` command has an absolute pitch. Computed on the message thread from the
compiled table whenever `tableGeneration (part)` changes; editor only.

| The lane contains | Marked controls (primary and their secondary bindings) | Caption |
|---|---|---|
| wave lane N: `wave` | `<p>.oscN.wave`, `.sync`, `.ring` | the written waveform ("table: Saw"; a combination the switch does not offer is named from its bits in the switch's order and spelling, "table: Pulse+Noise", never "Off"); sync and ring share one caption ("table: sync on, ring off") |
| wave lane N: `adsr` | `<p>.oscN.attack`, `.decay`, `.sustain`, `.release` | one caption for the four, under the envelope picture: "table: attack …, decay …, sustain …, release …" |
| wave lane N: `wave` or `pitch` with an absolute pitch (`=note`) | `<p>.oscN.coarse`, `.fine` | the note name ("table: C5, fixed pitch": bend, glide, vibrato and unison detune do not apply to it, `ProgramEngine::effFrequency`), from the first held step with an absolute pitch; ", then moves" when a later held step has another absolute pitch; ", then follows the key" when a later held step has a relative pitch (whatever frequency that gives at the display run's note). A lane with only relative pitches adds to the controls: no mark |
| pulse lane N: `set`, `sweep` or `pingpong` | `<p>.oscN.pw` | the written width, which includes the PW offset |
| filter lane: `cutoff` or `sweep` | `<p>.filter.cutoff` | the written cutoff (with the cutoff offset), from the first held step at which the table owns it. When the lane's first write to the cutoff is a sweep or ping-pong step, the table starts from the host cutoff: "the table moves it from here" (badge "MOVED BY TABLE") |
| filter lane: `cutoff`, and the display run's cutoff is the table's from the note-on step (a `cutoff` command runs at step 0 before any sweep step) | `<p>.filter.key_follow`, `<p>.vel.cutoff` | "no effect: the table sets the cutoff" (badge "NO EFFECT"): `effCutoff` stops reading the host cutoff, into which `hostFor` folds them (owner decision F25). Otherwise not marked: a sweep starts from that host cutoff (`stepSweep`), and before a later `cutoff` command the host cutoff sounds |
| filter lane: `res` / `mode` / `route` / `volume` | `<p>.filter.resonance` / `<p>.filter.mode` / `<p>.osc1.filter` `.osc2.filter` `.osc3.filter` / `<p>.chip.volume` | the written value (the routing in the switch's own words, "Filter" / "Direct") |

- `gate on`, `gate off` and flow commands mark nothing. **The restart section's `firstwave` marks
  nothing:** it writes the control of every active oscillator only until tick 1 or the lane's first
  control write (`ProgramEngine.cpp`, `firstWave[n]`), which is not ownership (8.6.2).
- **Caption value:** the first value the display run (9.9.4.4, the page's run) writes to that register
  after the note-on, in the parameter's own text (the note name for absolute pitches), followed by ",
  then moves" when the run writes more than one distinct value **of that control's own field** before
  the note-off (the waveform bits, the sync bit and the ring bit of the control register are three
  fields; each envelope stage is one). When that first write comes after step 0, the control's own value
  sounds until then and the caption says from when: "table from step 41: 14.3 kHz (2000)" (steps counted
  from 1). On a line shared by several controls (sync and ring), ", then moves" follows each member whose own
  field moves, the members then parted by "; "; where the line is narrow the wording may leave "table"
  to the badge and say "both move". A wave written with the chip's test bit is named with it
  ("Saw+Test"). "set later by the table" when the lane has the command but the run does not reach it (rows reached only later, or never:
  a static scan cannot tell, and the caption says so).
- **Run inputs:** a caption is computed again when a value its run starts from changes: the oscillator's
  pulse width for a pulse lane that sweeps or ping-pongs; the cutoff, key follow and velocity to cutoff
  for a filter lane that sweeps; the Table page's offsets.
- **Shown** as `BoundComponent::setOverrideMark`: a small badge outlined in the part's colour after the
  control's label ("SET BY TABLE", or "TABLE" where that does not fit), left of the value text, which
  stays readable; a toggle or an unlabelled switch draws no badge of its own. The caption is a separate
  line under the control (`MarkLine`), reserved in the layout so that a mark moves no control, with a
  shorter wording where the long one does not fit. Help on the badge, the caption line and in the control's
  description: `ui.table_owned` for a value the table sets, `ui.table_moved` for "the table moves it
  from here", `ui.table_no_effect` for the "no effect" marks; spoken as "set by the table: <value>". Display only: the control
  stays editable.
- **Secondary bindings and pictures:** the envelope picture's dots and the filter curve's dot are drawn
  dimmed while the table sets their values (not for a cutoff the table only sweeps) and stay draggable.
  The pictures keep drawing the controls' own values; under a picture whose inputs are marked stands
  "The table changes this while a note plays."
- **Dimming follows the table:** Pulse width and Ring stay active while the table's wave lane writes a
  wave that uses them, whatever the control's own waveform is.

#### 9.9.8 Step speed (F8, F17, F18, F22)
- **Captions:** "Fixed rate", "Free rate", "Follow tempo" in the editor; the parameter keeps "Frame",
  "Free", "Tempo" (aliases, count tested).
- **Figures:** `P = engine::tickPeriodCycles (TickParams { rate, clockHz = Part::kClockHz[chip.clock],
  mult, freeHz, bpm, sync })`, steps per second `clockHz / P`, ms per step `1000 P / clockHz`, `bpm` as
  9.9.4.4. `StepSpeedText` (JUCE-free) gives the sentence:
  | Mode | Sentence (one decimal) |
  |---|---|
  | Fixed rate | "Fixed rate: the table steps 50.1 times a second (20.0 ms each), as on the original machines. It does not follow your song's tempo." |
  | Free rate | "Free rate: you choose the steps per second. Now 30.0 a second (33.3 ms each). It does not follow your song's tempo." |
  | Follow tempo | "Follow tempo: the steps follow your song's tempo. 12 per beat at 128 bpm (from the host) = 25.6 steps a second." ("(Tempo when stopped)" while `UiFeed::hostPlaying` is false) |
  With a multiplier above x1 the figures include it; with no table: "This sound has no table."
- **Follow tempo does:** the step length is a fixed part of a beat at the engine's tempo; a tempo change
  applies from each voice's next tick (8.6.1, 8.16). **It does not:** place steps on the song's beat grid
  (each note starts its own steps at its note-on; a global tick phase is S5), or change the Arp + Seq
  page's arpeggiator.
- **Dimming:** `tick.sync` unless Tempo; `tick.free_hz` unless Free; `tick.*` while the part has no table;
  `chip.clock` never (it sets both parts' fixed rate and the chip's own speed); `tick.mult` not by mode.
- **Play line (per part):** "Table steps: " + "Fixed rate, 50.1 per second (20.0 ms)" / "Free rate, 30.0
  per second (33.3 ms)" / "Follow tempo, 12 per beat (25.6 per second at 128 bpm)" / "No table"; and "Table
  page >". A click (or Enter) sets `EditorState::part` and `EditorState::page` = `table`. Role link; writes
  UI state only.

#### 9.9.9 Real time, threads, budgets
- **Nothing new on the audio thread.** The editor uses the existing `UiFeed` and `UiNotes` as 9.1.4 and
  9.3.4. The first release has **no** marker of the step a table plays now; if it comes later it is one
  relaxed `std::atomic<std::int32_t>` per part in `UiFeed`, with its own contract and 9.1.4's gates.
- The one change reachable from `processBlock` is E1b's (9.9.4.0), with its gates there. `chip_bench` is
  not the gate (it measures `Chip::render` only); `part_bench` is.
- Threads: everything of 9.9 runs on the message thread, except the cutoff text functions (any thread,
  atomics only), `tableGeneration` (an atomic) and the two new `PresetManager` reads (under its lock,
  any thread). The editor starts no threads.
| Budget | Limit |
|---|---|
| Mirror tick, all 204 changed | ≤ 60 µs |
| Page paint at 100 % / 200 % | ≤ 4 ms / ≤ 10 ms |
| Scope (one strip) / envelope (one) / filter curves / timeline run / draft check (32 KB) | ≤ 1 / 2 / 1 / 5 / 2 ms (UI bench; to confirm when first measured) |
| Editor open | ≤ 250 ms to first paint |
| Idle, automated, memory, open/close, two instances, paint allocations | as 9.5 |

#### 9.9.10 Tests and gates
| Test | What it proves | Step |
|---|---|---|
| Vintage unchanged | 9.9.1's five-point gate | every step |
| B-Side bit dump | `[.bside-bitdump]` identical before and after | E1b on, every step |
| Host mapping | 9.9.4.0 | E1b |
| Help texts | `docs/ui/bside-help-texts.md`: each of the 204 IDs exactly once; no unknown IDs except `ui.*`; every `ui.*` the editor uses exists; ≤ 2 sentences, ≤ 170 characters; the page hints exist | E1c |
| Registry completeness | primary placements equal B-Side's list, each once; secondary bindings on the same page or frame; alias counts (`tick.rate` 3, `oscN.filter` 2, `osc3.mute` 2, `chip.clock` 2, …) | E1c (stubs list every parameter), each page step |
| UI state | `UiState` round trip; a session without it opens with defaults | E1c |
| Open, resize, close | the editor made by `createEditor()` opens, resizes to 75 % and 200 % and closes, 200 times, in process (B-Side's rig); pluginval 10's GUI tests on macOS | E1c, E8 |
| Automation follow | 9.6's test over all 204, incl. the cutoff text after a model or variation change, marks and pictures after `setTable`, `selectProgram`, tone loads, `setStateInformation` | each page step |
| Layout snapshot | per page × part × 100 / 150 %; Table also with the mistake list, the new-table bar and the red bar: `tests/bside/ui/golden/*.txt` exactly | each page step |
| Pictures | 9.9.4.1, 9.9.4.2, 9.9.4.3, 9.9.4.4 (each able to fail) | E3, E4, E5 |
| Filter mode toggles | 9.9.4.6 | E4 |
| Step speed | the figures equal `tickPeriodCycles` for every mode, clock, multiplier, sync and 3 tempos; one processor check at a known tempo: a table that writes a new pulse width every tick, the cycles between writes on the voice's chip equal P (to confirm in E5 how the writes are observed); dimming; Play and Browser lines | E5, E7 |
| Marks | each row of 9.9.7 marks exactly its controls with its caption; `firstwave` marks nothing; no table, no marks | E5 (summary), E8 (wired) |
| Table editor | every row of 9.9.6's tables through `TableDraftModel` (injected check) and through the real `PresetManager`: Apply with and without mistakes (the refused case changes nothing), our own Apply keeps caret and undo, Revert, Clear + Apply (empty = no table), undo, new table with different and with the same lines, part switch, reopen after a change, session error with and without a draft, drafts never in `getStateInformation`, limits, CR LF and lone CR, byte-to-character columns on a line with non-ASCII text, keys (Esc, Cmd/Ctrl+Return, Cmd/Ctrl+1 … 7, Tab) | E6 |
| Cutoff text | 9.9.5 | E2 (and `cutoffRegisterForHz` in E1c) |
| Paint allocations, two instances | 9.5, with `TableTextEditor`'s overlay measured and the contained `CodeEditorComponent` exempt as a JUCE class | E1c, E8 |
| `host_smoke_bside`, VST3 validator | as today (no editor: `host_smoke` links the headless processors module and never opened an editor; 9.6's editor clause for it is dropped) | every step |
B-Side's UI tests use `VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN` (`ShellContractTests.cpp`). A hidden
`BSideTests "[.uishots]"` writes every page × part at 100 % and 200 % for human review. Manual:
`docs/ui-test-checklist.md` gets a B-Side section (E8).

#### 9.9.11 Not in the first release
| Item | Where it would go |
|---|---|
| Graphical table editor (S6: draw pitch steps, pick waves per step, drag loops and labels, insert and delete rows, lane views, copy and paste, templates) | Table page: a switch "Text / Steps" above the text; the timeline model is its read side |
| `.bstable` files of their own | the Table text toolbar (tone files carry tables already) |
| Marker of the step that plays now | `UiFeed` (9.9.9), drawn on the timeline |
| Keeping the text of a session table that could not be read | `PresetManager` (it keeps only the error); the red bar offers it |
| Undo that survives closing the window | `TableDrafts` would hold the history (it is JUCE-free today) |
| S5: Shared Chip layout | Filter + Chip: "Filter for" becomes a layout row; the voice limit joins Voices on Play |
| S5: chord into one voice (`key1` … `key3`) | the table text; the timeline draws the three keys |
| S5: Look-ahead restart | a fourth segment of "How each note starts" |
| S5: kit mode | Table page: a key-range chooser; Play's keyboard strip shows the ranges |
| S5: global tick phase | Step speed: "Steps start: with each note / on the song's beat" |

#### 9.9.12 Milestones
E1a and E1b may run side by side (disjoint files); E1c follows both. After E1c, **E2 to E5 and E7 run in
parallel and each edits only the files of its "Owns" column**; E6 follows E5 (it edits `TablePage.*`);
E8 runs alone at the end. E1c creates every file a later step fills (pages, models, `CutoffText.*`,
`TableMarks.*`, `SharedPageHooks.*`, test files, golden names) as compiling stubs, lists all of them in
`CMakeLists.txt` (`BS_SOURCES`) and `tests/bside/CMakeLists.txt`, and constructs the final page classes in
`BSideEditor.cpp`: no later step edits `BSideEditor.cpp`, a CMake list or a shared file. A step that
needs a file it does not own asks the orchestrator, who makes the change in one serial step. **Records**
(`CHANGELOG.md`, `docs/status.md`, `docs/decisions.md`, `docs/engineering-notes.md`) are written by the
orchestrator at each merge from the step's report; agents do not touch them.
| Step | Scope | Owns (only these files change) | Gates | Agents (model) | Depends on |
|---|---|---|---|---|---|
| **E1a** shared | 9.9.1's shared changes: page moves, `KeyboardPanel`, hooks, row layout, override mark, text dependency, the three `PresetManager` additions; test helpers to `tests/support/ui` | `source/common/ui/pages/*`, `source/common/ui/controls/Panel.h` (only: `Panel` loses `final`, so `KeyboardPanel` can derive from it), `source/common/ui/controls/BoundComponent.*`, `SegmentedSwitch.*`, `source/common/presets/PresetManager.*`, `source/vintage/ui/*` (includes, `PlayPage` split, `VintageEditor.cpp`), `CMakeLists.txt` (`VS_*` lists only), `tests/support/ui/*`, `tests/ui/*` (includes), `tests/CMakeLists.txt` | 9.9.1 points 1–4; preset tests unchanged plus tests of the three `PresetManager` additions | implementer **opus**; reviewer **opus** | owner approval (F15–F22) |
| **E1b** host mapping | 9.9.4.0; the `[.bside-bitdump]` case | `source/bside/engine/HostMapping.h`, `Part.cpp`, `Part.h`, `tests/bside/render/*` (the dump case), one new test file in `tests/bside/integration/` and its line in `tests/bside/CMakeLists.txt` | 9.9.4.0's gates; dump identical | implementer **opus**; reviewer **opus** (audio thread) | owner approval; beside E1a |
| **E1c** editor shell | `BSideUiData`, `BSideEditor` with the frame and the final page classes as stubs (every parameter reachable through plain controls, as M7a), page names, `UiState`, `TableDrafts` member, `CutoffParameter` with its binding (text still in register units), `cutoffRegisterForHz` and tests, stubs of every later file and test, the B-Side UI rig, help texts embedded, docs-check paths, the identity-test rewrite, `docs/layout.md` | `source/bside/ui/**`, `source/bside/PluginProcessor.*`, `PluginEditor.h` (removed), `source/bside/params/ParameterLayout.cpp`, `CutoffText.*`, `PartMappings.h`, `source/bside/program/TableMarks.*` (stub), `CMakeLists.txt` (`BS_SOURCES`, `BSideUiData`), `tests/bside/CMakeLists.txt`, `tests/bside/ui/**`, `tests/bside/integration/ShellContractTests.cpp`, `scripts/preflight/docs-check.sh`, `docs/ui/bside-help-texts.md`, `docs/layout.md`, `source/common/ui/frame/FrameParts.*` (only: three page icons appended to `PageIcon` after Vintage's) | help texts, registry, UI state, open/resize/close, paint, `cutoffRegisterForHz`, Vintage and B-Side gates, pluginval 10 | implementer **sonnet**; test agent **sonnet**; reviewer **opus** | E1a, E1b |
| **E2** cutoff text | 9.9.5 | `source/bside/params/CutoffText.*`, `tests/bside/ui/CutoffTextTests.cpp`, `tests/bside/integration/ParamTests.cpp` (the listed lines) | 9.9.5 | implementer **sonnet**; reviewer **opus** | E1c |
| **E3** Oscillators | page, scope, envelope | `source/bside/ui/OscillatorsPage.*`, `models/ChipScopeModel.*`, `models/ChipEnvelopeModel.*`, `tests/bside/ui/OscillatorsTests.cpp`, `tests/bside/ui/golden/oscillators_*` | 9.9.4.1, 9.9.4.2, layout, follow | implementer **opus**; test agent **sonnet**; reviewer **opus** | E1c |
| **E4** Filter + Chip | page, response, routing, toggles | `FilterChipPage.*`, `models/ChipFilterResponse.*`, `models/FilterModeBits.h`, `RoutingView.*`, `FilterModeToggles.*`, `tests/bside/ui/FilterChipTests.cpp`, `golden/filter_*` | 9.9.4.3, 9.9.4.6, layout, follow | implementer **sonnet**; reviewer **opus** | E1c |
| **E5** Table: speed, picture, marks summary | page (step speed, offsets, note start, timeline; the text panel's place), `StepSpeedText`, timeline, `TableMarks` | `TablePage.*`, `models/TableTimelineModel.*`, `TableTimelineView.*`, `models/StepSpeedText.*`, `source/bside/program/TableMarks.*`, `tests/bside/ui/TablePageTests.cpp`, `tests/bside/ui/TableMarksTests.cpp`, `golden/table_*` | 9.9.4.4, step speed, marks summary, layout | implementer **opus**; test agent **sonnet**; reviewer **opus** | E1c |
| **E6** Table: text editor | 9.9.6 | `TableTextEditor.*`, `TableTokeniser.*`, `models/TableDraftModel.*`, `TableDrafts.h`, `TablePage.*` and `golden/table_*` (after E5 has merged), `tests/bside/ui/TableEditorTests.cpp` | 9.9.6's tests, layout | implementer **opus** (state); test agent **sonnet**; reviewer **opus** | E5 |
| **E7** shared pages with B-Side contents | Play part panels and Table steps line; Arp + Seq note and Browser line through the hooks | `PlayPartPanels.*`, `SharedPageHooks.*`, `tests/bside/ui/SharedPagesTests.cpp`, `golden/play_*`, `golden/arpseq_*`, `golden/effects_*`, `golden/browser_*` | Play and Browser lines, registry, layout, follow | implementer **sonnet**; reviewer **sonnet** | E1c (the Step speed text of E5: E7 calls `StepSpeedText`, whose stub E1c declares; final figures when E5 merges) |
| **E8** polish | marks wired on every page, every inactive rule, accessibility, budgets measured, stubs and placeholders gone, `[.uishots]`, checklist, README, screenshots | any `source/bside/ui/**` and `tests/bside/ui/**` file (alone), `docs/ui-test-checklist.md`, `README.md`, `docs/images/*`, `docs/screenshots.md` | all of 9.9.10; budgets; manual checklist where possible | implementer **sonnet**; independent reviewer **opus** | E2–E7 |

**As built (2026-11-30).** E1c to E7 were merged as one branch (`bside/pages`, owner decision F26). Files changed
beyond a step's own column, each granted by the orchestrator and gated by the Vintage-unchanged comparison:
`tests/bside/ui/ControlContractTests.cpp` and `RegistryTests.cpp` (the filter's passes may be the three toggles; a
graph handle's secondary binding is not a component; the no-table dimming of `tick.*`), `tests/bside/ui/AccessibilityTests.cpp`
(one allow-list entry for the Browser's extra line), `tests/bside/integration/ParamTests.cpp` (the cutoff's generic
text case uses whole registers), `source/bside/chip/Filter.*` (`linearPartAt`, read-only, 9.9.4.3),
`source/bside/params/ParameterLayout.cpp` (a comment). The judgement calls are in `docs/decisions.md`, "B-Side editor
steps E2 to E7".

**As built, E8 (2026-12-01).** Files changed beyond E8's column, each granted by the orchestrator and gated by the
Vintage-unchanged comparison: `source/common/ui/controls/BoundComponent.*` (where the override mark is drawn: a badge
after the label; 9.9.7), `source/common/ui/models/GraphModels.h` (a stepped handle moves by whole steps from the
keyboard; no Vintage handle is stepped), `source/common/ui/pages/ArpSeqPage.cpp` and `BrowserPage.cpp` (the note line
reads as a link; the extra line has a title and a description), `tests/ui/SharedHookTests.cpp` (the Browser's extra
line: its text is in the name, its help in the description), `source/bside/program/TableMarks.*` (per lane: the wave bits written, whether a `cutoff`
command exists), `docs/ui/bside-help-texts.md`. The judgement calls are in `docs/decisions.md`, "B-Side editor step E8".

**Owner review points:** (1) end of E1c: the clickable frame with stub pages and B-Side's name; (2) end of
E2–E7: every page, the cutoff in Hz in a host; (3) end of E8: hands-on in hosts before 0.10.0 (F2).

## 10. Packaging and the release run (M8, owner decisions 2026-11-19; both plugins from 0.10.0)

The first release has **no code signing and no installers**. A release is one zip per platform
that the user unpacks and copies into the VST3 folder.

**Amended for version 0.10.0 (2026-12-01; owner decision F2, 2026-11-27): one release holds both
plugins.** Version 0.9.0 was Vintage only, built with `-DVS_BUILD_BSIDE=OFF`. From 0.10.0 a release
run builds, validates and packs both plugins, each in its own zip per platform; the build keeps one
version number. **B-Side's identity (class IDs, bundle identifier, plugin code) is frozen when
0.10.0 is published.** "Product" below is one of: `vintage` ("Exitium Vintage Synth", file prefix
`Exitium-Vintage-Synth`) and `bside` ("Exitium B-Side", file prefix `Exitium-B-Side`).

### 10.1 Release assets

| Asset | Bundle inside | Marked |
|---|---|---|
| `<prefix>-<version>-macOS.zip` | universal (`arm64` + `x86_64`), min macOS 11 | |
| `<prefix>-<version>-Windows.zip` | `Contents/x86_64-win` + `Contents/arm64-win` | ARM64 experimental |
| `<prefix>-<version>-Linux.zip` | `Contents/x86_64-linux` + `Contents/aarch64-linux` | ARM64 experimental |
| `SHA256SUMS.txt` | one line per zip, `shasum -a 256` format | |

Three zips per product: six zips and the checksum file (seven assets). A zip holds exactly one
product; nobody has to install both.

`<version>` is `project(VERSION)` of `CMakeLists.txt`, the only place a version number is
written by hand. Every zip has one top-level folder `<product name> <version>/` (`Exitium Vintage
Synth 0.10.0/`, `Exitium B-Side 0.10.0/`) with:

- `<product name>.vst3/` — the bundle exactly as built and validated (the macOS bundle
  keeps its ad-hoc signature: it is packed with a tool that preserves it, never re-created);
- `INSTALL.txt` — for this platform only: where to copy the bundle (per-user and system-wide
  folder), how to get past the unsigned-plugin warning (macOS: the download quarantine; Windows:
  the downloaded-file block), how to uninstall, the minimum system (macOS 11; Windows 10;
  glibc 2.35), and that the ARM64 build of Windows and Linux is experimental (built and
  unit-tested, not validated by pluginval, not performance-tuned). **Both products' texts say
  that the plugin is a public beta** (owner decision F29): its parameters and saved state can
  still change before 1.0.0, so a session or sound saved now may not load unchanged later. The
  wording names no release ("a public beta", not "in this first release"), so it stays true in
  later versions. **Uninstalling** names the product's own folder of saved sounds
  (`Documents/Exitium/Vintage Synth`, `Documents/Exitium/B-Side`), never the shared `Exitium`
  folder, which holds the other plugin's sounds too;
- `LICENSE.txt` — the project's licence (AGPLv3), a copy of `LICENSE`;
- `SOURCE.txt` — where the complete corresponding source is: the repository URL, the release
  tag and the full commit hash the binaries were built from (AGPLv3 section 6);
- `THIRD-PARTY.txt` — every third-party component that is linked into or embedded in the
  binary, with its licence name and where its licence text is; the font licence
  `resources/fonts/inter/OFL.txt` is included in full (the OFL requires it to accompany the
  font). Derived from what the build really links, not from memory, **per product** (B-Side's list
  is checked against B-Side's link line and embedded data; the generated reference data of
  B-Side's chip model is the project's own and no third-party component).

Text files in the Windows zip use CRLF line endings; the others LF. No file in a zip names a
third-party brand beyond the components credited in `THIRD-PARTY.txt` and the operating systems.

### 10.2 The release build

- Configured like a normal build: both plugins are built, validated (pluginval where a normal run
  does, the VST3 validator, the bundle and dependency checks, the distro checks), merged per
  platform and uploaded. The option `VS_BUILD_BSIDE` stays for developers (default ON) and is not
  used by any workflow; every `RELEASE_BUILD` condition that skipped B-Side in `build.yml` is
  removed, so a release run and a normal run validate the same things.
- **One product per zip, checked both ways:** the packer fails if a bundle carries the other
  product's bundle identifier or class IDs, or (where the built binaries allow it, see 10.3) its
  product name.
- Built by `build.yml` only, from a manual dispatch with the input `release: true` (default
  false) and `targets: all`. No other trigger exists (CLAUDE.md, "CI stays manual-only").
  With `release: true` every validation step of a normal run still runs and must pass before
  anything is packed.
- Three final jobs, as built (the first draft of this contract had one):
  - `pack` (macOS runner, read-only; needs every build, bundle-merge, distro and sanitizer job)
    packs the six zips and the checksum file with `scripts/package-release.sh`, verifies each
    zip with `verify`, runs the script's self-test on one zip of each product and uploads one
    workflow artifact `release-<version>`. All zips are packed on macOS: the macOS zip needs `ditto`,
    `lipo` and `codesign`, and one packer run gives one set of checksums.
  - `zip-smoke` (macOS, Windows x64, Linux x86_64) unpacks both of the platform's zips and loads
    each bundle from its zip (`host_smoke --profile vintage` and `--profile bside`).
  - `package` (needs `pack` and `zip-smoke`; **the only job with `contents: write`**, a rule
    `docs-check.sh` enforces) creates a **draft** GitHub release `v<version>` targeting the
    built commit with the seven assets. Its text is `resources/release/RELEASE-NOTES-HEADER.md`
    (not signed with a developer certificate, ARM64 builds experimental, which zip is which
    plugin, **both plugins a public beta**, F29; no wording tied to one version) followed by the
    matching `CHANGELOG.md` section. Nothing is published and no tag exists until the owner
    publishes the draft. A second run for the same version replaces the draft's assets; it
    refuses to touch a release that is already published and re-reads the draft state right
    before deleting it.
- A release run stops in `plan`, before any build minute is spent, when: `targets` is not `all`;
  `CHANGELOG.md` has no section for the version; a release of that version is already
  published; a tag `v<version>` exists and does not point at the built commit; the repository
  is not public (`SOURCE.txt` promises a reachable source). `package` repeats the tag, public
  and published checks.
- All release runs share one concurrency group and never cancel each other: a second one waits,
  a third replaces the waiting one. A normal run is in another group.
- File modes do not survive the artifact store: `pack` sets them (755 for folders and binaries,
  644 for the rest) and `verify` checks the modes recorded in the zip.

### 10.3 `scripts/package-release.sh`

One script, used by CI and by the local gate, bash 3.2 compatible, no dependencies beyond the
base system of each runner (the Windows job runs it in Git Bash).

- `package-release.sh pack --product vintage|bside --platform macos|windows|linux --bundle <path
  to .vst3> --version <v> --commit <sha> --out <dir>` writes the zip and prints its path.
  `--product` is required (no default: a forgotten argument must not pack the wrong identity). It checks before packing: the
  bundle's `moduleinfo.json` reports the same version; the expected architecture slices are
  present (`lipo` on macOS; the `Contents/<arch>-<os>` folders with one binary each elsewhere);
  the identity and other-product check (below); every text file of 10.1 was produced.
- `package-release.sh verify <zip>` takes the product from the zip's top-level folder name (an
  unknown name is refused), unpacks into a temporary folder and repeats the checks from
  the zip alone (layout, files, version, slices, on macOS `codesign --verify` of the unpacked
  bundle), and that the zip holds no symlink pointing outside the folder and no macOS metadata
  files.
- `package-release.sh sums <dir>` writes `SHA256SUMS.txt`.
- **Identity and the other-product check:** `resources/release/IDENTITY.txt` holds the class
  IDs and the bundle identifier of Exitium Vintage Synth, and
  `resources/release/IDENTITY-BSIDE.txt` those of Exitium B-Side in the same format
  (`docs-check.sh` holds each against `CMakeLists.txt`, the `mac` step against the built
  bundle). **The Vintage file does not change:** its identity is frozen since 0.9.0. `pack` and
  `verify` require exactly the product's class IDs in `moduleinfo.json` and, on macOS, its
  bundle identifier in `Info.plist`, and they search every file and the four texts for the
  OTHER product's bundle identifier and class IDs (any letter case, also as UTF-16, in the
  bundle's files and in the four texts alike). The other product's full NAME (company word
  included) is searched the same way in every file of both products. As established from real
  builds (macOS universal and Linux aarch64, 2026-12-01): neither built binary contains the
  other product's full name, bundle identifier or class IDs; B-Side's embedded help text
  contains the lowercase words "vintage synth" and "vintage", so "Vintage" alone is never
  searched. Windows and Linux x86_64 binaries are scanned for the first time in the rehearsal. The four-character plugin code is not searched in binaries: a
  pattern that short matches by chance.
- **`verify` refuses before unpacking:** any symlink, any entry not written by a Unix host, a
  name that is not plain ASCII or contains a backslash, `//`, a `.` or `..` component or a
  component ending in a dot or space, duplicate names (also by letter case), a damaged zip, and
  more than 200 MB of real content. The entry list, folders included, must equal the expected
  list of the platform.
- `package-release.sh changelog <version>`, `tag-check <version> <sha>` and `repo-public` are
  the workflow's precondition checks; `selftest <zip>` proves each refusal.
- The text files come from templates under `resources/release/` with the placeholders
  `@VERSION@`, `@COMMIT@`, `@TAG@`, `@REPOSITORY_URL@`, `@PRODUCT@` (the product name),
  `@BUNDLE@` (the bundle's file name), `@SLUG@` (the folder name of a source clone) and the
  product's folder of saved sounds; `@BEGIN_<PRODUCT>@` / `@END_<PRODUCT>@` mark text for one
  product. An unreplaced or half-written placeholder or marker (any `@` word left in a rendered
  text) is an error. One set of
  templates serves both products where the text is the same; a text that differs per product
  (B-Side's beta paragraph, the third-party list if it differs) has its own template or a marked
  block, never a copy of the whole file that can drift.
- **Vintage's zips stay what they were, except two passages of `INSTALL.txt`:** for the same
  bundle, version and commit, the entry list, the modes, `LICENSE.txt`, `SOURCE.txt` and
  `THIRD-PARTY.txt` of a Vintage zip are byte for byte what the 0.9.0 packer wrote, and
  `INSTALL.txt` differs only by the added beta paragraph (F29) and the uninstall sentence's
  folder (10.1). Shown once by packing with the old and the new script and comparing; the
  comparison's output, with the `INSTALL.txt` diff, goes into the step's report.
- **`selftest` proves every refusal:** for each check of `pack` and `verify`, removing the check
  makes `selftest` fail. That includes the zip's file name against the product of its top-level
  folder, the folder's version against the file name's, the beta paragraph, the uninstall
  folder, `codesign --verify` and the minimum macOS on macOS, CRLF in the Windows texts, the
  content of `THIRD-PARTY.txt` (B-Side's block present in B-Side's, absent in Vintage's), the
  UTF-16 search of the texts (LE and BE), and `pack`'s own placeholder refusal.

### 10.4 Gates

- Local gate: the `mac` step of `scripts/preflight.sh` packs both bundles it just validated and
  verifies both zips (so the packer runs on every full gate); a self-test proves, for each
  product, that `verify` fails for a zip with a missing file, a wrong version, a missing slice,
  the other product's identity, and a bundle packed under the wrong `--product`.
- CI: a dispatched `release: true` run is green on all five targets, and the unpacked zips
  load in a host (each product's bundle taken from its zip, on macOS, Windows x64 and Linux
  x86_64). The release path of the workflow runs only in a release run: its first real test is
  the rehearsal of 0.10.0, whose draft is deleted or replaced before the real run.
- Owner gate: the owner installs both plugins from the zips on the machines they have, following
  only `INSTALL.txt`, before publishing the draft.
