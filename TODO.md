# TODO

The project's task list: what is asked for, what is broken and what needs doing. It is kept
current in every pull request (rule in `CLAUDE.md`, "Task list"). What is merged and how it went
is in [`docs/status.md`](docs/status.md) and [`CHANGELOG.md`](CHANGELOG.md); why something was
decided is in [`docs/decisions.md`](docs/decisions.md). This file holds only the tasks.

## How this list works

- **Three lists.** *Features* are additions to what the plugins can do. *Bugs* are reported
  problems in the latest release. *Tasks* are everything else: dependency updates, refactoring,
  cleanup, checks, records.
- **Three statuses.** `Todo` (not started), `In progress` (someone is working on it; say who or
  which branch in the notes), `Done` (merged to `main`, or closed with the reason in the notes).
- **IDs** are `F-n`, `B-n` and `T-n`, counted per list and never reused. Use them in branch
  names, commit messages and pull requests.
- **Order inside a list:** In progress, then Todo in the order they should be done, then Done
  (newest first).
- **A new item** gets one line: what is wanted, where it came from (owner, an issue number, a
  review) and the date. Details belong in the contract (`docs/architecture.md`) or the issue,
  not here.
- **Bugs are tracked for the latest release only** (now 0.10.1). When a new release is
  published, every open bug is checked against it: still present, it stays with the new
  version; gone, it is set to Done. A bug reported against an older release is first reproduced
  on the latest one.
- **Done items are removed at the next release.** They stay visible until then; after that the
  changelog and `docs/status.md` are the record.
- **"Plugin"** says which plugin an item belongs to: Vintage, B-Side or Both.

