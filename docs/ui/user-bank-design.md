# The User bank: design, approved by the owner (2027-01-01)

F-12 (user slots: a user bank that always exists). **Approved on 2027-01-01: the owner's "all as
recommended"** (U1 A, U2 A, U3 A, U4 A, U5 A, U6 B); the contract is `docs/architecture.md` 6b.7.
Written before any code changed. It applies to both plugins. It amends `docs/ui/save-design.md`; rules R1 to R37 are there,
the new ones start at R38 (section 8). "Today" means 0.10.1 plus the fixes under way for 0.10.2.

## Summary

1. The bank chooser always shows **Factory** and **User**. User has 64 slots of your own, empty at first.
2. **Save** on a changed factory program asks one thing, the name, and puts it into the first free User
   slot: 2 clicks. After that, Save on that program is 1 click.
3. The Browser then shows User with the new program marked, so you see where it went.
4. **Save as new...** keeps a second version in another slot. Program files, tone files and bank files
   move behind one **More...** menu.
5. Looking at a bank no longer changes the sound. Only loading a program does.
6. Save writes without a question only over the version your program came from. If the slot holds
   something else by now (an old song, a second window), it asks.
7. Bank files are for **sound bundles**: open one, copy programs from it into User, or save User as one.
8. No file format, session field or program number changes. Old songs and files load as before.
9. The work is three steps. **Step 1 removes your complaint**; I suggest releasing steps 1 and 2 together.

## Decisions for the owner

| # | Question | Options | Recommended |
|---|---|---|---|
| **U1** | You save changed Factory A3 and it goes into User A1. What does the Browser show? | **A** User, with A1 marked. **B** Factory, as before; only the message says where it went. | **A**: you see the program arrive. Factory is one click away. |
| **U2** | You then play User A1, and the host or keyboard sends program number 5. Which program is that? | **A** Program 5 of the bank you are playing from (User A5), as with a bank file today. **B** As A, and MIDI Bank Select chooses Factory or User; a later step. **C** Always Factory; User cannot be reached by number. | **A** now. B can be added later without undoing anything. |
| **U3** | You reopen a song whose changed program came from User B3, and press Save. | **A** The first Save asks: a new slot, or replace B3. After that, one click. **B** One click straight into B3, as today. | **A**: on another computer, or months later, B3 may hold another sound, and B would destroy it. |
| **U4** | "Into a new bank file" and "Into a bank file of yours" in the Save window. | **A** Remove both. To build a bundle, open the bank file and use "Save here..." on a slot (step 3). **B** Keep both behind More... | **A**: they caused the extra banks with one program each. They stay behind More... until step 3 replaces them. |
| **U5** | People who already have `My bank`, `My bank 2` and so on. | **A** Nothing moves by itself. The files are listed in the bank chooser, and "Copy all to User" copies one. **B** The plugin offers the copy once, when User is first created. | **A**: no surprise, and no question at the moment of the first save. |
| **U6** | What goes into 0.10.3? | **A** Step 1 only. **B** Steps 1 and 2. **C** All three. | **B**: step 1 alone still lets a look at the other bank break one-click saving. |

**Decided (owner, 2027-01-01): all as recommended.** U1 A, U2 A, U3 A, U4 A, U5 A, U6 B (steps 1 and 2
go into 0.10.3; step 3 follows).

---

## 1. The words a user sees

| Word | One-line explanation in the editor |
|---|---|
| **Program** | Both parts' sounds and all settings: what the top bar shows. |
| **Factory** | The 64 programs that come with the plugin. They never change. |
| **User** | Your own 64 slots. Save puts your programs here. |
| **Empty slot** | A free place in User. |
| **Bank file** | 64 programs in one file, to share or to keep as a bundle. |
| **Program file** | One program in one file. |
| **Tone file** | The sound of one part only, in one file. |

"Your bank" disappears from the texts. "Import" and "Export" are not used: "Open bank file..." and
"Save "User" as a bank file..." say what happens.

## 2. Saving, case by case

Clicks with the mouse, without typing. "Today" is counted from the code and the investigation of
B-20 (saving a bank in 0.10.1).

