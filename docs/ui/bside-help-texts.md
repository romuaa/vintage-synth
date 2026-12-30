# Hover help texts: Exitium B-Side

The help bubble and help line texts of B-Side's editor, in the format of `docs/ui/help-texts.md`
(`docs/architecture.md` 9.3.8). Design: `docs/ui/bside-editor-design.md`. This file is B-Side's single
source of help texts: it is embedded (target `BSideUiData`) and parsed like Vintage's file, and
`tests/bside/ui/HelpTextTests.cpp` checks it: every B-Side parameter has exactly one text, no text names an
unknown ID, every `ui.*` the editor uses exists, the page hints below are what the help line shows.

Why a file of its own: the editor's test checks each plugin's file against that plugin's
parameters. B-Side's 64 per-part parameters do not exist in Vintage Synth and Vintage's do not exist
in B-Side, so one shared file would fail both checks. The 75 shared parameters (master volume,
keyboard layout, effects, arpeggiator and sequencer, limiter) keep Vintage's wording here, word for
word, except `arp.tempo`, which also sets the tempo of a table that follows the tempo.

Format (one entry per line, nothing else on the line):

    - `<id>`: <text>

- `<part>.` stands for `lower.` and `upper.`: one entry covers both parts.
- `NN` in `seq.stepNN.*` stands for 01 … 16; the editor puts the step number into the text.
- `ui.*` entries are controls and pictures that are not parameters.
- Plain language, at most two short sentences and 170 characters, no third-party names. Every
  statement was checked against the engine code and `docs/architecture.md` section 8 (2026-11-29).
