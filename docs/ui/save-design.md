# Saving programs, tones and banks: design for the owner's approval (2026-12-07)

This is a **design proposal, not a contract**. It solves two items of `TODO.md` together:

- **B-2 (both plugins):** a factory program can be overwritten. It must not be: a changed factory
  program is saved as a user program.
- **T-12 (both plugins):** saving a tone file or a bank file is unclear; the editor must explain
  itself.

Nothing here changes code, file formats, parameter IDs or the saved plugin state. When the owner has
answered the decisions at the end, the orchestrator writes the rules into `docs/architecture.md`
(6b.3, 9.3.7, 9.3.8) and the implementation follows from there.

| Deliverable | Where |
|---|---|
| This note | `docs/ui/save-design.md` |
| Wireframes, today and proposed (1600 x 884, like the other wireframes) | `docs/ui/wireframes/save/*.png` |
| Their sources and the render script (headless Chrome, no plugin build) | `docs/ui/wireframes/save/src/` |

The pictures use B-Side's frame and factory bank. The top bar and the Browser page are the same code
in both plugins (`source/common/presets`, `source/common/ui/pages/BrowserPage.*`), so they show
Vintage Synth too; only the rail, the bank's names and a few help texts differ.

## Summary

- **The grid always shows what a bank holds.** Today the current slot shows the current program's
  name, so a factory slot looks overwritten after Init, a loaded or saved program file, or a host
  rename. From now on a factory slot shows its factory program, always.
- **A program that is not in a slot says so.** After loading or saving a program file (and after Init
  in the factory bank) the current program belongs to no slot: the top bar shows `--` as it already
  does for a session whose bank is missing.
- **Save never writes where the user did not choose.** "Save a copy of this bank" writes a file and
  changes nothing else. It no longer quietly turns the copy into the current bank.
- **Saving explains itself.** Save opens a small Save window that says what each choice is (program,
  tone, bank) and where it goes. After every save one sentence says what was saved, where, and what
  is current now.

## Words the user sees

The contract's terms (6b.1) stay. The editor explains them in one line wherever the user chooses:

| Word | One-line explanation in the editor | File |
|---|---|---|
| **Program** | Both parts' sounds and all settings: what the top bar shows. | `.vsprog` / `.bsprog` |
| **Tone** | The sound of one part only (Lower or Upper). B-Side: "with its table". | `.vstone` / `.bstone` |
| **Bank** | 64 programs in slots A1 to H8: what the grid shows. | `.vsbank` / `.bsbank` |
| **Factory bank** | The bank that comes with the plugin. It cannot be changed. | built in |
| **Your bank** | A bank file of yours. Save writes into it. | `.vsbank` / `.bsbank` |

---

## Today

### What was checked

The survey in `TODO.md` is **correct** in every point (details below). The built-in factory data is
never written: `PresetManager::factory` is only ever copied (`setBank`, `selectProgram`,
`restoreSessionInfo`, `resolvePendingBank` in `source/common/presets/PresetManager.cpp`), and
`storeInBank` and `renameProgram` check `status == BankStatus::User` before they write a bank file.
But the editor makes factory slots *look* overwritten in more ways than the survey lists (M1 to M12
below).

