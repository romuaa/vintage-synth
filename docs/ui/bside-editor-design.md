# Exitium B-Side editor: design for the owner's approval (round 1, 2026-11-29)

**Approved by the owner on 2026-11-30** (`docs/decisions.md`, "B-Side's first release", F15 to F22):
pictures OK; seven pages; the step-speed switch on the Table page with a link on Play, no switch in the
top bar; editor captions "Fixed rate / Free rate / Follow tempo" while the parameter keeps "Frame /
Free / Tempo"; the cutoff in Hz in both host and editor, followed by the register number; the table
editable as text (Apply, Revert, Clear, list of mistakes) with the read-only picture; "set by table"
marks; the chip clock on the Table page. **The contract `docs/architecture.md` 9.9 now rules;** where
this note and the contract differ, the contract wins. The text below is the design as approved and is
not updated.

This was a **design proposal, not a contract**. Nothing here changes code, parameters, presets or the
saved state.

| Deliverable | Where |
|---|---|
| Wireframes, one per page and state (1600 x 884, like Vintage's) | `docs/ui/wireframes/bside/*.png` |
| Their sources (HTML, CSS and a little JavaScript) and the render script | `docs/ui/wireframes/bside/src/` |
| Help texts for every B-Side control and picture | `docs/ui/bside-help-texts.md` |
| This note | `docs/ui/bside-editor-design.md` |

Inputs: owner decisions F1 to F14 (`docs/decisions.md`, "B-Side's first release"), the M7 UI
direction (tabbed workspace, one purpose per page, sliders not knobs, graphs, live automation), the
Vintage editor contract (`docs/architecture.md` 9) and B-Side's parameters as built
(`source/bside/params/PartParamList.h`, `ParameterLayout.cpp`: 204 parameters).

## Decisions for the owner

Each item is an either/or. My recommendation is marked; the wireframes show the recommended option.

1. **Page split.** (a) **Seven pages: Oscillators, Filter + Chip, Table, Play, Arp + Seq, Effects,
   Browser (recommended).** (b) The working list's six pages, with one Chip page holding the three
   oscillators, the filter and the chip (about 45 controls: it would need tabs inside the page or
   scrolling). (c) Eight pages: the three envelopes on their own page, as Vintage has.
   Reason for (a): each oscillator is one sound source on the chip, with its own envelope, so one
   strip per oscillator reads like the instrument works; the filter and the chip model belong
   together because the model changes the filter curve.
2. **Where the step-speed switch lives (F8).** (a) **On the Table page, top left, as the first
   thing on the page; plus a read-only "Table steps" line with a link on Play (one per part), a
   pointer on Arp + Seq, and the step speed in the Browser's detail panel (recommended).** (b) As (a),
   and also a small switch in the top bar on every page. (b) is always visible, but the top bar is
   full at the design size and the switch would be the only per-part control there.
3. **Words for the step speed.** (a) **The editor says "Fixed rate / Free rate / Follow tempo"; the
   host keeps the parameter's labels "Frame / Free / Tempo" (recommended; the component library
   supports such captions, as Vintage's "Normal / Low freq").** (b) Rename the parameter labels
   themselves before 1.0, so the host says the same. The same question applies to the restart
   policy, which keeps "Clean / Precondition / Authentic" in both options.
4. **Cutoff in Hz (first-release scope, 8.11).** (a) **The parameter's own text becomes Hz,
   computed for the part's chip model and variation with the chip filter's own curve, followed by
   the register number ("2.4 kHz (1100)"); typed values may be Hz or a plain register number. Host
   and editor show the same text (recommended: the editor's "one text" rule, 9.2.1).** (b) Only the
   editor shows Hz; the host keeps register numbers 0 to 2047.
5. **The table in the first release.** (a) **A text editor with Apply, Revert and Clear, mistakes
   listed by line while you type, and a read-only picture of what the table plays (recommended).**
   (b) View only: the text read-only plus the picture; editing waits for the graphical table
   editor (S6).
6. **"Set by table" marks.** (a) **Controls whose value the sound's table writes at every note
   carry a small "SET BY TABLE" mark and a caption with the table's value (recommended).** (b) No
   marks; only the Table page tells. Without marks a player moves, for example, the Pulse width of
   a sound whose table sets the width, and hears no change.
7. **Where the chip clock goes.** `chip.clock` is the one B-Side parameter for both parts. (a)
   **In the step-speed panel of the Table page, labelled "both parts", next to the Fixed rate it
   sets (recommended).** (b) On the Play page, beside the keyboard layout, where the other
   whole-instrument settings are; far from the Fixed rate.

## The pages and why this split

| # | Page | Kind | Purpose | Controls | Wireframes |
|---|---|---|---|---|---|
| 1 | Oscillators | part page | the three sound sources: wave, pitch, pulse width, sync, ring, loudness envelope | 30 per part | `01a-oscillators-lower.png`, `01b-oscillators-upper.png` |
| 2 | Filter + Chip | part page | the filter, what goes through it, the chip model and its settings | 15 per part | `02-filter-chip.png` |
| 3 | Table | part page | how fast the table steps (F8), what it plays, its text, live offsets, note start | 8 per part + the clock | `03a-table-fixed.png`, `03b-table-tempo.png`, `03c-table-free.png`, `03d-table-error.png` |
| 4 | Play | global page | keyboard layout, and how each part is played | 3 + 11 per part | `04-play.png` |
| 5 | Arp + Seq | global page | the shared arpeggiator and step sequencer | 58 | `05a-arp.png`, `05b-seq.png` |
| 6 | Effects | global page | the shared chorus, delay and reverb; output settings | 11 (+ 2 in the popover) | `06-effects.png` |
| 7 | Browser | global page | the bank of 64, loading and saving | none | `07-browser.png` |

- **Why not the working list (Chip, Table, Play, Arp + Seq, Effects, Browser):** a single Chip page
  would hold 45 controls per part. Vintage's pages hold 9 to 16 primary controls (plus the step
  grid); the owner asked for one purpose per page, and a page that needs scrolling or inner tabs
  is two pages.
- **Why the envelopes stay in the oscillator strips:** on the chip each oscillator has its own
  envelope; together they make one complete voice. A separate Envelopes page would show three
  envelopes away from the waves they shape. Thirty controls in three identical strips read like
  ten (the Arp + Seq page has 58 for the same reason).
- **Why Filter + Chip:** the chip model changes the filter curve (Model A shifts with its
  variation and distorts; Model B is clean). Putting them on one page lets the curve show what the
  model does, with the other model drawn dashed for comparison.
- **Why a Table page:** the table is what makes a chip sound move (arpeggios, drums, sweeps). It
  needs room for the step speed, a picture over time and the text.
- **Same frame as Vintage:** top bar, page rail with the product name block ("EXITIUM / B-Side /
  version", 9.3.8), part switch and part tint on part pages, help line and bubbles, size menu,
  output popover. Seven rail buttons, as in Vintage, so the name block keeps its room.
- **Vintage's pages reused with B-Side's contents:** Arp + Seq, Effects and Browser are the same
  shared-shell functions with the same parameter IDs, ranges and defaults (checked:
  `source/common/params/FxArpParams.*`, `GlobalParams.*`; B-Side's layout adds them through the
  same appenders). They are drawn as in Vintage. Play keeps Vintage's keyboard panel; its part
  panels differ because the per-part playing parameters differ (below). B-Side has no
  `global.vintage`, so Play has no Character panel.

## Pages in detail

`<p>` = the edited part (`lower` or `upper`). Captions differ from the parameter's choice labels
only where listed. All value text is the parameter's own (9.2.1).

### 1 Oscillators (part page; 30 per part)

Three identical strips, one per oscillator (N = 1, 2, 3). The source of sync and ring is named on
the button: oscillator 1 listens to 3, 2 to 1, 3 to 2 (the chip's wiring).

| Panel | Label | ID | Control | Notes |
|---|---|---|---|---|
| Oscillator N | (picture) | | scope | the wave over two cycles, with the pulse width; "Off: silent (its pitch can still drive sync or ring)" |
| | Waveform | `<p>.oscN.wave` | segmented, two rows (5 + 4) | Off, Triangle, Saw, Pulse, Noise / Tri+Saw, Tri+Pulse, Saw+Pulse, Tri+Saw+Pulse |
| | Coarse tune (semitones) | `<p>.oscN.coarse` | bipolar slider, stepped | |
| | Fine tune | `<p>.oscN.fine` | bipolar slider | |
| | Pulse width | `<p>.oscN.pw` | slider | inactive unless the wave contains Pulse |
| | Sync to Osc M | `<p>.oscN.sync` | toggle | |
| | Ring by Osc M | `<p>.oscN.ring` | toggle | inactive unless the wave contains Triangle |
| Loudness envelope | Attack, Decay, Sustain, Release | `<p>.oscN.attack` `.decay` `.sustain` `.release` | 4 stepped sliders (2 x 2) | envelope picture above with four handles; inactive while the wave is Off and the table does not play this oscillator |

The strip header says where the oscillator goes ("goes through the filter" / "goes direct"); the
switch itself is on Filter + Chip. "SET BY TABLE" marks (decision 6) sit beside Waveform, Pulse
width and the envelope when the table writes them, with a caption of the table's value
("Table at each note: A 2 ms, D 750 ms, S 10, R 750 ms").

### 2 Filter + Chip (part page; 15 per part)

| Panel | Label | ID | Control | Notes |
|---|---|---|---|---|
| Filter | Passes: Low, Band, High | `<p>.filter.mode` | three toggles bound to one choice (new, small) | the 8 choices are the 8 combinations; all off = "Off" |
| | (picture) | | filter curve, handle | dot: x = cutoff, y = resonance (secondary bindings); dashed: the other model |
| | Cutoff | `<p>.filter.cutoff` | slider | "2.4 kHz (1100)" (decision 4) |
| | Resonance | `<p>.filter.resonance` | slider, stepped | |
| | Key follow | `<p>.filter.key_follow` | slider | |
| | Playing softer closes the filter by | `<p>.vel.cutoff` | slider | |
| | Filter for | `<p>.filter.topology` | segmented | "Per note", "Shared"; a sentence beside it |
| What goes through the filter | Osc 1, 2, 3 | `<p>.osc1.filter` `.osc2.filter` `.osc3.filter` | segmented each | "Direct", "Filter" (Off, On); drawn as the signal path into the filter and the volume |
| | Osc 3 when direct | `<p>.osc3.mute` | segmented | "Heard", "Silent" (Off, On); inactive while oscillator 3 goes through the filter |
| Chip | Model | `<p>.chip.model` | segmented, large | with a sentence on what each model does |
| | Chip variation (Model A only) | `<p>.chip.variation` | slider | inactive on Model B |
| | Chip volume | `<p>.chip.volume` | slider, stepped | |
| | Volume click | `<p>.chip.volume_dc` | segmented | Off, On |
| | Resolution | `<p>.chip.resolution` | segmented | Smooth, Authentic |

The filter controls (all but "Filter for") are inactive while no oscillator goes through the
filter, neither by the switches nor by the table's `route` command. The panel notes that Model,
Filter for, Resolution and Volume click fade the part's notes for 3 ms (8.21.1, "Structural
switches").

### 3 Table (part page; 8 per part + `chip.clock`)

| Panel | Label | ID | Control | Notes |
|---|---|---|---|---|
| Step speed | (mode) | `<p>.tick.rate` | segmented, large | "Fixed rate", "Free rate", "Follow tempo" (decision 3), with a sentence that gives the real figures |
| | Fixed rate (chip clock, both parts) | `chip.clock` | segmented | "50 per second", "60 per second" (decision 7) |
| | Steps per beat | `<p>.tick.sync` | segmented | "6", "12", "24", "48"; inactive unless Follow tempo |
| | Free rate (steps per second) | `<p>.tick.free_hz` | slider (exponential, as the parameter) | inactive unless Free rate |
| | Speed multiplier | `<p>.tick.mult` | segmented | x1 to x8, active in all modes |
| Shape the table | Pulse width offset | `<p>.macro.pw_offset` | bipolar slider | |
| | Cutoff offset | `<p>.macro.cutoff_offset` | bipolar slider | |
| | Sweep depth | `<p>.macro.sweep_depth` | slider | inactive while the table has no `sweep` or `pingpong` |
| | How each note starts | `<p>.restart.policy` | segmented | with a sentence for the chosen policy |
| What the table plays | (picture) | | timeline | lanes Osc 1-3 (pitch steps, gate, wave), pulse widths, filter; beat lines; key release |
| Table text | (text) | | text editor | Apply, Revert, Clear; status chip; mistakes listed; size against the limits |

- The step-speed panel and Sweep depth are inactive (still editable) while the part has no
  table: the picture then says "This sound has no table: every note follows the Oscillators and
  Filter + Chip pages." The pulse width and cutoff offsets stay active: they also move the
  controls' own values (8.21.1), and the note start applies to every note.
- `chip.clock` is never shown inactive: it also sets how fast the chip's envelopes run.
- The layout is the same in the three step-speed modes; only the dimming, the sentence and the
  picture change (03a, 03b, 03c).

### 4 Play (global page; 3 + 11 per part)

| Panel | Label | ID | Control | Notes |
|---|---|---|---|---|
| Keyboard layout | Whole / Dual / Split | `key.mode` | segmented | as Vintage |
| | Split key | `key.split_point` | keyboard strip pill | as Vintage; the keys play notes |
| | Balance Lower <-> Upper | `mix.balance` | bipolar slider | as Vintage |
| Lower part / Upper part | Voices | `<p>.assign.mode` | segmented | as Vintage |
| | Unison voices | `<p>.assign.unison_voices` | segmented | as Vintage |
| | Unison detune | `<p>.unison.detune` | slider | as Vintage |
| | Glide time | `<p>.porta.time` | slider | as Vintage |
| | Glide | `<p>.porta.mode` | segmented | "Always", "Legato only" |
| | Pitch bend range | `<p>.bend.range` | slider (stepped) | as Vintage |
| | Mod wheel vibrato | `<p>.mod.wheel_vibrato` | slider | Vintage's is `mod.wheel_vco` |
| | Vibrato speed | `<p>.vibrato.rate` | slider | B-Side only |
| | Playing softer makes it quieter by | `<p>.vel.volume` | slider | on Vintage's Envelopes page there |
| | Pan L <-> R | `<p>.mix.pan` | bipolar slider | as Vintage |
| | Level | `<p>.mix.level` | slider | B-Side only (Vintage's level is on Sound) |
| | Table steps | | display line, link | "Fixed rate, 50 per second (20 ms)"; opens the Table page for that part (F8) |

### 5 Arp + Seq, 6 Effects, 7 Browser (global pages, shared)

- **Arp + Seq:** Vintage's page unchanged (9.3.5: `arp.*`, `seq.length`, `seq.stepNN.*`). One
  added display line under the top switch: "Arpeggios inside a sound (its table) are timed on the
  Table page >". `arp.tempo`'s help text says that it is also the tempo of a table that follows
  the tempo while the host is stopped (`BSideProcessor::hostOrArpTempo`).
- **Effects:** Vintage's page unchanged (9.3.6), with the output popover (`master.limiter`,
  `master.limiter.ceiling`) and Master in the top bar (9.3.8).
- **Browser:** Vintage's page unchanged (9.3.7) with B-Side's bank and its nine categories (Init,
  Lead, Bass, Arpeggio, Percussion, Pad, Sound FX, Dual, Split). One added line in the detail panel:
  the selected program's step speed, read with the existing `slotValue` (both parts' when the
  program is Dual or Split). Tone loads and tone files carry the tone's table already
  (`applyTone`, 8.8); their help texts say so.

## How decision F8 is met

The requirement: the step rate of table arpeggios is a clear switch in B-Side's own editor, where
the arpeggio programs are played, understandable without knowing what a "tick" is.

- **A clear switch:** three large segments, "Fixed rate", "Free rate", "Follow tempo", the first
  control of the Table page (top left). The parameter names stay as they are in the host
  (decision 3).
- **Plain words instead of "tick":** the panel is called "Step speed: how fast the table runs";
  a sentence under the switch gives the real figures for the chosen mode, for example "Fixed rate:
  the table steps 50 times a second (20 ms each), as on the original machines. It does not follow
  your song's tempo." or "Follow tempo: the steps follow your song's tempo. 12 per beat at 128 bpm
  (from the host) = 25.6 steps a second." The figures come from the engine's own
  `engine::tickPeriodCycles` with the chip clock and the tempo the engine uses (host tempo while
  it plays, else `arp.tempo`).
- **Seen, not only read:** the timeline draws the song's beats over the table's steps. At a fixed
  or free rate the dashed beat lines drift against the steps; when it follows the tempo the beat
  lines are solid and fall on steps. Each note starts its own steps (8.6.1), so the picture shows
  a note played on a beat.
- **Visible without hunting:** the Table page is one click from every page; the Play page shows
  each part's step speed in words with a link to the Table page; the Arp + Seq page points to it
  for "arpeggios inside a sound"; the Browser shows a program's step speed before it is loaded.
  Option (b) of decision 2 would add a switch in the top bar.
- **All four parameters stay host-automatable** and follow automation and program changes live,
  like every control (9.1.5).

## The table in the first release

**Seen:** the text exactly as stored (8.14: tables are kept as the user wrote them, comments and
label names included) and a timeline of what it plays. **Edited (decision 5 (a)):**

| Step | Behaviour | API |
|---|---|---|
| Open | the text is `PresetManager::currentTable (part)` | existing |
| Type | the text is a local copy; it is checked 150 ms after the last key with the table reader, and up to 8 messages are listed under the text ("line L, column C: what (expected what)", then "and N more"; 8.6.5); each mistake is marked in its line; a click on a message moves the cursor there | `bs::validateTableText` (existing, message thread, linear time, bounded input) |
| Apply (button, Cmd+Enter / Ctrl+Enter) | only when the text has no mistakes: `setTable (part, lines)`; the status chip says "Applied"; the program counts as changed unless the canonical form is the same (8.14) | `PresetManager::setTable` (existing) |
| Revert | the text becomes the applied table again | `currentTable` |
| Clear | empties the text; after Apply the part has no table | `setTable (part, {})` |
| A new table arrives (program, tone, session, host program change) | unedited text is replaced at once. Edited text is kept, and a bar above it says "This part got a new table. Show the new table / Keep my edits"; it asks nothing modal, so a host program change never blocks | `PresetManager::changes()` |
| A session's table could not be read | a red bar: "The table saved in this session could not be read: message. This part plays without a table." | `PresetManager::tableError (part)` (existing) |
| Limits | the footer shows lines and bytes against 1024 lines and 32 768 bytes (8.14) | — |

While the text has mistakes, Apply is unavailable and the sound keeps the last applied table: a
typo never silences a part (03d). Keyboard: Tab inserts four spaces inside the text; Esc leaves
the text so that Tab moves the focus again (9.2.5).

**Left to the graphical table editor (S6, later):** editing rows with the mouse (draw pitch steps,
pick waves per step, drag loops and labels), inserting and deleting rows, per-lane views, copy and
paste of lanes, templates, loading and saving `.bstable` files on their own (tone files already
carry a table), a live marker of the step that plays (it needs a new field in `UiFeed`, written by
the audio thread), and keeping the text of a session table that could not be read (the manager
keeps only the error today).

## Pictures (graphs)

Every picture is computed on the message thread, only when one of its inputs changed (mirror tick
or `PresetManager::changes()`), by the engine's own JUCE-free code, as 9.4 requires. None touches
the audio thread or adds anything to it.

| Picture | Shows | Computed from | Notes |
|---|---|---|---|
| Oscillator scope (x3) | two cycles of the wave at the pulse width; ring and sync drawn from the source's pitch ratio | `chip/Waveforms.h` (the chip's own wave and ring rule) and `CombinedWaveforms` (combined waves of the part's model), with the three accumulators run offline at the oscillators' relative pitches (coarse, fine) | new (medium-large) |
| Loudness envelope (x3) | the ADSR on the sliders' scale, with four handles | the chip's envelope rule (8.15.4) run offline at a display rate; the times from `map::envNominalMs` | reuses `EnvelopeView` with a new picture model |
| Filter curve | magnitude over 20 Hz - 20 kHz for mode, cutoff, resonance; the other model dashed | `chip::Filter`'s linear response (`Filter::response`), from a `Filter` the page prepares once per model at a display rate (preparing costs up to 8 ms: done when the page opens or the model changes, never per tick); Hz labels from `Filter::cutoffCurveHz` | reuses `ResponseCurveView`; small-signal, like Vintage's (Model A's distortion is not drawn) |
| Signal path | which oscillators go through the filter | the three `oscN.filter` and the table's `route` | new (small) |
| Table timeline | per step: pitch (relative steps), gate, wave, pulse width, cutoff; key release; beats | the compiled table run offline by `engine::ProgramEngine` into a recording `ProgramSink` (both JUCE-free; the S2c tests drive them the same way) for a fixed number of steps, note-off at a fixed step; step period from `engine::tickPeriodCycles`; beats from `UiFeed::hostBpm` / `hostPlaying` or `arp.tempo` | new (large) |
| Step-speed sentence | steps per second, ms per step | `engine::tickPeriodCycles` and the chip clock | new (small) |
| SET BY TABLE marks | which controls the table overrides | the compiled program's lanes and commands (wave lane: wave, sync, ring; `adsr`: envelope; `pitch =note`: coarse and fine; pulse lane: width; filter lane: cutoff, resonance, mode, route, volume) | new (medium) |
| Keyboard strip, arpeggiator preview, step grid, effect pictures, meters | as Vintage | as Vintage (9.4) | reused |

Wireframe figures that depend on the analog model (the Hz values, the curve shapes) are
illustrations; the editor computes them as above.

## Components: reused and new

Reused unchanged from `source/common/ui`: `Theme`, `ParamMirror`, `ParamHandle`, the models,
`Slider`, `SegmentedSwitch`, `Toggle`, `StepTypeToggle`, `PowerSwitch`, `Panel`, `GraphView`,
`ResponseCurveView`, `ScopeView` (fed with the chip scope's samples), `EnvelopeView`, `PianoRollView`,
`KeyboardStrip`, `StepGrid`, `FxViews`, the frame (`EditorFrame`, top bar, page rail, part
switch, help line, help bubble, meter, output popover, product name), `HelpTexts` (given B-Side's
file), `ControlRegistry`.

| New or changed | What | Size |
|---|---|---|
| B-Side editor shell | `BSideEditor`, page list and names (saved by name, 9.1.3), embedding `bside-help-texts.md`, the registry test for 204 parameters | medium |
| Shared pages | Arp + Seq, Effects and Browser move from `source/vintage/ui` to `source/common/ui` unchanged (Vintage's layout snapshots must stay identical); Play splits into the shared keyboard panel and an instrument's part panels; two optional display lines (Arp + Seq pointer, Browser step speed) | medium |
| Oscillators page | three strips; `SegmentedSwitch` laid out in two rows (small change); chip scope model (medium-large); chip envelope picture model (small-medium) | medium + the models |
| Filter + Chip page | mode as three toggles on one choice (small); signal-path view (small-medium); chip filter response adapter (small-medium) | medium |
| Cutoff text in Hz (decision 4) | text and parsing in `ParameterLayout.cpp` from `Filter::cutoffCurveHz` and its inverse (bisection, any thread) | small |
| Table page | step-speed panel and sentence (small); timeline view with the offline engine run (large); text editor: line numbers, mistake marks, the message list, Apply/Revert/Clear, the "new table" bar (large) | large |
| Text editor component | `juce::CodeEditorComponent` with a small tokeniser gives line numbers, colouring and undo, but lives in `juce_gui_extra`, which `common/ui` does not use today (9.1.1: `juce_gui_basics` only); the alternative is `juce::TextEditor` plus a painted gutter. A contract choice, not an owner question | part of the above |
| SET BY TABLE marks (decision 6) | the analysis of the compiled table, and a display-only mark on `BoundComponent` (a small change to a shared class) | medium |
| Play "Table steps" line | display text and a link that sets page and part (`EditorState`) | small |

## Parameter → page

All 204 parameters have a primary control. **Shown: 204. Deliberately not shown: 0.**

| Page | Parameters | Count |
|---|---|---|
| Oscillators | `<p>.oscN.wave`, `.coarse`, `.fine`, `.pw`, `.sync`, `.ring`, `.attack`, `.decay`, `.sustain`, `.release` (N = 1..3) | 30 x 2 = 60 |
| Filter + Chip | `<p>.filter.mode`, `.cutoff`, `.resonance`, `.key_follow`, `.topology`; `<p>.vel.cutoff`; `<p>.osc1.filter`, `.osc2.filter`, `.osc3.filter`; `<p>.osc3.mute`; `<p>.chip.model`, `.variation`, `.volume`, `.volume_dc`, `.resolution` | 15 x 2 = 30 |
| Table | `<p>.tick.rate`, `.sync`, `.free_hz`, `.mult`; `<p>.macro.pw_offset`, `.cutoff_offset`, `.sweep_depth`; `<p>.restart.policy`; `chip.clock` | 8 x 2 + 1 = 17 |
| Play | `key.mode`, `key.split_point`, `mix.balance`; `<p>.assign.mode`, `.assign.unison_voices`, `.unison.detune`, `.porta.time`, `.porta.mode`, `.bend.range`, `.mod.wheel_vibrato`, `.vibrato.rate`, `.vel.volume`, `.mix.pan`, `.mix.level` | 3 + 11 x 2 = 25 |
| Arp + Seq | `arp.mode`, `.target`, `.pattern`, `.octaves`, `.rate`, `.gate`, `.swing`, `.hold`, `.tempo`; `seq.length`; `seq.stepNN.note`, `.type`, `.velocity` (16 steps) | 58 |
| Effects | `fx.chorus.mode`, `.mix`; `fx.delay.ping_pong`, `.time`, `.feedback`, `.damping`, `.level`; `fx.reverb.predelay`, `.decay`, `.damping`, `.level` | 11 |
| Top bar | `master.volume` | 1 |
| Output popover | `master.limiter`, `master.limiter.ceiling` | 2 |
| **Total** | per part 64 x 2 = 128; global 76 | **204** |

Every per-part suffix appears on exactly one of Oscillators, Filter + Chip, Table, Play
(30 + 15 + 8 + 11 = 64), as Vintage's registry test requires for its pages.

## Inactive rules (display only; values stay editable)

| Control(s) | Inactive when |
|---|---|
| `<p>.oscN.pw` | the wave has no Pulse (Off, Triangle, Saw, Noise, Tri+Saw) |
| `<p>.oscN.ring` | the wave has no Triangle (Off, Saw, Pulse, Noise, Saw+Pulse) |
| `<p>.oscN.attack` … `.release` | the wave is Off and the table has no rows in that oscillator's wave lane |
| `<p>.osc3.mute` | `<p>.osc3.filter` is On |
| `<p>.filter.*` except `.topology`, and `<p>.vel.cutoff` | no oscillator goes through the filter (switches and the table's `route`) |
| `<p>.chip.variation` | `<p>.chip.model` is Model B |
| `<p>.tick.sync` / `<p>.tick.free_hz` | `<p>.tick.rate` is not Tempo / not Free |
| `<p>.tick.*` | the part has no table |
| `<p>.macro.sweep_depth` | the part has no table, or the table has no `sweep` or `pingpong` |
| `<p>.assign.unison_voices`, `<p>.unison.detune`, `<p>.porta.mode`, `key.split_point`, `mix.balance`, effects, limiter, arp/seq | as Vintage (9.3.9) |
| part pages for Upper | `key.mode` is Whole (banner, as Vintage) |

## Later steps (S5): where they would go

Not designed now, and nothing in this layout blocks them.

| S5 item | Place |
|---|---|
| Shared Chip layout (several notes on one chip, voice limit) | Filter + Chip: "Filter for" becomes a layout row (Per note / Shared filter / Shared chip); the voice limit joins Voices on Play |
| Chord into one voice (`key1` to `key3` pitches) | the table text accepts them (the reader rejects them until S5); the timeline gets the three keys; Play's Voices may get a fourth choice |
| Look-ahead restart | a fourth segment in "How each note starts" (the row has room), with the latency in its sentence |
| Kit mode (key ranges to sub-tables) | Table page: a key-range chooser above the text and the timeline; Play's keyboard strip shows the ranges |
| Global tick phase | Step speed panel: a row "Steps start: with each note / on the song's beat" (the offsets panel below has room to give) |

## Regenerating the pictures

The sources are `docs/ui/wireframes/bside/src/*.html` with `wire.css`, `wire.js` (frame and controls)
and `pages.js` (the oscillator strip, the Table page, the Arp + Seq top). They use no network and no
installed package. Render all pictures, or some:

```
docs/ui/wireframes/bside/src/render.sh
docs/ui/wireframes/bside/src/render.sh 03a-table-fixed.html
```

The script runs the Google Chrome already installed on the Mac in headless mode
(`--headless=new --window-size=1600,884 --force-device-scale-factor=1`) with a throw-away profile,
and writes `docs/ui/wireframes/bside/NN-name.png`. Set `CHROME` to another Chrome or Chromium
executable if needed. Fonts: Helvetica Neue and Menlo (macOS system fonts); another system gives
the same layout with other glyphs.

## Not determined, and limits of this design

- **Hz values and curve shapes in the wireframes are illustrations,** not computed by the chip
  filter (no build was made for this design). The scope's combined waves and the envelope curve
  shape are drawn approximately; the editor draws them from the chip's own code.
- **Table reader message wording** in 03d follows the reader's pattern (`TableReader.cpp`); the
  list of commands in the "expected" part and the wording of the range message are written from
  the source, not from a run.
- **Filter response for the picture:** whether `chip::Filter` can give its linear response
  without a full `prepare` for each model was not checked; the design assumes one prepared filter
  per model, kept by the page.
- **Text editor component:** `CodeEditorComponent` needs `juce_gui_extra` (see Components).
- **Wireframes show the top bar as built in Vintage** (slot, bank, name menu, Load..., Save...,
  meter, Master, LIMIT, Size), not the round-3 wireframes' bar; the version in the name block is
  the planned release version 0.10.0 (F2); the build reports 0.9.0 today.
