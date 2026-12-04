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

## Bugs (latest release: 0.10.0)

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| B-1 | Both | The space bar starts the host's transport while the plugin window is active (it types a space only while B-Side's table text has the focus) | Todo | Seen by the owner on macOS, 2026-12-01: "ok for now". No keyboard-focus setting was changed (F27). |

## Tasks

| ID | Plugin | Item | Status | Notes |
|---|---|---|---|---|
| T-1 | Both | Records after publishing 0.10.0 (README, changelog header, `CLAUDE.md`, status) and this task list | In progress | Branch `records/0.10.0-published`. |
| T-2 | Both | Dependency update: two pinned CI actions (pull request 63) | Todo | Held by the owner until after the release (F31). |
| T-3 | Both | Dependency update: JUCE 9.0.5 to 9.0.6 (pull request 62) | Todo | Held until after the release (F31). Its own commit; full local gate and one CI run; `CLAUDE.md` names the JUCE version. |
| T-4 | Vintage | Retake the eight pictures in `docs/images/` | Todo | They predate the product-name block in the editor. |
| T-5 | Vintage | Go through the factory programs | Todo | Owner, 2026-11-19: some programs sound exactly the same. Deferred ("later"). |
| T-6 | Both | Hands-on install of 0.10.0 from the Windows and Linux zips | Todo | The release run loaded both plugins from the zips on Windows x64 and Linux x86_64; nobody has done it by hand. |
| T-7 | Both | A real screen-reader pass through both editors | Todo | Not done anywhere. |
| T-8 | Both | Hands-on check on Windows ARM64 and Linux ARM64 | Todo | Both are experimental: built and unit-tested only. |
| T-9 | Both | Owner's review of the decisions still marked "(review)" in `docs/decisions.md` | Todo | Among them the S4a and S4b readings and the B-Side editor contract. |
| T-10 | B-Side | Remove the avoidable cutoff-table rebuilds on a resonance write | Todo | Two of three rebuilds per write are avoidable (cost only; no change in sound). |
| T-11 | Both | Decide what to do if the validation tool's host crashes in the middle of a run again | Todo | Seen once in CI (2026-11-26). Options: retry the whole call, or nothing. |