Both editors use the same code: `VintageEditor.cpp:66` and `BSideEditor.cpp:78` set
`bar.smartSave = true` and `setCompactLayout (true)`, and both build the shared `BrowserPage`.
`PresetActions::showSaveMenu` and the `smartSave == false` branch of `PresetBar` are no longer
reached from either editor; only tests call them. (`docs/decisions.md` line 1283 still says the
second plugin's bar keeps its Save menu. That is out of date.)

### Every path

The top bar is `PresetBar` (`source/common/presets/PresetBar.cpp`). The Browser is `BrowserPage`
(`source/common/ui/pages/BrowserPage.cpp`). Both call `PresetActions`
(`source/common/presets/PresetActions.cpp`), and that calls `PresetManager`.

| # | Where | Control | Calls | What it does to bank, slot, names, read-only note, session | Misleads? |
|---|---|---|---|---|---|
| T1 | top bar | `<` `>` | `selectPrevious/Next` → `selectProgram` | Loads the next stored program; slot follows; not modified. | no |
| T2 | top bar | program name menu | `PresetBar::handleProgramMenuResult` → `selectProgram` | Same as T1. | no |
| T3 | top bar | Load... > Program file... | `PresetActions::loadProgramFile` → `PresetManager::loadProgramFile` | `applyProgram (file, currentIndex, markModified = false)`: the file's program takes the **current slot**, not marked modified. The grid cell and the host list show the file's name in that slot (`slotMeta`, `programName`). The session stores it as that slot. | **M2** (factory), **M3** (user bank) |
| T4 | top bar | Load... > Bank file... | `loadBankFile` → `PresetManager::loadBankFile` | `setBank` then `selectProgram (0)`: the bank file is shown and A1 loads, **also when the current sound is modified** (no question). | M10 (not B-2; noted) |
| T5 | top bar | Load... > Tone into Lower/Upper... | `loadToneFile` | Only that part changes; slot stays; modified. | no |
| T6 | top bar | Save... | `PresetActions::save` | Linked to a slot of a user bank: `storeInBank (currentIndex)`, writes the bank file at once, **says nothing** on success. Otherwise the Save as menu (B5). | silent (M6) |
| B1 | Browser | bank chooser > Factory (read-only) | `BrowserPage::chooseBank (1)` → `setBank ({}, {})` | Shows the factory bank. A1 loads only if the sound was not modified; a modified sound **keeps its slot index**, so its name now shows in the factory slot of that index. | **M11** |
| B2 | Browser | bank chooser > Load bank file... | `chooseBank (3)` → `loadBankFile` | As T4. | M10 |
| B3 | Browser | grid double-click, Enter, Load program | `loadSelected` → `selectProgram` | As T1. | no |
| B4 | Browser | Load tone > Lower / Upper | `loadToneInto` → `applyToneFromSlot` | As T5. | no |
| B5 | Browser | Save | `PresetActions::save` | As T6. In the factory bank: the Save as menu. | M6 |
| B6 | Browser | Save as... | `PresetActions::showSaveAsMenu` | Menu: "Program file...", "Bank file (a copy of this bank)...", in a user bank also "Store in slot of this user bank" > 64 slots. | see B7, B12 |
| B7 | Browser | Save as > Program file... | `saveProgramAs` → `PresetManager::saveProgramFile` | Writes the program under the file's name. Then `current.name` = file name, **modified cleared**, **slot unchanged**. The current slot's cell, the host list and the session now show the new name in that slot. | **M1** |
| B8 | Browser | Save as > Bank file (a copy of this bank)... | `saveBankAs` → `PresetManager::saveBankFile` | Writes the **stored** 64 programs (the current program's unsaved changes are **not** in the file). Then the copy **becomes the current bank** (`status = User`, `bankFile = file`, bank renamed to the file name). Says nothing. The grid keeps the factory names; the bank label shows the file name; the read-only note disappears (`refreshState`, `readOnlyNote.setVisible (factory)`); Save now writes in place into the copy. The file name is suggested from the **program's** name (`chooseAndSave`: `r.suggestedName = presets.currentName()`). | **M4, M5, M6** |
| B9 | Browser | Export bank... | `saveBankAs` | Exactly B8 (same function). | M4, M5, M6 |
| B10 | Browser | Import... | `loadBankFile` | As T4. | M10 |
| B11 | Browser | Init (blank) | `PresetManager::initialise` | `applyProgram (Init, currentIndex, modified)`: the current slot's cell shows "Init" with the modified dot, **also in the factory bank**. | **M9** |
| B12 | Browser | Save as > Store in slot > A1 ... H8 | `storeInSlot` → `storeInBank (slot)` | User bank only: replaces the slot, writes the file, the program is now that slot. The menu names the program it replaces. Silent on success. | M6 |
| B13 | Browser | Save tone... | `saveToneAs (editedPart)` → `saveToneFile` | Writes the edited part's tone; nothing else changes. File name suggested from the **program's** name, not the part's. Silent. | M6, M13 |
| B14 | Browser | Load tone file... | `loadToneFile (editedPart)` | As T5. | no |
| H1 | host | rename program | `BiTimbralProcessor::changeProgramName` → `renameProgram` | In the factory bank: renames the **current program's displayed name**, so the factory slot's cell and the host list show the new name. In a user bank: writes the bank file. | **M12** |
| H2 | host / MIDI | program change | `requestProgram`, `pollRequests` → `selectProgram` | As T1 (a modified sound is replaced without a question, as on hardware). | no |
| S1 | host | load session | `restoreSessionInfo` | Restores slot, name, modified flag. A name changed by M1, M2, M9 or M12 comes back in the factory slot. A user bank saved outside `Banks/` (B8 lets the user pick any folder) is later reported "not found" (`createSessionInfo` stores only a plain name inside `Banks/`). | M1 to M12 persist; **M7** |

When the user is refused: `storeInBank` in the factory bank returns "The factory bank is read-only.
Save the bank to a file first; then the copy can be edited." That message sends the user down the
path of M4 and M5. This is **M8**.

### Where a user is misled

| # | What the user sees | Why it misleads |
|---|---|---|
| M1 | After "Save as > Program file", the factory slot shows the new name, without the modified dot. | It looks as if the factory slot now holds the user's program. |
| M2 | After loading a program file, the factory slot shows the file's name, not modified. | Same as M1. |
| M3 | Same in a user bank: the slot shows the file's name, not modified, but the bank file still holds the old program. | Save would overwrite the slot, but nothing marks the slot as different. |
| M4 | After saving a bank copy, the grid still shows the factory names and the read-only note is gone. | It looks as if the factory bank became editable. Save then writes "in place". |
| M5 | The copy is named after the current program (a bank called "Copper Fanfare"). The copy does not hold the current, changed sound. | The user thinks the changed program is in the bank. It is not. |
| M6 | No save says that it worked, or where the file went. | The user cannot tell what happened. |
| M7 | A bank saved outside the `Banks` folder works now, but the session reports it "not found" later. | The user learns this only when a song is reopened. |
| M8 | The refusal message tells the user to save the bank first. | That is the path of M4 and M5. |
| M9 | Init in the factory bank shows "Init" in the factory slot. | The factory slot looks replaced (the modified dot is the only hint). |
| M10 | Loading a bank file replaces a modified sound without a question. | Unsaved work is lost. This is not part of B-2. It is listed for the orchestrator (a candidate item for `TODO.md`). |
| M11 | Choosing the factory bank while the sound is modified puts that sound's name into the factory slot with the same index. | It looks as if the factory slot was replaced. |
| M12 | A host's rename shows the new name in the factory slot. | Same. Two existing tests assert this behaviour (listed under "What the change touches"). |
| M13 | A tone file is suggested under the program's name, not the part's. | "Copper Fanfare.vstone" does not say which part it holds. |

Pictures of today (in `docs/ui/wireframes/save/`): `01-today-save-as-menu.png` (the factory bank,
Save as menu open), `02-today-after-bank-copy.png` (after "Bank file (a copy of this bank)") and
`03-today-after-program-file.png` (after "Save as > Program file").

---

## Proposed

### Rules

Each rule is a testable statement. "Linked to slot s" means the current program belongs to slot s
of the bank shown (`isDetached() == false`, `currentIndex() == s`). "Unlinked" means it belongs to
no slot (`isDetached() == true`; the top bar shows `--`; this state exists today for a session
whose bank is missing).

**What banks show**

- **R1. The factory bank never changes.** For every slot of the factory bank, `slotMeta`,
  `programName`, `slotValue`, the program menu and the host program list equal the built-in factory
  program after any sequence of user, host and session actions (edit, Init, load or save any file,
  store, rename, bank switch, session restore).
- **R2. The grid shows what the bank holds, in every bank.** `slotMeta (s)` and `programName (s)`
  return the stored program's metadata, also for the current slot. The current program's name is
  shown by the top bar and by the Browser's new "Current program" line (R12), not by the grid.
  In a user bank a slot changes only when the bank file is written (store, rename), as today.

**Which slot the current program belongs to**

- **R3.** Choosing a program (`<` `>`, the program menu, the grid, host, MIDI) links it to that
  slot, unmodified.
- **R4.** Editing, loading a tone (from the grid or a tone file) keep the link and mark the program
  changed.
- **R5.** Loading a program file unlinks the program, unmodified: it is the file's program, in no
  slot. (Today it takes the current slot: M2, M3.)
- **R6.** Saving a program file unlinks the program, unmodified, with the file's name: from now on
  it is that file's program (the usual meaning of "Save as"). The slot it came from and its bank
  are unchanged. (Today: M1.)
- **R7.** Init in a user bank keeps the slot and marks it changed (as today, so Save stores the
  blank program there). Init in the factory bank unlinks it, changed. (Decision D4.)
- **R8.** Showing another bank while keeping a changed sound (the bank chooser's Factory entry)
  unlinks it, still changed. (Today: M11.)
- **R9.** A session restored in the factory bank is linked to its slot only if its saved name is
  that factory slot's name; otherwise it is unlinked, with its flag as saved. This keeps sessions
  saved by 0.9.0 and 0.10.0 that hold M1, M2, M9 or M12 from showing a changed name in a factory
  slot. It needs no new state: an unlinked program is saved as `program = -1`, as today.
- **R10.** The changed mark (`*` in the top bar, the dot in the grid) means: the sound is not stored
  where the top bar says it is (its slot, or the file it was loaded from or saved to). An unlinked
  Init is changed.

**Saving**

- **R11. Save writes in place only into a slot of your own bank.** Linked to a slot of a user bank:
  Save stores there at once and confirms (R13). In every other case (the factory bank, or unlinked)
  Save opens the Save window (D1), the same as "Save as...". Nothing is written until the user has
  chosen the place.
- **R12. A changed factory program is saved as your own program.** From the factory bank the Save
  window offers only places of your own: a slot of the bank file you have open (if any), a slot of
  another bank file of yours, a new bank file, or a program file. The factory bank is never a
  choice. Afterwards (D3 "show"): saved into a bank, the program is linked to that slot of that bank,
  which the grid now shows, unmodified. Saved as a program file: R6. In every case the factory bank
  shows exactly what it showed before (R1).
- **R13. Every save says what, where, and what is current now.** After every successful save, one
  sentence (texts below) is shown in the help line for 8 seconds or until the next hover. It names:
  what was saved (program, tone or bank copy, with its name), where (slot and bank name, or the file
  name and its folder) and what is current now. The Browser's "Current program" line always says
  what is current and where it is kept. Errors stay as today (an alert box).
- **R14. Nothing is replaced without being named first.** Before a program is stored into an
  occupied slot, the Save window shows "Replaces B3 'Glass Pad'" for the chosen slot. The guard that
  refuses a slot choice when the bank changed while the window was open stays
  (`bankChangedSince`).
- **R15. "Save a copy of this bank" changes nothing but the new file.** (Today "Export bank..." and
  "Save as > Bank file".) It writes the 64 stored programs of the bank shown to a new file. It does
  not change the bank shown, the bank name, the link, the current name or the changed mark
  (`bankGeneration` unchanged). If the current program is changed, the confirmation adds that those
  changes are not in the copy.
- **R16. A new bank file** (Save window "Into a new bank file", or the bank chooser's "New bank
  file...") holds what D2 says. The program being saved goes into the slot chosen (default A1). The
  new bank becomes the bank shown: it was made to be used, and the confirmation says so.
- **R17. Storing into a slot of another bank file of yours** reads that file with the strict reader,
  replaces the slot and writes it atomically, through the same path as `storeInBank`. A file that is
  not a bank of this plugin is refused and nothing changes. Afterwards: D3.
- **R18. Suggested file names.** Program file: the program's name. Tone file: the program's name
  and the part ("Copper Fanfare Lower"). New bank: "My bank", then "My bank 2", and so on, the
  first name not yet in `Banks/`. Copy of a bank: the bank's name plus " copy" ("Factory copy").
  A bank is never suggested under a program's name (today: M5).
- **R19. A bank file outside the `Banks` folder** is written, but the confirmation adds: "Songs find
  banks only in the Banks folder, so this one will be reported as not found when a song is
  reopened." (M7.)
  A bank file **in** the `Banks` folder whose name a song is never looked up by (one with "..",
  one starting with "-", ".", "~" or a space, a Windows device name, a character a file name
  cannot have on every system) is written too, and its confirmation is followed by: "Songs will not
  find a bank with this file name: choose a name without ".." and not starting with "-", ".", "~"
  or a space." This holds for a new bank file, a copy and storing into a bank file.
- **R20. The host cannot rename factory programs.** `changeProgramName` in the factory bank changes
  nothing (today: M12). In a user bank it works as today.
- **R21. The refusal text changes.** `storeInBank` in the factory bank returns "Factory programs
  cannot be changed. Use Save to keep your version as your own program." (M8.)

**What does not change**

- **R22.** The file formats, the parameter IDs, `stateVersion` (1) and the session's `Preset` child
  (`bankKind`, `bank`, `bankName`, `program`, `name`, `category`, `author`, `modified`) stay as they
  are. Every file saved by 0.9.0 and 0.10.0 loads as before. Every session loads to the same sound;
  only R9 may show it unlinked instead of in a factory slot. Nothing here needs an owner decision on
  compatibility: **no format or state change is needed.**

**Added on 2026-12-07 (owner decision F35)**

- **R23.** Init has its own group in the Browser, apart from saving: heading "Start from
  scratch", button "New blank program". It is not a way to save, and it no longer sits under "Save
  the program". (Owner, 2026-12-07, F35.)
- **R24.** An action that replaces the whole current sound with something the user did not pick
  from the grid asks first when the current program is changed: "New blank program" and loading a
  bank file (the top bar's "Load... > Bank file...", the Browser's "Load bank file..." and the bank
  chooser's "Load bank file..."; bug B-4). The question names the program: 'Discard your unsaved
  changes to "Copper Fanfare"?', with the buttons "Discard changes" and "Cancel"; Cancel is the
  default and changes nothing. An unchanged program is replaced without a question. The question
  is the editor's: the manager's functions and a host's calls do not ask. The question never blocks
  the host (no modal loop). (Owner, 2026-12-07, F35.)

**Added on 2026-12-07 after the independent review of the editor step** (orchestrator's calls,
for the owner's review; `docs/decisions.md`)

- **R25.** The Save window and the discard question belong to the program they were opened for.
  When the current program is replaced while one of them is open (a host or MIDI program change, a
  session restore, another editor action), the window closes and the question is dismissed as
  Cancel, nothing is saved or discarded, and the help line says: "The program changed; nothing was
  saved." (for the question: nothing is shown). An edit of a parameter does not count: the window
  stays, and Save stores the sound as it is when Save is pressed.
- **R26.** A confirmation (R13) is never cut off. While it shows, it has the whole width of the
  help row. The warning of R19 is its own message, shown after the confirmation it belongs to, for
  its own 8 seconds. Every text of the table "Confirmation texts" fits at 100 % with a bank name
  and a program name of 24 characters; a longer name is shortened in the middle, never the
  sentence's end.
- **R27.** The Banks, Programs and Tones folders are created when the user starts a save that
  suggests them (when the file dialog is about to open), so the first new bank of a new user lands
  in `Banks/` and gets no warning of R19. Nothing is created by opening the editor or by loading.
- **R28.** While the session's bank is missing or still pending, the grid shows the factory
  programs, and everything that names "the bank shown" names it "Factory": the title and suggested
  name of "Save a copy...", its confirmation and the bank name written into the copy.
- **R29.** A save that fails (the error is shown as before, nothing changes) leaves the Save
  window open, or opens it again, with the place, the slot, the part and the name as the user set
  them.
- **R30.** For a program file, the name stored is the file's name (R6): the Name field is the
  suggested file name, and a name changed in the file dialog wins.
- **Texts.** Names inside sentences are in double quotes everywhere (R14's example and the
  your-bank note included). Texts the editor adds to this note's tables: the question window's
  title "Unsaved changes"; the help line's label "SAVED" before a confirmation; "The bank changed;
  nothing was saved." and "The bank file changed; nothing was saved."; the slot menu's header
  'Save "X" into which slot? It replaces the program named.'; 'your bank "X" is unchanged' when a
  new bank is made from a bank of the user's; the your-bank note's variant "(outside the Banks
  folder)"; B-Side's `ui.init`: "Starts a new sound: every parameter goes to its default and both
  tables are removed. Nothing is saved or stored; unsaved changes are asked about first."
- **Screen reader.** What will be replaced (R14) is part of the slot chooser's description and is
  announced when it changes; the factory line of the Save window is a readable text element; the
  part switch is a group of radio buttons (9.2.2).

**Added on 2026-12-08 after the second review of the editor step**

- **The extension of a saved file** (B-23) is added behind the whole name the dialog returned
  unless it ends with it already ("Live v1.5" is written as "Live v1.5.vsbank"). When a file of
  that longer name exists, the editor asks first ('"Live v1.5.vsbank" exists already. Replace
  it?', "Cancel" the default): the system's dialog did not ask about it. "Cancel" writes nothing;
  a save that came from the Save window brings the window back with the user's choices (R29), while
  the program is still the one it was opened for; after any other save nothing more happens. Dots at
  the end of the name are dropped before the extension is added ("Three..." is written as
  "Three.vsprog"). When that question cannot be asked because another question is open, nothing is
  written and the error window says "Another question is open: nothing was saved." (R29). A name
  of nothing but dots and spaces ("...", ".vsbank") is refused: nothing is written and the error
  window says "The file needs a name." (R29).
- **R25, also without the window** (B-21). A file dialog that the Save window did not open (the
  bank chooser's "New bank file...", "Save tone file...") belongs to the program current when it
  was asked for, with the same refusal. "Save a copy..." belongs to the bank shown then: if that
  changed meanwhile, nothing is written ("The bank changed; nothing was saved.").
- **R25, made exact.** "The program it was opened for" is checked inside the manager, in the same
  step that captures the sound for the save: a save names the program it expects, and the manager
  refuses when another program is current ("The program changed; nothing was saved."). A window
  that R29 opens again belongs to the program of the window it replaces: when that program is no
  longer current, no window opens and R25's message is shown. A place that is no longer offered is
  never replaced by another one silently: the window says "Your bank is not available now; choose
  where to save." above the places.
- **R26, made exact.** A message is measured before it is shown. When it is wider than the help
  row, its names (program, bank, file) are shortened further in the middle, then the folder part
  is dropped, until it fits; the end of the sentence is never cut.
- **Message labels.** The help row's label is "SAVED" before a confirmation only; "NOT SAVED"
  before "The program changed; nothing was saved." and the two "changed; nothing was saved"
  texts; "NOTE" before the warning of R19 and every other message.
- **Loading a bank file after the program changed.** When the program was replaced while the bank
  file dialog of R24 was open, nothing is loaded and the help row says: "The program changed;
  no bank was loaded."
- **Errors.** An error window belongs to the editor: it closes with it and never blocks an editor
  opened later.
- The place rows of the Save window shorten a long bank name in the middle, as confirmations do.

**Added on 2026-12-08 after the third review of the editor step**

- A "NOT SAVED" message stays for its full 8 seconds: a hover does not end it (the help text of
  the hovered control follows it). It is announced to a screen reader when it appears.
- The notice of a reopened window goes away, and the window returns to its usual height, once a
  place is chosen. When another bank of the user's is shown than the one chosen before, the notice
  reads: "The bank you chose is not shown now; choose where to save."
- Save in place reads the program it belongs to before anything else, so a session restored during
  the click gives "The program changed; nothing was saved." and never another error.

**Added on 2026-12-08 after the review of B-7 (bug B-8)**

- **R31.** A save is about the sound you hear, so it addresses the slot that sound is linked to.
  A program change that the host has asked for and the plugin has not applied yet does not count:
  until it is applied, Save in place, the Save window's "your bank" slot and its "will replace"
  text all name the slot of the current sound, never the requested one. The host's own program
  list may already show the requested program. Once the request is applied, the program has
  changed and R25 holds for anything opened before.
  While the request is queued, the editor's displays of the current program (the top bar's
  position and the tick in its program menu, the Browser's current mark, its selection and its
  Current program line) show the slot of the current sound, and move to the requested slot when
  the request is applied. "New blank program" (R7) keeps the slot of the current sound. The host
  is told the requested program (its number, and that slot's name in its list). Next and previous
  step from the slot of the current sound (R32). A state the host saves meanwhile holds the current sound with its slot, name and
  flag, not the request (known, bug B-9). A session restored meanwhile drops the request. A choice
  made in the editor meanwhile is governed by R32. A MIDI Program Change is never reported before it is applied.
- **R32.** The later action wins. When the user replaces the program in the editor (a program
  chosen in the Browser, the menu or with next and previous, "New blank program", a loaded
  program file, a bank switch that replaces the sound) while a host's program request is still
  queued, the request is dropped: the user's program stays, and the host is told the user's
  program from then on. A request that arrives after the user's action is queued and applied as
  usual. Next and previous step from the slot the editor shows (the slot of the current sound).
  A discard question (R24) that is answered "keep" drops nothing.
  A MIDI Program Change that was received and not applied yet is dropped by the user's action in
  the same way. The request is dropped once, before the replacement starts, also when the
  replacement begins with a bank switch (the Browser's "Factory", a bank file). What is not a
  replacement drops nothing: a save, a bank switch that keeps the changed sound, a failed load. A
  request that is still queued after such a bank switch is applied by its number in the bank then
  shown. A request the host makes on the message thread is applied at once and replaces an older
  queued one. R25 comes first: a request applied while a discard question or a file dialog is
  open closes it, and the answer given later does nothing.
- **R34.** A program and its slot belong to one bank. A program chosen by its number (by the
  user, the host or a MIDI Program Change) is read from the bank that is in force when it is
  applied, never from a bank that a session restore replaced while the choice waited for that
  restore: the sound, its name and the slot it is linked to always belong to the same bank.
  (R33 is reserved for bug B-9.) Two things follow for a session restore whose user bank has
  not been looked up yet. A host's program request that was queued, or a MIDI Program Change
  that was received, is applied by the message thread only after that bank has been looked
  up, in the bank then shown (the user bank, or the factory bank when the user bank is
  missing). While that bank is pending, such a request never makes the plugin give it up;
  when it is missing, applying the request in the factory bank ends the report, as any choice
  there does. A choice made on the message thread (by the user, or by the host there) ends
  the wait, also one that had to wait for the restore: it applies that number in the factory
  bank shown. "New blank program" decides its slot in the same step in which it is applied.
  Known and left: a MIDI Program Change received shortly before a restore is applied after
  it; a request that waits for a pending bank can wait two poll periods. A restore started
  on the message thread from inside another apply's own notification is R35's case.

- **R35.** The later action wins also inside one call. While a program or a tone is being
  applied, each parameter it writes is reported to the host (a gesture begins, the value, the
  gesture ends), and a host may answer any such report at once, on the message thread, by
  choosing another program or restoring a session. That nested action replaces the whole
  sound and is the later one: when it returns, the program or tone that was being applied
  stops. It writes no further parameter, commits no table, links no slot and marks nothing
  modified; the sound, name, slot and "unchanged" mark are those of the nested action alone.
  Known and left:
  - A nested action that replaces only part of the sound (a tone applied to one part) does
    not stop the outer program. The outer program overwrites the parts of it still to be
    written; when the tone comes at the last write it stays under the program's name, marked
    unchanged.
  - A bank switch alone, nested in an apply, does not stop it: the apply links the slot and
    name it read from the old bank. No host report leads there; it needs an editor action
    delivered by a message loop that the host runs inside a report.
  - A program chosen from inside a session restore's own parameter step is overwritten by
    the rest of the restore. The plugin-format wrapper drops parameter reports while a state
    restore runs, so only a listener inside the process reaches it.
  - A state saved from inside such a report holds the sound as far as it was written.

- **R36.** A session restored in a user bank is shown unchanged in its slot only if its sound
  is what that slot holds. When the session's bank has been read (R34), and the session came
  back unchanged, linked to a slot of it, the restored sound is compared with the slot's
  stored program; if they differ, the program is marked changed (R10). Slot, name and bank
  stay as restored: only the mark is set. The comparison:
  - Every parameter a program stores: equal when the two values differ by no more than
    2^-16 of the larger magnitude of the parameter's range ends. (The same file loads a few
    last-digit steps apart on different systems, T-23; the bound is far above that and far
    below one step of any stepped parameter or anything audible.) Parameters a program does
    not store do not count.
  - B-Side's tables: equal in canonical form (a reformatted table is the same table).
  - Names, category and author do not count: a renamed slot holds the same sound.
  It never marks an untouched song: a session saved from an unchanged slot whose bank file
  was not rewritten reopens unchanged, on every system, also a session and bank written by
  0.9.0 or 0.10.0. When the comparison cannot be made (a restored table did not check out,
  or a program is being applied at that moment), nothing is marked. (A bank file with a
  table that does not check out is refused whole, so the session's bank is then "not
  found".) A bank file with fewer programs than the bank has slots is filled up with blank
  programs first, and those are compared like any other. A session saved with its mark keeps it; a session
  in the factory bank (R9) or in no slot is not compared. The comparison and the mark are
  made in one step with the bank's arrival, on the message thread, under the writer lock,
  which is taken after the file is read: a restore on another thread in between gets its
  own comparison, never this one's mark. The program counter is not advanced (an edit does
  not advance it either). Known and accepted: a song saved by 0.10.0 after "Load program
  file..." in a user bank holds the file's sound linked to the slot as unchanged; it now
  reopens marked changed, which is what R10 says.

**Added on 2026-12-29 (task T-16, orchestrator's call, for the owner's review)**

- **R37.** A save never replaces a symbolic link by a plain file.
  (a) Where the plugin reads a place through links (a file the user picked in a file dialog:
  program files, tone files, bank files chosen by path, also the bank shown after such a choice),
  a save onto a link writes the file the link points to; the link itself stays. The temporary
  file is created next to the real target, so the replacement stays one atomic rename on one
  volume. A chain of links is followed to its end. Every check made before writing (folder,
  read-only) is made on that target. The file written is the one the operating system itself
  opens, or would create, through the link. Systems differ for ".." in a link's text: Windows
  removes it, with the name before it, by the text alone; macOS and Linux go to the real parent
  of the folder reached. The exception is a bank file in the `Banks` folder, (b).
  (b) Where the plugin refuses to read a link (a bank file found by name in the banks folder when
  a session is restored), a save there is refused in the same way: nothing is written and the
  error window says why, as for a read-only file. A host's rename of a program has no error
  window: the rename does not happen and the host is told the name the slot still has.
  A save of a **bank** file onto a symbolic link that is itself directly in the plugin's `Banks`
  folder is refused in the same way, however the file was chosen (dialog or by name): songs open
  the banks of that folder by name and never through a link. This covers a new bank file, a copy
  of the bank, storing into a bank file and storing or renaming in the bank shown. Program and
  tone files there are written through, and so are bank files onto links anywhere else.
  A pipe, a device or any other thing that is neither an ordinary file nor a folder is never
  replaced, whether it was chosen directly or reached through a link: the save is refused.
  (c) A link that cannot be resolved (its target's folder does not exist, a loop) or that points
  to a folder: the save is refused, nothing is written and the error window says why. A dangling
  link whose target's folder exists is written through: the target file is created.
  (d) The confirmation sentence after a save names the path the user chose (the link), as today;
  R19 judges that path too.
  "Save a copy of this bank" still refuses the file of the bank shown (R15), also when it is
  reached through a link to the file or to a folder on the way. A hard link to that file is
  another name of it and takes the copy as any file does: the bank shown keeps its own.
  In the same way, a new bank file (R16), a program file and a tone file are never written onto the file of the bank shown, which would lose all its programs: the save is refused, nothing is written or changed, and the error says what to do instead.

### The Save window (D1 "window", recommended)

A small window inside the editor, opened by Save (when it does not store in place), by "Save as..."
in the Browser and by Save... in the top bar. It is built like the output popover: inside the editor
window, not a system dialog; Esc or Cancel closes it; nothing is written until the last button.

```
+-- SAVE --------------------------------------------------------------- [x] -+
|                                                                             |
|  What do you want to save?                                                  |
|  (o) The program    both parts' sounds and all settings (what the top bar   |
|                     shows)                                                  |
|  ( ) One tone       the sound of one part only   [ Lower | Upper ]          |
|                                                                             |
|  Name  [ Copper Fanfare                       ]                             |
|                                                                             |
|  Where should it go?                                                        |
|  ( ) Into your bank "My Bank"        slot [ B3 v ]  Replaces B3 "Glass Pad" |
|  ( ) Into a bank file of yours...    you choose the file, then the slot     |
|  (o) Into a new bank file...         a new bank of 64; yours goes into A1   |
|  ( ) As a program file...            one program in one file (.vsprog)      |
|                                                                             |
|  Factory programs cannot be changed. Your version is saved as your own.     |
|                                                                             |
|                                           [ Cancel ]   [ Save... ]          |
+-----------------------------------------------------------------------------+
```

- "Into your bank ..." is shown only while a user bank is shown. It is preselected when the
  program is linked to that bank, with its slot.
- "Into a new bank file..." is preselected in the factory bank. "As a program file..." is
  preselected when the program is unlinked.
- With "One tone" the only place is "As a tone file... (.vstone): load it later into either part".
  The part switch starts at the part being edited.
- The last button says "Save" when no file dialog follows (a slot of the bank shown) and
  "Save..." when one does.
- The factory line is shown only while the factory bank is shown.
- File dialogs that follow have titles that say what is saved (below).

Pictures: `05-save-window-factory.png` (a changed factory program), `06-save-window-user-bank.png`
(a slot of your bank, with "Replaces"), `07-save-window-tone.png` (one tone).

**D1 "menu" instead (smaller change):** the Save as menu is rewritten with the same words, and there
is no name field (the name comes from the file name, as today):

```
Save "Copper Fanfare *"
  Factory programs cannot be changed: choose a place of your own     (grey line)
  ---------------------------------------------------------------
  Program into a slot of "My Bank"                              >   (user bank only)
  Program into a bank file of yours...
  Program into a new bank file (yours in A1)...
  Program as a program file (one program, .vsprog)...
  ---------------------------------------------------------------
  Lower tone only, as a tone file (.vstone)...
  Upper tone only, as a tone file (.vstone)...
```

The menu is cheaper (only `PresetActions` changes; no new component, no new keyboard and screen
reader work). But a menu cannot show a one-line explanation next to each choice, and it cannot ask
for a name. T-12 asks for the editor to explain itself, so I recommend the window.

### The Browser page

Picture: `04-browser-factory-changed.png`. Changes against today (`07-browser.png` of B-Side, and
9.3.7):

| Element | Today | Proposed |
|---|---|---|
| Grid | the current slot shows the current program's name | the stored programs only (R2); the current slot keeps its outline and changed dot while linked |
| Bank chooser button | "Factory (read-only)" or the bank's name | "Factory (cannot be changed)" or "Your bank: My Bank" |
| Bank chooser menu | Factory (read-only); the user bank (greyed); Load bank file... | Factory (cannot be changed); Your bank: My Bank (greyed, ticked); --; Load bank file...; New bank file... |
| Current program line (new; under the grid, full width) | none | the sentence of the table below |
| Panel title (B-24) | "Selected program" | "Program and bank": only Load program and the tone buttons act on the selected cell; Save and Save as... act on the current program |
| Section "Your programs" | Save, Save as..., Init (blank) | heading "Save the program"; buttons Save, Save as... |
| Section "Start from scratch" (new; R23) | "Init (blank)" under "Your programs" | its own heading "Start from scratch"; button "New blank program"; asks first when the program is changed (R24) |
| Section "Tone files (the part you are editing)" | Save tone..., Load tone file... | heading "One part's sound (tone file): Lower"; buttons "Save tone file...", "Load tone file..." |
| Section "Banks" | Import..., Export bank... | heading "Banks (64 programs)"; buttons "Load bank file...", "Save a copy..." |
| Note under the panel | "Factory programs are read-only: Save as... stores a copy in your user area." (factory only) | factory: "Factory programs cannot be changed. Save keeps your version as your own program." Your bank: "Your bank "My Bank" (My Bank.vsbank). Save writes into it." |

**Current program line** (help `ui.current_program`):

| State | Text |
|---|---|
| linked, factory, unchanged | Current program: A3 "Copper Fanfare", factory bank. |
| linked, factory, changed | Current program: A3 "Copper Fanfare" *, changed. Factory programs cannot be changed: Save keeps your version as your own. |
| linked, your bank, unchanged | Current program: B3 "Glass Pad", your bank "My Bank". |
| linked, your bank, changed | Current program: B3 "Glass Pad" *, changed. Save writes it into B3 of "My Bank". |
| unlinked, unchanged | Current program: "My Lead", in no slot of this bank (from a program file). Save asks where to keep it. |
| unlinked, changed | Current program: "Init" *, in no slot of this bank. Save asks where to keep it. |

"(from a program file)" is shown only while the editor knows it (it is not saved with the session).

### The top bar

No new controls. The slot shows `--` while unlinked (as today for a missing bank). The bank label
shows "Factory" or the bank's name, as today. The Load... menu says what each file is:

```
Load...
  Program file...   both parts and all settings
  Bank file...      64 programs, shown in the Browser
  -----------------------------------------------
  Tone file into Lower...   one part's sound
  Tone file into Upper...   one part's sound
```

(JUCE draws the right-hand text as the item's "shortcut" text, in grey. If that does not look
right, the explanations go into the item text in parentheses.) Save... opens the Save window when
it does not store in place (R11). Picture: `09-menus.png` (it also shows the D1 "menu" alternative).

### File dialog titles

| Action | Title of the system file dialog |
|---|---|
| Save program file | Save the program "Copper Fanfare" as a program file |
| Save tone file | Save the Lower part's sound as a tone file |
| New bank file | Name the new bank file (64 programs) |
| Into a bank file of yours | Choose your bank file to save "Copper Fanfare" into |
| Save a copy of this bank | Save a copy of the bank "Factory" (64 programs) |
| Load program file | Load a program file (both parts and all settings) |
| Load bank file | Load a bank file (64 programs) |
| Load tone file | Load a tone file into the Lower part |

I could not check how each system shows a file dialog's title: macOS may show it as a message
line, not as a window title. The texts work either way.

### Confirmation texts (R13)

Shown in the help line (`EditorFrame`'s help row) for 8 seconds or until the next hover:

| After | Text |
|---|---|
| Save in place | Saved "Glass Pad" into B3 of your bank "My Bank". |
| Into a slot of your bank (another slot) | Saved "Glass Pad" into B5 of your bank "My Bank", replacing "Old Pad". Current program: B5. |
| Into a new bank file | Saved "Copper Fanfare" into A1 of the new bank "My bank" (Banks folder). The grid now shows it; the factory bank is unchanged. |
| Into a bank file of yours | Saved "Copper Fanfare" into C2 of your bank "Live" (Live.vsbank). The grid now shows "Live". |
| As a program file | Saved the program "My Lead" as My Lead.vsprog (Programs folder). Current program: that file, in no slot. |
| As a tone file | Saved the Lower part's sound as Copper Fanfare Lower.vstone (Tones folder). Nothing else changed. |
| A copy of the bank | Saved a copy of "Factory" as Factory copy.vsbank (Banks folder). The grid still shows "Factory". |
| ... and the current program was changed | + " Your unsaved changes to "Copper Fanfare" are not in the copy." |
| ... and a bank outside `Banks/` | + R19's sentence |

Picture: `08-after-save-new-bank.png`.

### Help texts

These replace or add entries of `docs/ui/help-texts.md` (Vintage) and `docs/ui/bside-help-texts.md`
(B-Side; its tone texts add "with its table"). All are at most two sentences and 170 characters.
IDs that exist keep their ID; new ones are marked.

- `ui.save`: Stores the current program, not a cell you only selected, in its slot of your bank. From the factory bank or in no slot, it asks where to keep it.
- `ui.save_as`: Saves the current program, not a cell you only selected, or one tone: to a slot of your bank, a new bank or a file. The factory bank is never changed.
- `ui.init` ("New blank program"): Starts a new sound: every parameter goes to its default. Nothing is saved or stored; unsaved changes are asked about first.
- `ui.bank`: The bank shown in the grid: the factory bank, which cannot be changed, or a bank file of yours.
- `ui.import_bank` ("Load bank file..."): Shows a bank file of yours in the grid and loads its first program.
- `ui.export_bank` ("Save a copy..."): Writes the 64 programs of the bank shown to a new bank file. The grid keeps showing this bank.
- `ui.save_tone`: Saves only the sound of the part you are editing, as a tone file. You can load it later into either part.
- `ui.current_program` (new): The program you hear now and where it is kept. A * means it has changes that are not saved there yet.
- `ui.save_what` (new): The program is both parts' sounds and all settings. A tone is the sound of one part only.
- `ui.save_where` (new): Where your version goes. Factory programs cannot be changed, so it goes into a bank of yours or a file of its own.
- `ui.save_name` (new): The name stored with the program. It is also suggested as the file name.
- `ui.save_slot` (new): The slot of your bank to save into. The program in it now is named beside it and will be replaced.

B-Side variants: `ui.save_tone`: "Saves only the sound of the part you are editing, with its table,
as a tone file. You can load it later into either part." `ui.save_what`: "The program is both parts'
sounds, their tables and all settings. A tone is the sound of one part, with its table."

---

## Decisions for the owner

Each answer is one word. My recommendation is marked; the pictures show it.

1. **D1. Where the save choices appear.** "window": the Save window with one-line explanations and
   a name field (recommended; new component, more tests). "menu": the rewritten Save as menu (only
   `PresetActions` changes; no explanations beside the items, no name field).
2. **D2. What a new bank file holds besides the program being saved.** "blank": 63 Init programs
   (recommended: the grid shows at once that this is your own bank). "copy": a copy of the bank
   shown (as today's bank copy: the grid looks like the factory bank again).
3. **D3. After saving into a bank file that is not shown.** "show": the grid shows that bank and
   the program is linked to its slot (recommended: Save then writes there again). "stay": the grid
   keeps the bank it showed and the program is unlinked.
4. **D4. Init in the factory bank.** "leave": the program leaves the slot (`--`) (recommended:
   there is no slot it could be saved into). "keep": it keeps the factory slot's place, marked
   changed, as Init does in your bank; the factory cell still shows the factory name (R2).

---

## What the change touches

**Vintage and B-Side hardly differ.** All of the logic and the layout are in `source/common`. Per
plugin there are only: the help text files, the file extensions (from `Instrument`), B-Side's tables
inside programs and tones (already handled by the shared readers and writers and the file caps), and
each plugin's layout snapshots and UI shots. Neither editor's own `.cpp` needs more than one line:
where the confirmation goes, if the frame does not take it on its own.

### Code (by file and function)

| File | Function | Change | Rules |
|---|---|---|---|
| `source/common/presets/PresetManager.*` | `slotMeta`, `programName` | return the stored meta, also for the current slot | R1, R2 |
| | `loadProgramFile` | apply unlinked (`slot = -1`), unmodified | R5 |
| | `saveProgramFile` | after writing: unlinked, unmodified, name = file name | R6 |
| | `initialise` | factory bank: unlinked (D4) | R7 |
| | `setBank` (or `BrowserPage::chooseBank`) | a kept, changed sound becomes unlinked | R8 |
| | `restoreSessionInfo` | factory bank: link only if the saved name equals the slot's name | R9 |
| | `saveBankFile` | split: `saveBankCopy (file)` writes and changes nothing else; new `createBankFile (file, name, slot)` (D2) and `storeInBankFile (file, slot, name)` (D3) through the strict reader and `writeFile` | R15, R16, R17 |
| | `storeInBank` | optional name; new refusal text | R12, R21 |
| | `renameProgram` | factory bank: change nothing | R20 |
| `source/common/presets/PresetActions.*` | `save`, `showSaveAsMenu`, `handleSaveAsChoice`, `chooseAndSave`, file titles, `showLoadMenu` | open the Save window (or the D1 "menu"); suggested names; titles; a message handler for confirmations beside the error handler | R11, R13, R14, R18, R19 |
| | `showSaveMenu`, `handleSaveChoice` | no longer reached from an editor; remove with their tests, or keep for B-Side's old bar (orchestrator's choice) | - |
| `source/common/presets/PresetBar.*` | `save.onClick`, `smartSave` | Save goes through `PresetActions::save` in both editors; `smartSave` can go | R11 |
| `source/common/ui/pages/BrowserPage.*` | constructor labels, `refreshState`, `bankText`, `showBankMenu`, `chooseBank`, `resized` | new labels and note; the Current program line; "New bank file..." in the bank chooser | R2, R8, R13 |
| new `source/common/ui/SaveWindow.*` (D1 "window") | - | the window: radio groups, name field, slot chooser with "Replaces", factory line, keyboard and screen reader roles; JUCE-free model in `common/ui/models` (choices allowed per state, default choice, button text) | R11, R12, R14 |
| `source/common/ui/frame/EditorFrame.*` | help line | `showMessage (text, ms)`: a timed message that the next hover replaces | R13 |
| `docs/ui/help-texts.md`, `docs/ui/bside-help-texts.md` | entries above | changed and new `ui.*` texts | T-12 |
| `CMakeLists.txt` (`VS_COMMON_SOURCES`) | - | the new window's source files | - |

### Existing tests that cover this code (and must change)

| Test | File | Why it changes |
|---|---|---|
| "slotMeta: ... the current slot shows the current program" | `tests/preset_unit/PresetBrowserApiTests.cpp:59` | R2: asserts that the factory slot shows "Renamed" |
| "Host program list: 64 programs of the current bank", sections "names follow the bank" and "the factory bank's slot names are read-only" | `tests/preset_unit/PresetManagerTests.cpp:672`, `:695`, `:705` | R2, R20: asserts `getProgramName (kSlotDual) == "Mine"` in the factory bank |
| "Banks: save, load, store a program into a slot" | `tests/preset_unit/PresetManagerTests.cpp:456` | R15: `saveBankFile` no longer makes the copy the current bank |
| "PresetActions: program, bank and tone files ..." section "bank: saved (it becomes the user bank)" | `tests/preset_unit/PresetBrowserApiTests.cpp:275` | R15 |
| "PresetActions: save stores in place in a user bank and asks elsewhere" | `tests/preset_unit/PresetBrowserApiTests.cpp:308` | new choices and ids (D1) |
| "Browser: the modified marker follows an edit and a save" | `tests/ui/BrowserPageTests.cpp:184` | R7 (Init in the factory bank leaves A1, D4) |
| "Browser: Save stores in place ...; Init, Import and Export ..." | `tests/ui/BrowserPageTests.cpp:407` | R15 (Export no longer switches), labels |
| "Browser: the bank chooser switches ..." and "Bank chooser: Factory shows the bank without loading anything while the sound is modified" | `tests/ui/BrowserPageTests.cpp:475`, `:1020` | R8 |
| "Top bar: Save is the contract's Save ..." | `tests/ui/BrowserPageTests.cpp:696` | R11, `smartSave` |
| "Menus: a choice that names a slot is refused when the bank changed" | `tests/ui/BrowserPageTests.cpp:745` | the guard moves into the Save window (R14) |
| Browser layout snapshot | `tests/ui/golden/browser_100.txt`; B-Side's `LayoutGoldenTests.cpp` and `UiShots.cpp` | the new line and labels |
| Help texts | `tests/ui/HelpTextTests.cpp`, `tests/bside/ui/HelpTextTests.cpp` | new `ui.*` entries (counts) |
| Accessibility inventory | `tests/ui/AccessibilityInventoryTests.cpp`, `tests/bside/ui/AccessibilityTests.cpp` | the window's controls |

These stay as they are and must still pass: the session tests (`PresetManagerTests.cpp:757`, `:778`,
`:884`, `:1194`, `:1243`), "Storing into or renaming a slot fails visibly" (`:1875`), the file
location test (`:498`), the B-Side table preset tests (`tests/bside/integration/TablePresetTests.cpp`)
and the B-Side Browser line tests (`tests/bside/ui/SharedPagesTests.cpp:559`, `:620`, `:664`).

### New tests (each can fail)

| Rule | Test |
|---|---|
| R1 | Run a scripted sequence of every action in the factory bank (edit, Init, load and save program, tone and bank files, store refusal, host rename, bank chooser with a changed sound, session save and restore). After each step, all 64 `slotMeta`, `programName` and `slotValue` equal `makeFactoryBank`. Run it for both plugins. |
| R2 | In a user bank, after an edit and a host rename of another slot, `slotMeta (current)` equals the bank file's program until Save. |
| R3, R4 | `selectProgram (s)`: linked to s, unmodified; after `applyToneFromSlot` and `loadToneFile`: still s, modified. |
| R5 | `loadProgramFile` in the factory and in a user bank: `isDetached()`, not modified, the slot's cell unchanged. |
| R6 | `saveProgramFile` from factory A3: detached, not modified, `currentName()` = file name, `slotMeta (A3)` = the factory name. |
| R7 | Init: user bank keeps the slot and is modified; factory bank is detached and modified (D4). |
| R8 | Bank chooser to the factory bank with a modified sound: detached, modified, all 64 cells factory. |
| R9 | A 0.10.0-style session (factory, program 5, name "My Lead", modified 0) restores detached; one with the factory name restores linked to slot 5. Both sessions are built in the test, in the form 0.10.0 writes. |
| R10 | After each R3 to R8 action, `isModified()` matches the table of R10. |
| R11 | Linked to a user bank slot: Save writes the file and opens nothing. Factory or detached: Save opens the window and writes no file (the folder is still absent). |
| R12 | From a changed factory program, each place in the window: the file holds the program, the factory bank is unchanged (R1), and the link is as D3 says. The window model never offers the factory bank. |
| R13 | Each save calls the message handler once with the expected text (the table above); a failed save calls only the error handler. |
| R14 | Choosing an occupied slot shows "Replaces <slot> '<name>'"; a bank change while the window is open refuses the slot choice and writes nothing. |
| R15 | `saveBankCopy`: `bankGeneration`, `bankStatus`, `bankName`, link, name and changed flag are unchanged; the file loads in another instance with the 64 stored programs; it does not hold the current, unsaved changes. |
| R16 | New bank: slot A1 (or the chosen slot) holds the program; with D2 "blank" the other 63 are Init; the bank is shown and linked; it loads in another instance. |
| R17 | Store into a bank file that is not shown: only that slot of the file changes (byte compare of the rest after a reload); a non-bank file is refused and nothing changes; D3. |
| R18 | Suggested names: a program file under the program's name; a tone file "<name> Lower"; a new bank "My bank", then "My bank 2" when the first exists; a copy "<bank> copy". |
| R19 | A bank written outside `Banks/`: the message has the extra sentence. |
| R20 | `changeProgramName` in the factory bank: `getProgramName` and `currentName()` unchanged. |
| R21 | `storeInBank` in the factory bank returns the new text. |
| R22 | Program, tone, bank and session files saved by the 0.10.0 release load as before, and a saved session's `Preset` child has the same properties as before. `tests/fixtures` holds only a pre-preset session (`state_m5.bin`) today, so these fixtures must first be made with the released 0.10.0 plugins (both). |

## Not covered here

- **M10** (loading a bank file replaces a changed sound without a question) is a separate bug.
  It is listed for the orchestrator to add to `TODO.md` if the owner agrees.
- Saving onto an existing program file by Save, without a file dialog, after a program file was
  loaded. Today and in this proposal, Save asks again.
- I did not build the plugins. The pictures are drawn with the same HTML helpers as B-Side's
  wireframes. They are not screen shots.

## Regenerating the pictures

`docs/ui/wireframes/save/src/render.sh` renders every `NN-name.html` in that folder to
`../NN-name.png` with headless Chrome, as B-Side's `render.sh` does. The pages use B-Side's shared
`wire.css` and `wire.js` (`docs/ui/wireframes/bside/src/`) unchanged, plus `save.js` for the parts
that are new here.