## Features

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| F-1 | B-Side | S5, the next B-Side step after its first release | Todo | Owner decision F1. The contract comes first. To take in: pulse-width and filter movement that keeps running across notes (a finding of the bank's survey). |
| F-2 | Both | Signed builds and installers | Todo | Waits for the owner's signing identities (skill `release`, "Later"). |
| F-3 | Both | Playing from the computer keyboard | Todo | Deferred by the owner ("later"). |
| F-4 | Vintage | A "Clean" switch for Cross Mod | Todo | Deferred by the owner. Reference: branch `study/crossmod-aliasing`. |
| F-5 | Vintage | Top-bar redesign | Todo | Deferred by the owner. |
| F-6 | Vintage | Final category colours in the Browser | Todo | Deferred by the owner. |
| F-7 | Both | Digits of equal width in value displays | Todo | Deferred by the owner. |
| F-8 | Both | Research: folders that the user creates for their own sounds | Todo | Owner, 2026-12-04. Research first: whether and how; then a proposal for the owner. |
| F-9 | Both | The user's sounds have a default place in the user's home directory, the standard one of each platform (macOS, Windows and Linux will differ) | Todo | Owner, 2026-12-04: use the industry-standard approach, for example a folder `Exitium` in the documents folder or similar. Today's place is `Documents/Exitium/<plugin>`; check it against each platform's convention, and keep sounds saved with 0.9.0 and 0.10.0 found. |
| F-10 | Both | Research: more effects inside the instrument's signal path, at least distortion and flanger | Todo | Owner, 2026-12-04. Effects after the plugin's output are left to the host. Answer: (a) can other effect plugins be loaded and placed in the signal path from the instrument's own window; (b) should new effects be separate effect plugins or be built into the instruments; (c) should existing effects (chorus, delay, reverb; check whether a wah exists) be reworked into effect plugins. A recommendation for the owner before any contract. |
| F-11 | Both | A very good, fully parametric graphical equaliser in the instruments, next to the existing filters | Todo | Owner, 2026-12-04. Research with F-10: a separate effect plugin that can be inserted into the instrument, or built into the instruments' code. |
| F-12 | Both | User slots: a place of the user's own that is always there, so that saving a changed program takes one step (the owner: "have empty slots (user slots) on a bank file on top of the factory sounds") | Todo | Owner, 2026-12-30: saving an altered full program, the most used case, is still cumbersome; bank files stay, for releasing sound bundles. Needs a design for the owner's choice first (a user bank that always exists, or user slots in the same grid as the factory programs); nothing is built before that. The owner on tone files (saving one part's sound), 2026-12-30: "maybe keep it but it is not the most used case": they stay, out of the main saving path. |

## Bugs (latest release: 0.10.1)

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| B-3 | Vintage | Not verified: during a demo the plugin seemed to stop responding to changes of factory program | In progress | Owner, 2026-12-05. Diagnosis (2026-12-07, branch `bugs/b3-diag`, hidden test `[.b3diag]`): **not reproduced**; in every sequence tried the last program selected was fully applied (editor, host, MIDI, restores, bypass, re-prepare). Candidates that fit: a single click in the Browser only selects and shows a program's details, it does not load it; a host does not send a program that the plugin already reports as current; a host that records automation plays a program's parameter values back. Waiting for the owner's answers (host, how programs were changed, what the top bar showed). Rechecked at the release of 0.10.1 (2026-12-29): stays open; never reproduced, and nothing in 0.10.1 was aimed at it. |
| B-18 | Both | A bank file that is a symbolic link in the Banks folder, loaded by hand ("Load bank file..."), is recorded in the song by its name; the reopened song refuses the link and reports the bank as not found | In progress | Found by the fix round of T-16 (a save onto a symbolic link), 2026-12-29; older than it, also in 0.10.1. Low: it needs a link placed in the Banks folder by hand. The sound of the song is kept; only the bank is missing. Options: warn when such a bank is loaded, or record it as a bank outside the Banks folder. |
| B-19 | Both | A bank file saved onto a symbolic link in the Banks folder is not refused when the Banks folder itself is reached through a linked folder (the check compares the path as text) | In progress | Found by the Windows fix round of T-16 (a save onto a symbolic link), 2026-12-30; shown on macOS. Low: it needs a link to the Banks folder and a link inside it, both made by hand; the save writes through the link, and by reading the code a song does not record that bank by name. Fix: compare the real folders. |
| B-20 | Both | Saving a bank in 0.10.1 on macOS: the owner saved a bank, the file did not appear, and when it did its first slot did not hold the program the owner had tried to save | In progress | Owner, 2026-12-30: "It was unclear what the different save buttons do still. When I saved a bank the file did not appear and when it did the first item was not populated with the patch I tried to save." Not about links (B-18, B-19). To find out: which save path does this (the Save window's "Into a new bank file", which should put the program into A1, or the Browser's "Save a copy...", which copies the bank shown and changes nothing else), and whether anything is wrong beyond the wording. An agent reproduces every save path. The wish behind it is F-12. |

## Tasks

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| T-5 | Vintage | Go through the factory programs | Todo | Owner, 2026-11-19: some programs sound exactly the same. Deferred ("later"). |
| T-6 | Both | Hands-on install of the latest release (0.10.1) from the Windows and Linux zips | Todo | The release run loaded both plugins from the zips on Windows x64 and Linux x86_64; nobody has done it by hand. |
| T-7 | Both | A real screen-reader pass through both editors | Todo | Not done anywhere. |
| T-8 | Both | Hands-on check on Windows ARM64 and Linux ARM64 | Todo | Both are experimental: built and unit-tested only. |
| T-9 | Both | Owner's review of the decisions still marked "(review)" in `docs/decisions.md` | Todo | Among them the S4a and S4b readings and the B-Side editor contract. |
| T-22 | Both | The owner's trial of the new saving in a host: real file dialogs (titles, the overwrite question), the error and question windows inside a host, focus after a dialog closes, and a screen reader | Todo | From the reviews of B-2 step 2, 2026-12-08: none of this can be checked by the tests. Start with `scripts/dev-host.sh`. 2026-12-29: the owner went through the saving of 0.10.1 in a macOS host before publishing (Save window, file dialogs, confirmations, the questions, wording) and replied "installed ok". Still open: an error window inside a host, and a screen reader (T-7). 2026-12-30: add to the trial the space bar (T-28: it must start and stop the host after any mouse click in the editor, and type a space in the text fields). |
| T-28 | Both | Check that the space bar types a space in every text field of both editors (program and file names in the Save window, the Browser's search, a typed parameter value, B-Side's table text) and starts and stops the host everywhere else | Done | Owner, 2026-12-09, from closing B-1 (the space bar starting the host: wanted behaviour). 2026-12-30, branch `tasks/t4-t10-t16-t28`: every text field types a space; the check found that a mouse click gave button-like controls the keyboard focus, which then took the space bar (409 of about 1,300 places pressed). Fixed: a press gives such a control no focus, and the focus does not land on one by itself (rule in `docs/architecture.md` 9.2.5). Two independent reviews (2 must, 3 should, 3 nit; then 0, 0, 3). Tested with the framework's own focus, mouse and key code in a window in memory; **not tried in a real host or a real window** (the owner's part, with T-22). The owner decided on 2026-12-30 that space keeps activating a control reached with Tab. Left: a click on the greyed Slot box of the Save window no longer ends typing in Name (hidden test `[.t28-review2-open]`). |
| T-4 | Vintage | Retake the eight pictures in `docs/images/` | Done | 2026-12-29, branch `tasks/t4-t10-t16-t28`: rendered off-screen by a hidden test case (`VintageSynthTests "UI shots: the eight*"`), 1360 x 784, as B-Side's are; they show the product name, the new saving and version 0.10.1. The orchestrator looked at all eight. They will show an old version number after the next version bump. |
| T-10 | B-Side | Remove the avoidable cutoff-table rebuilds on a resonance write | Done | 2026-12-29, branch `tasks/t4-t10-t16-t28`: a resonance write with the cutoff moving builds the table once instead of three times (`Filter::adoptCutTable`); the output is bit for bit the same (the independent review: 8,000 random write sequences, 242 million samples, none differing). A mode write in the same window still builds up to two more. |
| T-16 | Both | Saving onto a symbolic link replaces the link by a plain file (the link's target stays as it was) | Done | Found by the independent review of B-2 step 1, 2026-12-07. 2026-12-29, branch `tasks/t4-t10-t16-t28`, rule R37 (`docs/ui/save-design.md`, the orchestrator's call, for the owner's review): a save writes through the link to its target; a bank file onto a link in the Banks folder is refused (no song could reopen it); a pipe or device is never replaced; a link that cannot be followed is refused. One independent review (0 must, 4 should, 5 nit), one fix round read by the orchestrator. CI run 52723539760 failed on Windows in two of its tests: a link reached through a linked folder was refused there (Windows removes ".." from a path by its text). Fixed 2026-12-30: the system itself is asked what it opens through the link; a dangling link is walked by each system's own rule. CI run 52741388981 is green on Windows (the two tests ran and passed). Beside it: B-19. Found beside it: B-18. |
| T-31 | Both | The sanitizer job of `build.yml` no longer fits its 60-minute limit safely: split it in two or make it faster | Done | Found by CI run 48521783923 (2026-12-10): cancelled at 60 minutes with no test failed. 2026-12-29, branch `tasks/t31-t19-ci`: the job runs as two shards on two runners, each builds the test binaries and runs every second test of the tier; the limit is 60 minutes again, per shard (`docs/architecture.md` 7.1.4). Before running, a shard checks that exactly its tests would run. Reviewed independently (no test can be lost; three gaps in the checks, fixed). CI run 52620647176 (2026-12-29): green, the shards ran 846 and 845 of 1691 tests in 20 and 22 minutes. |
| T-19 | Both | CI: the merge step of the two bundle jobs checks a missing architecture folder only for the last plugin (a failing first test of `test A && test B` inside the loop is ignored) | Done | Found by T-14, 2026-12-07. 2026-12-29, branch `tasks/t31-t19-ci`: `scripts/ci/merge-bundles.sh` checks both folders of both plugins and names the plugin and the folder. What the old script really missed: Vintage without its x64 folder (Windows and Linux) and Vintage's Linux x64 folder without a library. Self-test in the local `docs` step (22 cases). Reviewed independently: no case is looser than before. Both bundle jobs passed in CI run 52620647176. |
| T-29 | Both | A bug-fix release of both plugins (0.10.1) | Done | Owner, 2026-12-09. Published on 2026-12-29 on the owner's "installed ok, publish": tag `v0.10.1` at `1716755`, six zips and `SHA256SUMS.txt`, from release run 48657094818. The owner installed both plugins from the macOS zips and went through the list of what 0.10.1 changed. The open bugs were rechecked (B-3 stays) and the Done items removed. |
