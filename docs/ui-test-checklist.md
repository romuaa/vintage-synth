# Manual test checklist (plugin host)

Hands-on checks in JUCE's AudioPluginHost (`scripts/dev-host.sh`, see README "Try it in a plugin
host"), before testing in real DAWs. From M7a the plugin shows its own editor (contract:
`docs/architecture.md` section 9); the general sections apply to every editor, "Custom editor" to
the M7 one. Each line is one check with its expected result.

The host has no CPU meter: use Activity Monitor, and `voice_bench` for budgeting.

## B-Side (chip synth)
Open it with `scripts/dev-host.sh --plugin bside` (the "Exitium B-Side" node); the general sections below apply too.
Lines marked **(host)** can only be checked by a person in a host; the rest are also covered by tests.

**Sound and programs**
- Play keys on Init: a pulse tone per note, up to 16 notes at once, no clicks. Pitch bend moves it.
- Load one program of each kind (a lead, a bass, a table arpeggio, a drum, a pad, the Dual program B7 and the Split program B8):
  each sounds like its name; changing program while holding keys fades the part without a click and leaves no hanging note.
- Set Key Mode to Split or Dual: each part plays its own sound; the split point and balance act.
- Save a program and a bank: files end in `.bsprog` and `.bsbank`, in `Documents/Exitium/B-Side/`. A Vintage Synth file
  refuses to load, and the other way round.
- Bypass while holding a chord: it fades out and stays silent; un-bypass: nothing hangs. Save the session and reload it: all
  values come back, both plugins in one project are independent.

**Oscillators** (Lower and Upper: use the part switch)
- Change a waveform: the picture follows; Pulse width is dimmed unless the wave has Pulse, Ring unless it has Triangle.
- Load "Major Steps": Oscillator 1 shows a small "SET BY TABLE" badge beside the Waveform and Pulse width labels, and one line
  "SET BY TABLE table: sync off, ring off" under the Sync and Ring buttons; the line under each control names the table's value
  (Pulse width: "table: 25.0 %"), and the control's own value stays visible. The controls stay editable. Load an Init program:
  the marks go.
- Type and apply on the Table page `[wave1]` / `    gate on ticks 40` / `    wave saw+gate =72` / `    wave saw+gate +0`: under
  Waveform "table from step 41: Saw", under the tuning "table from step 41: C5, fixed pitch, then follows the key". Play C4 and
  C5: the first 40 steps follow the key at the control's tuning, then one step is C5 for both keys, then they follow the key.
- A table that toggles only sync (`l:` / `    wave saw+gate` / `    wave saw+sync+gate` / `    jump l`): Waveform says "table: Saw"
  with no "moves", the sync and ring line "table: sync off, then moves; ring off".
- Hover each kind of badge and its line: a value the table sets says "The table sets this value ..."; a cutoff the table only
  sweeps says "The table moves this value ..."; Key follow and Playing softer with a `cutoff` at the table's start say "This
  control has no effect now ...". Press and drag on a badge: the slider moves as when dragged beside it.
- Marks with different tables on both parts: load "Short Kick", then load the tone of "Major Steps" into Upper (Browser): Lower
  and Upper each show their own table's marks; switch parts with the part switch and check both. Load another tone: they follow.
- No mark covers a value, a button or another mark at 75 %, 100 % and 200 %, on Oscillators and Filter + Chip.
- Drag the envelope dots and use the arrow keys on a focused dot: the four sliders follow.
- While this page is open, automate Pulse width or Coarse tune from the host **(host)**: the control and the picture follow smoothly.

**Filter + Chip**
- Drag the dot on the curve: cutoff left and right, resonance up and down. Arrow keys: Left and Right move the cutoff, Up and Down
  move the resonance by one step.
- Switch Model: the Hz text of the cutoff changes. A host may show the old Hz until it redraws **(host)**.
- Set all three oscillators to Direct: Passes, Cutoff, Resonance, Key follow and Playing softer are dimmed. Load a program
  whose table uses `route` (or type one): they are active again, and the routing picture says the table can change the routing.
- A table with a `cutoff` command at its start ("Ring Bass"): Cutoff is marked with the written value, Key follow and Playing
  softer say "no effect". A table that only sweeps the cutoff ("Narrow Band Lead"): Cutoff says "the table moves it from here"
  and Key follow and Playing softer are not marked.
- Model A: the line "On Model A a higher number can give a lower Hz." shows under the Cutoff; on Model B it is hidden.

**Table**
- The three step speeds (Fixed rate, Free rate, Follow tempo): the sentence and the figures follow. Under Follow tempo, change the
  host tempo while it plays **(host)**: the steps per second change; stopped, the tempo of the Arp + Seq page is used.