| Case | Today | New | What happens |
|---|---|---|---|
| Changed factory program, first save ever | 3 | **2** | Save, Save. Goes into User A1. |
| Changed factory program, later | 6 | **2** | The same. Goes into the next free slot. |
| Changed User program | 1 | **1** | Stored in its slot at once. |
| Keep this version as a new program too | 4 | **2** | Save as new..., Save. |
| After "New blank program" or a loaded program file | 3 | **2** | As a changed factory program. |
| Save over another program on purpose | 4 | **3** | Select the slot, Save here..., Replace. (Step 3) |
| Rename a User program | 3 | **3** | Rename..., type, Rename. Stores no other change. (Step 3) |
| Empty a User slot | not possible | **2** | Delete..., Delete. (Step 3) |
| User is full | - | 3 or more | The window asks which program to replace. |

Moving and reordering slots is not included. "Save here..." and "Delete..." together do it by hand.

**One button does the common case: Save**, in the top bar on every page. The Browser has the same
button.

**After a save** you see four things:

- The help row: `SAVED  Saved "Copper Fanfare" into User A1. The factory program is unchanged.` It stays for
  the full 8 seconds. Today moving the mouse ends it, which is why it is easy to miss.
- The Save button reads "Saved" for 2 seconds.
- The top bar shows `User  A1  Copper Fanfare`, without the `*`.
- The Browser shows User, with A1 outlined and selected (U1).

## 3. The Save window

**Normal state.** One field. Enter saves, Esc closes.

```
+-- SAVE ------------------------------------------- [x] -+
|                                                         |
|  Name  [ Copper Fanfare                             ]   |
|                                                         |
|  Goes into User A4, the first free slot.                |
|  The factory program stays as it is.                    |
|                                                         |
|  [ More... ]                     [ Cancel ]  [ Save ]   |
+---------------------------------------------------------+
```

The second line shows only for a factory program. If User already has a "Copper Fanfare", the name
offered is "Copper Fanfare 2".

**The slot no longer holds the version you started from** (an old song, another window):

```
+-- SAVE ------------------------------------------- [x] -+
|  Name  [ Glass Pad                                  ]   |
|                                                         |
|  User B3 holds another version now: "Glass Pad".        |
|  (o) Keep both: save this one into User A7 (free)       |
|  ( ) Replace the one in User B3                         |
|                                                         |
|  [ More... ]                     [ Cancel ]  [ Save ]   |
+---------------------------------------------------------+
```

**User is full:**

```
|  User is full (64 programs). Choose one to replace:     |
|  [ B5  Old Pad                                      v]  |
|  [ More... ]                  [ Cancel ]  [ Replace ]   |
```

Nothing is preselected in the list, and Replace is grey until you choose.

**User cannot be read** (damaged file, no permission, written by a newer version):

```
|  Your User bank cannot be read, so nothing can be       |
|  saved into it. The file is left as it is.              |
|  User.vsbank: Unsupported preset format 2 (this         |
|  version reads format 1).                               |
|  [ More... ]  [ Show the file ]            [ Close ]    |
```

More... still offers a program file, so the sound can be kept.

## 4. The Browser and the menus

```
[ Factory | User | My bank  v ]   [ Search name...  ]   ( All ) ( Bass ) ( Pad ) ...
+--------------------------------------------------+  +- SELECTED PROGRAM -----------+
| A1 Copper Fanfare | A2 Warm Reed | A3 Night Bus  |  | Glass Pad                    |
| A4 (empty)        | A5 (empty)   | ...           |  | B3   Pad                     |
| ...                                              |  | [ Load program             ] |
|                                                  |  | Take only the sound of ...   |
|                                                  |  | [ -> Lower ]  [ -> Upper ]   |
|                                                  |  | [Save here][Rename][Delete]  |
|                                                  |  +- WHAT YOU HEAR --------------+
|                                                  |  | [ Save ]   [ Save as new...] |
|                                                  |  | [ More...                  ] |
|                                                  |  | Start from scratch           |
|                                                  |  | [ New blank program ]        |
+--------------------------------------------------+  +------------------------------+
Current program: User B3 "Glass Pad" *, changed. Save stores it there.
```

- **The bank chooser** is a switch with Factory and User. The third part opens a menu with the bank files in
  your Banks folder and "Open bank file...". It carries the name of the bank file that is open, or "Files".
