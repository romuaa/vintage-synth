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

## Bugs (latest release: 0.10.1)

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| B-3 | Vintage | Not verified: during a demo the plugin seemed to stop responding to changes of factory program | In progress | Owner, 2026-12-05. Diagnosis (2026-12-07, branch `bugs/b3-diag`, hidden test `[.b3diag]`): **not reproduced**; in every sequence tried the last program selected was fully applied (editor, host, MIDI, restores, bypass, re-prepare). Candidates that fit: a single click in the Browser only selects and shows a program's details, it does not load it; a host does not send a program that the plugin already reports as current; a host that records automation plays a program's parameter values back. Waiting for the owner's answers (host, how programs were changed, what the top bar showed). Rechecked at the release of 0.10.1 (2026-12-29): stays open; never reproduced, and nothing in 0.10.1 was aimed at it. |

## Tasks

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| T-28 | Both | Check that the space bar types a space in every text field of both editors (program and file names in the Save window, the Browser's search, a typed parameter value, B-Side's table text) and starts and stops the host everywhere else | Todo | Owner, 2026-12-09, from closing B-1. Confirmed so far only for B-Side's table text in the owner's macOS host. Part of it needs a real host (T-22). |
| T-4 | Vintage | Retake the eight pictures in `docs/images/` | Todo | They predate the product-name block in the editor. |
| T-5 | Vintage | Go through the factory programs | Todo | Owner, 2026-11-19: some programs sound exactly the same. Deferred ("later"). |
| T-6 | Both | Hands-on install of the latest release (0.10.1) from the Windows and Linux zips | Todo | The release run loaded both plugins from the zips on Windows x64 and Linux x86_64; nobody has done it by hand. |
| T-7 | Both | A real screen-reader pass through both editors | Todo | Not done anywhere. |
| T-8 | Both | Hands-on check on Windows ARM64 and Linux ARM64 | Todo | Both are experimental: built and unit-tested only. |
| T-9 | Both | Owner's review of the decisions still marked "(review)" in `docs/decisions.md` | Todo | Among them the S4a and S4b readings and the B-Side editor contract. |
| T-10 | B-Side | Remove the avoidable cutoff-table rebuilds on a resonance write | Todo | Two of three rebuilds per write are avoidable (cost only; no change in sound). |
| T-16 | Both | Saving onto a symbolic link replaces the link by a plain file (the link's target stays as it was) | Todo | Found by the independent review of B-2 step 1, 2026-12-07. Every save writes a temporary file and renames it over the target. Decide: write through the link, or refuse. |
| T-22 | Both | The owner's trial of the new saving in a host: real file dialogs (titles, the overwrite question), the error and question windows inside a host, focus after a dialog closes, and a screen reader | Todo | From the reviews of B-2 step 2, 2026-12-08: none of this can be checked by the tests. Start with `scripts/dev-host.sh`. 2026-12-29: the owner went through the saving of 0.10.1 in a macOS host before publishing (Save window, file dialogs, confirmations, the questions, wording) and replied "installed ok". Still open: an error window inside a host, and a screen reader (T-7). |
| T-31 | Both | The sanitizer job of `build.yml` no longer fits its 60-minute limit safely: split it in two or make it faster | Done | Found by CI run 48521783923 (2026-12-10): cancelled at 60 minutes with no test failed. 2026-12-29, branch `tasks/t31-t19-ci`: the job runs as two shards on two runners, each builds the test binaries and runs every second test of the tier; the limit is 60 minutes again, per shard (`docs/architecture.md` 7.1.4). Before running, a shard checks that exactly its tests would run. Reviewed independently (no test can be lost; three gaps in the checks, fixed). CI run 52620647176 (2026-12-29): green, the shards ran 846 and 845 of 1691 tests in 20 and 22 minutes. |
| T-19 | Both | CI: the merge step of the two bundle jobs checks a missing architecture folder only for the last plugin (a failing first test of `test A && test B` inside the loop is ignored) | Done | Found by T-14, 2026-12-07. 2026-12-29, branch `tasks/t31-t19-ci`: `scripts/ci/merge-bundles.sh` checks both folders of both plugins and names the plugin and the folder. What the old script really missed: Vintage without its x64 folder (Windows and Linux) and Vintage's Linux x64 folder without a library. Self-test in the local `docs` step (22 cases). Reviewed independently: no case is looser than before. Both bundle jobs passed in CI run 52620647176. |
| T-29 | Both | A bug-fix release of both plugins (0.10.1) | Done | Owner, 2026-12-09. Published on 2026-12-29 on the owner's "installed ok, publish": tag `v0.10.1` at `1716755`, six zips and `SHA256SUMS.txt`, from release run 48657094818. The owner installed both plugins from the macOS zips and went through the list of what 0.10.1 changed. The open bugs were rechecked (B-3 stays) and the Done items removed. |
