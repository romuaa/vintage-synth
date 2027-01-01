# Project status

Where the project is, what is parked, what comes next, and the history of what was merged.
The orchestrator keeps this file current; `CLAUDE.md` links here. Read "Where the project is"
first when resuming.

## Where the project is (2026-12-30) — read this first when resuming

**RESUME EXACTLY HERE (written 2026-12-30). Release 0.10.1 is published. The six tasks the owner
gave after it (T-31, T-19, T-4, T-10, T-16, T-28; see "In flight" below for each) are merged:
pull request 85 on "merge 85", pull request 86 on "merge 86 when the run is green" (CI run
52741388981 green). **In flight (the owner's decisions of 2026-12-30, `docs/decisions.md`): release 0.10.2** (branch
`release/0.10.2`: the version and the changelog section; then the release run and a draft, each
on the owner's word) **and the saving rework for 0.10.3**: B-20 (a bank saved with "Save a
copy" did not show up and did not hold the edited program; an agent reproduces every save
path) and F-12 (a user bank that always exists, the owner's choice; design for approval
first). B-18 and B-19 (links in the Banks folder) are later. No other feature is started.
- **0.10.2 also carries four saving bugs found with B-20** (the owner: "in, fix the bank
  overwrite before 0.10.2", then "Fix B-21, B-23 and B-24 also for this release"): B-22 (a new
  bank file over the file of the bank shown replaced its programs), B-21 (a save through a file
  dialog without the program guard), B-23 (a file name with a dot lost what follows the dot),
  B-24 (the Browser's Save buttons under "Selected program"). An implementer (sonnet), one
  independent review (opus: mergeable after small fixes, 0 must, 2 should, 8 nit; no way left
  in these fixes to replace the bank shown or to store a sound under another program's name;
  19 mutations), one fix round (sonnet) read by the orchestrator, no second independent review.
  Two nits left on purpose: a path spelling of macOS that a user must type by hand, and a gap
  of microseconds in "Save a copy...". **Not fixed in 0.10.2 and said in its notes: B-25** (two
  instances that show one bank file undo each other's stores; hidden test `[.b25]`); the owner
  decided on 2026-12-31 that it waits for the user bank ("B-25 later"). **Not verified:** a real host and the systems'
  own file dialogs (whether they add the extension themselves), the look of the new "File
  exists" question.
- **The orchestrator's full `scripts/preflight.sh` passed on `6306c90`** (all seven steps,
  23m48s, full tier). The run before it failed in the macOS sanitizer step on the new B-Side
  save test, which lacked the skip every editor test carries there (the system graphics
  library's known false report); test code only. Pull request 88 holds the branch. **Not
  verified: Windows** (below).
- **CI run 52855016332 on `b99091b` (`targets=no-macos`, the owner's "run 88", 2026-12-31)
  failed in both Windows jobs, in one test** (1 of 1544 on x64, 1 of 1542 on ARM64: "Saving
  review: a refused new bank leaves no trace, whatever spelling of the shown file is used").
  Linux x86_64 and ARM64, both sanitizer shards and the seven distribution checks passed; the
  bundle jobs were skipped. Cause, in test code only: the helper that lists a folder
  (`tests/support/SymLink.h`) converted names to the Windows code page, which throws for the
  test's accented name; the plugin's path code uses wide strings there. Fixed in `394b048`
  (names read as UTF-8; retry 1 of 3); the orchestrator's full `scripts/preflight.sh` passed
  on it (all seven steps, 21m29s).
- **CI run 53028613042 on `9f9d267` (`targets=windows`, the owner's "run 88 again",
  2026-12-31) is green in its first attempt:** Windows x64, Windows ARM64 and the Windows
  bundle job; the test that had failed ran to its end and passed in both jobs (not skipped).
  The Linux jobs were not run again: they passed on `b99091b`, and since then only that test
  helper and records changed. The commit after `9f9d267` changes records only. Next: the
  owner's merge word for pull request 88, then the release run on `main`.
- **Pull request 88 is merged** (the owner's "merge 88 when green", 2027-01-01; merge commit
  `6dbeaa1`; branch deleted). **Release run 53060494703 on `main` at `6dbeaa1` (`targets=all`,
  `release=true`, the owner's "release run") made no draft:** every job passed (macOS universal, Windows ARM64, Linux x86_64 and ARM64,
  both sanitizer shards, the seven distribution checks) except Windows x64, which was
  cancelled at its 60-minute limit during clean-up after every step had succeeded (build 36
  minutes with 0 % compiler-cache hits, smoke tests, the validation tool, slow tests 18
  minutes); the bundle, pack, zip and draft jobs were skipped. T-33 (the Windows x64 job has
  no margin with a cold compiler cache). A rerun of the failed job needs the owner's word. No
  tag `v0.10.2` exists.
- **F-12 (the user bank that always exists) is approved** (the owner's "all as recommended",
  2027-01-01; `docs/decisions.md`). Contract: `docs/architecture.md` 6b.7. Steps 1 and 2 are
  built on `design/f12-user-bank` (pull request 87) for 0.10.3, step 1 first (an implementer, an independent
  review); step 3 follows after 0.10.3. The lines below are the state before the approval.
  - **Step 1, manager half: built, reviewed, fixed** (2027-01-01; merged into the branch as
    `5abbdd9`). An implementer (opus), the first independent review (opus: mergeable after
    small fixes, **1 must, 3 should, 2 nit**; 36 mutations, 30 caught; no path found that
    overwrites a bank that cannot be read), one fix round (opus; the contract amended for
    the rename rule and "Replace"). It closes B-25 (two instances that show the same bank
    file undo each other's stores). The fix round let a refused rename update the bank in
    memory on a host's thread. **The second review (opus, that commit only): mergeable
    after small fixes, 0 must, 2 should, 1 nit** (15 mutations, 14 caught; the thread
    sanitizer reports nothing on the preset tests). Both shoulds are races of a host's
    refused rename against the message thread, reproduced only with a forced interleaving,
    neither able to overwrite a stored program: a program applied during the take-in keeps
    no changed mark; the bank shown and the User bank in memory can diverge when User is
    chosen while shown. Hidden tests `[.f12-review2-1]` and `[.f12-review2-2]`. By the rule
    for timing-window bugs the owner is asked before any work (recommended: drop the
    take-in on a host's thread, which removes both). **Not
    run yet:** the orchestrator's full gate, a CI run; the fixtures written by release
    0.10.2 are not made.
  - **Step 1, editor half: built, merged into the branch as `150c8ab` (2027-01-01),
    reviewed once and fixed (opus, `51e9b42`, merged as `bbdb1e4`: all of the must, the five
    shoulds and four nits; the seven hidden tests run normally now; its gates: quick
    preflight, both sanitizer steps, the slow tests). The second independent review (opus,
    that commit only, branch `review/f12-editor-2`) is in flight.**
    **The first independent review (opus; its tests merged as `28292d1`): mergeable after
    small fixes, 1 must, 5 should, 5 nit** (34 mutations: 23 caught by the author's tests,
    10 more by the reviewer's, 1 survivor; no path found that overwrites a program in User
    without the user's word). The must: "Save this program into a bank file..." compares
    names only, so a newer version with the same name, stored by another instance while
    the slot menu is open, is replaced. The shoulds: the Save window's state when User
    becomes unreadable before Save; no way back from an unreadable User in the bank
    chooser; the top bar still names an unreadable User's programs; a store by another
    instance cancels "Save "User" as a bank file..."; a refusal text names removed
    controls. Seven hidden tests, `[.f12-editor-review-1]` to `-7`, each in both plugins.
    **No editor code has run under a sanitizer in the review** (the macOS sanitizer step
    skips editor tests; the Linux one was not run by the reviewer). An implementer
    (opus): Save, the Save window with its four states, the More... menu, the Browser's
    bank chooser and "(empty)" slots, in both plugins; 44 layout goldens changed (labels
    and the Browser panel), no render golden. Its gates: quick preflight, both sanitizer
    steps and the slow tests passed; not the full set. The orchestrator looked at four of
    its 14 pictures (scratchpad, `f12/`). **Open from its report:** the refusal text of a
    new bank file still names removed controls; "Save this program into a bank file..."
    has no check of the version it replaces; the pictures in `docs/images/` and the save
    wireframes are stale; the help texts `ui.bank` and `ui.more` describe step 2 (kept:
    steps 1 and 2 are released together).
- **The design of F-12 (the user bank) is written** (`docs/ui/user-bank-design.md`, branch
  `design/f12-user-bank`, draft pull request 87) and waits for the owner's six decisions (U1
  to U6). Nothing of it is built. Still the owner's: T-22 (the saving trial in a host,
now with the space bar of T-28), which no test here replaces.**
- **Published.** "Exitium Synths & FX 0.10.1" is public since 2026-12-29 (the owner's
  "installed ok, publish"; the orchestrator published the draft). Tag `v0.10.1` points at
  `1716755` (checked with `git ls-remote --tags origin`); seven assets (six zips and
  `SHA256SUMS.txt`), the ones release run 48657094818 built and the orchestrator verified on
  2026-12-11. It is the latest release on the host.
- **The owner's check before publishing (2026-12-29):** both plugins installed from the macOS
  zips following only each `INSTALL.txt`, then a list of 15 points on what 0.10.1 changed
  (loading of 0.10.0 songs and files, the Save window, the file dialogs, the factory bank, the
  Browser line and the questions, a song reopened after its slot was overwritten, the wording).
  The owner's answer: "installed ok". **Not done by anyone:** a hands-on install from the
  Windows and Linux zips (T-6), an error window inside a host and a screen reader (T-22, T-7).
- **Records after publishing (in pull request 82):** `README.md`, `docs/installing.md`,
  `docs/roadmap.md`, `CHANGELOG.md` (the header; the heading's date is the day of
  publication), `CLAUDE.md`, the skill `add-parameter`, `TODO.md`, `docs/decisions.md`, this
  file. `SECURITY.md` needed no change (it names no version). In `TODO.md` the open bugs were
  rechecked against 0.10.1 (B-3 stays open, never reproduced) and the 35 Done items removed;
  T-29 is Done.
- **Not in 0.10.1** (merged to `main` after `1716755`, under "Unreleased" in the changelog):
  T-27, T-30 and T-20, test and gate code only.
- **In flight since 2026-12-29 (the owner's "The CI problems needs to be fixed first", then
  "implement / fix all tasks", the ones agents can do):** one branch and pull request per item.
  No feature is started (the owner's "start on all features" was followed by "stop").
  - **T-31 (the sanitizer job of the build workflow in two shards) and T-19 (the bundle merge
    checks every plugin): done on `tasks/t31-t19-ci`.** The contract first (`docs/architecture.md`
    7.1.4), an implementer (sonnet), one independent review (opus: "mergeable after small fixes",
    0 must, 3 should, 4 nit; with real test projects on three ctest versions no test was lost and
    none ran twice; no bundle case is looser than before), one fix round by the orchestrator (the
    reviewer's seven test cases; the docs check fails on `continue-on-error` in the job, on a
    `pack` job that does not need it and on a cache saved by more than shard 1). A breakage line
    from showing those checks fail was committed by mistake and removed in the next commit; the
    new check caught it at the gate. The orchestrator's full `scripts/preflight.sh` passed on
    `ff0554d` (all seven steps, 28m53s, full tier; other agents were building, load 32).
    **CI run 52620647176 on `e86173b` (`targets=no-macos`, the owner's "run when ready") is
    green in its first attempt, every job:** Windows x64 and ARM64, Linux x86_64 and ARM64, both
    sanitizer shards, both bundle jobs, the seven distribution checks. Shard 1 ran 846 and shard
    2 ran 845 of the 1691 tests; their jobs took 20 and 22 minutes with 89 % compiler-cache
    hits (the unsharded job took 52 to 53 minutes); shard 1 saved the cache, shard 2 did not.
    The commit after `e86173b` changes records only. **Not seen:** a shard with a cold cache
    (estimated at about 22 minutes of build plus 23 to 27 of tests).
  - **T-4, T-10, T-16 and T-28 are on one branch, `tasks/t4-t10-t16-t28`** (the orchestrator's
    call: one gate and one CI run for four small items; it contains the CI branch above).
    - **T-4 (the eight Vintage pictures retaken):** an agent (sonnet); rendered off-screen by a
      hidden test case, as B-Side's are; the orchestrator looked at all eight.
    - **T-10 (B-Side: one cutoff-table build per resonance write instead of three):** an
      implementer (opus), one independent review (opus: mergeable, 0 must, 1 should, 3 nit; its
      own harness: 8,000 random write sequences, 242 million samples, none differing from
      `main`; its test that pins one build per write is taken). Nothing per sample was added.
      `chip_bench` by the orchestrator, alone, `main` against the branch, both built fresh the
      same way (arm64, three runs each, 96 kHz, ns per internal sample): `resMoveB` 72.4 to
      54.5, `resMoveA` 127.7 to 106.2, `tickB` 94.1 to 76.0, `tickA` 164.6 to 141.0; `chainB`
      26.3 and 26.1 (limit 32), `chainA` 56.6 and 56.6 (limit 67), `s3bB` 6.1 (limit 7). One
      resonance write with the cutoff moving: 2.0 to 1.0 us (Model B), 3.0 to 1.5 us (Model A).
    - **T-16 (a save onto a symbolic link replaced the link by a plain file):** rule R37
      (`docs/ui/save-design.md`). An implementer (sonnet), one independent review (opus: 0 must,
      4 should, 5 nit: a bank saved onto a link in the Banks folder was lost to songs, a pipe
      was replaced through a link), one fix round (sonnet) read by the orchestrator, no second
      independent review. Found beside it: B-18 (a linked bank loaded by hand is not found by
      the reopened song).
    - **T-28 (the space bar types a space in text fields and starts the host elsewhere):** the
      tests (sonnet) found that a mouse click gave button-like controls the keyboard focus,
      which then took the space bar. Contract `docs/architecture.md` 9.2.5. Fix round one
      (sonnet), the first independent review (opus: 2 must, 3 should, 3 nit: Esc no longer
      closed the Save window after the plugin window lost and regained the system's focus; the
      Save window reopened after a failed save took the space bar), fix round two (opus: the
      editor remembers whether the last input was a press or a key), the second independent
      review (opus: mergeable, 0 must, 0 should, 3 nit; `main` and the branch compared over
      about 15,800 probe lines: space consumed 409 times on `main`, 0 on the branch outside
      text fields; Tab order and keys on Tab stops as on `main`). **Not verified: a real host
      and a real window** (the tests run the framework's own focus, mouse and key code on a
      window in memory); the owner's trial is added to T-22. The owner decided (2026-12-30) that space
      keeps activating a control reached with Tab. Left: one hidden test
      (`[.t28-review2-open]`, a click on the greyed Slot box of the Save window).
    - **Pull request 85 (T-31, the sanitizer job in two shards, and T-19, the bundle merge
      check for every plugin) is merged** on the owner's "merge 85" (2026-12-30), merge commit
      `2d2226e`. Pull request 86 holds the four tasks of this branch; its one CI run is
      dispatched on the owner's "run 86".
    - **CI run 52723539760 on `def86a6` failed in both Windows jobs, in the same 2 of about
      1,515 tests, both of T-16 (a save onto a symbolic link); every other job passed.** Cause:
      the resolver built the target path as text with "..", which Windows removes by the text
      before it follows any link, so a link reached through a linked folder was refused (a
      product defect); one test expected the macOS and Linux rule for ".." inside a link's
      text. Fix (opus, read by the orchestrator, retry 1 of 3): the system itself is asked what
      it opens through an existing link (`canonical`); a dangling link is walked name by name
      by each system's rule; every `[links]` test of these two now also reads through the link
      with plain file I/O. Against the system on macOS: 30,000 random links, no mismatch.
      **Windows is not run locally**; the rule for ".." in a link's text on Windows rests on the
      vendor's documentation, which one third-party source contradicts. Found beside it: B-19
      (the Banks-folder refusal is missed when the folder is reached through a linked folder).
    - **The orchestrator's full `scripts/preflight.sh` passed on `b8d5998`** (all seven steps,
      23m55s, full tier; before the fix on `55c9186`, 28m19s).
    - **CI run 52741388981 on `b8d5998` (`targets=no-macos`, the owner's "run 86 again") is
      green in its first attempt, every job:** Windows x64 and ARM64, Linux x86_64 and ARM64,
      both sanitizer shards, both bundle jobs, the seven distribution checks. On Windows x64
      1515 of 1515 tests passed; the two link tests that had failed ran and passed (not
      skipped), so the vendor's documented rule for ".." in a link's text holds there. The
      commit after `b8d5998` changes records only.
- **Pull request 82 (these records) is merged on the owner's "merge 82" (2026-12-29), without
  a dispatched build run:** records and `CLAUDE.md` only, nothing compiled or packaged. The
  root returns to `main`; the branch `records/release-0.10.1-draft` is deleted.
- **New rule (owner, 2026-12-29; `CLAUDE.md`, "Task list"):** an item's ID is always given
  with a short description of the item.
- **Open with the owner:** what comes next: the features of `TODO.md` (F-1 to F-11: B-Side's
  next step S5, signing and installers, the deferred editor items, and the research on user
  folders, more effects and an equaliser), or a task; recommended T-31 (split the sanitizer
  job of `build.yml`, which runs close to its time limit). Also the answers for B-3 (the
  plugin seemed to stop responding to program changes in a demo): the host, how programs were
  changed, what the top bar showed.
- **Kept branches:** `bugs/b3-diag` (local), `bside/s3a-modela`, `study/crossmod-aliasing`.

**The resume point of 2026-12-11 follows (history: release 0.10.1 as a draft; it is published
now, see above).**
- **State at the hand-over to a new session (checked 2026-12-16):** the draft "Exitium Synths
  & FX 0.10.1" is still a draft, no tag `v0.10.1`. Pull requests 83 (T-27, `e7e9e97`) and 84
  (T-30 and T-20, `801afbb`) are merged; `main` is at `801afbb`. **Open: pull request 82
  only** (branch `records/release-0.10.1-draft`, checked out in the root, level with `main`
  plus records; the owner's "wait on 82": the records after the publication come here). No
  agent, no worktree, no stash and no CI run is in flight. Kept branches: `bugs/b3-diag`
  (local), `bside/s3a-modela`, `study/crossmod-aliasing`.
- **THE NEXT SESSION ASKS THE OWNER THESE AGAIN, in its first "What I need from you" (the
  owner's instruction of 2026-12-16), after checking that each is still open:**
  1. **Release 0.10.1:** install both plugins from the draft's two macOS zips following only
     each `INSTALL.txt`, then publish the draft on the repository's releases page. Reply
     "installed ok" and "published", or say what went wrong. Publishing is the owner's act.
  2. **What comes next:** name the features to prioritise (F-1 to F-11 in `TODO.md`), or name
     tasks to take meanwhile. Recommended: T-31 next (split the sanitizer job of `build.yml`,
     which sits close to its time limit; the one open task that can fail a release run).
     Reply "take T-31" or name others.
  Nothing else is started before one of the two is answered.
- **T-30 and T-20: CI run 49265271934 on `6e6eab3` (`targets=no-macos`, the owner's "run 84",
  2026-12-14) is green in its first attempt, every job:** Windows x64 and ARM64, Linux x86_64
  and ARM64, the sanitizers, both bundle jobs, the seven distribution checks. Merged on the
  owner's "merge 84 when green"; the commit after `6e6eab3` changes records only.
- **T-30 and T-20 were done on their branch (2026-12-13), scripts and one test helper.** Branch `tasks/t30-t20-gate-checks` (the owner's "take the gate
  tasks T-30 and T-20"). The `docs` step of the local gate now fails on a statement straight
  after Catch2's `FAIL` in the test sources and on a workflow whose actions are not pinned by
  full commit, whose runner images are not versioned or whose container images have no digest;
  each check has a self-test (22 and 44 cases) and fails when it cannot run. The first check
  found `tests/bside/trace/ShapeDataTests.cpp` (a `return` after `FAIL` that the Windows builds
  had accepted); rewritten to one return. An implementer (sonnet), read by the orchestrator,
  one fix round (the two call sites could pass without running), no separate review. The
  orchestrator's full `scripts/preflight.sh` passed on `7dddef6` (all seven steps, 22m11s,
  full tier), and again on `3f9ddd0` after `main` with T-27 was merged in (21m33s); the `docs` step takes 14 s (10 s before). **Not verified:** the branches for a missing `ruby` or
  `python3` were not shown failing.
- **T-27: CI run 49162365573 on `db9c365` (`targets=no-macos`, the owner's "run 83") is green
  in its first attempt, every job:** Windows x64 and ARM64, Linux x86_64 and ARM64, the
  sanitizers, both bundle jobs, the seven distribution checks. Merged on the owner's "merge 83,
  when green"; the commit after `db9c365` changes records only. The agent's worktree and its
  local branch were removed on the owner's "cleanup t27".
- **T-27 was done on its branch (2026-12-13), test code only.**
  Branch `tasks/t27-shared-display`: the contract note (`docs/architecture.md` 7.1.2), then the
  agent's commit, then the records. Cause: not the test and not the editor. The Linux tests of
  one run share a virtual display; when a window takes the focus the toolkit walks the parents
  of the focused window, which can be another test process's and vanish meanwhile, and with no
  host there is no X error handler, so Xlib ends the process. Any test that opens a window
  could be hit. An agent (opus) reproduced it in the gate's container (264 of 1,800 runs with
  18 processes on one display; none of 1,800 with a display per process; 2 of 10 gate-like
  rounds) and none after the change (0 of 1,800, 0 of 10). Both editor rigs now install a
  handler that ignores only BadWindow on a window-tree query. Read by the orchestrator, no
  separate review. The orchestrator's full `scripts/preflight.sh` passed on `fac9fdb` (all
  seven steps, 23m45s, full tier). **Not verified:** the path is not reproduced for B-Side's rig, which
  got the same call.
- **Release run 48657094818 on `main` at `1716755` (`targets=all`, `release=true`, the owner's
  "release run") is green in its first attempt, every job:** macOS universal, Windows x64 and
  ARM64, Linux x86_64 and ARM64, the sanitizers (53 minutes for the job, under the 90-minute
  limit), both bundle jobs, the seven distribution checks, the packing, the zip smoke tests
  on macOS, Windows and Linux, and the draft. The macOS job got a runner after ten minutes.
- **The draft, checked by the orchestrator (skill `release`, step 3):** title "Exitium Synths
  & FX 0.10.1", six zips and `SHA256SUMS.txt`; `shasum -a 256 -c` says OK for all six;
  `scripts/package-release.sh verify --license LICENSE <zip>` says "verify: ok" for each;
  every `SOURCE.txt` names the tag `v0.10.1` and the commit `1716755`. **Not done:** a
  hands-on install (the owner's step 4; Windows and Linux hands-on stay T-6).
- **Then, in order:** the owner's install from the macOS zips following only `INSTALL.txt`;
  the publication (the owner's act; it creates the tag); after it the records of the skill
  `release`, step 5, the recheck of the open bugs against 0.10.1 and the removal of the Done
  items in `TODO.md`. No new feature before the features are
  prioritised with the owner.
- **How the draft came about (2026-12-10, history).** Version 0.10.1 came to `main` with pull
  requests 79 (`de2d071`) and 80 (`a4d5e60`), on the owner's "A" after three CI runs. The
  first release run, 48629247273 on `a4d5e60`, made no draft: in attempt 1 the macOS job was
  cancelled after 15 minutes without a runner (every other job passed); the orchestrator
  reran the failed jobs without asking first; in attempt 2 macOS built and failed in the
  smoke tests on one test of 1472, T-32 (`tests/ui/SaveFlowReviewTests.cpp:956` and `:957`:
  `171 <= 2`, `137 <= 2`), its first run ever on a macOS runner.
- **T-32 (test code only, pull request 81, merged on the owner's "merge 81" as `1716755`).**
  Cause: on a small screen the editor opens at 75 %, the question window takes that scale as
  its own, and the test compared its scaled bounds with the editor's centre on screen; on
  screen the window is centred, so the product is unchanged. An agent (opus) found it,
  reproduced 171 and 138 on this Mac at 75 %, fixed the test and showed it failing with the
  window detached from the editor and with the old measurement; the orchestrator changed the
  first run to keep the editor's own size; no separate review. The orchestrator's full
  `scripts/preflight.sh` passed on `129557f` (all seven steps, 23m35s, full tier). The macOS
  job of run 48657094818 confirms the fix on a runner. It had no `build.yml` run of its own.
- **How 2026-12-10 went before the merges (history):**
- **CI run 48623448982 on `bb4eb30` (`targets=windows`, the owner's "run 3 windows") is
  green in its first attempt:** Windows x64 (build, 1455 smoke tests, the validation tool on
  both plugins, 236 slow tests), Windows ARM64, the Windows bundle job. The PowerShell
  unpacking of `scripts/ci/pluginval.sh` works on the new runner image. Together with run
  48565959590 (Linux x86_64 and ARM64, the sanitizers, the seven distribution checks, green
  on `f528537`; since then only that script's Windows branch and records changed) every job
  of a `no-macos` run has passed on the release branch's code. The commit after `bb4eb30`
  changes records only.
- **CI run 48565959590 on `f528537` (`targets=no-macos`, 2026-12-10, the owner's "run 2")
  failed in one step.** Passed: Windows ARM64 (build, smoke and slow tests: the MSVC fix
  holds), Linux x86_64, Linux ARM64, the sanitizers (33m28s for the job, on the fresh
  cache), all seven distribution checks. **Windows x64:** build and smoke tests passed, then
  the validation step stopped at `scripts/ci/pluginval.sh: line 30: unzip: command not found`
  (exit 127): the runner image changed between the two runs of the day (20261129.326.1 to
  20261207.335.1) and has no `unzip` in Git Bash any more. Not run on Windows x64 therefore:
  the validation tool, the validator, the slow tests, the Windows bundle job. Fixed in
  `scripts/ci/pluginval.sh` (Windows unpacks with PowerShell); **this cannot be tried on this
  Mac, only a CI run shows it.**
- **CI run 48521783923 on `9b0a674` (`targets=no-macos`, 2026-12-10) failed.** Passed: Linux
  x86_64, Linux ARM64, all seven distribution checks. **Windows x64 and ARM64 failed in the
  build** on one MSVC-only warning in a B-5 test helper
  (`tests\preset_unit\PresetR36Tests.cpp(96)`: C4702, a `return` straight after `FAIL`, the
  trap of 2026-11-30); no other error in the log; the Windows tests did not run and both
  bundle jobs were skipped. **The sanitizer job was cancelled at its 60-minute limit** with
  no test failed (1324 of 1691 done): the build took 21.5 minutes (67 % compiler-cache hits,
  from the cache `main` saved on 2026-12-01) and the runner was slower than the day before
  (the three slowest tests 611, 603 and 513 s against 409, 446 and 354 s in run 48396028495,
  whose job took 52 minutes). The new R36 tests add about one minute. T-31.
- **The fix:** commit `6d2792f` on `bugs/b5-rewritten-slot` (test code only: the helper
  returns once), merged into `release/0.10.1` (`75097a4`). The orchestrator's full
  `scripts/preflight.sh` passed on `75097a4` (all seven steps, 21m20s, full tier); it cannot
  see this warning (T-30). The commit after it changes records only.
- **The owner's "b" and "run 2" (2026-12-10):** the sanitizer job's limit is 90 minutes until
  the job is split (T-31; contract commit `c586171`, then one line in `build.yml`).
- **Standing:** the owner closed B-1 (wanted behaviour; T-28 is its check) and, as "won't
  fix", B-6, B-9, B-15, B-16, B-17 and T-17: window bugs are weighed by how likely they are
  before any fix (`docs/decisions.md`, owner's decisions of 2026-12-09). B-3 waits for the
  owner's answers; T-22 and T-28 need the owner's trial in a real host. Kept branches:
  `bugs/b3-diag` (local), `bside/s3a-modela`, `study/crossmod-aliasing`.
- **B-12 is merged (pull request 78, merge commit `c67e880`, 2026-12-09, the owner's "A").**
  CI run 48396028495 on `c5d229c` (`targets=no-macos`): green in its first attempt, every
  job (Windows x64 and ARM64, Linux x86_64 and ARM64, the sanitizers, both bundle jobs, the
  seven distribution checks). The two commits after it changed records only.
- **How B-12 was fixed (2026-12-09), rule R35.** A whole replacement (a program,
  "New blank program", a file, a session restore) made from inside a report of an apply's own
  parameter write wins; the apply stops and nothing is queued. The contract first, an
  implementer (opus), one independent review (opus: "mergeable after small fixes"; it found
  that a replacement made from a write's gesture-begin report was missed), one fix round
  (four lines, read by the orchestrator, no second independent review). Nothing the audio
  thread runs changed. The orchestrator's full `scripts/preflight.sh` passed on `24254e7`
  (all seven steps, 26m35s, full tier; the quiet log lists no test names, so the `[r35]`
  tests were not seen by name; the validator step was rerun visibly); after `main` was
  merged in, the `docs` and `linux` steps were run again. Known and left: B-15, B-16, B-17.
- **T-11 is merged (pull request 77, merge commit `1904f47`, 2026-12-09, the owner's "merge
  77"), scripts only.** CI run 48383299239 on `ff01035` (`targets=linux`): green in its first
  attempt (Linux x64 and ARM64, the sanitizers, the bundle job, all seven distribution
  checks); no retry was needed in it, so the retry path itself has not run in CI. The Linux validation wrapper
  runs the whole call once more when the first attempt ends in the known host crash in the
  middle of a run; nothing more is accepted. An implementer (sonnet; 37 self-test cases,
  each rule shown to fail when broken), read by the orchestrator, no separate review.
  **Not verified:** the real path under gdb runs only in CI's Linux x86_64 jobs; the local
  gate runs the self-test, not the wrapper.
- **Attempt 2 of run 48344930493: `distro ubuntu-22.04` passed;** every job of the run is
  green. Only records commits follow the tested `195b393`.
- **CI run 48344930493 on `195b393` (2026-12-09): everything passed except `distro
  ubuntu-22.04`,** where the validation tool's host crashed in the middle of B-Side's run
  (T-11's signature, third sighting). Windows x64 and ARM64 built and passed their tests,
  so the one-line fix holds; Linux x64 and ARM64, the sanitizers, both bundle jobs and the
  other six distribution checks passed. Re-running the failed job needs the owner's word.
- **CI run 48276878654 on `20f9b88` (2026-12-09) failed on Windows only, as T-25 predicted:**
  one old MSVC warning (C4100, an unreferenced parameter in
  `tests/preset_unit/PresetSaveSafetyTests.cpp`, inside a Windows-only branch) is now an
  error. The build kept going and showed no other. Linux x64 and ARM64, the Linux sanitizers
  and all seven distribution checks passed. Fixed in one line; a second run needs the
  owner's word.
- **T-25 is done on its branch (2026-12-09), build files and test code only.** Branch
  `tasks/t25-test-warnings` contains the B-13/B-14 branch (and so T-26): one CI run on it
  stands for all three pull requests. Four Vintage test targets did not turn warnings into
  errors outside the macOS step; `tests/CMakeLists.txt` now sets it once and checks it at
  configure time. An implementer (sonnet); read by the orchestrator, no separate review (a
  build-file change proved by a deliberate warning failing both the macOS and the Linux
  build). **Not verified:** MSVC: those four targets fail on warnings there for the first
  time, so the first Windows run may show old warnings in Vintage test sources.
- **B-13 and B-14 are fixed on their branch (2026-12-09), rule R34.** A program chosen by its
  number is read and applied in one `writer` scope; the poll applies nothing while a restored
  session's bank is pending, and an idle poll takes no lock; "New blank program" decides its
  slot under the same lock. The contract first (two commits), an implementer (opus, told to
  stop if the change would not stay small: about 15 lines of new logic), one independent
  review (opus: "mergeable after small fixes"; it added tests for a restore on the message
  thread and for B-Side, and two hidden ones), one fix round. Nothing the audio thread runs
  changed (`ApplyGate` gained one const query for the message thread); both sanitizers report
  nothing. Costs taken: B-Side's table parse runs under `writer`; a request can wait two poll
  periods while a bank is pending. **Not verified:** Windows (MSVC) and Linux x86_64 until
  the CI run; the fix round has no second independent review (it was read by the
  orchestrator and each change has a test that fails without it). **To delete after the
  merge:** `agent/b13-b14`, `agent/b13-fix`, `review/b13` (local, contained in the branch).
- **B-9 stopped after two rounds (2026-12-09).** Local branches, nothing on `main`:
  `bugs/b9-requested-program-in-state` at `082cec3` (rule R33 in its contract commits, the
  fix, the first review's tests) and `review/b9-2` at `0c5692d` (the same plus the second
  review's tests, four of them hidden). Round one (opus) fixed the bug and let a restored
  request override a later host program change; the first review (opus) caught it. The fix
  round restructured every apply (a restore counter, a refusal path, a put-back, a test
  hook) and made a program change that waits for a restore apply the previous bank's
  program under a factory slot; the second review (opus) caught that, proved one new line
  needed and untestable, and recommends one locked step for the take, the bank decision and
  the program read. By the rule that an agent which fails the same gate twice is not sent a
  third time, the work stopped. R33's sentence that the host is never told the dropped
  number is false between the restore and the bank lookup and must be reworded if B-9 is
  rebuilt. The cost of the design itself: a restore of such a state is complete only after
  the next poll.
- **T-26 is fixed on its branch (2026-12-09), test code only.** An implementer (sonnet), one
  independent review (opus: "mergeable after small fixes"; pinned to one core, the "both
  tables or neither" test failed 5 of 5 times with no product defect), one fix round: two
  single-thread tests force the collision, the threaded test no longer requires it, the
  defect checks run before the time-limit failure. Not repeated after the fix: the one-core
  run. **To delete after the merge:** nothing besides the branch.
- **CI run 48152961774 on `a5d2511` (`targets=no-macos`, 2026-12-08) is green in its first
  attempt:** Windows x64 and ARM64, Linux x86_64 and ARM64, the sanitizers, both bundle jobs
  and all seven distribution checks. It ran the head of pull request 73, which contains the
  heads of 70, 71 and 72, so T-21, B-7, B-8 and B-10 are confirmed on those systems. T-21's
  test passed on Windows x64, where it had failed twice. The records written after the run
  (this bullet) changed no code.
- **B-10 is fixed on its branch (2026-12-08), rule R32.** An action in the editor that replaces
  the program drops a host program request queued before it and a MIDI Program Change not yet
  applied, once, before the replacement starts (`PresetManager::dropPendingRequests`); next and
  previous step from the slot the editor shows. The contract first (three commits), an
  implementer (opus), one independent review (opus: "mergeable after small fixes"; it added
  six tests and three hidden ones), one fix round, which also brought MIDI under the rule;
  that part was read by the orchestrator and has tests that fail on the code before it, but
  no second independent review. Nothing changed on the audio thread's side; the thread
  sanitizer reports nothing. **Found beside it:** B-12 (a program set from inside a parameter
  notification), with a hidden test. The orchestrator's full `scripts/preflight.sh` passed on
  `9896f1e` (all seven steps, 32m01s, full tier). **Not verified:** Windows (MSVC) and Linux
  x86_64, until the CI run dispatched on this branch for all four. **To delete after the merge:** `review/b10` (local,
  contained in the branch).
- **B-8 is fixed on its branch (2026-12-08), rule R31.** A save addresses the slot of the
  current sound, not a program the host has asked for and the plugin has not applied yet
  (`PresetManager::linkedIndex`); the Save window, "New blank program", the top bar and the
  Browser follow the same slot. The contract first (two commits), an implementer (opus), one
  independent review (opus: "mergeable after small fixes", all in records and contract text;
  it added eight tests and two hidden ones). Nothing changed on the audio thread; the thread
  sanitizer reports nothing. **Found beside it:** B-9 (state saved while a request is queued),
  B-10 (an editor choice replaced by a queued request), B-11 (the blank program's slot during
  a restore); B-9 and B-10 have hidden tests that fail until they are fixed. The
  orchestrator's full `scripts/preflight.sh` passed on `c13af92` (all seven steps, 25m58s,
  full tier). **Not verified:** Windows (MSVC) and Linux x86_64, until the CI run. **To delete after
  the merge:** `review/b8` (local, contained in the branch).
- **B-7 is fixed on its branch (2026-12-08).** `PresetManager::restoreSessionInfo` replaces
  everything a reader sees in one locked step and advances the program counter last; the Save
  window, the discard question and the loading of a bank file read the counter first; a bank
  switch advances it last. An implementer (opus, three commits), one independent review of
  the locking (opus: "mergeable after small fixes"; its own test showed that the first commit
  alone left the Save window exposed, 37 of 40 runs), one fix round. Nothing was added on the
  audio thread; the thread sanitizer reports nothing for the save tests of both plugins.
  **Found by the review: B-8** (a queued host program request and Save in place; also in
  0.10.0), with a hidden test that fails until it is fixed. The branch contains the T-21
  branch, so that its records do not collide and its CI run cannot fail on T-21. The orchestrator's
  full `scripts/preflight.sh` passed on `b0e8bb5` (all seven steps, 24m51s, full tier; the
  quiet log does not list test names, so the two new tests were not seen by name in it).
  **Not verified:** Windows (MSVC) and Linux x86_64, until the CI run. The agents'
  worktrees are removed. **To delete after the merge:** `review/b7` (local, contained in the
  branch) and `review/b2-editor-4` (local; the review ran its probe: it passes on old and new
  code alike and rests on a 200 ms sleep, so it is not adopted).
- **Pull request 69 is merged (2026-12-08, merge commit `4499586`) and the cleanup is done.**
  Deleted: `bugs/b2-b3-programs`, `bugs/b2-editor`, `review/b2-editor`, `-2`, `-3`,
  `review/t23-t24`, `tests/t23-fixture-compare`, `tests/t24-failed-save`; the worktrees
  `b2-editor`, `b2-review` and `t21` are removed. **Kept:** `review/b2-editor-4` (local, until B-7 is merged; see above), `bugs/b3-diag` (local), `bside/s3a-modela`,
  `study/crossmod-aliasing`.
- **T-21 is fixed on its branch (2026-12-08), test code only.** An implementer (sonnet), one
  independent review (opus: "mergeable after small fixes"), one fix round. On this Mac the
  reviewer ran it 300 times in a row, in 24 parallel loops and with every core loaded, all
  passing; a writer thread that starts 200 ms late, which is what failed on Windows, passes,
  and the old test fails on it. The orchestrator's full `scripts/preflight.sh` passed on
  `4c3e055` (all seven steps, 24m03s, full tier). **Not verified:** Windows (MSVC) and Linux
  x86_64, until the CI run. T-26
  lists four more tests with the same weakness.
- **CI run 48054224495 on `d9ff73c` (`targets=no-macos`, 2026-12-08) is green in its second
  attempt.** First attempt: Windows ARM64, Linux x86_64, Linux ARM64, the sanitizers and all
  seven distribution checks passed; Windows x64 failed in the smoke tests on the unstable test
  T-21 only (`tests/bside/ui/CutoffTextTests.cpp(377): CHECK( writes.load() > 100 )`, with
  `0 > 100`), after its eleven fixture tests and three changed save tests had passed. On the
  owner's choice the Windows x64 job alone was run again: smoke tests, the validation tool and
  the slow tests passed, and the Windows and Linux bundle jobs passed. T-23 and T-24 are so
  confirmed on Windows x64 and ARM64 and Linux x86_64 and ARM64. The records written after the
  run (this bullet, `TODO.md`, `docs/decisions.md`) changed no code. T-21 was not fixed by pull
  request 69; see the bullet above.
- **T-23 and T-24 are fixed (2026-12-08, later the same day).** Both in tests only, no product
  code. T-23: the cause is the framework's range conversion, a fused multiply-add with Apple
  Clang and GCC on arm64 and two rounded steps with MSVC and on x86_64 (an arm64 build with
  `-ffp-contract=off` gives the 85 distinct mismatch lines of the CI log exactly); the fixture
  tests stay bit for bit on macOS arm64 and pass within 2 ulp of the parameter's range
  elsewhere (`tests/support/FixtureFloatCompare.h`; `docs/decisions.md`, "T-23 and T-24").
  T-24: the three tests make the bank file read-only, not the folder
  (`tests/support/FailingSave.h`). An implementer each (opus, sonnet), one independent review
  (opus: both "mergeable after small fixes"; it corrected the reason for the bound: one
  conversion gives at most 1 ulp, the framework keeping an approximately equal old value the
  second, so 2 has no margin), one fix round. The orchestrator's full `scripts/preflight.sh`
  passed on `e6eb565` (all seven steps, 21m18s, full tier; the eleven fixture tests and the
  four changed save tests seen in its log). **Not verified: Windows x64 and ARM64 and Linux
  x86_64**, where both failures were: only the second CI run can show them fixed
  (`gh workflow run build.yml --ref bugs/b2-b3-programs -f targets=no-macos`, on the owner's
  word). T-24's result on Windows rests on an existing test of the same store that passed
  there in run 48006107833. New from the review: T-25. The agents' worktrees are removed;
  **also to delete after the merge of 69:** branches `tests/t23-fixture-compare`,
  `tests/t24-failed-save`, `review/t23-t24` (local, all contained in or superseded by the
  pull request's branch). The bullet below is the state before these fixes.
- **Where the session of 2026-12-08 stopped.** Pull request 68 (T-14) is merged (`0b9fca3`);
  `main` was merged into the branch of pull request 69 (`43b52c1`; conflicts in the records
  only, both sides kept; after it only the docs and scan steps of the gate were rerun, the
  merge brought no plugin code). **CI run 48006107833** on `43b52c1` (`targets=no-macos`, `tests=full`, the owner's "ci 69")
  **failed, with two real findings, both in tests (T-23, T-24 in `TODO.md`); do not re-run
  it before they are fixed.** Everything compiled on all four systems, MSVC included. Only
  the plan job and Linux ARM64 passed; the seven distro checks failed only because the
  Linux x86_64 job uploaded no bundle. (1) **T-23:** the ten "Release 0.10.0 fixtures"
  tests fail on Windows x64, Windows ARM64, Linux x86_64 and in the Linux sanitizer job
  (x86_64): they compare loaded values bit for bit with values recorded on arm64, and
  these systems give values one to four steps of the last digit away (`master.volume`
  -6.0 against -5.99999905; also `master.limiter.ceiling`, `mix.level`, `osc1/2.fine`,
  `macro.cutoff_offset`). The local gate is arm64 only, so it could not see this.
  (2) **T-24:** three tests fail on Windows only, because the save they expect to fail
  succeeds there (a folder made read-only does not stop a write on Windows):
  `tests/ui/SaveFlowReviewTests.cpp:443`, `tests/ui/SaveFlowReview2Tests.cpp:187`,
  `tests/bside/ui/SaveFlowTests.cpp:516`. T-21 and T-11 did not occur. The failed jobs'
  log is not kept; read it again with `gh run view 48006107833 --log-failed`. **Next:**
  fix T-23 and T-24 (an implementer and an independent reviewer; T-23 touches a gate,
  which must not be loosened beyond what the platform difference needs), the full local
  gate, then ask the owner before the second CI run. **Open with the owner:** the word to merge pull request 69; the
  trial of the new saving in a host (T-22, `scripts/dev-host.sh`); whether B-7 is fixed
  before or after the merge (recommended: after, in its own pull request with a locking
  review); the answers for B-3. **Cleanup after the merge of 69:** branches
  `bugs/b2-b3-programs`, `bugs/b2-editor`, `review/b2-editor` and `review/b2-editor-2` to
  `-4`; worktrees `.claude/worktrees/b2-editor` and `b2-review`. Kept on purpose:
  `bugs/b3-diag` (local), `bside/s3a-modela`, `study/crossmod-aliasing`. **After that:**
  the S5 contract (F-1; needs the owner's scope decisions first), then the rest of T-13.
- **B-2, B-4, T-12 and T-15 are built (2026-12-08), branch `bugs/b2-b3-programs`.** The
  saving design (`docs/ui/save-design.md`, R1 to R30; the owner's F34 and F35) in two steps:
  the preset manager (reviewed independently twice) and the editor (reviewed three times; the
  second review found a high-severity defect that the first fix round had introduced, a
  restored session saved under the old name through the reopened Save window; fixed, and the
  "program changed" check now runs inside the manager where the sound is captured). The
  fixtures of release 0.10.0 (`tests/fixtures/release-0.10.0/`) load as the release read
  them. The orchestrator's full `scripts/preflight.sh` passed on `17c95f8` (all seven steps,
  20m35s); the run before it failed in the Linux sanitizer step on a test helper's undefined
  behaviour (`docs/engineering-notes.md`), fixed in the tests only. **Not verified:** Windows
  and Linux x86_64 (CI run 48006107833 failed in tests, see above; the code
  compiles with MSVC); real file dialogs,
  the windows inside a real host and a screen reader (T-22, the owner's trial); the moment
  between the two steps of a session restore has no deterministic test (a probe of 1500
  clicks gives 0 wrong results). Found on the way and open in `TODO.md`: B-5, B-6, T-16,
  T-17, T-21.
- **T-14, the workflow cleanup, is merged (pull request 68, 2026-12-08).** The shell of `build.yml` is now scripts under `scripts/ci/`; an
  independent review compared every job's old and new steps and found no change in what
  runs; its seven small points are fixed. **CI run 47916148559** on `ff61bdf` (`targets=all`, `tests=full`, the owner's "all"):
  no single attempt was green, but every job passed in one of the two. Attempt 1: plan,
  Windows ARM64, Linux x86_64 and ARM64, the sanitizers and all seven distro checks passed;
  Windows x64 failed on one unstable test (T-21), which cancelled macOS and skipped the
  bundle jobs. Attempt 2 (failed jobs re-run): Windows x64, macOS and both bundle jobs
  passed; the distro check ubuntu-26.04 failed because the validation tool's own host
  crashed (T-11, second sighting). Neither failure is in the workflow or the scripts.
  **Not verified:** the release path (`pack`, `zip-smoke`, `package`; only with
  `release=true`) and the validator's build step (cache hit). The orchestrator's full
  `scripts/preflight.sh` passed on `8a482d0` (all seven steps, 30m37s). The commits after `ff61bdf`
  change records only.
- **Published.** "Exitium Vintage Synth and Exitium B-Side 0.10.0" is public since
  2026-12-04 (the owner's "publish", F31 in `docs/decisions.md`; the orchestrator published
  the draft). Tag `v0.10.0` points at `1497c88` (checked with `git ls-remote --tags
  origin`); seven assets (six zips and `SHA256SUMS.txt`), the ones the rehearsal run built
  and the orchestrator verified on 2026-12-02. It is the latest release on the host.
  **B-Side's identity (`resources/release/IDENTITY-BSIDE.txt`) is frozen from now on**, as
  Vintage's has been since 0.9.0.
- **The owner's check before publishing (2026-12-04):** both plugins installed from the
  macOS zips following only each `INSTALL.txt`; both load in the owner's macOS host; a
  Vintage session or program saved with 0.9.0 still loads; the release text read. All "ok".
  **Not done by anyone:** a hands-on install from the Windows and Linux zips of 0.10.0 (the
  release run's zip smoke test loaded both plugins on Windows x64 and Linux x86_64).
- **Records after publishing:** `README.md`, `CHANGELOG.md` (the header; the heading's date
  is now the day of publication, 2026-12-04, where the draft was built on 2026-12-01),
  `CLAUDE.md`, `docs/screenshots.md`, the comment in `IDENTITY-BSIDE.txt`, the skills
  `release` and `add-parameter`, this file. `SECURITY.md` needed no change (it names no
  version). **Pull request 64** (the records of the draft) was merged on 2026-12-02 on the
  owner's "merge 64" **without a dispatched build run** (files under `docs/` only).
- **Next, in order:**
  1. **The dependency updates (T-2, T-3) are in pull request 66** (branch
     `deps/actions-and-juce-9.0.6`, 2026-12-05; it replaces Dependabot's 62 and 63, each
     update its own commit): JUCE 9.0.6 (the release tag) and two CI actions (pins
     compared with their tags). The orchestrator's full `scripts/preflight.sh` passed on
     it (all seven steps, 30m16s, JUCE built from scratch). CI run 47439685082 on
     `bfc04a6` (`targets=no-macos`): every job green at the first attempt (Windows x64 and
     ARM64, Linux x86_64 and ARM64, the sanitizers, both bundle jobs, the seven distro
     checks). The commit after it changes records only. **Merged on 2026-12-07 (the
     owner's "merge 66").**
  2. Bug B-2 of `TODO.md` (a factory program can be overwritten), the owner's order (F33).
  3. S5 (owner decision F1): its contract first. A finding to take in: pulse-width and
     filter movement that keeps running across notes (from the bank's survey).
- **The release's name is "Exitium Synths & FX"** (F33). The published 0.10.0 was renamed
  on 2026-12-05 (title only); the release run's own title and texts still say the old name
  (task T-13).
- **The task list is `TODO.md`** (new on 2026-12-04, the owner's request; F32): features,
  bugs of the latest release and other tasks, each Todo, In progress or Done. Open items
  that were scattered through this file are listed there (the pictures in `docs/images/`
  that predate the product-name block are T-4).
- **The owner's standing choices for the orchestrator:** its own branch lives in the
  repository root, agents in worktrees; the root returns to `main` after each merge.

**The resume point of 2026-12-02 follows (history: release 0.10.0 as a draft).**
- **State.** `main` is at `1497c88` with version 0.10.0. Steps 1 to 5 of the plan below are
  merged. The rehearsal release run (46739528702 on `1497c88`, `targets=all`,
  `release=true`) is green and created the **draft** release "Exitium Vintage Synth and
  Exitium B-Side 0.10.0" with seven assets (six zips and `SHA256SUMS.txt`). The draft
  targets commit `1497c88`, so later commits on `main` do not move the tag. No tag
  `v0.10.0` exists; publishing creates it. Nothing is public yet.
- **What the run proved.** The release path of `build.yml` ran for the first time: pack
  and verify on real binaries of all five targets, the zip smoke test of both plugins on
  macOS, Windows x64 and Linux x86_64, the draft. The first attempt's pack job was
  cancelled after 15 minutes without a step ("not acquired by Runner of type hosted",
  macOS runner capacity); `gh run rerun --failed` ran the three release jobs green.
- **The orchestrator's check of the draft (2026-12-02).** All seven assets downloaded:
  `shasum -a 256 -c SHA256SUMS.txt` OK for six zips; `scripts/package-release.sh verify
  --license LICENSE <zip>` "ok" for each; each `SOURCE.txt` names `1497c88`. A copy of
  the assets is in the developer folder of `docs/bside-oracle-adapter.md`, subfolder
  `release-0.10.0-draft` (outside the repository).
- **Waiting for the owner, in this order:**
  1. Install both plugins from the draft's macOS zips, following only each `INSTALL.txt`
     (this replaces the developer builds installed on 2026-12-01); check that both load
     in the host and that a Vintage session or program saved with 0.9.0 still loads.
  2. Read the release text on the draft page; wording changes go into the `## [0.10.0]`
     section of `CHANGELOG.md` and into the draft.
  3. Publish: the owner presses "Publish release", or says "publish". Publishing is the
     owner's act each time; it freezes B-Side's identity (`IDENTITY-BSIDE.txt`). A defect
     that needs a code change: delete the draft, fix through a pull request, run the
     release run again.
- **After publishing (one pull request):** `README.md` (status box, download text, the
  Roadmap and the B-Side paragraph that says "no release yet"), `SECURITY.md` (supported
  versions), the changelog header ("Released so far"), `CLAUDE.md` (the lines "in
  development, not yet released" and "Version 0.9.0 is a public beta"),
  `docs/screenshots.md` ("not part of 0.9.0"), this file. Check with `git ls-remote
  --tags origin` that `v0.10.0` points at `1497c88`.
- **Then:** S5 (owner decision F1).

**The resume point of 2026-11-29 follows (history: steps 1 to 6 as they went).**
- **The bank of 64 is merged** (pull request 52, merge commit `494f1d6`, 2026-11-28, the
  owner's "merge when green"): 64 factory programs, twelve render goldens. The owner
  auditioned it (F9 to F12 in `docs/decisions.md`): all 48 new programs "ok", the kit
  balance good, Model B for every drum, noise drums left as they are. CI run 46173087728 on
  `3ca503c` (`targets=no-macos`): every job green (Windows x64 and ARM64, Linux x86_64 and
  ARM64, the sanitizers, both bundle jobs, the seven distro checks). The branch is deleted.
- **The tail fix is merged** (pull request 53, merge commit `8a63e31`, 2026-11-29, the
  owner's "merge when green"; contract 8.23, owner decision F13). The first CI run
  (46303856000) failed on Windows only: `std::getenv` and `std::fopen` in
  `TailDiagnosisTests.cpp` (MSVC C4996); fixed, and the `docs` step of the local gate now
  refuses both functions outside `tests/support/Env.h`. The second run (46308525170 on
  `117fb33`, `targets=no-macos`) passed in every job: Windows x64 and ARM64, Linux x86_64
  and ARM64, the sanitizers, both bundle jobs, the seven distro checks. The branch is
  deleted. The six programs that moved (B1, C2, C3, C6, C8, D7) were accepted by the owner
  after listening to before-and-after files (F14).
- **Step 3, the B-Side editor design, is approved** (2026-11-30, F15 to F22): seven pages,
  wireframes in `docs/ui/wireframes/bside/`, help texts in `docs/ui/bside-help-texts.md`,
  the note `docs/ui/bside-editor-design.md`. Branch `bside/editor-design` (documents only).
- **The editor's contract is `docs/architecture.md` 9.9**, written after the approval and
  amended after an independent review (it found gates that could not work, a refactor that
  would not have stayed bit-identical, files shared between parallel steps, and that Model
  A's cutoff curve is not monotonic). Its judgement calls are in `docs/decisions.md`,
  "B-Side editor contract" (review).
- **The design and the contract are merged** (pull request 54, merge commit `8e95dbe`,
  2026-11-30, the owner's "merge 54"). **Merged without a CI run:** it changed only files
  under `docs/` (nothing compiled, embedded or packaged).
- **Decided by the owner on 2026-11-30:** F23 (typed Hz on Model A: the lowest matching
  register), F24 (hosts may show the old Hz until they redraw after a model change), F25
  (key follow and velocity-to-cutoff marked when the table owns the cutoff).
- **In flight: step 4, the editor build**, steps E1a to E8 of 9.9.12, each with one owner
  per file; the orchestrator writes the records at each merge. Owner review points: the end
  of E1c (the first clickable build), the end of E2 to E7 (all pages), the end of E8.
  - **E1a (shared pages and hooks) is merged** (pull request 55, merge commit `ff6a75e`,
    2026-11-30, the owner's "merge when green"). Vintage's screenshots, raw renders and
    saved state byte-identical before and after. CI run 46422484708 on `bb368da`
    (`targets=no-macos`): every job green after two reruns of jobs that had failed on
    downloads from the Ubuntu package servers (the sanitizer job once, the two Ubuntu
    distro checks twice); no job failed in our code.
  - **E1b (the part's host mapping as a pure function) is merged** (pull request 56,
    merge commit `7a183b8`, 2026-11-30, the owner's "merge when green"). 166 raw render
    files byte-identical before and after on arm64 (author, reviewer's 160, the
    orchestrator's own rebuild). The first CI run failed only in the sanitizer job, on the
    wall-clock check of the table-tail work test (untouched by E1b; 965 and 607 ms
    against 500 ms): that check is now asserted in builds without a sanitizer only. The
    second run (46451767585 on `7214545`, `targets=no-macos`) passed in every job.
  - **E1c to E7 are one branch, `bside/pages`, and one pull request** (the owner's F26:
    "one"; "dispatch when ready, merge when green"). Each step was built by its own agent
    on its own files, reviewed independently, fixed, and merged into the branch:
    E1c the shell (sonnet), E2 cutoff text in Hz (sonnet), E3 Oscillators (opus), E4
    Filter + Chip (sonnet, the Model A curve by opus), E5 Table: speed, picture, marks
    (opus), E6 table text editor (opus), E7 shared pages (sonnet). Every review found
    real defects; the largest: Model A's filter curve up to 6 dB off the sound (E4), the
    cutoff text showing the Hz of the rounded register (E2), a drag of the filter dot
    rewriting the cutoff (E4), wrong "set by table" captions (E5), a keyboard trap after
    Esc (E6), and tests that could not fail (E3, E6).
  - **Vintage's screenshots, renders and state and B-Side's 166 raw render files are
    byte-identical before and after every step.**
  - **Merged** (pull request 58, merge commit `859b3fc`, 2026-11-30, the owner's "merge
    when green"). The first CI run (46495675734) failed on Windows only: two MSVC-only
    warnings in four places (a local named like an outer class's member; a `return`
    straight after `FAIL` in three test helpers). Fixed; the second run (46506369054 on
    `3b1db47`, `targets=no-macos`) passed in every job. The branch is deleted.
  - **E8 (polish) is merged** (pull request 59, 2026-12-01, the owner's "dispatch, merge
    when green"): the "set by table" marks on the
    Oscillators and Filter + Chip pages, the remaining inactive rules, accessibility of
    the Browser line and the mistake list, arrow keys on a stepped picture point, help
    texts, the checklist, README and pictures. The first round (sonnet) was not mergeable
    after its independent review (marks covered controls; some captions were false; value
    tests could not fail); the fix round (opus) rebuilt the mark's layout and compares
    every caption with a real voice. F25 is now applied only when the table sets the
    cutoff from the note-on (see `docs/decisions.md`). A second review found two more
    false captions and three test gaps; a second fix round closed them. CI run 46615825245
    on `c5b31b5` (`targets=no-macos`): every job green after two reruns of jobs that had
    failed on the download of the plugin validator (Linux x86_64 once, with the seven
    distro checks that need its build; one distro check once more); no job failed in our
    code. **Step 4, the editor build, is complete.**
  - **The owner's trial (2026-12-01):** "Editor ok"; typing in the table text works in
    the owner's macOS host (F27 stays as built: no keyboard-focus setting changed).
    The host's transport still starts on the space bar while the plugin window is
    active; only while the table text has the focus does the space bar type a space.
    The owner: "ok for now". Nothing is open from the trial.
  - **Step 5, packaging for both plugins (2026-12-01): merged** (pull request 60, the
    owner's "dispatch, merge when green"; CI run 46653666651 on `39cab0f`,
    `targets=no-macos`: every job green at the first attempt; the three release jobs
    do not run in a normal run). Six zips and the checksum file (F28), both
    plugins a public beta in the texts (F29); contract `docs/architecture.md` section 10.
    Implementer (sonnet), independent review (opus), one fix round. The review's one
    must-fix: the uninstall text told users to delete `Documents/Exitium`, which would
    have deleted the other plugin's sounds; each text now names its own folder. The
    self-test's mutation run: 97 checks of `pack` and `verify` disabled one at a time, 94
    caught, 3 survive because an earlier check always fires first ("the zip is empty"
    after "cannot read the zip"; "unexpected top-level entries" and "missing file:
    bundle" after the entry-list comparison). The mutation run does not cover `sums`,
    `changelog`, `tag-check` and `repo-public`.
    **Not verified, and not verifiable before the version bump:** the release path of
    `build.yml` (jobs `pack`, `zip-smoke`, `package`) has never run; a release run for the
    published 0.9.0 stops in its first job. Windows and Linux zips were checked locally
    with synthetic bundles only (real headers and `moduleinfo.json`, no real binary), so
    the search for the other plugin's name has not seen real Windows or Linux x86_64
    binaries. Both are proven by the rehearsal run of step 6.
  - **Next:** step 6, release 0.10.0: version bump (`project(VERSION)`,
    `scripts/dev-host.sh`, the changelog heading), the rehearsal release run on the
    owner's go-ahead, the owner's install from the zips, the owner publishes. B-Side's
    identity freezes at that publication.
  - **Confirmed by the owner (2026-12-01, F30):** the sentence of B-Side's
    `THIRD-PARTY.txt` that its chip tables and reference data are the project's own.
  - **Step 6 started (2026-12-01, the owner's "go"):** the version is 0.10.0 (pull
    request 61, merged; CI run 46731014925 on `828cafd`, `targets=no-macos`: every job
    green at the first attempt). The rehearsal release run and the draft: see the resume point at the top.
- **Kept outside the repository:** the bank's audition package and gate logs, in the
  developer folder of `docs/bside-oracle-adapter.md`, subfolder `bank64-audition`.
- **The record of how the bank was made** (the session of 2026-11-27 and 28) follows; it
  is history now.
**Record of 2026-11-27 and 28: how the bank of 64 was made (finished; not a resume point).**
- **State when the session ended.** `main` is at `2a296be` (pull request 51 merged). The
  only work in flight is the branch **`bside/bank64`: local only, 25 commits ahead of
  `main`, head `ca871e6`, never pushed, no pull request, no CI run.** No agents, worktrees,
  stashes or open pull requests. The full gate passed on `7cd7314`; the commits after it
  change records and the contract only.
- **The owner answered the audition on 2026-11-28 (F9 to F13 in `docs/decisions.md`):** all
  48 programs "ok", the kit balance is good, **Model B for all drums**, noise drums "keep",
  the tail "fix now". The contract has both (8.22 "After the owner's audition"; 8.23).
- **The bank of 64 is in its pull request** (branch `bside/bank64`, pushed 2026-11-28): the
  six goldens are in (twelve in `bside_render`), and the orchestrator's full
  `scripts/preflight.sh` passed on `af6b32a` (all seven steps, 14m38s, full tier; the log is
  in the audition folder, `gate/`). One CI run is dispatched for Windows and Linux x86_64
  (the owner said "dispatch when ready"); **they are not verified until it is green.**
  Then: merge on the owner's word, delete the branch.
- **In flight: the tail fix (8.23),** worktree `.claude/worktrees/tail`, branch `bside/tail`
  (local, based on `bside/bank64`). The diagnosis is done and the rule is complete in the
  contract (commit `f3985cc` on that branch: the leave fade of the DC in the board's
  high-pass is the main cause; table releases the second; voices with looping tables were
  never freed). The agent (opus) is implementing it, including one audio-thread change (the
  idle rule after a note-off). It must stop and report if any golden, the level rule or the
  in-time gate moves. Then: independent review (opus, skill `realtime-review`), the full
  gate, its own pull request after the bank's, one CI run, the owner's merge word.
- **S4b is merged (pull request 48, merge commit
  `c3078d0`, owner's word "merge", 2026-11-27). S4 is done. The work now is B-Side's first
  release.** The owner's decisions on its scope are `docs/decisions.md`, "B-Side's first
  release: owner decisions" (F1 to F5): S5 comes after the release; one repository release
  for both plugins as version 0.10.0; a factory bank of 64 programs drawn from a survey of
  original tunes; both editor windows show the plugin's name; B-Side's editor pages are
  still open. The steps, in order, each with its own contract before it starts (**the
  contracts of steps 3 to 6 do not exist yet**):
  1. **Product name in both editors** (contract 9.3.8): **merged** (pull request 51, merge
     commit `2a296be`, 2026-11-27; the owner's "ok" on the pictures and "dispatch and merge
     when green"). CI run 45978859890 on `1da3e85` (`targets=no-macos`): every job green,
     Windows x64 and ARM64, Linux x86_64 and ARM64, the sanitizers, both bundle jobs and the
     seven distro checks. The branch `ui/plugin-name` is deleted. **Open:** the eight
     pictures in `docs/images/` were taken before the name block existed and do not show it.
  2. **The bank of 64** (contract 8.22, branch `bside/bank64`, local, not pushed). The
     survey (developer-only, outside the repository, subfolder `bank64-survey` of the
     developer folder of `docs/bside-oracle-adapter.md`) proposed 48 programs; the owner
     said "go" and "fill" (F6, F7), and the arpeggio step rate is to be switchable in the
     editor (F8; the parameters exist). **Done so far:** the contract; the 48 program files
     drafted by three agents in parallel and merged into the branch (measured by the agents,
     roughly levelled, not yet under test); a diagnosis of why Model A percussion fails the
     "hits within 1 dB" gate (the envelope's DC through the board's high-pass: a modelled
     property, no engine change; the rule for Model A drums is in 8.22; the hidden test
     `ModelAFirstHitTests.cpp` is the record; not compared with the reference). All ten
     percussion drafts are on Model B for now. **Also done:** the integration (tests, level
     rule and fixed targets over 64, final trims, the sound document); the independent
     review ("mergeable after fixes": all 48 rows met; the in-time gate had been weakened
     and is corrected; the document's errors fixed; the reviewer's row tests added); the
     orchestrator's full `scripts/preflight.sh` on `7cd7314` (all seven steps PASS, 18m34s,
     full tier). **Waits for the owner's audition:** the package is outside the repository,
     in the developer folder of `docs/bside-oracle-adapter.md`, subfolder
     `bank64-audition` (`AUDITION.md` is the sheet): the 48 programs, the kit with B1 to
     B3, seven drums as Model A / Model B pairs, E4 at both step rates, and the question
     whether Clean should make noise drums identical from hit to hit. **Then, in order:**
     the owner's changes as their own step; six new goldens (C5, D6, E6, F5, G5, H8); the
     gate again; push, pull request, one CI run (Windows and Linux x86_64 are **not
     verified**: nothing is pushed); the owner's merge word. **Its own step before the
     release (not in this branch):** the tail reported to the host leaves out a table's
     envelope release (14 programs sound 0.02 to 0.38 s past it, A6 and A7 of `main`
     among them; contract 8.22, "After the independent review"). A finding for the S5 contract:
     pulse-width and filter movement that keeps running across notes is common in the
     survey and is not on the S5 list.
  3. **B-Side editor design:** wireframes and help texts in `docs/ui/` for the owner's
     approval; no code before that. Today `docs/ui/wireframes/` holds Vintage's eight
     pictures only. Requirement from the owner (F8): the tick rate (Frame or Tempo) is a
     clear switch where the arpeggio programs are played.
  4. **B-Side editor build**, page by page, as M7 was done.
  5. **Packaging:** the packer, the identity check and the release run extended to B-Side.
  6. **Release 0.10.0:** rehearsal run, the owner's hands-on check, the owner publishes.
  - **CI time: the owner said "leave" (2026-11-27).** The 20-minute target for a full CI run
    is not chased further; the slow tests stay in the build row and the sanitizer tests in
    one job (`docs/decisions.md`, "Faster tests").
  - **Cleaned up after the merge (2026-11-27):** the remote branch `bside/s4b-sounds`
    (deleted by GitHub), the local branches `bside/s4b-sounds` and `bside/s4b-tiers`, the
    worktrees `.claude/worktrees/fast-tests` and `.claude/worktrees/s4b-tiers`. Branches
    left: `main`, `bside/s3a-modela` and `study/crossmod-aliasing` (both kept on purpose).
  - **CI run 45903351762 on `4b53c8e` (`targets=no-macos`, `tests=full`): green at the first
    attempt on every job**, Windows x64 included (both bundle jobs and the seven distro checks
    too); the pull request's CodeQL and security scan passed. Job totals: Windows x64 23m49s
    (build 10m22s on the refreshed compiler cache, smoke tests 0m57s, slow tests 10m35s),
    Windows ARM64 17m31s, Linux x86_64 16m13s, Linux ARM64 11m28s, sanitizers 26m43s (tests
    21m09s). Windows x64 and the sanitizer job are still over the 20-minute target, by test
    time, not build time. A `tests=smoke` run has not been tried.
  - **How the branch got here:** CI run 45706438078 (on `274bf15`) had Windows x64 cancelled by
    its 60-minute limit while the unit tests were still running. The owner did not raise the
    limit; the tests were made faster instead ("Faster tests" below, pull request 49, merged
    2026-11-26). Then, on this branch: `main` merged in (only `CHANGELOG.md` conflicted; both
    sides kept), `bside_render` registered through `vs_discover_tests`, and 30 of the branch's
    own test cases tagged `[slow]` (measured here at 0.3 s or more; tag strings only, no test
    body or threshold changed; none needed `[serial]`; done by an agent, diff read by the
    orchestrator, no independent reviewer). 1,235 tests, 212 of them slow. The orchestrator's
    full `scripts/preflight.sh` passed on `1f6f139` (13m05s, all seven steps, full tier, 18
    jobs); the commits after it change only this file.
  - The audition files are outside the repository (the developer folder of
    `docs/bside-oracle-adapter.md`, subfolders `s4b-audition`, `-2`, `-3`).

**B-Side S4, how it went (2026-11-24 to 2026-11-27; all merged).**
- **S4 is done.** The owner decided Model A's CPU budget (O11: Model A has its own gate at its
  measured cost; Model B keeps 5 % / 10 %). The contract is `docs/architecture.md` 8.21:
  S4a (the part and its wiring into the plugin) and S4b (factory programs, level rule, render
  goldens, the owner's audition). The orchestrator's nine readings in that contract
  (`docs/decisions.md`, "B-Side S4 contract") were confirmed by the owner on 2026-11-24;
  row 1 sets Model A's figures at 11 % (16 voices), 22 % (Dual), 27 % (Dual with effects)
  and 30 % (16 voices at a 192 kHz host).
- **S4a is merged (pull request 47, 2026-11-24, owner's word "merge").** Built, reviewed twice
  by independent reviewers with their own tests, fixed twice. The orchestrator's full
  `scripts/preflight.sh` passed on the final code (80 min, all seven steps) and every CPU gate
  passed at the orchestrator's bench (16 voices: 4.39 to 4.51 % on Model B, 9.71 to 9.73 % on
  Model A). **CI run 45455730779: Windows ARM64, Linux x86_64, Linux ARM64, the sanitizers and
  the distro checks passed. Windows x64 is not a green job:** its build, unit tests and
  pluginval steps all succeeded, but the job hit its 60-minute limit during clean-up and was
  marked cancelled, so the Windows bundle job did not run. The owner chose to merge without a
  rerun. The Windows x64 time problem was handled by "Faster tests" below
  (pull request 49).
- **What S4b is (built 2026-11-25, merged 2026-11-27, pull request 48):** `mix.level` per part (204 parameters), `kChipGain` 1.2822 (Init as
  loud as Vintage's Init), 16 factory programs with the level rule and per-program offsets,
  a program apply that fades the part, `bside_render` goldens for six programs. **The owner
  auditioned the bank in three rounds and accepted it** (`docs/decisions.md`, "S4b audition:
  the owner's decisions"): the steal stays as it is, Shared keeps the average of the notes'
  gains, the new Init level stays; A2, A6, B1, B3 and B4 were changed to the owner's ear and
  the kit balance set (offsets B1 +4.5, B2 +1.5, B3 +2.0, B4 +3 dB). **An engine defect was
  found by the hat and fixed:** under Clean a note could start 33 ms late; Clean now clears
  the envelope counters at every note start (8.21.2). An independent review with its own
  tests found no click and no real-time defect; its findings are fixed or written into the
  contract. The orchestrator's full `scripts/preflight.sh` passed on commit `4907ba4`
  (85 min, all seven steps, 1,235 tests on macOS) and every CPU gate passed at the
  orchestrator's bench (16 voices: 4.33 to 4.36 % on Model B, 9.59 to 9.63 % on Model A;
  chain 26.7 to 26.9 ns and 57.4 to 57.5 ns). CI run 45903351762 was
  green on every job (the resume item above).
- **S4b's readings await the owner's review:** rows 1 to 38 in `docs/decisions.md`, "S4b
  contract: orchestrator's calls".
- **Open after S4b:** B1 has no level trim left upwards (`mix.level` at +6 dB); the drums'
  hit-to-hit peak spread is within 1 dB only on the gate's phrase (up to 2.1 dB at other
  spacings: noise peaks are a draw); under Precondition and Authentic a note can still wait
  33 ms, as on the chip.
- **S4a's readings await the owner's review:** 20 by the implementer, 8 from the fix round and
  the calls on both reviews, all in `docs/decisions.md` under "B-Side S4 contract".
- **Owner decisions that bound S4** (`docs/decisions.md`, O1 to O11): Model B is accepted by
  ear; no further effort goes into Model A's sound (O10); its open points below are known
  deviations, not work items, unless the owner reopens them.
- **Open, recorded, not being worked on:** Model A's sweep opens later but faster than the
  reference and closes the same way; its cutoff steps below code 480; the 16 pinned
  overdriven Model A alias rows; mode-plus-cutoff write rows at -83 to -86 dB against the
  reviewers' ideals (unestablished); cutoff-table rebuilds on every resonance write
  (avoidable cost); a thin margin (write gate -90.7 dB against -90).
- **Kept on purpose:** remote branches `bside/s3a-modela` (the signal-dependent Model A form,
  not accepted, exists nowhere else) and `study/crossmod-aliasing`. Developer-only material
  under `~/Library/Caches/bside-oracle/` (listening files, review harnesses) survives a
  restart; nothing else from the sessions needs to.
- **Docker:** the agents' leftovers were removed on 2026-11-24 (owner's word). The images
  `vs-linux-check:*` belong to the local gate and are rebuilt by it when missing.

**Faster tests (pull request 49, merged 2026-11-26; contract `docs/architecture.md` 7.1; owner's
"go").** Why: two Windows x64 CI jobs in a row were cancelled at the 60-minute limit (pull
requests 47 and 48). The causes found: tests ran one at a time (20 to 28 minutes per target),
164 of 1,229 tests carried 90 % of that time, and the Windows x64 compiler cache on `main` was
stale after a compiler update on the runner image (0 % hits, a 31-minute build; a cache saved on
a feature branch is not readable from another branch). The limit is not raised (owner).
- **Built, reviewed independently, fixed:** tests tagged `[slow]` (182 of the 1,192 on `main`)
  give a smoke tier (`ctest -LE slow`) and the unchanged full tier; 23 tests with a time limit
  run alone (`[serial]`); every ctest call of the gates is parallel (`scripts/test-jobs.sh`,
  `VS_TEST_JOBS`); `scripts/preflight.sh --quick` runs the smoke tier; `build.yml` has the input
  `tests` (`full` default, `smoke`). The reviewer built `main` and the branch and found the same
  1,192 tests and labels, and no failure in ten random-order runs at 4 to 54 jobs, also under
  load; its findings (a guard script that could not fail, a docs check that did not read the
  workflow's use of the tier) are fixed and shown failing on mutations.
- **Orchestrator's gate on `05e175e`:** the full `scripts/preflight.sh` passed in 13m20s, all
  seven steps, full tier, 18 jobs (the same gate took 85 minutes on the S4b branch). Read from
  the gate's summary; `--quick` took 2m33s at the implementer's run.
- **CI run 45892104628 on `56d4092` (`targets=no-macos`, `tests=full`, owner's "dispatch"):
  green after one rerun of one job.** All four build rows and the sanitizer job passed at the
  first attempt, so the workflow change, the guard script under Git Bash and the changed test
  files on MSVC and GCC x86_64 are confirmed. Measured:

  | Job | Build | Smoke tests | Slow tests | Job total |
  |---|---|---|---|---|
  | Windows x64 (compiler cache still cold) | 27m45s | 0m57s | 10m58s | 43m02s |
  | Windows ARM64 | 8m43s | 0m49s | 6m41s | 18m00s |
  | Linux x86_64 | 5m36s | 0m37s | 6m30s | 14m41s |
  | Linux ARM64 | 6m12s | 0m33s | 5m43s | 13m15s |
  | Linux sanitizers | 4m19s | - | 25m01s (all tests) | 30m12s |

  Smoke meets its target (within 10 minutes per row) once the build is warm. **Two rows miss the
  20-minute full target:** Windows x64, expected until the run on `main` refreshes its cache,
  and the sanitizer job, whose tests take 25 minutes on four cores (46 minutes before).
- **The one failed job, `distro debian-13`:** pluginval's host crashed with the known signature
  (`docs/engineering-notes.md`, "pluginval 1.0.4 crashes at teardown") but between "Open plugin
  (cold)" and "Open plugin (warm)" of B-Side, not after the last test, so the wrapper rejected
  it as designed. The branch changes no plugin source. The rerun of that job passed; the
  accepted signature is unchanged.
- **Run on `main` after the merge (45898183484 on `5fa04c4`, owner's "yes"): green at the first
  attempt, every job.** It refreshed all five compiler caches. Windows x64 itself still built
  cold in this run (28 minutes, 0 % hits of 705 compiles, job total 43m25s) and saved the new
  cache at 22:10 UTC; the next Windows x64 run is the first that can show a warm build. Other
  job totals: Linux ARM64 13m19s, Windows ARM64 17m29s, Linux x86_64 23m20s (its build took
  9m12s and its slow tests 11m19s here, against 5m36s and 6m30s in the run before: runner
  variance, not measured further), sanitizers 26m06s.
- **Open:** whether the pluginval host crash in the middle of a run returns (seen once; then
  decide between a retry of the whole pluginval call and nothing); the two slowest tests
  (115 s and 77 s in CI) and the other heavy gates could be made cheaper, each a judgement on
  what a smaller set still gates. **Closed by the owner ("leave", 2026-11-27):** the
  20-minute target is not chased further, so no larger runner, no split sanitizer job and no
  job of their own for the slow tests.

**Release 0.10.0 (both plugins, a public beta) is published** (2026-12-04; tag `v0.10.0` at `1497c88`). **Exitium Vintage Synth 0.9.0 (a public beta) is released** (2026-11-20; shown as the latest release on GitHub since 2026-11-21, owner's word;
tag `v0.9.0` at commit `116c5f8`: three zips and `SHA256SUMS.txt`). **M8 is done.**
**Everything below is merged to `main`, B-Side S3 and S4 included (2026-11-27). Model A's
dynamics stay open as a known deviation (owner decisions O4, O5, O7 and O10).** **All five targets are confirmed** (2026-11-20): macOS by the local gate; Windows
x64 and ARM64 and Linux x86_64 and ARM64 by the first CI runs after the repository became public
("First CI runs" below).

- **Exitium Vintage Synth is feature-complete up to M7:** engine, effects, arp/seq, presets and
  64 factory programs, the custom editor with all pages (M7a–M7f). The owner has tried and
  approved every page.
- **Exitium B-Side:** S1 to S4 are merged (2026-11-27). The plugin plays its chip model: two
  parts of 16 note voices, both chip models with their filters, the patch program engine,
  16 factory programs (A1 to B8) and 204 host parameters. Since then it has its own editor and
  the bank of 64, and it is released with 0.10.0 (2026-12-04); the owner's decisions on that release are in
  `docs/decisions.md`, "B-Side's first release: owner decisions".

**Repository housekeeping (2026-11-16, owner's word):** all merged branches are deleted, on GitHub
and locally. Kept since then: `study/crossmod-aliasing` (pushed by owner
decision: the Cross Mod aliasing study's experimental code, built against the old `source/dsp/`
layout, never to be merged as is; the reference for the deferred "Clean" Cross Mod switch).
The branches kept today are listed under "Kept on purpose" above.
GitHub deletes a PR's branch on merge; delete the local branch after each merge too.

**Skill `orchestrate` exists twice (2026-11-16):** the owner's personal, generic one
(`~/.claude/skills/orchestrate/`) and this repository's (`.claude/skills/orchestrate/SKILL.md`).
The personal one is the one a session lists and holds the process; its first instruction is to
read this repository's file, which holds only what is specific to this project (serial files,
worktrees, gates, model routing, commit rules) and overrides it. If a session did not read the
repository's file, read it by hand before orchestrating. Checked 2026-11-16: `/orchestrate`
loads the personal skill and reaches the repository's file through that instruction.

**Public since 2026-11-20** (owner flipped visibility after the pre-public audit; its decisions
are in `docs/decisions.md`, "Pre-public audit"). Actions are free now, and CI still runs only when
the orchestrator dispatches it (see "Decisions").

**First CI runs (2026-11-20), all dispatched by hand:**
- Run 44627905615 (`main`, `no-macos`): Linux ARM64 and the sanitizer job passed; Linux x86_64
  built and passed its unit tests, then hit the job's 30-minute limit (cold cache); Windows failed
  to build, in B-Side test, tool and benchmark sources only (`getenv` as an error, a
  signed/unsigned comparison, `1L << 40` with a 32-bit `long`).
- Run 44634121070 (`m8/ci-fixes`, `no-macos`): every Linux job green (x86_64 with pluginval and
  the validator, the seven distro load tests, sanitizers, ARM64); Windows built, 2 tests failed
  on both rows (test assumptions: `/proc/...` is writable on Windows, a path separator).
- Run 44638566407 (`m8/ci-fixes`, `windows`): Windows x64 (tests, pluginval, validator), Windows
  ARM64 (tests, host_smoke) and the merged Windows bundle green.
- **Release rehearsal:** run 44695944505 (`main` at `116c5f8`, `all`, `release=true`): every job
  green at the first attempt (all five targets, both merged bundles, the seven distro load
  tests, sanitizers, `pack`, the three `zip-smoke` jobs, `package`). It created the **draft
  release `v0.9.0`** (three zips and `SHA256SUMS.txt`, target commit `116c5f8`; no tag exists
  until the owner publishes). The orchestrator downloaded the zips: checksums match and
  `package-release.sh verify` passes on each.

**Next steps:**
1. **Vintage:** 0.9.0 (2026-11-20; M8 is done) and 0.10.0 (2026-12-04, together with B-Side)
   are released. The identity (class IDs, bundle ID, codes) is frozen (skill `release`).
   How M8 went: History, "Vintage M8".
2. **B-Side:** S1 to S4 are merged and the six steps of its first release are done (product
   name in both editors, the bank of 64, editor design, editor build, packaging, release
   0.10.0, published 2026-12-04). Next: S5 (owner decision F1).

**Deferred by the owner ("later"):** final Browser category colours, a top-bar redesign, digits of
equal width, playing from the computer keyboard, a "Clean" Cross Mod switch, **a go-through of the factory
preset set (2026-11-19: some presets sound exactly the same)**. **Not done anywhere:**
a real screen-reader pass; a hands-on check on Windows ARM64 or Linux ARM64.

**How work is run:** skill `orchestrate` (brief → implementer → independent reviewer → fixes →
orchestrator's full `scripts/preflight.sh` → PR → merge only on the owner's word). Lessons of
this wave are in `docs/engineering-notes.md`; the main one: an independent reviewer with its own
harness found real defects in every step, also after an author reported "all gates pass".
Developer-only tools outside the repository (reference adapter, tune-to-trace tool, rendered
listening files) live under `~/Library/Caches/bside-oracle/`; nothing there is named in the
repository.

## History (newest facts first within each area)

- **Vintage M8, as it went (record, moved here 2026-11-27; written as a list of next steps).** **started 2026-11-19.** Order: (a) **done:** pre-public audit of the
  whole history, the workflow-trigger check in the local gate, the "nan" fix of the shared text
  parser (`common/params/ParamFactory.cpp`) and the tip cleanup after the audit; (b) **done:** the owner made the repository public;
  (c) **done:** the first Windows and Linux x86_64 runs and their fixes ("First CI runs"
  above); (d) packaging: version 0.9.0, one
  zip per platform, licences and install notes inside, a manual release workflow, B-Side
  excluded (`VS_BUILD_BSIDE=OFF`) **(built as contract 10: `scripts/package-release.sh`,
  the `release` input of `build.yml`)**; (e) **done:** the release rehearsal
  (`gh workflow run build.yml --ref main -f targets=all -f release=true`) gave the draft
  release `v0.9.0`; (f) **done (2026-11-20):** the owner installed from the zips and tried the plugin by hand in
  Cubase 15 Pro on macOS, Reaper on an Arch-based Linux, and Reaper and Cubase 15 Pro on
  Windows 11, automation record and playback included; no defect found; demo video
  https://youtu.be/IdVCa7lpVsQ; two other people praised the usability. Published on the
  owner's word as a pre-release; the owner had that mark removed on 2026-11-21. **The identity (class IDs, bundle ID, codes) is frozen from
  now on.** The next release is made as the skill `release` describes.
  **Owner's studio check passed for now (2026-11-19):** played in the dev host from a USB MIDI
  keyboard; sound, MIDI Program Changes from the keyboard, mod wheel, pitch bend and the
  arpeggiator are fine. Not done: a real screen-reader pass.

### B-Side S3 and the state when parked (records, moved here 2026-11-27)

Written while the work was in flight and kept as written: "in flight", "waiting for the owner",
"open findings" and "unmerged" describe those days. Today S3a, S3b and S4 are all merged, the
branch `bside/s3a-filter` is gone, the S4 budget question was answered by owner decision O11,
and the obligations for S4 were met in S4a.

**B-Side is resumed (owner's word, 2026-11-22)** after the 0.9.0 release it waited for (owner
decision 2026-11-19: Vintage first). The owner's three answers on resuming are in
`docs/decisions.md`, "B-Side resumed: owner decisions" (O1: if the escalated Model A attempt
fails, a pull request with Model B and the output stage only, plus listening files; O2: a cheap
rate correction inside 7 ns or decide at S4; O3: S3b may start stacked on the S3a branch).

**B-Side S3a, merged, and S3b, in flight (2026-11-23):** `bside/s3a-filter` had `main` merged in (the tests give
the parked figures).
- **Diagnostic, done** (`tests/bside/trace/FilterDiagnosticTests.cpp`, hidden: run it with
  `bside_trace "[s3a-diag]"`; it asserts nothing the gates do not and took 249 s under the
  sanitizers in CI; report
  and data in the developer cache, `s3a-diag/REPORT.md`): the Model A corner errors are 99 %
  wrong coefficients, not a missing stage or the estimator. The reference is a two-pole whose
  two integrators follow the instantaneous node levels (DC acts on the low-pass integrator,
  swing on the band-pass one, a shared floor near 220 Hz); no law in a followed DC or rms comes
  closer than 13 to 15 % rms. Limits of the reference itself: cutoff 380 repeats only within
  3 %; at cutoff 300 to 380 with swing its shape is 1.2 to 2.6 dB away from any two-pole.
- **Escalated attempt on the Model A filter: failed, closed (2026-11-23).** Build round and fix
  round by a stronger model; the accuracy gates are not met. Its result, a signal-dependent
  form as a second entry point (`Filter::processSignalDependent`), is **not part of S3a** and
  stays on the pushed branch `bside/s3a-modela` (never merged as is). Figures of that form
  after the fix round: corners within 5 % on 58 % of the fitting and 55 % of the held-out
  segments (rms 10.3 / 10.7 %); on the gate traces worst corners 18.4 % (resonance), 33.5 %
  (level), 31.8 % (voices), 6.2 % (cutoff sweep); at rest `a_filter_a` 28 of 32 within 5 %
  (worst 9.1 %) and `a_modes_a` outside (6.52 % / 1.05 dB); about 35 ns per sample against 7,
  and it would alias inside its loop. `Filter::process` keeps round 2's fixed form for Model A
  (committed gates pass; the `a_s3a_*` corners stay reported, up to 74.7 % and 224.5 %).
  **Owner decision O1 applies: the owner judges the Model A deviation by ear.** Listening
  files (reference, fixed form, signal-dependent form; six cases with a README) are in the
  developer cache, `s3a-esc/listen/`. What a further attempt would need: decisions on that
  branch, "B-Side S3a round 3", rows T12 to T18.
- **Closing step, done (2026-11-23)** (contract 8.19.3; decisions "B-Side S3a closing step",
  rows C1 to C13, and "orchestrator's calls"). Built, reviewed independently a third time
  ("mergeable after small fixes"), fixed. On the branch:
  - the rate correction (matched poles and a designed output row at no per-sample cost): worst
    0.19 dB Model B, 0.10 dB Model A against the analog response at every rate (was 3.2 dB);
    the reviewer's own time-domain measurement gave 0.18 / 0.10 dB. The output row keeps the
    prototype's phase: within 30 degrees, but for seven named settings at 88.2 and 96 kHz
    (band-pass and low + band at low cutoffs, at 20 kHz), at most 33.7 degrees, gated at their
    figure plus 2;
  - `processWithCutoff` on a table of the mapping (within 0.05 dB and 0.8 degrees), following
    Model A's damping, band weights and `variation` at the cutoff given;
  - the Shared topology's DC: Model B equals n Per Note chips (also with signal in the band-
    and high-pass); Model A a documented, pinned difference of up to 2.7 dB at 16 chips;
  - tests that can fail (each shown failing on a mutation); the test sources build with GCC 13.
  **Known deviations left:** Model B's high-pass stop-band floor is about 6 to 7 dB low on
  noise at mid and full level (a second-order term fitted for it was removed again: right on
  noise, 6 to 12 dB too much second harmonic on band-pass and pulse tones, aliasing at -36 dB;
  decisions row C6); Model A's dynamics (above).
  **Orchestrator's gate on `6a47319`:** the full `scripts/preflight.sh` passed (65m43s: docs,
  scan, mac, validator, linux, both sanitizer runs). `chip_bench` alone, 96 kHz, three runs:
  `s3aB` 5.5 to 5.6 ns (budget 7), `s3aA` 7.5 to 7.7, `cutB` 10.4 to 10.6, `cutA` 27.2 to 27.4.
  **Open, outside S3a:** `ChipRender.cpp` fails one GCC 13 warning (`-Warray-bounds`); GCC 11,
  the compiler of CI and the local gate, accepts it. To fix in S3b, which reworks that file.
  **Windows and Linux x86_64, first CI run (45107913251, on `61983f3`):** Windows x64 and
  ARM64, Linux x86_64 and ARM64, both bundles and six of seven distribution checks passed.
  **Two jobs did not:** (1) `linux-sanitizers` was cancelled at its 40-minute limit with about
  27 of 1077 tests left (28 minutes on `main`; S3a's tests add about 8 minutes there): the
  diagnostic is hidden and the limit is 60 minutes now; (2) the Ubuntu 22.04 distribution
  check: pluginval ends with a segmentation fault at exit for **both** plugins, after every
  test passed; Vintage's code and the check are identical to `main`, where the same job
  passed on 2026-11-20 (the image and its packages are fetched by tag at run time), so the
  cause is outside this branch. **Second run (45112409601, on `35df64f`, Linux only):** the
  sanitizer job passed (53 minutes) and Linux ARM64 passed; Linux x86_64 failed in the same
  way, this time on B-Side in the build job (so the distribution checks had nothing to test).
  **Diagnosis:** a use-after-free in the validation tool itself at teardown (its bundled
  framework version; fixed upstream later), on Linux x86_64 in about 6 to 7 % of runs, with
  any plugin. Pull request 42 (`ci/pluginval-teardown`) runs the tool under a debugger and
  accepts a crash with that exact signature only; its run 45121955371 is green. Pull request
  42 is merged and `main` is merged in here. **Third run (45140132683, on `3faf2cc`, Linux
  only): green.** Linux x86_64, Linux ARM64, the sanitizer job, the bundle and all seven
  distribution checks passed; every pluginval invocation ended normally (no crash to accept
  in this run). Windows x64 and ARM64 were confirmed by the first run on `61983f3`; since
  then only the workflow, one test tag and records changed.
- **S3b (2026-11-23; owner decision O3).** S3a is merged (pull request 41, on the owner's
  word, 2026-11-23). Contract 8.19.4, two steps, each its own pull request: S3b-1 on
  `bside/s3b-chain` (pull request 43, now against `main`), S3b-2 on `bside/s3b-alias`.
  **S3b-1, built, reviewed independently, fixed; waiting for the owner:** the renderer's two
  buses in double precision, routing / volume / mode writes at their cycle, `ChipVoice` (the
  whole chain `Chip` -> `Filter` -> `OutputStage`, Per Note or with a shared filter), the
  traces S3a had to skip, now through the real chain. The review found real defects (Shared
  depended on the owner's block length; write timing a cycle late against the reference; a
  full write queue reordered writes; tests that could not fail); all fixed, the contract
  amended (8.19.4, "After the independent review"), decisions D1 to D20.
  **Orchestrator's gate on `379ffa9`:** the full `scripts/preflight.sh` passed (72m01s: docs,
  scan, mac, validator 47 of 47 for both plugins, linux, both sanitizer runs). `chip_bench`
  alone, three runs, 96 kHz: `s3aB` 5.5 to 5.9 ns (budget 7), `chainB` 26.9 to 27.4,
  `chainA` 42.6 to 45.6, `busesB` 19.9 to 20.6, `busesA` 34.0 to 34.2, `moveB` 34.7 to 36.8,
  `moveA` 65.4 to 66.5.
  **Not met:** the buses' cost allowance of 1 ns over the single sum holds for `typical` but
  not for `noise` (+1.2 to +2.5 ns at 192 kHz; one attempt, no gain; D20). Recorded, not
  widened. **For the owner's S4 budget question:** Model A's whole chain is about 43 ns per
  internal sample at 96 kHz on the S4 gate's patch (Model B about 27), before S3b-2 adds to
  it. **Windows and Linux x86_64:** the first CI run (45168692336) failed in one
  job, Linux ARM64, on a Vintage test that depended on the scheduler (the editor feed's
  seqlock test; fixed in the test, feed unchanged); the second (45175007274, on `44bc753`)
  was green on every job. **Merged** (pull request 43, on the owner's word, 2026-11-23).
  **Listening files** (filter sweeps of both models through the chain) are in the developer
  cache, `s3b1/listen/`.
  **S3b-2, the aliasing of the static curves, on `bside/s3b-alias`: built, reviewed
  independently four times, fixed after each; the fourth review found no defect in the
  code. Merged (pull request 44, on the owner's word "merge both when green", 2026-11-24;
  full local gate on `8405f75`, quick gate and CI run 45274663699 green on `6f5eebf`, after a
  first run failed to build two test files on Windows).** As built:
  a linear-phase half-band pre-filter before Model B's mixer curve (the curve at the internal
  rate); Model A's voice bend folded into the renderer; Model A's pre-filter on both buses and
  its output function, gain and mixer curve at twice the rate; Model A's mixer curve continued
  smoothly past the range it was fitted on. The chain's latency is a run-time value
  (`ChipVoice::latencySamples ()`; Model B 8 + 21 samples at 96 kHz, Model A more).
  **The reviews found, and the rounds fixed:** Model A's output-function coefficients half a
  2x sample early (mode writes 0.31 samples early); voice counts not delayed with the
  pre-filter; a Shared mode write taking effect at the end of the owner's block; resonance
  writes switching the filter at the window's first sample (up to -78 dB of excess), and a
  first fix that broke when another write landed inside its window (third review): replaced
  by one rule, the filter keeps one state and every change of its dynamics lands at its own
  place (resonance between two samples, cutoff from its own sample on); the excess over an
  ideal render (the same chain at 32 times the rate) is at most -97.7 dB for resonance
  alone and combined with volume, mode and cutoff writes at 1 to 200 cycles' distance; a test that passed while hiding failing rows; a
  test-side reference without Model B's pre-filter; several tests that could not fail.
  **The alias gate as it stands (8.19.4, restated after the first review):** absolute limits
  with ideal voices on every row and with real chips on the direct and low-pass rows; real
  chips elsewhere within 1 dB of the same chain with its curves at four times the rate; every
  multi-voice row over five constellations of voice phases. Full set: 22456 measurements, no
  row failing outside the pinned list.
  **Known deviation, pinned (owner decisions O6 and O8):** Model A with its mixer overdriven
  (two or three full-level voices through the low-pass at resonance 15): 16 listed rows, the
  excess over the limit up to 12.4 dB at 88.2 kHz, 11.1 dB at 96 kHz and 0.2 dB at 128 kHz,
  none above; each row gated two-sided at its worst figure. To revisit with the Model A
  filter form and the S4 budget.
  **Orchestrator's gate on `8405f75`:** the full `scripts/preflight.sh` passed (69m11s: docs,
  scan, mac with 1123 tests, validator 47 of 47 for both plugins, linux, both sanitizer
  runs). An earlier run of it had failed in the macOS sanitizer step on a read past the end
  of a buffer in a test's own measuring code (fixed in the test; figures moved by at most
  0.3 dB). `chip_bench` alone, three runs, 96 kHz: Model B filter + output stage +
  pre-filter (`s3bB`) 6.3 to 6.4 ns (budget 7); `chainB` 30.6 to 30.9; `chainA` 63.4 to
  64.2 (S3b-1: about 43); `busesA` 44.1 to 44.4; `moveB` 40.8 to 41.1; `moveA` 93.0 to 93.5.
  **For the owner's S4 budget question:** Model A's whole chain is about 64 ns per internal
  sample (the second reviewer: 16 Model A voices at 96 kHz are about 10 % of a core against
  the 5 % gate). A resonance write costs about 0.4 to 0.6 us with the cutoff still and 2 to
  3 us with it moving; a full tick of writes 3.5 to 6 us per voice.
  **The write gate:** 240 rows against an ideal render at 32 times the rate, all inside
  -90 dB; the thinnest is -90.7 dB (Model B, resonance writes through band + high-pass at
  88.2 kHz).
  **Obligations for S4:** the plugin target compiles the chip sources with the contraction
  rule (`bs_chip_fp_rules`, already applied to `BSide`); a shared filter's owner switches
  mode and resonance at `ChipVoice::sharedSwitchSample ()` (within half a sample; 0.6 on
  Model A's output) or blends as `ChipVoice.h` describes to reach 0.02; `ChipVoice::prepare`
  takes 0.5 to 8 ms (filter design), off the audio thread; the reported latency includes the
  pre-filters.
  **Open, small:** GCC 11 ran one statement three times in a range-for of the alias test
  (written out instead; cause not isolated; the third review found no undefined behaviour
  in the test's code); one unpinned row of the full set sits at its limit (Model A, 128 kHz,
  high-pass) and has only been run on this Mac; two bend mutations are reported, not tested;
  the third and fourth reviewers measured -83 to -86 dB against their own ideal renders on
  rows that combine a mode write and a cutoff write at resonance 15 (output bit-identical to
  the merged S3b-1 code; dependent on the reference's timing convention; not established as
  a defect); two of three cutoff-table rebuilds per resonance write are avoidable.
- **Model A's filter form, parked (owner decisions O4, O5, O7, O8):** the owner compared the
  fixed form, the signal-dependent form and three in-between candidates by ear against the
  reference: none accepted (fixed too soft, signal-dependent too harsh, the best candidate a
  little better everywhere but still brighter on the resonant sweep, at about ten times the
  fixed form's cost). The fixed form stays until the S4 budget decision. **Owner, 2026-11-23
  (O10): Model B is accepted by ear ("practically perfect; some minor audible things, ok");
  Model A opens later but faster than the reference and closes the same way, so the start
  and end of a sweep are cleaner than the reference; no further effort goes into Model A
  for now beyond finishing what is in flight.** **The cutoff jump at code 512, fixed and merged (scope O9; pull request 45, on the owner's
  word "merge both when green", 2026-11-24; full local gate on `69284ce`, the branch with
  S3b-2 merged in; CI run 45282103029 green on `9acd3e3`):** from code
  480 up Model A's cutoff mapping follows the reference (the fall at 511 -> 512 is -15.4 %
  against the reference's -15.0 %; in the owner's one-voice sweep the jump there is -1.44 dB
  in 2 to 5 kHz, was -2.23, reference -1.67; every write at or above 480 within 0.34 dB of
  the reference's step in that band); **up to register value 479.0 the mapping is
  bit-identical to the S3a form.** Reviewed independently twice (the first version, with a
  hand-shaped curve near code 384, failed its review; the second had the fall at 512 tuned to
  a gate, put back on the reference). **One named exception:** at the write 510 -> 515 the
  0.8 to 2 kHz band moves by 0.46 dB where the reference barely moves (a miss of 0.53 dB,
  gated at 0.58): the level dependence of Model A's corner. **Open, with Model A's parked
  dynamics:** below code 480 the sweep keeps its steps (383 -> 384: -1.42 dB against the
  reference's -0.49 dB), the reference's steps at 255 -> 256 and 319 -> 320 are missing, and
  the start and end of a sweep are cleaner than the reference (O10). Three reported corner
  lines in the join (codes 480 to 500) moved 1.3 to 3.8 points the wrong way; the resonant
  sweep's largest step fell from 2.33 to 1.45 dB (reference 0.79), not gated.
- **Independent review of round 2, done** (no commits; logs in the developer cache,
  `s3a-review2/`). **Model B and the output stage: mergeable after small fixes.** Open findings,
  to be fixed after the escalated attempt (they touch the same files):
  1. The static curves (Model B mixer curve, Model A per-voice bend and mixer, Model A output
     quintic) run at the internal rate and alias: -67 dB (Model B) and -53 dB (Model A) for a
     3.85 kHz saw at 88.2 kHz, against budgets of -100 and -80 dB. No contract gate covers it
     yet. To settle in the S3b contract before the renderer's interface is fixed.
     **Design study done (2026-11-23, prototypes in the developer cache, `s3b-alias/`):** every
     stage can meet its budget at every rate with 3 dB to spare. Model B mixer: a linear-phase
     half-band filter on the mixer sum before the curve (about +0.3 ns in the chain at 96 kHz,
     13 to 39 samples of latency). Model A voice bend: folded into the renderer (bent steps and
     bent slope changes; exact, no latency; about +2.5 to 5 ns per voice). Model A filter output
     function and mixer: the same pre-filter, then the curves at twice the rate (about +7.5 ns,
     24 to 46 samples). Antiderivative forms and plain 2x oversampling do not reach the budgets.
     Open: the methods move weak in-band products of bright tones by a few dB (judgement call
     for the S3b contract); a Model A filter with signal-dependent rates aliases inside its
     loop and would need the filter itself run at 2x to 4x.
  2. Rate dependence confirmed (1.94 dB at 88.2 kHz in round 2's metric, 3.31 dB over all modes
     up to 20 kHz), and a correction at no per-sample cost exists: matched poles and a fitted
     output row (low-pass 1.79 -> 0.02 dB; the band-pass alone needs a better numerator). This
     is the cheap correction of owner decision O2.
  3. Fitting hygiene: the resonance tables were fitted at the gate's own setting (cutoff 1024);
     harmless for Model B (held out within 0.16 dB), but Model A's committed corner gate
     (4.97 %) does not generalise (held out 13.4 %).
  4. `AnalogReferenceTests.cpp` and `ReferenceDataTests.cpp` do not build on GCC 13
     (a dangling-reference warning; GCC 11, the CI compiler, is clean).
  5. Model B high-pass and band-pass: the stop-band floor is about 10 dB too low at mid and full
     level on held-out traces (outliers up to 19.5 %); the committed mode gate passes.
  6. Shared topology: its DC differs from n Per Note chips (up to +3.4 dB on a volume step,
     Model B, 16 chips); the header comment claims otherwise and the test is blind to DC.
  7. Model A `processWithCutoff` keeps the stored Q and band-pass weights and ignores
     `variation`.
  8. Test gaps: nothing pins the board low-pass frequency; the volume-DC-off test writes the
     volume to 0 and so cannot see the volume applied before the high-pass; no cost assertion.

**B-Side, state when parked on 2026-11-19 (the background of the work in flight):**
- Merged: everything up to and including the render cost step (PR #32) and the alias follow-up
  step (PR #33, 2026-11-19; see History).
- **S3a is unfinished and unmerged** on the pushed branch `bside/s3a-filter` (contract 8.19.1;
  two rounds of work, one independent review). Model B and the output stage are close (first
  review: corners within 3.1 %, peaks within 0.1 dB; cost after round 2 about 4.9 ns against 7,
  measured on a busy machine; round 2 not yet reviewed). **The Model A filter fails its gates:**
  in the reference its cutoff and resonance move with the level and DC routed into the filter;
  four level-dependent structures were tried and none came within tolerance (decisions on that
  branch, "B-Side S3a round 2", rows R1, R2, R12: corners up to 75 % off on the gate traces).
  The author failed the same gate twice, so the next step is the escalation of the skill
  `orchestrate`: a diagnostic test that isolates the level-dependent cutoff, then a stronger
  model. Also open there: the internal-rate dependence of the filter response (row R11, up to
  2.0 dB at 88.2 kHz), band-pass and two-tone distortion, the resonance-write DC step. Round 2
  found that Model A bends each voice before its envelope (`OutputStage::shapeVoice`, row R3):
  S3b must apply it per voice in the renderer. If the escalated attempt fails too, ask the
  owner: accept a documented Model A deviation, or spend more; Model B could merge separately.
- Developer-only material outside the repository, under `~/Library/Caches/bside-oracle/`:
  `s3a-park/` (the author's round 2 report, the reviewer's harness), `s3a/` (the author's
  fitting data), `s3a-review/` (the reviewer's held-out traces: an author must not read them).
- Then: **S3b** (8.19.2: two buses in double precision in `Chip::render`, 8.20.1; routing,
  topology, the remaining traces, filter sweeps for the owner), **S4** (polyphony 8.5, wiring
  into the plugin, decimator with the alias gate after it and the exact measurement on the
  summed path, factory patches, owner audition; **owner decision 2026-11-19:** the Model A CPU
  budget is decided at S4 with real numbers, filter and per-voice bend included), then B-Side's
  own release work. **Chip follow-ups, small:** the Model B read value in the first step after a
  waveform change (8.15.2 (c) step 5); at the next reference regeneration a full-noise-fill
  trace and a noise-before-first-shift trace; an independent model for the program engine's
  goldens; defects 3 and 4 of 8.18.1.

### Earlier history

- **B-Side alias follow-up step is merged to `main`** (PR #33, owner approved 2026-11-19; contract as built: architecture 8.20.1; decisions "B-Side alias
  follow-up step"). Narrow Model B pulses: the cause was the float conversion of the output (its
  rounding errors gather on a few lines for a periodic signal), fixed by a noise-shaped
  conversion; exact measurement now at least 13.4 dB inside -100 dB at every rate (was up to
  2.7 dB outside). Synced targets at exact ratios: a reset that met the target's own wrap lost
  its step every second period; now at least 8.4 dB inside the budget over 11 970 rows.
  Reviewed independently (no contract defect; test gaps closed). **Binding for S3b and S4:**
  any later float addition undoes the shaping, so the buses and the part's sum stay in double
  and S4 gates the summed path by the exact measurement. Open: defects 3 and 4 of 8.18.1.

- **B-Side render cost step is merged to `main`** (PR #32, owner approved 2026-11-19; contract as built: architecture 8.18.1; decisions "B-Side render cost step").
  `Chip::render` at 96 kHz, ns per chip per internal sample: silent 61 -> 2, typical Model B
  56 -> 13, Model A typical 217 -> 36, the S4 gate patch 265 -> 31, three combined waveforms at
  12 kHz about 5000 -> 183. **Model A is still above its target of 24** (every further saving
  changed the audible band); S3/S4 must find more or ask the owner about the Model A budget.
  The three defects of 8.17 and two siblings fixed; output no longer depends on where
  `renderUntil` stops; above 3.85 kHz combined waveforms use step moments (alias limit -80 dB).
  Three independent reviews, each with findings (the first: a division by zero that only
  x86-64 or UBSan shows). **Open, older defects, reports only:** narrow pulses and
  integer-ratio sync (the alias follow-up step), a width write's edge two cycles early, frozen
  against crawling lines.

- **B-Side parameter step is merged to `main`** (PR #31, owner approved 2026-11-18): the 127 host parameters of 8.7 (63 per part from one X-macro list in
  `source/bside/params/PartParamList.h`, then `chip.clock`; 202 in all), mappings in
  `bside/params/PartMappings.h` (continuous register values for Smooth, `authenticRegister` for
  Authentic), a binding per part (`PartParamBinding`). **Inert:** nothing on the audio thread
  reads them until S4. Typed text always gives a finite value in range; choices accept any case
  and a bare number. Reviewed independently (no contract difference; test gaps closed). The JSON
  value cap of B-Side preset files rose to 192 000. **Owner decision 2026-11-18:** `chip.clock` is saved
  with a program (it is part of the sound). **Follow-up, small:** Vintage's shared
  text parser (`common/params/ParamFactory.cpp`) still turns typed "nan" into a NaN value.

- **Wave 3 is merged to `main`** (PR #9, owner approved 2026-11-13): M5 (effects and arp/sequencer
  in the plugin, 170 parameters, host bypass, sine-sync alias fix, offline = real time for Cross
  Mod), S0 (common library `source/common/`) and M6a (presets and banks, preset bar, 8 placeholder
  programs). Verified by the local gate only.
- **Wave 4a is merged to `main`** (owner approved 2026-11-14): M6b, the 64 factory programs
  (`docs/factory-sounds.md`, level rule enforced by tests, eight golden references by owner
  decision); the output stage (fixed −6.02 dB trim, soft limiter `master.limiter` /
  `master.limiter.ceiling` as session settings, 172 parameters; default level approved by the
  owner); the VCF slope crossfade on sounding voices. Verified by the local gate only.
  The owner checks the factory sounds by ear later, in the studio; adjust then if needed.
- **M7b–M7e (all editor pages) are merged to `main`** (owner tried them and approved,
  2026-11-15; the Play page keys play notes at the owner's request): Envelopes and LFO (pictures from the real envelope and LFO code), Play
  (keyboard strip whose keys play notes) and Effects (pictures, on/off switches), Arp + Seq (step grid, pattern cards,
  preview computed by the real arpeggiator; small audio-thread additions for the playing step and
  held-key order, audio byte-identical), Browser (grid, categories, search, tone loading) and the
  program menu on the program name. Each page reviewed independently and fixed; the placeholder
  page is removed; time parameters now print whole milliseconds ("45 ms").
- **M7f (editor polish) is merged to `main`** (owner tried it and approved, 2026-11-15): held
  keys tinted and sounding notes marked on the keyboard strip (owner decision; no dots), no
  allocation in the editor's own paint code (whole-editor test; the dashed external-change
  outline is the known exception), accessibility handlers for the Browser grid, chips and tone
  switch with an inventory test over the whole editor, theme tokens, one shared test graphics
  context. Reviewed independently and fixed. **Deferred by the owner ("later"):** final category
  colours, a top-bar redesign, digits of equal width, playing from the computer keyboard. No real
  screen-reader pass was done.
- **M7a (editor foundation) is merged to `main`** (owner tried it and approved, 2026-11-14): the
  custom editor frame (page rail, part switch with tint, preset bar, output meter and limiter
  popover, help line and bubbles, 75–200 % scaling), the Sound page with live pictures, placeholder
  pages for the rest, live automation by polling (no parameter listeners), the audio → editor feed
  and the `UiState` session child. **Owner feedback for the next pages:** the frame and the Sound
  page look good; pages made only of sliders (Play, Arp + Seq) are messy and not intuitive, so
  those pages need purpose-built controls and pictures (redesign in `docs/ui/` first, owner
  approves before code); clicking the preset name must open a list of the programs, grouped by
  purpose (Horns, Keys, Leads, Noise, Radical, Strings, ...). **Next:** that redesign, then
  M7b–M7e; only the page list in `VintageEditor::buildPages` is a serial edit.
- **B-Side S2b-1 and S2c are merged to `main`** (owner approved 2026-11-15): our own
  combined-waveform tables (`chip/CombinedWaveforms.*`: a small fitted resistor-network model per
  chip model, tables computed from its parameters; measurements in `tests/bside/shapes/`, fit tool
  `bside_shapefit gen | fit | verify | report`; exempt checkpoints that differ from the reference
  fell from 1752 to 81 of 6850 and are pinned by a budget file) and the patch program engine
  (`source/bside/engine/`: tick clock, lanes, commands, restart policies, 72 golden write traces).
  Contract as built: architecture 8.15.2, 8.15.8, 8.16. Both reviewed independently and fixed.
  Not wired into the plugin yet. **Open:** the first Model B step after a waveform change is not
  proven (8.15.2 (c) step 5); pulse combinations fit worst (about 92 % of entries exact on
  Model B).
- **B-Side S2b-2 (band-limited waveform rendering) is merged to `main`** (owner approved
  2026-11-16, with the open points below): `Chip::render` (`chip/ChipRender.cpp`, `RenderTables.*`): the three
  oscillators after envelope and converter, before the filter; latency 8 internal samples; every
  alias budget of 8.4.5 met with at least 3 dB to spare (measured before any decimator). The
  shared `BlepTable.h` is now a template; Vintage's instance is bit-identical. Reviewed
  independently four times (each of the first three rounds found defects in the prediction of
  sync, ring and pull-downs around writes; a state check against the chip now guards them).
  Contract as built: architecture 8.17. Not wired into the plugin. **Open:** three small known
  defects (8.17: a synced pulse at frequency 0, a placeholder-shapes ring case, a frequency drop
  on a sync source); cost is far above
  the S4 budget (a cost step comes before S4); S4 must gate aliasing after its decimator.
  **Next:** the render cost step, the parameter step (8.7), then S3 (filter and output path).
- **B-Side S2a (chip digital core) is merged to `main`** (PR #24, owner approved 2026-11-15):
  `source/bside/chip/` follows the per-cycle specification (8.15); every committed
  trace replays without a mismatch (`bside_trace`; fields that depend on a combined-waveform
  table are exempt until S2b, counted per trace), and eight real tunes replay exactly
  (developer-only, outside the repository). An independent model written from the contract alone
  (`tests/bside/unit/IndependentModel.h`) agrees with the chip. Not wired into the plugin yet.
  **Next:** S2b (combined-waveform tables, waveform rendering), S2c (program engine); the chip's
  fast path needs its cost reduced in S4 (engineering notes).
- **B-Side reference data is merged to `main`** (owner approved 2026-11-14; the owner listened to
  the reference emulator on eight tunes and confirmed it as the sound to match):
  76 traces with digital references and audio features in `tests/bside/reference/` (generated by
  the adapter outside the repository), the analysis tools (`SpecAnalysis`, `AnalogMeasure`), the
  test target `bside_trace`, and the per-cycle chip specification (architecture 8.15). **Owner
  decision 2026-11-14: "follow, own tables"**: the digital core follows the reference per cycle;
  combined-waveform shapes and analog constants are our own fits; B-Side stays GPL-compatible for
  good. Reviewed twice; the specification replays all 26 digital traces without a mismatch.
  **Next:** the S2a fidelity pass against it, then S2b (waveforms), S2c (program engine).
  A developer-only tune-to-trace tool lives outside the repository (owner approved 2026-11-14).
- **B-Side S1d (patch tables in presets and sessions) is merged to `main`** (owner approved
  2026-11-14): tables in program, tone and bank files and in the session, stored as the user wrote
  them; a wait-free hand-over of the compiled table to the audio thread (`ProgramHandover.h`,
  exhaustively model-tested; nothing reads it until S2c). Contract as built: architecture 8.14.
  Vintage files and states byte-identical. Reviewed twice.
- **B-Side S1b is merged to `main`** (plugin shell): a second plugin "Exitium B-Side" (test-tone
  part, shared parameters, presets, state; no chip model yet), `VS_BUILD_BSIDE` (default ON), the
  local gate, `host_smoke`, the dev host (`scripts/dev-host.sh --plugin bside`) and the CI
  workflow extended to two plugins. Vintage proven unchanged (build commands, dumps, bundle).
  **Next on B-Side:** the oracle adapter and reference data, the preset-model extension (8.8),
  then S2 (chip digital core, program engine).
- **B-Side S1c (JUCE-free part) is merged to `main`** (owner approved 2026-11-14): patch table
  reader, writer and compiler (`source/bside/program/`), trace, reference and spec formats with
  replay driver and comparer (`source/bside/trace/`), shared scanner (`source/bside/text/`), test
  target `bside_unit`, adapter interface `docs/bside-oracle-adapter.md`. Reviewed twice with
  independent fuzzing; guarantees in architecture 8.13. Not done: the preset-model extension (8.8)
  and any reference data.
- **B-Side S1a is merged to `main`** (owner approved 2026-11-14): the shared processor skeleton
  `source/common/shell/` (pure refactor; raw renders, parameter list, states and preset files
  byte-identical, shown by the author and again by an independent reviewer). Contract as built:
  architecture 8.2.5. **Next:** S1b (plugin shell; first tighten the skeleton per 8.2.5), S1c
  (table and trace readers, in progress on `bside/s1c-formats`), and M7a (editor foundation).
- **M7 editor contract is written** (architecture section 9, wireframes and help texts in
  `docs/ui/`). M7 code starts only after S1a has merged (both touch the editor); M7a first.
- **M7 UI direction (owner, 2026-11-14):** a tabbed workspace, one purpose per full page (Sound,
  Shape, Play, Arp+Seq, Effects, Browser), as simple as possible, sliders instead of knobs (knobs
  are hard with a mouse), graphs for visualisation. Every control and graph follows host
  automation and program changes live. Wireframe drafts are being iterated outside
  the repository; no UI code before the owner approves a draft.
- MIDI Program Change timing: accepted as is for now (owner will test later).
- **M3 bi-timbral: done** (Upper part, Whole/Dual/Split, balance and pan, stereo, oversampling by
  host rate, product renamed to Exitium Vintage Synth). **M4 arp/sequencer module: done**, standalone
  in `source/common/seq/`, not wired in. Audition approved by the owner.
- **The list "Merged without Windows / Linux x86_64 verification" (20 entries, 2026-11-12 to
  2026-11-20) is closed:** the runs of 2026-11-20 above compiled and tested all of it on MSVC
  (x64 and ARM64) and on Linux x86_64. What they found: test-code portability only, no defect in
  either plugin. The packer on real Windows and Linux bundles and the release jobs were proven
  by the release rehearsal (run 44695944505).
  **Local-first verification stays the policy:** run the local gates before any push; agents
  never trigger workflows. When a change cannot get a CI run, start a new such list here.
- **Cross Mod:** the owner chose to keep today's sound ("Classic"); it is exempt from the −100 dB
  alias gate (documented in decisions). A "Clean" switch comes later, low priority. Two defects
  from the study are being fixed: sine-carrier sync aliasing, and bounce ≠ playback for sync + cross-mod.
- **M2 polyphony: done** (16 voices, Poly/Unison/Solo, steal fade, pedal, portamento, velocity, bend
  range, mod wheel; audition approved by ear; 32 voices = 5 % of a core at 48 kHz). Lower part only.
- M0 skeleton: done. M1 single-part voice engine: done (mono, Lower part only; demo approved by ear;
  all panel interpretations confirmed by the owner).
- CI: green on macOS universal, Windows x64 and Windows ARM64 (build, tests, host_smoke, pluginval
  where available); Trivy green; Dependabot active. History: `CHANGELOG.md`.
- Compiler cache confirmed: a warm CI run takes macOS 3.5 / Win x64 6.7 / Win ARM64 5.9 min (98 % hits).
- **Wave 0 (contracts): done** — `docs/architecture.md`; judgement calls in `docs/decisions.md`
  are marked (review) until the owner confirms them.
- **Wave 1: done, awaiting the owner's merge approval** (one PR). Contains M2, the M5 effect blocks
  (`source/common/fx/`, standalone, not wired in; first listen approved), the golden-render harness, the
  VST3 validator in CI, CI cost controls and the plugin-host script.
- **Planned second instrument: "B-Side",** a chip synth as a separate plugin in this repository
  (`docs/architecture.md` section 8); starts with extracting a common library after M3.
- **Done after Wave 1:** Linux x86_64 target with a sanitizer CI job; public-release audit
  (`SECURITY.md`, `CONTRIBUTING.md`). The owner flips visibility; then one follow-up change removes
  the draft-PR cost tier and the "private repo" wording. **Next: Wave 2** (M3 + M4). Open engine item for M3: 1× oversampling at host rates ≥ 88.2 kHz
  (32 voices cost 18 % of a core at 192 kHz).
- Then: Wave 2 = M3 Upper part + Whole/Dual/Split, with M4 arp/sequencer in parallel;
  Wave 3 = integrate M4/M5 + M6 presets/banks/goldens; Wave 4 = M7 custom UI + M8 release.