- **Looking is not loading.** Choosing Factory, User or a file changes the grid only. The sound, its slot, the
  Save button and the host's program list stay. A program becomes current when you load it. Today the
  switch loads A1, or cuts a changed program loose from its slot.
- **Empty slots** read "(empty)", dimmed. They have no category. Loading one gives a blank program in that slot.
- `<` and `>` step through the bank of the current program and skip empty User slots.
- For a Factory or bank-file program the row "Save here / Rename / Delete" is one button, **Copy to User**. A bank
  file also has the three buttons, because it is yours to edit.
- **A new instance** starts as today: Factory A1. The plugin does not remember a bank per computer. A song
  remembers the bank and slot of its program. When the editor opens, the Browser shows that bank.
- **The program menu** in the top bar gets a "User programs" submenu, so your sounds are two clicks away
  on every page.

**More...** is one menu, the same in the top bar and the Browser:

```
Save what you hear
  As a program file...
  Lower part only, as a tone file...
  Upper part only, as a tone file...
Load
  Program file...              both parts and all settings
  Tone file into Lower...      one part's sound
  Tone file into Upper...      one part's sound
Bank files (64 programs in one file)
  Open bank file...
  Save "User" as a bank file...
  Copy all of "My bank" to User...        (only while a bank file is shown)
  New empty bank file...
Show my files                             (opens Documents/Exitium/<plugin>)
```

More... in the Save window shows only its first group.

### Every control of today

| Today | Becomes |
|---|---|
| Top bar **Save...** | Kept, label **Save**. Same button as in the Browser. |
| Top bar **Load...** | Renamed **More...**, the menu above. |
| Browser **Save** | Kept. |
| Browser **Save as...** | Renamed **Save as new...**: always a new User slot. |
| Browser **Save tone file...**, **Load tone file...** | Moved into More... |
| Browser **Load bank file...** | Moved into More... and the chooser, as **Open bank file...** It no longer loads A1. |
| Browser **Save a copy...** | Moved into More..., as **Save "User" as a bank file...**, naming the bank shown. |
| Bank chooser **New bank file...** | Moved into More..., as **New empty bank file...** (step 3). It takes no program with it. |
| Save window, "What": program or one tone | Removed. Tone files are in More... |
| Save window, "Where": your bank and slot | Removed. User is the place; "Save here..." picks a slot. |
| Save window, "Where": a bank file of yours, a new bank file | Removed (U4). |
| Save window, "Where": program file | Moved into More... |
| Browser **Load program**, **-> Lower**, **-> Upper**, **New blank program** | Kept. |

## 5. Bank files: bundles and old banks

**Make a bundle, "Road Set".** Show User, More... > Save "User" as a bank file..., name it. The file holds the stored
programs. To pick only some: New empty bank file..., load each program, select a slot in the
file, Save here...

**Install a bundle.** Put the file into the Banks folder (More... > Show my files). It is then in the chooser's
menu. Or use Open bank file... from anywhere.

**Take programs from it.** Select one, Copy to User: it goes into the first free slot and your current sound does not
change. Or More... > Copy all to User: copies every program that is not empty, in order. If there is not enough room,
nothing is copied: `"Road Set" holds 40 programs and User has 12 free slots. Nothing was copied.`

**Users of 0.10.x** see `My bank`, `My bank 2` and the others in the chooser's menu. Nothing is moved, renamed or
deleted. Songs that use them open as before, and Save on such a program still writes into that file with one click.
Before step 3, one program moves with three clicks: load it, Save as new..., Save.

---

*From here on: detail for the review and the implementation.*

## 6. The User bank's file

| Question | Answer |
|---|---|
| Where | `Documents/Exitium/<plugin name>/Banks/User.vsbank`; B-Side: `User.bsbank`. An ordinary bank file, format 1. |
| Per plugin | Two plugins, two folders, two User banks. They cannot be mixed: the file names its instrument. |
| Created | By the first save or copy into User. Opening the editor, looking at User or loading a song creates nothing. |
| Already there | A 0.10.x bank that someone named "User" becomes the User bank, with its programs. It is shown as "User" whatever name the file holds. |
| What "empty" means | The slot holds exactly the blank program: name "Init", no category or author, every stored parameter at its default, no table. There is no mark in the file. |

Why no mark: the format stays, 0.10.2 can read and write the file, and filling an empty slot can never lose
anything. Two consequences:

- An untouched blank program saved as "Init" still counts as an empty slot. The window therefore offers
  "My program" as the name for a program called "Init".
- If a later version changes a parameter's default, older empty slots would show as programs called "Init". That
  change must then also recognise the old blank program.

### Several windows, one file

Each instance keeps the bank in memory. Today `storeInBank` and `renameSlot` write that whole copy, so of two
instances that both save, the second removes the first one's program. With a bank shared by every
instance this must change (R43, R44):

| Situation | Behaviour |
|---|---|
| Two instances in one host both save | Each save reads the file again, changes one slot and writes. Both programs are kept. |
| Both saw A4 as the first free slot | The second save finds A4 taken and uses the next free one. The message names the real slot. |
| Both edit User B3 | The second Save finds another version in B3 and opens the window ("Keep both" / "Replace"). |
| A grid is out of date | It is refreshed when the Browser or a bank or program menu opens, before every save, and every 2 s while an editor is open (file time and size only). |
| The program playing was replaced elsewhere | The sound stays. The program is marked changed. |
| Two hosts at once | As above; everything is decided from the file, not from memory. |
| Both write within the same few milliseconds | One save can be lost. It needs two people or a script. No lock file: proposed as "won't fix". |
| 0.10.2 and the new version side by side | 0.10.2 still writes its whole copy and can remove newer programs. Goes into the release notes. |

### When something is wrong with the file

| State | Shown | Save |
|---|---|---|
| No file yet | 64 empty slots | creates it |
| File gone while the plugin runs | the programs from memory | writes them back, plus the new one |
| Damaged, no permission, newer format | "User (cannot be read)", no cells | refused, window state above; the file is never touched |
| Read-only | normal | refused: "The file is read-only (User.vsbank)"; the window stays open (R29) |
| The file is a symbolic link | as "cannot be read", with the reason "is a link" | refused, as R37 (b). A linked **folder** works. |
| Documents folder cannot be written | normal, empty | refused: "The folder could not be created"; More... can save a program file elsewhere |
| Cloud folder, file not downloaded | "User (cannot be read)" until it is there | refused, never treated as empty |
| Cloud service made a conflict copy | it is listed as a bank file | copy the programs over by hand |

Two traps for the implementer:

- **"No file" and "cannot open the file" must be told apart.** `readPresetFile` returns only a sentence today. A
  placeholder left by a cloud service (a hidden file beside the real name) counts as "cannot be read".
- **On Windows `resolveBankFile` uses `juce::File::isSymbolicLink`**, which is true for every reparse point,
  so possibly for cloud files too. `isLinkFile` in the same file exists for that reason. Use it here.

## 7. Sessions, hosts and program numbers

**What a session stores:** the same fields as today. For a User program: `bankKind = user`, `bank = User.vsbank`,
`bankName = User`, `program`, `name`, `modified`. No new field, so `stateVersion` stays 1. 0.10.2 opens such a
song as one with a bank file called "User".

| Song reopened | Shown | Save |
|---|---|---|
| User B3 holds the same sound | User B3, unchanged | nothing to do; after an edit, one click |
| B3 holds something else | User B3, changed (R36) | asks: keep both, or replace (U3) |
| The song was saved with unsaved changes | User B3, changed | asks once (U3) |
| B3 is empty, or there is no User file | User B3, changed. No "bank not found". | one click into B3: nothing can be lost |
| User cannot be read | "User cannot be read", in no slot; the sound is the song's | window state above |
| Names a bank file (0.9.0 to 0.10.2) | as today, also "bank not found" | as today, plus the question of U3 |
| Factory program | as today (R9) | as a factory program |

The sound always comes from the song, never from the bank.

**Numbers** (U2, option A):

| Current program from | Host list and MIDI program 1 to 64 | 65 to 128 |
|---|---|---|
| Factory | Factory A1 to H8, exactly as today | ignored, as today |
| User | User A1 to H8; an empty slot gives a blank program, named "Init" in the host | ignored |
| A bank file | that file's A1 to H8, as today | ignored |

MIDI Bank Select does nothing, as today. Looking at another bank does not change the list. A program change reads the
bank from memory, never from the disk.

