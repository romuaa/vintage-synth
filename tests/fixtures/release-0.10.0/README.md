# Files written by release 0.10.0

Gate 2 of the saving contract (`docs/architecture.md` section 6b.6, rule R22): program, tone, bank
and session files that release 0.10.0 itself wrote must load as before, in both plugins. These
files were written by the code of tag `v0.10.0` (commit `1497c88d78e0b8bc4fc035a260e167aac49b726c`)
built with the dependencies pinned at that tag. Next to every file is `<file>.expected.txt`: what
release 0.10.0 itself read back from it in a second, fresh instance. The tests compare the current
code against that text, not against the current code's own output.

Nothing in this folder is edited by hand and nothing is regenerated casually: a regeneration with
another tree would turn the fixtures into a record of that tree. Regenerate only when a fixture is
to be added, and then only from the tag.

## Layout

| Path | What |
|---|---|
| `vintage/` | Exitium Vintage Synth: extensions `.vsprog`, `.vstone`, `.vsbank` |
| `bside/` | Exitium B-Side: extensions `.bsprog`, `.bstone`, `.bsbank`, with tables |
| `generator/` | The generator's source as it ran (a record: no current target builds it) |

## The fixtures (same names in both folders; `<x>` is the plugin's extension)

| File | What it is |
|---|---|
| `program_edited.<x>prog` | A factory program (slot 21) after twelve parameter edits through the host API; B-Side: with a table in each part |
| `program_factory.<x>prog` | An untouched factory program (slot 37), saved as is |
| `program_init.<x>prog` | The result of "Initialise", saved |
| `tone_lower.<x>tone`, `tone_upper.<x>tone` | The tone of each part of an edited program (B-Side: lower with a table, upper without). Read back into the OTHER part |
| `factory_bank_copy.<x>bank` | The factory bank saved to a file |
| `user_bank.<x>bank` | A user bank named "Fixture Bank": the factory bank with slots 4, 11, 21 and 48 (indexes 3, 10, 20, 47) stored from edited programs through `storeInBank`; index 20 renamed "Renamed Fixture" (B-Side: slots with tables). Sessions s5 and s6 name this file |
| `session_s1_fresh.state` | `getStateInformation` of a fresh instance: factory program untouched |
| `session_s2_edited.state` | A factory program edited (modified flag set) |
| `session_s3_saved_program.state` | After "save program file" from factory slot 31: a non-factory name ("Saved Elsewhere") in a factory slot |
| `session_s4_init.state` | After "Initialise" in the factory bank |
| `session_s5_user_bank.state` | In `user_bank` (a plain file name inside `Banks/`), stored slot index 10 selected, unmodified |
| `session_s6_user_bank_edited.state` | The same, edited |
| `session_s7_tables.state` | B-Side only: tables in both parts, edited |

## Format of `<file>.expected.txt`

UTF-8, LF line ends, one record per line, fields separated by one TAB. Nothing is quoted; names
cannot hold tabs or line breaks (the release cleans them). A table line is the text after the
last TAB that the record format names, verbatim (it may start and end with spaces).

| Record | Meaning |
|---|---|
| `plugin`, `kind` | `vintage` or `bside`; `program`, `tone`, `bank` or `session` |
| `file.name`, `file.category`, `file.author` | Read by the release's own file parser (`parseProgram`, `parseTone`) |
| `file.table <tab> <tone key> <tab> <n> <tab> <text>` | The parsed file's table lines (a tone: `file.table <tab> <n> <tab> <text>`) |
| `file.bankName`, `file.bankAuthor`, `file.programs` | A bank file read by `parseBank` |
| `slot <tab> <i> <tab> <name> <tab> <category> <tab> <author>` | Slot i of a bank as parsed |
| `slotTable <tab> <i> <tab> <tone key> <tab> <n> <tab> <text>` | Table lines of slot i (B-Side) |
| `managerSlotValues <tab> <i> <tab> <hex> ...` | `PresetManager::slotValue` of every parameter of slot i after `loadBankFile`: the float bit patterns as 8 hex digits, space separated, in schema order |
| `managerSlotMeta <tab> <i> <tab> <name> <tab> <category> <tab> <author>` | `PresetManager::slotMeta(i)` after `loadBankFile` |
| `name`, `category`, `author`, `modified`, `detached`, `currentIndex`, `bankStatus`, `bankName`, `isFactoryBank` | The manager's state after the load or restore |
| `param <tab> <id> <tab> <9 digits> <tab> <0xbits>` | Every parameter's plain value; the bit pattern is the one to compare, the decimal is for people |
| `tableLines <tab> <tone key> <tab> <count>`, `table <tab> <tone key> <tab> <n> <tab> <text>` | The tables the manager holds (B-Side) |
| `userBankFile`, `bankStatusBeforePoll` | Sessions: the bank file a session needs in `Banks/`; the bank status right after `setStateInformation`, before the message-thread poll |
| `fixture.children`, `fixture.preset.<property>` | The session blob's children (other than parameters) and the properties of its `Preset` child, in order |
| `resaved.children`, `resaved.preset.<property>` | The same for the state the release saved again from the restored instance |

