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
| B-2 | Both | A factory program can be overwritten. It must not be: a changed factory program is saved as a user program | Todo | Owner, 2026-12-04. Read in the code (2026-12-05, not yet reproduced by hand): storing into the factory bank is refused and the Browser says it is read-only; but after "Save bank as..." the saved copy becomes the current bank, with the same programs and names, and Save writes into it. Waiting for the owner's steps. |
| B-3 | Vintage | Not verified: during a demo the plugin seemed to stop responding to changes of factory program | Todo | Owner, 2026-12-05: felt it at some point while showing factory programs; not sure whether it was a mistake in the use of the plugin or the host, or a defect. First try to reproduce (program changes from the editor, from the host and by MIDI, also while notes sound and with a changed program). Closed as Done with the reason if it cannot be reproduced. |
| B-1 | Both | The space bar starts the host's transport while the plugin window is active (it types a space only while B-Side's table text has the focus) | Todo | Seen by the owner on macOS, 2026-12-01: "ok for now"; kept as a bug on 2026-12-05 (F33). No keyboard-focus setting was changed (F27). |

## Tasks

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| T-18 | Both | A shorter README that introduces both plugins first and links to the rest; the details moved to their own files under `docs/` | In progress | Owner, 2026-12-07. Branch `docs/readme-refactor`. New: `docs/vintage-synth.md`, `b-side.md`, `installing.md`, `building.md`, `testing.md`, `roadmap.md`, `third-party.md`. |
| T-13 | Both | Rename the release from "Exitium Vintage Synth and Exitium B-Side" to "Exitium Synths & FX" | In progress | Owner, 2026-12-04 and 05 (F33): more instruments and effect plugins are expected; the name must show whole on the releases page. The published 0.10.0 is renamed too (title only; tag and files unchanged). Left to do: the release title and texts of the release run (`docs/architecture.md` section 10 first). |
| T-4 | Vintage | Retake the eight pictures in `docs/images/` | Todo | They predate the product-name block in the editor. |
| T-5 | Vintage | Go through the factory programs | Todo | Owner, 2026-11-19: some programs sound exactly the same. Deferred ("later"). |
| T-6 | Both | Hands-on install of 0.10.0 from the Windows and Linux zips | Todo | The release run loaded both plugins from the zips on Windows x64 and Linux x86_64; nobody has done it by hand. |
| T-7 | Both | A real screen-reader pass through both editors | Todo | Not done anywhere. |
| T-8 | Both | Hands-on check on Windows ARM64 and Linux ARM64 | Todo | Both are experimental: built and unit-tested only. |
| T-9 | Both | Owner's review of the decisions still marked "(review)" in `docs/decisions.md` | Todo | Among them the S4a and S4b readings and the B-Side editor contract. |
| T-10 | B-Side | Remove the avoidable cutoff-table rebuilds on a resonance write | Todo | Two of three rebuilds per write are avoidable (cost only; no change in sound). |
| T-11 | Both | Decide what to do if the validation tool's host crashes in the middle of a run again | Todo | Seen once in CI (2026-11-26). Options: retry the whole call, or nothing. Seen a second time on 2026-12-07 (run 47916148559, attempt 2, distro check ubuntu-26.04, B-Side, "Open plugin (warm)": a segmentation fault inside the tool's own event loop; the same bundle check passed in attempt 1). |
| T-12 | Both | Saving a tone file or a bank file is unclear: the editor must explain itself. Today it is not clear at all what a tone file is and what a bank file is | Todo | Owner, 2026-12-04. Editor wording and layout; the owner judges the result. |
| T-19 | Both | CI: the merge step of the two bundle jobs checks a missing architecture folder only for the last plugin (a failing first test of `test A && test B` inside the loop is ignored) | Todo | Found by T-14, 2026-12-07; behaviour kept as it was (`scripts/ci/merge-bundles.sh`). |
| T-20 | Both | The local gate does not check that actions are pinned by commit and that runner images are pinned; only the trigger policy and the permissions are checked | Todo | Found by the independent review of T-14, 2026-12-07 (an unpinned action and `ubuntu-latest` both pass `scripts/preflight/docs-check.sh`). The rule is in `CLAUDE.md`. |
| T-21 | B-Side | A test depends on thread scheduling: "Cutoff text: reading the text from another thread while the model changes..." requires the writer thread to have run more than 100 times during the reads (`tests/bside/ui/CutoffTextTests.cpp:377`) | Todo | Failed once on Windows x64 in CI run 47916148559 (2026-12-07, attempt 1; passed in attempt 2): the reads finished in 0.04 s before the writer got its turn. The reader should wait until the writer runs, not assert that it did. |
| T-14 | Both | Clean up and refactor the GitHub Actions workflows | Done | Owner, 2026-12-04 and 2026-12-07: large sections of tangled shell code in them; make them as simple as possible with the same function. Built, reviewed independently and fixed (2026-12-07), branch `tasks/t14-workflows`: the shell of `build.yml` is 20 named scripts under `scripts/ci/`, every step is a one-line call (901 lines to about 610). Triggers, inputs, pins, runner images, job names, caches and artifacts are unchanged. CI run 47916148559 (`targets=all`, `tests=full`, 2026-12-07): every job passed in one of its two attempts; the two failures were an unstable test (T-21) and the validation tool's own host crashing (T-11), neither in the workflow. The full local gate passed on the branch (all seven steps, 30m37s, 2026-12-08). Pull request 68. The release path runs only in a release run. |
| T-3 | Both | Dependency update: JUCE 9.0.5 to 9.0.6 | Done | Pull request 66, merged 2026-12-07; full local gate and CI run 47439685082 green. |
| T-2 | Both | Dependency update: two pinned CI actions | Done | Pull request 66, merged 2026-12-07. |
| T-1 | Both | Records after publishing 0.10.0 (README, changelog header, `CLAUDE.md`, status) and this task list | Done | Pull request 65, 2026-12-05. |