**Worth knowing:** after a save the current program is in User, so numbers now mean User slots. A player who
relies on factory numbers must load a factory program again. This is how a bank file behaves today, but it
will happen more often. The manual must say it.

## 8. Rules

### Changed rules of `save-design.md`

| Rule | Change |
|---|---|
| R6 | Saving a program file from a program in a slot changes nothing else: slot, name and changed mark stay. In no slot: as today. |
| R7 | "New blank program" leaves its slot in every bank. Today Save after it would replace the User program it started from. |
| R8 | Applies only when the current program's bank is really replaced. Looking at a bank is R46. |
| R11, R12 | Replaced by R40 and R41. |
| R13, R26 | A SAVED message stays its full 8 seconds; a hover does not end it. |
| R14 | Holds. The place is now "Save here..." and the two window states that replace. |
| R16, R17 | Removed from the Save window (step 3, U4). A new bank file is empty. |
| R18 | Program name: a free name in User ("Copper Fanfare 2"). "My bank" is only for a new empty bank file. |
| R24 | From step 2 on, no question for opening a bank file: nothing is discarded any more. It stays for "New blank program". |
| R28 | While a session's bank is missing or pending, "the current program's bank" is Factory. A missing User file is not "missing". |
| R29, R30 | Hold. The window that comes back is the new one. |
| R36 | Holds, and is applied again after a refresh (R44). |
| R37 | Holds; `User.vsbank` falls under (b). |

R1 to R5, R9, R10, R15, R19 to R23, R25, R27, R31, R32, R34 and R35 stay as they are. R22 (no format or state change) holds.

### New rules

- **R38. User always exists.** The chooser offers Factory and User in every state. Without a file User shows 64
  empty slots. Only a save or copy into User creates the file.
- **R39. Empty.** A slot is empty when its program is the blank program (section 6). Empty slots show "(empty)", form no
  category, and are skipped by `<` and `>`. With no other program to go to, `<` and `>` do nothing.
- **R40. Where Save goes.** A program linked to a slot of User or of a bank file: that slot, if R41 allows it. Every other
  program: the Save window, and from there the first empty User slot. "Save as new..." always opens the window.
- **R41. What Save may overwrite without asking.** Save writes at once only if the slot, read from the file at that
  moment, is empty or holds the program the current one was loaded from or last saved as. Sounds compare as in R36, names
  exactly. A restored program has no such origin unless R36 found it equal to its slot. Otherwise the
  window opens in its second state, with "Keep both" chosen. This holds for bank files too. A rename made in this
  instance is not "another version". "Replace" after a question replaces only the program the question named: if the
  slot holds something else by then, nothing is written and the question is asked again (added after the review of
  step 1).
- **R42. After a save into User** the program is linked to that slot, unchanged. The Browser shows User with
  the slot selected, also when another bank was being looked at. "Save here..." links to its slot in the same way,
  in User or in a bank file.