- A sound with no table: the step-speed controls are dimmed; the offsets and "How each note starts" stay active.
- Table text, typing **(host)**: letters, digits, space, Return, arrows, Backspace, Tab (puts in spaces), Esc (leaves the text, the
  next Tab moves on), Cmd/Ctrl+Z (undo), Cmd/Ctrl+Return (Apply), Cmd/Ctrl+3 (keeps working inside the text). Check that the host's
  transport key (usually Space) still works after you click in the plugin outside the text, and does not start playback while you type.
- Type a mistake: the status chip says "Not applied", the list names line and column, a click or Return on a message jumps there,
  Apply is off. Fix it: Apply works and the sound changes.
- Change program while the text has unapplied edits **(host)**: the edits are kept and a bar tells you; Revert brings back the table.
- Close and reopen the window: unapplied text is still there; save the session and reload: it is not saved.

**Play**
- The line "Table steps: ..." of each part and "Table page >" (a click or Enter opens the Table page of that part).
- Key Mode Whole, Upper part selected: a banner says "Upper is not heard in Whole mode" and points to Dual or Split on Play.

**Editor window (B-Side)**
- Cmd/Ctrl+1 to 7 open the seven pages in rail order (also while typing in the table text).
- Close and reopen the window, and save and reload the session **(host)**: the editor opens on the page, part and size it had.
- Two instances in one project **(host)**: each has its own page, part, size, marks and table text; editing one does not move the other.
- Sizes: use the Size menu from 75 % to 200 %: nothing overlaps or is cut off on any page; the layout keeps its proportions.

**Arp + Seq, Effects, Browser**
- The Arp + Seq note about arpeggios inside a sound opens the Table page. In the Browser, select a program: "Step speed (table)"
  shows Fixed rate, Free rate, or Follow tempo without figures.

**Screen reader** **(host)**
- With a screen reader, walk each page by Tab: every control says what it is, which part, and its value; the pictures say what
  they show now; the mistake list reads each message and "press" jumps to the place.

## Editor window
- Open and close the editor 50 times quickly: no crash, no memory growth, it reopens at the same size.
- Resize the editor (when resizable) and the host window: the layout follows, no repaint artefacts.
- Quit the host while the editor is open: clean quit.

## Custom editor (M7)
Start it with `scripts/dev-host.sh`:
- The editor opens on the Sound page at 100 % (or the largest menu size that fits the screen); the
  Size menu (top right) and the corner resizer keep the proportions; text stays sharp at 200 %;
  close and reopen the session: page, edited part and size come back.
- LOWER / UPPER: the frame line, headers, sliders and curve turn orange / teal and the text says
  "Editing: LOWER/UPPER"; with key mode Whole, editing Upper shows the warning at the right of the
  help row.
- Sound page: oscillator octave and waveform switches change the pictures above them (Pulse with
  PWM source Manual shows the width; Sync shows the restarts); the filter curve follows cutoff,
  resonance, steepness and high-pass; drag the cutoff dot (left/right cutoff, up/down resonance,
  Shift fine) and the high-pass dot; double-click a dot resets it; the dashed curve is the other
  steepness. Play a resonant saw sweep: the peak you hear is where the curve shows it.
- Signal path: "Effects > Out" opens the Effects page.
- Output: the meter moves with the sound and turns red above -0.1 dBFS; LIMIT and the chevron
  open the output popover (limiter switch, ceiling, reduction meter); Esc or a click outside closes it.
- Host automation of cutoff with the Sound page open: slider, handle and curve move together and
  show the AUTO marker; a program change moves everything at once without markers.

Live automation and program changes:
- Draw host automation for cutoff, a switch (VCF slope) and a sequencer step; play it back with the
  editor open on that page: slider, graph handle and curve, switch and step move with the sound,
  never a stale value; the "AUTO" marker appears while they move and fades after they stop.
- Same with automation on a page that is not shown, then switch to it: it shows the current values at once.
- Map a MIDI controller to cutoff in the host and turn it: the slider and filter curve follow.
- Send MIDI Program Changes, use `<` `>` and the browser: every page shows the new program's values at
  once, the name changes, the modified dot clears; master volume and limiter stay.
- Record automation by dragging a slider and a filter-curve handle (cutoff and resonance together):
  the host records one clean gesture per parameter; playing it back reproduces the move.
- Drag a slider while the host plays automation of it in Read mode: the slider follows your hand, the
  marker shows; after letting go it jumps to the automated value and the host's lane is unchanged.

Parts, pages and help:
- Switch Lower/Upper: the tint, "Editing: LOWER/UPPER" and every value change; Play, Arp + Seq,
  Effects and Browser show "whole instrument". Check it in greyscale (system colour filter): the
  edited part is still obvious from the text.
- Edit Upper in Whole mode: the banner says Upper is not heard.
- Hover every control on every page: a help bubble after about half a second, the help line at once,
  text matches the control.
- Inactive looks: unison controls outside Unison, split key outside Split, balance in Whole, ceiling
  with the limiter off, delay/reverb controls at level 0, arp controls with Arp/Seq Off.