How the read-back was made: a second fresh processor; for a session, `Locations` pointing at a
temporary folder holding a copy of `user_bank` as `Banks/user_bank.<x>bank` (s5, s6), then
`setStateInformation`, then `pollRequests()` (the message-thread poll that resolves a user bank).
Program and tone files go through `loadProgramFile` / `loadToneFile`; bank files through
`loadBankFile`. Parameter values are the processor's raw parameter values.

`detached`, `currentIndex` and the current slot's name are recorded for completeness only; a change
in progress alters them on purpose, so the tests do not assert them.

## Regenerating (from the tag, with its own dependencies)

```sh
REPO=<the repository checkout>
git -C "$REPO" worktree add --detach .claude/worktrees/rel0100 v0.10.0     # 1497c88d78e0b8bc4fc035a260e167aac49b726c
cd "$REPO/.claude/worktrees/rel0100"
# The submodules at the tag, not the current ones: JUCE d60b7a78030661574a615b586d9325ba7a7fa7dd,
# Catch2 08092139210881f01a34e60c5f2fd6afa0ea4024 (as `git ls-tree v0.10.0 external/JUCE external/Catch2` says).
rmdir external/JUCE external/Catch2
git clone --no-checkout "$REPO/.git/modules/external/JUCE" external/JUCE
git -C external/JUCE checkout d60b7a78030661574a615b586d9325ba7a7fa7dd
git clone --no-checkout "$REPO/.git/modules/external/Catch2" external/Catch2
git -C external/Catch2 checkout 08092139210881f01a34e60c5f2fd6afa0ea4024
# (with network and a normal git: `git submodule update --init` at the tag does the same.)
mkdir tests/gen0100
cp <this folder>/generator/Gen0100.h <this folder>/generator/gen_vintage.cpp <this folder>/generator/gen_bside.cpp tests/gen0100/
git apply <this folder>/generator/tests-CMakeLists.diff       # adds the two executables to tests/CMakeLists.txt
cmake -S . -B build/gen -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build/gen --target gen_vintage gen_bside
build/gen/tests/gen_vintage <output>/vintage
build/gen/tests/gen_bside <output>/bside
```

The output is deterministic: two runs give byte-identical files (checked with `diff -r`). It was
produced on macOS, arm64, Release, Apple Clang. The generator needs no network and writes only to
the output directory (and a temporary folder it deletes).

## Comparing values

On macOS arm64, where these files were read back, the tests compare every float parameter value (`param`
and `managerSlotValues`) bit for bit. Elsewhere such a value passes when it is within 2 ulp(M) of the
recorded one, M being max(|lo|, |hi|) of the parameter's range and ulp(M) the spacing of float at M. NaN or
infinity passes only with identical bits. The reason is the framework's range conversion (JUCE's
`start + (end - start) * proportion`, and the snap to an interval): Apple Clang and GCC on arm64 compute it
as one fused multiply-add, MSVC and x86_64 as a rounded multiply and a rounded add. One conversion then
differs by at most 1 ulp(M) (measured for every proportion and every range of both instruments). A loaded
value can carry one more, because the framework keeps an old raw value that is approximately equal to the
new one, so 2 ulp(M) is the largest gap found over repeated loads, with no margin; these fixtures show at
most 1 ulp(M). The details are in `tests/support/FixtureFloatCompare.h`.
Everything else (names, categories, flags, counts, tables, bank status, the sessions' children and
properties) is compared exactly on every platform.

## Line endings

`.gitattributes` pins these files (`tests/fixtures/release-0.10.0/** -text`), so no checkout
converts their line ends. The tests would also survive a conversion: they read every fixture in
binary mode, split the expected files on LF and drop a trailing CR, and the JSON reader accepts
CRLF as white space (tried: with every text fixture converted to CRLF, all the fixture tests still
pass; the session files are binary).