- Ranges: an envelope stage has 16 settings; attack runs from 2 ms to 8 s, decay and release from
  6 ms to 24 s (the chip's nominal times, `PartMappings.h`).

## Oscillators (per part)

- `<part>.osc1.wave`: The basic tone of oscillator 1. Triangle is soft, Saw bright, Pulse hollow, Noise a hiss; the combined waves are thinner and buzzier.
- `<part>.osc1.coarse`: Tunes oscillator 1 in semitones, up to two octaves up or down.
- `<part>.osc1.fine`: Tunes oscillator 1 up to a semitone sharp or flat. A few cents against another oscillator make the sound thicker.
- `<part>.osc1.pw`: The width of the Pulse wave: 50 % is square and hollow, narrow widths sound thin and nasal. Only waves with Pulse change.
- `<part>.osc1.attack`: How long oscillator 1 takes to reach full volume after you press a key, from 2 ms to 8 s.
- `<part>.osc1.decay`: How long oscillator 1 takes to fall from full volume to the sustain level, from 6 ms to 24 s.
- `<part>.osc1.sustain`: The volume oscillator 1 keeps while you hold the key, from 0 (silent) to 15 (full).
- `<part>.osc1.release`: How long oscillator 1 takes to fade out after you let go, from 6 ms to 24 s.
- `<part>.osc1.sync`: Restarts oscillator 1 at every cycle of oscillator 3, so oscillator 3 sets the pitch. Tune oscillator 1 higher for a tearing lead.
- `<part>.osc1.ring`: Oscillator 3 turns the triangle of oscillator 1 into a bell-like, metallic tone. Works only on waves with Triangle.
- `<part>.osc1.filter`: Filter sends oscillator 1 through the filter. Direct lets it skip the filter.
- `<part>.osc2.wave`: The basic tone of oscillator 2. Triangle is soft, Saw bright, Pulse hollow, Noise a hiss; the combined waves are thinner and buzzier.
- `<part>.osc2.coarse`: Tunes oscillator 2 in semitones, up to two octaves up or down.
- `<part>.osc2.fine`: Tunes oscillator 2 up to a semitone sharp or flat. A few cents against another oscillator make the sound thicker.
- `<part>.osc2.pw`: The width of the Pulse wave: 50 % is square and hollow, narrow widths sound thin and nasal. Only waves with Pulse change.
- `<part>.osc2.attack`: How long oscillator 2 takes to reach full volume after you press a key, from 2 ms to 8 s.
- `<part>.osc2.decay`: How long oscillator 2 takes to fall from full volume to the sustain level, from 6 ms to 24 s.
- `<part>.osc2.sustain`: The volume oscillator 2 keeps while you hold the key, from 0 (silent) to 15 (full).
- `<part>.osc2.release`: How long oscillator 2 takes to fade out after you let go, from 6 ms to 24 s.
- `<part>.osc2.sync`: Restarts oscillator 2 at every cycle of oscillator 1, so oscillator 1 sets the pitch. Tune oscillator 2 higher for a tearing lead.
- `<part>.osc2.ring`: Oscillator 1 turns the triangle of oscillator 2 into a bell-like, metallic tone. Works only on waves with Triangle.
- `<part>.osc2.filter`: Filter sends oscillator 2 through the filter. Direct lets it skip the filter.
- `<part>.osc3.wave`: The basic tone of oscillator 3. Triangle is soft, Saw bright, Pulse hollow, Noise a hiss; the combined waves are thinner and buzzier.
- `<part>.osc3.coarse`: Tunes oscillator 3 in semitones, up to two octaves up or down.
- `<part>.osc3.fine`: Tunes oscillator 3 up to a semitone sharp or flat. A few cents against another oscillator make the sound thicker.
- `<part>.osc3.pw`: The width of the Pulse wave: 50 % is square and hollow, narrow widths sound thin and nasal. Only waves with Pulse change.
- `<part>.osc3.attack`: How long oscillator 3 takes to reach full volume after you press a key, from 2 ms to 8 s.
- `<part>.osc3.decay`: How long oscillator 3 takes to fall from full volume to the sustain level, from 6 ms to 24 s.
- `<part>.osc3.sustain`: The volume oscillator 3 keeps while you hold the key, from 0 (silent) to 15 (full).
- `<part>.osc3.release`: How long oscillator 3 takes to fade out after you let go, from 6 ms to 24 s.
- `<part>.osc3.sync`: Restarts oscillator 3 at every cycle of oscillator 2, so oscillator 2 sets the pitch. Tune oscillator 3 higher for a tearing lead.
- `<part>.osc3.ring`: Oscillator 2 turns the triangle of oscillator 3 into a bell-like, metallic tone. Works only on waves with Triangle.
- `<part>.osc3.filter`: Filter sends oscillator 3 through the filter. Direct lets it skip the filter.
- `<part>.osc3.mute`: Silent mutes oscillator 3 while it goes direct, so it can drive sync or ring without being heard. No effect while it goes through the filter.

## Filter (per part)

- `<part>.filter.cutoff`: Where the filter starts to cut, in Hz and as the chip's number; lower is darker. Type 2.4k, 800 Hz or 1100: for Hz it picks the lowest number that gives it.
- `<part>.filter.resonance`: Boosts the sound right at the cutoff, from 0 to 15. High settings whistle and make filter sweeps sound vocal.
- `<part>.filter.mode`: Three toggles: Low (darker), Band (thin and nasal) and High (thin and bright). Switch on any mix; with none on, filtered oscillators go quiet.
- `<part>.filter.key_follow`: Opens the filter more on higher keys and closes it on lower keys, from middle C. No effect when the table's cutoff command sets the cutoff at the note's start.
- `<part>.filter.topology`: Per note: every note has its own filter. Shared: all notes of this part go through one filter, as on the chip, so notes colour each other.
- `<part>.vel.cutoff`: How much softer playing lowers the cutoff, so soft notes sound darker; 0 means no change. No effect when the table's cutoff command sets the cutoff at the start.

## Chip (per part, and the clock for both)

- `<part>.chip.model`: Model A has a warm filter that distorts when pushed and differs from chip to chip. Model B has a clean filter.
- `<part>.chip.variation`: Model A only: which chip you have. Each setting moves the filter curve a little, as real chips differ from each other.
- `<part>.chip.volume`: The chip's own volume, from 0 to 15. On Model A it also changes the distortion; to balance parts, use Level on the Play page.
- `<part>.chip.volume_dc`: On: changing the chip volume clicks, as on the chip (loudest on Model A), and a table can play these clicks. Off: no click.
- `<part>.chip.resolution`: Smooth: pitch, pulse width and cutoff move smoothly. Authentic: they move in the chip's own small steps.
- `chip.clock`: The chip's speed on the two kinds of original machine, for both parts. One gives about 50 table steps a second, the other about 60.

## Table: step speed, offsets and note start (per part)

- `<part>.tick.rate`: How fast this sound's table steps: Fixed rate (about 50 or 60 a second, as on the chip), Follow tempo (with the song), or Free rate (you choose).
- `<part>.tick.sync`: How many table steps fit in one beat under Follow tempo (dimmed otherwise). 12 per beat at 120 bpm is 24 steps a second.
- `<part>.tick.free_hz`: The table steps per second under Free rate, from 10 to 400 (dimmed otherwise). The song tempo does not change it.
- `<part>.tick.mult`: Multiplies the step speed in all three modes: x2 runs the table twice as fast.
- `<part>.macro.pw_offset`: Moves every pulse width of this part up or down, also the ones the table sets. Good for live changes and automation.
- `<part>.macro.cutoff_offset`: Moves the cutoff of this part up or down, also the one the table sets. Good for live filter sweeps and automation.
- `<part>.macro.sweep_depth`: Scales every sweep in the table: 100 % plays it as written, 0 % stops it. Dimmed while the table has no sweep.
- `<part>.restart.policy`: How each note starts. Clean: at once, every time; Precondition: a voice reused at once can start late, as on the chip; Authentic: only the table.

## Playing (per part)

- `<part>.assign.mode`: Poly plays chords, one chip per note. Unison stacks several chips on one note at a time; Solo plays one note at a time.
- `<part>.assign.unison_voices`: How many chips play each note in Unison mode.
- `<part>.unison.detune`: How far apart the stacked chips are tuned in Unison mode, up to 50 cents. More detune sounds wider.
- `<part>.porta.time`: How long the pitch glides from one note to the next. Off: the notes jump.
- `<part>.porta.mode`: Always glides to every note. Legato glides only when you play notes that overlap.
- `<part>.bend.range`: How far the pitch wheel bends, in semitones (12 is one octave).
- `<part>.mod.wheel_vibrato`: How much vibrato the mod wheel adds, up to 100 cents. Its speed is set by Vibrato speed.
- `<part>.vibrato.rate`: How fast the mod wheel's vibrato is, from 0.5 to 12 times a second.
- `<part>.vel.volume`: How much quieter soft notes are. At 0 every note plays at full volume.
- `<part>.mix.pan`: Moves this part left or right.
- `<part>.mix.level`: The volume of this part, from -24 to +6 dB. Use it to balance this part against the other one.

## Whole instrument

- `key.mode`: Whole: the Lower sound on all keys. Dual: both sounds on every key; Split: Lower below the split key, Upper from it upwards.
- `key.split_point`: The lowest key of the Upper part in Split mode; keys below it play Lower. Drag the Split pill to move it, and press the keys to play them.
- `mix.balance`: The volume balance between the Lower and Upper parts. No effect in Whole mode.
- `master.volume`: The overall output volume. It is saved with your session, not with a program.
- `master.limiter`: A safety net that keeps loud peaks below the ceiling. Quiet sound passes untouched.
- `master.limiter.ceiling`: The highest level the limiter lets through. Lower leaves more headroom but is quieter.

## Effects

- `fx.chorus.mode`: Off, or one of two chorus settings that make the sound wider and shimmering.
- `fx.chorus.mix`: How much of the chorus is blended in.
- `fx.delay.time`: The time between echoes, from 1 ms to 2 s.
- `fx.delay.feedback`: How many times the echo repeats. Higher settings give longer trails.
- `fx.delay.damping`: Makes each repeat darker than the one before, like a natural echo.
- `fx.delay.ping_pong`: On bounces the echoes between left and right.
- `fx.delay.level`: How loud the echoes are. At 0 the delay is off.
- `fx.reverb.predelay`: A short gap before the reverb starts, which keeps the original sound clear.
- `fx.reverb.decay`: How long the reverb takes to fade away. Long settings sound like a big hall.
- `fx.reverb.damping`: Makes the reverb tail darker, like a room with soft walls.
- `fx.reverb.level`: How loud the reverb is. At 0 the reverb is off.

## Arpeggiator and step sequencer

- `arp.mode`: Off, Arpeggiator (plays the keys you hold one at a time) or Sequencer (plays your step pattern).
- `arp.target`: Which part the arpeggiator or sequencer plays: Lower, Upper or both. A part it does not play gets your keys as usual.
- `arp.pattern`: The order the held notes play in. Up & Down does not repeat the top and bottom notes.
- `arp.octaves`: How many octaves the pattern climbs through before it starts again.
- `arp.rate`: How long each step is, as a note length at the song tempo. A triplet (T) fits three steps into the time of two.
- `arp.gate`: How long each note sounds within its step. Short is choppy, 100 % is smooth.
- `arp.swing`: Delays every second step so the rhythm bounces. 50 % is straight.
- `arp.hold`: Keeps the pattern playing after you let go. The next keys you press start a new pattern.
- `arp.tempo`: The tempo used while the host is stopped, also by a table that follows the tempo. While the host plays, its tempo is used.
- `seq.length`: How many steps play before the pattern starts again.
- `seq.stepNN.note`: The pitch of this step in semitones, counted from the lowest key you hold.
- `seq.stepNN.type`: Note plays the step, Rest stays silent, Tie holds the previous note on without a new attack.
- `seq.stepNN.velocity`: How hard this step is played. What that changes depends on the part's velocity settings.
- `ui.arp_preview`: What the arpeggiator will play for the keys you hold, or an example chord. Each block is one note: its length follows Gate, and Swing shifts every second one.
- `ui.seq_grid`: Drag a top bar for pitch, a lower bar for velocity; R rests a step, T ties it. Drag across steps to paint them, and drag the flag to set the length.
- `ui.table_arp_note`: This page plays the keys you hold. Arpeggios inside a sound come from its table: click this line to open the Table page, where their step speed is.

## The table (not parameters)

- `ui.table_text`: This part's table as text. Tab puts in spaces; Shift+Tab or Esc leaves the text; unapplied text is kept when the window closes, but not saved with the session.
- `ui.table_apply`: Uses the text as this part's table (Cmd or Ctrl+Return). If it has mistakes nothing changes: the list below shows where.
- `ui.table_revert`: Brings back the table you hear now and drops the edits you have not applied.
- `ui.table_clear`: Empties the text. After Apply the part has no table and follows its controls only.
- `ui.table_errors`: What is wrong in the text: line, column, the mistake and what was expected. Click a message to jump there.
- `ui.table_timeline`: What the table plays for a held note and after the key is released, one block per step. The lines on top are the song's beats.
- `ui.table_owned`: The table sets this value while a note plays; you can still change the control, heard whenever the table does not set it. Edit the table on the Table page.
- `ui.table_moved`: The table moves this value while a note plays, starting from where the control stands. Change the control to move the whole sweep.
- `ui.table_no_effect`: This control has no effect now: the table sets the cutoff from the start of each note. Edit the table on the Table page to change that.
- `ui.table_steps`: The step speed of this part's table (Fixed rate, Free rate or Follow tempo). Click this line, or press Enter, to open the Table page and change it.
- `ui.browser_steps`: How fast the table of the selected program steps: Fixed rate, Free rate or Follow tempo. You can change it on the Table page after loading.

## Pictures (not parameters)

- `ui.osc_scope`: The wave of this oscillator over two cycles, drawn from the chip's own wave shapes and the pulse width.
- `ui.env_graph`: The loudness of this oscillator over time. Drag the dots: they move the same values as the sliders below.
- `ui.filter_curve`: How loud each frequency comes out of the filter. On Model A it shows one held note: loud sounds and chords in the Shared filter can differ.
- `ui.routing`: Which oscillators go through the filter; Direct ones skip it. A table can change this while a note plays.

## Interface items that are not parameters

- `ui.part`: Chooses which part the Oscillators, Filter + Chip and Table pages edit. The page is tinted in that part's colour.
- `ui.page`: Opens a page. Each page does one job; your sound is not changed by switching pages.
- `ui.preset`: Click the program name to pick another, listed by category. A dot means it was changed since it was loaded.
- `ui.output`: The output level and limiter. Click to open the output settings.
- `ui.fx_power`: Switches this effect on or off by setting its level. Switching it on again brings back the last level.
- `ui.load_program`: Loads the selected program: both sounds, their tables and all settings. Volume and limiter stay as they are.
- `ui.tone_source`: Which sound of the selected program to take: its Lower or its Upper tone.
- `ui.load_tone_lower`: Puts the chosen sound and its table into your Lower part. Nothing else changes.
- `ui.load_tone_upper`: Puts the chosen sound and its table into your Upper part. Nothing else changes.
- `ui.search`: Type part of a name or category. Programs that do not match are dimmed.
- `ui.bank`: The bank shown in the grid: the factory bank, which cannot be changed, or a bank file of yours.
- `ui.category`: Shows one category of the bank. Other programs are dimmed; All shows everything.
- `ui.program_cell`: One program. Click selects it; double-click or Enter loads it, and the arrow keys move.
- `ui.save`: Stores the current program, not a cell you only selected, in its slot of your bank. From the factory bank or in no slot, it asks where to keep it.
- `ui.save_as`: Saves the current program, not a cell you only selected, or one tone: to a slot of your bank, a new bank or a file. The factory bank is never changed.
- `ui.init`: Starts a new sound: every parameter goes to its default and both tables are removed. Nothing is saved or stored; unsaved changes are asked about first.
- `ui.import_bank`: Shows a bank file of yours in the grid and loads its first program.
- `ui.export_bank`: Writes the 64 programs of the bank shown to a new bank file. The grid keeps showing this bank.
- `ui.save_tone`: Saves only the sound of the part you are editing, with its table, as a tone file. You can load it later into either part.
- `ui.load_tone_file`: Loads a tone file, with its table, into the part you are editing. Nothing else changes.
- `ui.current_program`: The program you hear now and where it is kept. A * means it has changes that are not saved there yet.
- `ui.save_what`: The program is both parts' sounds, their tables and all settings. A tone is the sound of one part, with its table.
- `ui.save_where`: Where your version goes. Factory programs cannot be changed, so it goes into a bank of yours or a file of its own.
- `ui.save_name`: The name stored with the program. It is also suggested as the file name.
- `ui.save_slot`: The slot of your bank to save into. The program in it now is named beside it and will be replaced.
- `ui.size`: Sets the window size. Saved with your session.

## Page hints (shown in the help line when nothing is hovered; kept in the page list, as in Vintage)

- Oscillators: the three oscillators of the edited part, each with its wave, pitch and loudness envelope.
- Filter + Chip: the filter, what goes through it, and the chip model of the edited part. Drag the dot on the curve.
- Table: how fast this part's table steps, what it plays, and its text.
- Play: how the two parts share the keyboard, and how each part is played. The keys play notes.
- Arp + Seq: the arpeggiator or step sequencer for the keys you hold.
- Effects: chorus, delay and reverb for the whole instrument.
- Browser: pick a program from the grid, load it or only one of its sounds, and save your own.