- Every control: drag, fine drag (Shift, Cmd/Ctrl), wheel (a trackpad flick moves a switch by a step or two, not through all choices), double-click resets sliders and graph handles (on a switch it selects; reset is in the context menu), Delete does nothing, typed value (click
  the value, Enter), right-click shows the host's parameter menu where the host offers one.
- Keyboard only: Tab through the page in reading order, arrows change the focused control, Esc
  closes popovers; with the screen reader on, controls read "part, name, value".

Graphs:
- Filter: drag the cutoff/resonance handle and the high-pass handle; the sound matches the curve
  (sweep a saw with resonance: the peak is where the curve shows it); switching the slope redraws.
- Envelopes: drag each point; the times shown match the sliders; inverting Envelope 1 shows the mirrored ghost.
- LFO: drag the delay and cycle handles; the vibrato you hear starts and repeats where the graph shows.
- Arp preview: change pattern, octaves, rate, gate, swing: the preview matches what plays; hold a chord:
  the preview switches to your keys.
- Sequencer: draw steps by dragging across columns, set Rest/Tie, drag the length flag; with the host
  playing the highlighted step follows the sound.
- Effects: delay/reverb power switch turns off (level 0) and back on to the previous level.

Play page keyboard:
- Press a key: the note plays; lower in the key is louder; dragging glides one note at a time;
  dragging off the keys or releasing stops it. Switch page, close the editor or hide the window
  while a key is pressed: the note stops, nothing hangs.
- A held key is tinted in its part's colour (Dual: Lower in the upper half, Upper in the lower
  half); a sounding note shows a small bar above the octave names, also during the release tail
  and on notes the arpeggiator or sequencer plays. The bars never cover "C3", "C4", ...
- The split marker moves only by its pill (drag, arrows, wheel, double-click), not by a press on
  the keys. With the plugin bypassed, the keys play nothing.
- Program name in the top bar: a click opens the list of programs grouped by category.

Browser and files:
- Click, double-click, arrows + Enter in the grid; categories and search dim the rest; Load program,
  Load tone (Lower or Upper tone of the selected program into Lower or Upper), Save on a factory
  program (the window asks for a name; the program appears in User), Save again after an edit (no window), Save as new...,
  New blank program, and every item of More... with its real file dialog. Close the editor while a file dialog is open: no crash.

Size, screens, performance:
- Size menu 75–200 % and the corner resizer: layout identical in proportion, text sharp; the size
  comes back after reopening the session. Move the window between a normal and a HiDPI monitor.
- Two instances with open editors: independent values, meters and pages.
- Activity Monitor: editor open and idle ≤ 0.5 % of a core; 16 automated parameters + arp + meters
  ≤ 3 % at 100 % size.

## Parameters
- Move every parameter while holding a note: audible change, no clicks or zipper noise.
- Fast sweeps of cutoff, resonance and pitch while playing: no clicks, no crash, no sudden silence.
- Displayed values use the documented units (Hz, ms, cents, panel 0–10).
- Reset to default (double-click, or the host's reset): returns to the default value.

## Output level and limiter
- Hold a full-velocity chord in Dual with 16 notes per part: no harsh clipping at the default
  master volume, limiter on or off.
- Limiter on, ceiling −1 dB, master +6 dB, extreme effects (chorus II, delay and reverb at full
  level): loud but clean, no crackle; the host's output meter never passes the ceiling.
- Sweep the limiter ceiling from 0 to −12 dB and back while a loud chord sounds: the level follows
  smoothly, no clicks or zipper noise.
- Toggle the limiter while quiet material plays (below the ceiling minus 3 dB): no audible change.
- Toggle the limiter while a loud chord is being limited: the level changes smoothly (5 ms fade), no click.
- Load another program and initialise: the limiter switch and ceiling stay as set.

## State
- Set an unusual patch, File > Save, quit, relaunch, File > Open: identical sound and values.
- Two instances (duplicate the node): independent parameters, both sound, no cross-talk.

## Audio setup
- Change the buffer size (32 to 2048) while a note is held: no crash, the note continues or restarts cleanly.
- Change the sample rate (44.1 / 48 / 96 kHz) while playing: pitch stays correct, no hang.
- Switch the output device while playing: recovers without a crash.

## Playing
- 16-note chord, then a 17th note: all sound, the oldest is stolen without a click.
- Poly, Unison and Solo modes: switch while holding notes; voices release without a click.
- Pitch wheel, mod wheel and sustain pedal from a hardware controller respond as designed;
  pedal up releases the notes it was holding.
- Portamento in Always and Legato modes; unison detune from 0 to maximum.
- Toggle Bypass on the node while a note sounds: silence without a click, resumes afterwards.

## Silence and robustness
- After release the output falls to digital silence and CPU use drops.
- Unplug the MIDI keyboard or mute the input device: no crash.
- Hold a note for 10 minutes: level and pitch stay stable, CPU stays flat.
- One idle instance uses very little CPU; a 16-note chord stays within the `voice_bench` figures.
