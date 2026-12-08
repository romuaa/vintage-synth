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
- **Bugs are tracked for the latest release only** (now 0.10.0). When a new release is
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

## Bugs (latest release: 0.10.0)

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| B-3 | Vintage | Not verified: during a demo the plugin seemed to stop responding to changes of factory program | In progress | Owner, 2026-12-05. Diagnosis (2026-12-07, branch `bugs/b3-diag`, hidden test `[.b3diag]`): **not reproduced**; in every sequence tried the last program selected was fully applied (editor, host, MIDI, restores, bypass, re-prepare). Candidates that fit: a single click in the Browser only selects and shows a program's details, it does not load it; a host does not send a program that the plugin already reports as current; a host that records automation plays a program's parameter values back. Waiting for the owner's answers (host, how programs were changed, what the top bar showed). |
| B-1 | Both | The space bar starts the host's transport while the plugin window is active (it types a space only while B-Side's table text has the focus) | Todo | Seen by the owner on macOS, 2026-12-01: "ok for now"; kept as a bug on 2026-12-05 (F33). No keyboard-focus setting was changed (F27). |
| B-5 | Both | A song reopened in a user bank shows its program as unchanged in its slot, also when that slot of the bank file was rewritten since the song was saved (the sound is the song's, the slot holds something else, no `*`) | Todo | Found by the independent review of B-2 step 1, 2026-12-07; behaviour of 0.10.0. A comparison of the restored sound with the slot when the bank is read would mark it changed; to check first that it never marks an untouched song. |
| B-6 | Both | A parameter that the host automates while a save is writing its file is not counted as a change: the program is shown as unchanged although it differs from what was saved | Todo | Found in the fix round of B-2 step 1, 2026-12-07; behaviour of 0.10.0, a window of milliseconds. Detecting it touches the parameter listener, which the audio thread can reach: its own careful step. |
| B-7 | Both | A Save window opened in the microseconds between two steps of a host's session restore belongs to the restored program but shows the old program's name; its Save would store the restored sound under that name (as a new bank or a program file) | Todo | Found by the fourth check of B-2 step 2, 2026-12-08; older than B-2 and narrower since it (`PresetManager::restoreSessionInfo` advances the program counter with the bank status, then sets name and link in a second locked step). Not hit by any probe. Fix: one locked step, the counter advanced last; then a review of the locking. |
| B-2 | Both | A factory program can be overwritten. It must not be: a changed factory program is saved as a user program | Done | Owner, 2026-12-04. The built-in factory data was never written, but saving a bank copy made the copy the current bank without saying so, and a factory slot showed a saved program's name. Solved with T-12 as one design (`docs/ui/save-design.md`, approved by the owner on 2026-12-07, F34 and F35; rules R1 to R30; contract `docs/architecture.md` 6b.6). Step 1 (the preset manager) was reviewed independently twice, step 2 (the editor) three times plus a check of the last locking change; the fixtures written by release 0.10.0 load as that release read them. Pull request 69, not merged yet: its first CI run failed in tests (T-23, T-24, fixed since; a second run is needed). Left for the owner: trying the editor (wording and layout). |
| B-4 | Both | Loading a bank file ("Load... > Bank file...", the Browser's "Import..." and the bank chooser's "Load bank file...") replaces a changed sound without asking | Done | Found by the save design, 2026-12-07. Owner, 2026-12-07 (F35): it asks first, and so does "New blank program" (rule R24). Built with B-2, same pull request. |

## Tasks

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| T-13 | Both | Rename the release from "Exitium Vintage Synth and Exitium B-Side" to "Exitium Synths & FX" | In progress | Owner, 2026-12-04 and 05 (F33): more instruments and effect plugins are expected; the name must show whole on the releases page. The published 0.10.0 is renamed too (title only; tag and files unchanged). Left to do: the release title and texts of the release run (`docs/architecture.md` section 10 first). |
| T-26 | B-Side | Four more tests assert that another thread made progress during a fixed 1.5 seconds: `tests/bside/unit/HandoverTests.cpp:192`, `tests/bside/integration/TablePresetTests.cpp:976`, `:1058`, `:1101` | Todo | Found while fixing T-21, 2026-12-08. Same weakness as T-21 (the result depends on thread scheduling); none has failed in CI so far. Make each wait for the other thread instead of asserting that it ran. |
| T-25 | Both | Check whether the test executables are built with warnings as errors in CI and in the Linux step of the local gate, and make them so if not | Todo | Reported by the independent review of T-23 and T-24, 2026-12-08: only `scripts/preflight.sh` (macOS) passes `-DCMAKE_COMPILE_WARNING_AS_ERROR=ON`; the property is set on the plugins, `vs_juce_modules` and `vs_test_core`, not on `VintageSynthTests` and `BSideTests`; a GCC warning in `tests/ui/SaveFlowReview2Tests.cpp:320` (`-Wvolatile`) did not fail the Linux step. Not yet checked by the orchestrator beyond the property list; earlier CI runs did fail on MSVC warnings in test sources, so find out which targets those were. |
| T-4 | Vintage | Retake the eight pictures in `docs/images/` | Todo | They predate the product-name block in the editor. |
| T-5 | Vintage | Go through the factory programs | Todo | Owner, 2026-11-19: some programs sound exactly the same. Deferred ("later"). |
| T-6 | Both | Hands-on install of 0.10.0 from the Windows and Linux zips | Todo | The release run loaded both plugins from the zips on Windows x64 and Linux x86_64; nobody has done it by hand. |
| T-7 | Both | A real screen-reader pass through both editors | Todo | Not done anywhere. |
| T-8 | Both | Hands-on check on Windows ARM64 and Linux ARM64 | Todo | Both are experimental: built and unit-tested only. |
| T-9 | Both | Owner's review of the decisions still marked "(review)" in `docs/decisions.md` | Todo | Among them the S4a and S4b readings and the B-Side editor contract. |
| T-10 | B-Side | Remove the avoidable cutoff-table rebuilds on a resonance write | Todo | Two of three rebuilds per write are avoidable (cost only; no change in sound). |
| T-11 | Both | Decide what to do if the validation tool's host crashes in the middle of a run again | Todo | Seen once in CI (2026-11-26). Options: retry the whole call, or nothing. Seen a second time on 2026-12-07 (run 47916148559, attempt 2, distro check ubuntu-26.04, B-Side, "Open plugin (warm)": a segmentation fault inside the tool's own event loop; the same bundle check passed in attempt 1). |
| T-16 | Both | Saving onto a symbolic link replaces the link by a plain file (the link's target stays as it was) | Todo | Found by the independent review of B-2 step 1, 2026-12-07. Every save writes a temporary file and renames it over the target. Decide: write through the link, or refuse. |
| T-17 | Both | A program renamed by a host on its own thread while a store or another rename is writing: the file and the bank in memory can differ afterwards, or the rename is lost | Todo | Found by the second review of B-2 step 1, 2026-12-07. Not reachable in VST3 (the wrapper never calls the rename); behaviour of 0.10.0. |
| T-19 | Both | CI: the merge step of the two bundle jobs checks a missing architecture folder only for the last plugin (a failing first test of `test A && test B` inside the loop is ignored) | Todo | Found by T-14, 2026-12-07; behaviour kept as it was (`scripts/ci/merge-bundles.sh`). |
| T-20 | Both | The local gate does not check that actions are pinned by commit and that runner images are pinned; only the trigger policy and the permissions are checked | Todo | Found by the independent review of T-14, 2026-12-07 (an unpinned action and `ubuntu-latest` both pass `scripts/preflight/docs-check.sh`). The rule is in `CLAUDE.md`. |
| T-21 | B-Side | A test depends on thread scheduling: "Cutoff text: reading the text from another thread while the model changes..." requires the writer thread to have run more than 100 times during the reads (`tests/bside/ui/CutoffTextTests.cpp:377`) | Done | Failed on Windows x64 in CI runs 47916148559 (2026-12-07) and 48054224495 (2026-12-08, first attempt, `0 > 100`): the reads finished before the writer thread got its turn. Fixed 2026-12-08, branch `tests/t21-cutoff-text-threads`, test code only: the reader waits for the writer's first write, reads on until the writer has written more than 100 times, and one register must be read with two different texts; a 10 s limit fails with a message instead of hanging. Reviewed independently ("mergeable after small fixes": the write counter overflowed 32 bits within seconds, one check could not fail, the writer was not joined if the code under test threw; all fixed). What the test does not catch: a mixed model and variation pair (accepted by design) and a very narrow torn read (about 1 run in 30). Not verified on Windows until the pull request's CI run. |
| T-22 | Both | The owner's trial of the new saving in a host: real file dialogs (titles, the overwrite question), the error and question windows inside a host, focus after a dialog closes, and a screen reader | Todo | From the reviews of B-2 step 2, 2026-12-08: none of this can be checked by the tests. Start with `scripts/dev-host.sh`. |
| T-24 | Both | Three save tests provoked a failed save by making a folder read-only, which does not stop a write on Windows | Done | Found by CI run 48006107833 (2026-12-08). The tests make the bank file read-only instead (`tests/support/FailingSave.h`); the read-only folder stays covered at manager level on macOS and Linux. Built, reviewed independently and fixed, 2026-12-08; pull request 69. Windows confirmed only by the next CI run. |
| T-23 | Both | The "Release 0.10.0 fixtures" tests compared loaded parameter values bit for bit with values recorded on arm64; with MSVC and on x86_64 the same files load a last-digit amount away, so all ten tests failed there | Done | Found by CI run 48006107833 (2026-12-08). Cause: the framework's range conversion is a fused multiply-add on some systems only. The comparison is bit for bit on macOS arm64 and within 2 ulp of the parameter's range elsewhere (`tests/support/FixtureFloatCompare.h`; `docs/decisions.md`). Built, reviewed independently and fixed, 2026-12-08; pull request 69. Windows and Linux x86_64 confirmed only by the next CI run. |
| T-12 | Both | Saving a tone file or a bank file is unclear: the editor must explain itself. Today it is not clear at all what a tone file is and what a bank file is | Done | Owner, 2026-12-04. One design with B-2 (`docs/ui/save-design.md`): a Save window that says what each choice saves and where, new headings and labels, a Current program line, a confirmation after every save. Same pull request as B-2. The owner judges the wording and the layout at the trial. |
| T-15 | Both | Make the hold around a program apply safe against an exception | Done | Found by the B-3 diagnosis, 2026-12-07: a call that throws inside an apply left the hold on, and the audio kept the old values. The hold, the "apply in progress" counter and each parameter's change gesture now end on scope exit. Built, reviewed independently and fixed; same pull request as B-2. |
| T-14 | Both | Clean up and refactor the GitHub Actions workflows | Done | Owner, 2026-12-04 and 2026-12-07: large sections of tangled shell code in them; make them as simple as possible with the same function. Built, reviewed independently and fixed (2026-12-07), branch `tasks/t14-workflows`: the shell of `build.yml` is 20 named scripts under `scripts/ci/`, every step is a one-line call (901 lines to about 610). Triggers, inputs, pins, runner images, job names, caches and artifacts are unchanged. CI run 47916148559 (`targets=all`, `tests=full`, 2026-12-07): every job passed in one of its two attempts; the two failures were an unstable test (T-21) and the validation tool's own host crashing (T-11), neither in the workflow. The full local gate passed on the branch (all seven steps, 30m37s, 2026-12-08). Pull request 68. The release path runs only in a release run. |
| T-18 | Both | A shorter README that introduces both plugins first and links to the rest; the details moved to their own files under `docs/` | Done | Owner, 2026-12-07. Pull request 67, merged 2026-12-07. |
| T-3 | Both | Dependency update: JUCE 9.0.5 to 9.0.6 | Done | Pull request 66, merged 2026-12-07; full local gate and CI run 47439685082 green. |
| T-2 | Both | Dependency update: two pinned CI actions | Done | Pull request 66, merged 2026-12-07. |
| T-1 | Both | Records after publishing 0.10.0 (README, changelog header, `CLAUDE.md`, status) and this task list | Done | Pull request 65, 2026-12-05. |