- **R43. One slot at a time.** Every write to User or a bank file (save, copy, rename, delete, a host's rename) reads the
  file, checks the slot, replaces that slot only, and writes atomically. If the target of a new program is no longer
  empty, the next empty slot is used. A rename of a slot that holds another version by now is refused: nothing is
  written, the grid shows what the slot really holds, and the host is told the real name (added after the
  review of step 1).
- **R44. Refresh.** When the file changed, the bank in memory is replaced and `bankGeneration` advances. The sound, link,
  name and `programEpoch` stay. An unchanged current program that differs from its slot is marked changed. The refresh runs on
  the message thread, never from a host's call, and not while no editor is open, except before a write.
- **R45. A bank that cannot be read is never written**, replaced, renamed or treated as empty.
- **R46. Looking is not loading.** Choosing a bank in the Browser changes the grid, chips and selection only: not the sound,
  link, changed mark, host list, session or a queued program request.
- **R47. Numbers.** The host's list and program changes address the bank of the current program (section 7).
- **R48. Full.** With no empty slot the window asks which program to replace, with nothing preselected.
- **R49. Slot actions.** "Save here..." on an empty slot saves at once under the current name; on an occupied one it asks.
  "Delete..." always asks. If the current program is linked to a deleted slot, the sound stays, in no slot, changed. "Copy to
  User" and "Copy all to User" change neither the sound nor the bank shown. Copy all is all or nothing.
- **R50. One More... menu.** Every file action is in it and nowhere else, except opening a bank file, which the chooser also has.

### Texts

| Where | Text |
|---|---|
| Window, normal | `Goes into User A4, the first free slot.` / `The factory program stays as it is.` |
| Window, other version | `User B3 holds another version now: "Glass Pad".` or, if the names differ, `User B3 holds "Old Pad" now.` |
| | `Keep both: save this one into User A7 (free)` / `Replace the one in User B3` |
| Window, full | `User is full (64 programs). Choose one to replace:` |
| Window, unreadable | `Your User bank cannot be read, so nothing can be saved into it. The file is left as it is.` |
| Saved, from Factory | `Saved "Copper Fanfare" into User A1. The factory program is unchanged.` |
| Saved, new | `Saved "Glass Pad" into User A7.` |
| Saved in place | `Saved "Glass Pad" into User B3.` For a bank file: `... into B3 of "My bank".` |
| Saved, replacing | `Saved "Glass Pad" into User B5, replacing "Old Pad".` |
| Program file | `Saved a copy of "Glass Pad" as Glass Pad.vsprog in Exitium/Vintage Synth/Programs.` |
| Bank file | `Saved "User" (23 programs) as Road Set.vsbank in Exitium/Vintage Synth/Banks.` |
| ... with unsaved changes | + ` Your unsaved changes to "Glass Pad" are not in it.` |
| Copied (NOTE) | `Copied "Night Bus" to User A9.` / `Copied 20 programs of "Road Set" to User.` |
| Not copied (NOTE) | `User is full. Nothing was copied.` / the "Copy all" sentence of section 5 |
| Question, save here | `Replace "Old Pad" in User B5 by "Glass Pad"?` Buttons: Replace, Cancel |
| Question, delete | `Delete "Old Pad" from User B5? This cannot be undone.` Buttons: Delete, Cancel |
| Deleted, renamed (NOTE) | `Deleted "Old Pad". User B5 is empty.` / `Renamed User B5 to "Slow Pad".` |
| Current program line | `Current program: User B3 "Glass Pad".` |
| ... changed | `Current program: User B3 "Glass Pad" *, changed. Save stores it there.` |
| ... factory, changed | `Current program: Factory A3 "Copper Fanfare" *, changed. Save puts your version into User.` |
| ... in no slot | `Current program: "Init" *, in no slot. Save puts it into User.` |

Help texts (at most two sentences and 170 characters; B-Side's tone texts add "with its table"):

- `ui.save`: Stores your program. A User program goes back into its slot; a factory program is kept as a new one in User.
- `ui.save_as`: Keeps what you hear as a new program in the first free User slot. The program you started from stays as it was.
- `ui.more` (new): Files: save or load one program, one part's sound or a whole bank, and show the folder they are in.
- `ui.bank`: Which bank the grid shows. Looking at a bank does not change your sound; loading a program does.
- `ui.bank_files` (new): Bank files in your Banks folder, for example a bundle you were given. Copy programs from them into User.
- `ui.save_name`: The name of the program in the grid and in the host's list.
- `ui.save_here` (new): Saves what you hear into the selected slot. If the slot is taken, you are asked first.
- `ui.slot_rename` (new): Changes the name of the selected program. Its sound stays as it is.
- `ui.slot_delete` (new): Empties the selected slot, after a question.
- `ui.copy_to_user` (new): Copies the selected program into the first free User slot. Your current sound does not change.

`ui.save_what`, `ui.save_where`, `ui.save_slot`, `ui.save_tone`, `ui.load_tone_file`, `ui.import_bank` and
`ui.export_bank` go. The menu items explain themselves.

### Keyboard, focus, screen reader

- **Opened with a key**, the window focuses the name field with its text selected. **Opened with a press**, the focus goes to the
  window itself, as today, so the space bar stays the host's. Clicking the field starts typing.
- **Enter** saves from the field and from the window itself (new). On a focused button it presses that button. In the "full" state it does
  nothing until a program is chosen. Esc closes.
- **Tab order:** name, the two choices or the list (if shown), More..., Cancel, Save, close. It stays inside the window.
- **The bank switch** is one Tab stop: a radio group "Bank" with Factory and User (arrow keys), then the files button.
  A mouse press gives neither the focus.
- **Browser order:** bank, search, chips, grid, panel top to bottom.
- **Announced:** the line that says where the program goes is part of the name field's description. The SAVED sentence
  is announced when it appears; "Saved" on the button is not. An empty cell reads "A4, empty".

## 9. What the change touches

### Code

| File | Functions | Change | Step |
|---|---|---|---|
| `source/common/presets/PresetManager.*` | new `userBankFile()`, `refreshUserBank()`, `firstEmptySlot()`, `storeInUser()` | the User bank in memory and its state (absent, ready, unreadable) | 1 |
| | `storeInBank`, `renameSlot`, `storeInBankFile` | read again, check the slot, change one slot (R41, R43) | 1 |
| | `applyHeld`, `setCurrent`, `showUserBank`, `restoreSessionInfo` | keep the program's origin (R41) | 1 |
| | `resolvePendingBank` | an absent User file is an empty User bank; no origin unless equal | 1 |
| | `initialise` (R7), `saveProgramFile` (R6), `selectNext`, `selectPrevious` (R39) | as the rules say | 1 |
| | `slotMeta`, `slotValue`, `slotHasTable`, `applyToneFromSlot`, `selectProgram`, `saveBankCopy` | take the bank to read from: Factory, User or the open file | 2 |
| | `loadBankFile` | split: open for looking, and load a program from it | 2 |
| | new `copyToUser`, `copyAllToUser`, `clearSlot`, `createEmptyBankFile` | slot actions | 3 |
| `source/common/presets/PresetFiles.*` | `readPresetFile`, `resolveBankFile` | report "absent" apart from "cannot be read"; use `isLinkFile` | 1 |
| `source/common/presets/PresetModel.*` | new `isEmptyProgram` | R39 | 1 |
| `source/common/presets/PresetActions.*` | `save`, `saveAs`, `savesInPlace`, `storeInSlot` | R40 to R42 | 1 |
| | `showLoadMenu`, `handleLoadChoice` | become the More... menu | 1 |
| | `saveIntoNewBank`, `saveIntoBankFile`, `showBankFileSlots` | behind More... in step 1, removed in step 3 | 1, 3 |
| `source/common/presets/PresetBar.*` | labels, `bankText`, `programMenuModel` | Save, More..., "User programs" | 1, 2 |
| `source/common/ui/models/SaveModel.h` | `placesFor`, `defaultPlace` and the texts | replaced by the window's states | 1 |
| `source/common/ui/SaveWindow.*` | most of it | name, target line, two choices or a list, More... | 1 |
| `source/common/ui/pages/BrowserPage.*` | constructor, `refreshBank`, `refreshState`, `showBankMenu`, `chooseBank`, `resized` | buttons (1); bank switch and bank looked at (2); slot row (3) | 1 to 3 |
| `source/bside/ui/SharedPageHooks.cpp` | `browserStepSpeedText` | reads slots of the bank looked at | 2 |
| `source/common/ui/frame/EditorFrame.*` | `showMessage`, `openDialog` | full 8 seconds, announced | 1 |
| `docs/ui/help-texts.md`, `docs/ui/bside-help-texts.md` | `ui.*` | texts above | 1 to 3 |

Nothing here runs on the audio thread, and `requestProgram` stays one atomic store. A host may rename from its own thread, so the
read-check-write of `renameSlot` runs there too, as its write does today.

### Existing tests that change

| Test | Why |
|---|---|
| `tests/preset_unit/PresetSaveRulesTests.cpp`: R6, R7, R8, and the R31/R32 cases for Init in a user bank | changed rules |
| the same file: R16, R17 | step 3 removes these paths |
| `tests/preset_unit/PresetBrowserApiTests.cpp`: "PresetActions: Save stores in place only in a slot of your bank (R11)..." | R40 |
| `tests/preset_unit/PresetR36Tests.cpp`, `PresetR36ReviewTests.cpp` | must still pass; cases for User are added |
| `tests/ui/SaveFlowTests.cpp` and its four review files; `tests/bside/ui/SaveFlowTests.cpp` | window, places, sentences, the hover case |
| `tests/ui/BrowserPageTests.cpp`: chooser, files, "Top bar: Save is the contract's Save (R11)" | R40, R46, labels |
| `tests/ui/SpaceBarTests.cpp` | same rule; "first control" is now the name field |
| help text and accessibility tests of both plugins | new and removed controls |
| `tests/ui/golden/browser_*.txt`, `tests/bside/ui/golden/browser_*.txt`, and any snapshot that holds the top bar's labels | layout |
| `docs/images/browser.png`, `bside-browser.png`, and the pictures that show the top bar | pictures |

`Release0100FixtureTests.cpp` must pass **unchanged**: it is the proof that old files and songs load.

### New tests (each fails without its rule)

| Rule | Test |
|---|---|
| R38 | No file: User shows 64 empty slots; opening the editor and restoring a session create no file; the first save creates it with one program. Both plugins. |
| R39 | Blank is empty. One parameter, the name or a table changed is not. An "Init" with a changed sound is not. `>` goes from A3 to B1 when A4 to A8 are empty. |
| R40 | From Factory, after Init and after a program file: Save opens the window and writes nothing; commit fills the first empty slot. The second program lands in the next slot of the same file. |
| R41 | The slot is changed on disk behind the instance: Save writes nothing and the window has "Keep both" chosen. The same for a restored changed session. An empty slot: written at once. |
| R42 | After the save the Browser shows User with the slot selected; a second Save after an edit opens nothing. |
| R43 | Two managers on one folder, both loaded, save by turns: the file holds both programs. Both aim at A4: A4 and A5. The same with a host rename. |
| R44 | Manager A saves; B's grid shows it after a refresh; B's `programEpoch` and sound are unchanged; B's unchanged program from that slot is marked changed. |
| R45 | Damaged, format 2, unreadable, linked: every kind of write refuses and the file's bytes are the same afterwards. |
| R46 | Look at each bank with a changed User program: link, changed mark, host names and saved state are equal before and after; Save still takes one click. |
| R47 | Program change 5 with a Factory, a User and a bank-file program current. While looking at another bank: still the current one's. |
| R48 | 64 programs: the button is disabled until a choice; the other 63 are unchanged. |
| R49 | Each action, both answers. Copy all with one slot too few copies nothing. |
| R50 | The menu's items per state; the Save window's menu has the first group only. |
| R22 | A session with a User program has the same properties as before. A 0.10.2 song and bank file named "User" (new fixtures, made with the release) open with their programs. |

### Steps

| Step | Contains | Size | On its own it gives |
|---|---|---|---|
| **1. Save into User** | The User bank, safe writing, the new window, the More... menu, the messages, "User" in today's chooser menu | **Large** | Your complaint is solved: 2 clicks, then 1; one Save; the program is visible afterwards |
| **2. Look without loading** | The bank switch, looking at banks, the list of bank files, the refresh while open, "User programs", "Show my files" | **Medium** | Browsing never costs a sound; bank files are found |
| **3. Slot actions and bundles** | Save here, Rename, Delete, Copy to User, Copy all, New empty bank file; the old bank-file saves go | **Medium** | Bundles and moving old banks are comfortable |

The contract (`docs/architecture.md` 6b.6, 9.3.7) changes first, in its own commit. Each step can be released.
Until step 2, switching banks behaves as today: a changed program is cut loose from its slot, and the next Save makes a new one.

### Risks

| Risk | Answer |
|---|---|
| All of a user's sounds are in one file | Atomic writes (as today), one slot per write, never written when unreadable (R45). An automatic backup is not included. |
| Saving reads and writes 64 programs on the message thread | "Into a bank file of yours" does the same today. Measure once with a full B-Side bank with tables. |
| A slow or offline Documents folder stalls the editor | Reads only on the listed occasions; the 2-second check asks for time and size only, and only while an editor is open. |
| Program numbers now often mean User (section 7) | U2; a sentence in the manual and the release notes. |
| Step 1 touches rules with many review tests (R25 to R36) | The tests stay; an independent review, as for those rules. |

## 10. Not covered

- Moving slots by dragging, sorting, undo of a delete, more than 64 User slots, several User banks.
- Categories and authors: a saved program keeps the ones it came with. There is no editor for them.
- MIDI Bank Select (U2, option B).
- An automatic backup of User, and merging conflict copies of a cloud service.
- Remembering the last bank or program per computer.
- B-18 and B-19 (links in the Banks folder): later, as decided.
- Pictures: the text art stands in for wireframes; no plugin was built for this note.
