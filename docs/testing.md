# Testing, CI and security

How to build first: [building.md](building.md). Why the checks are set up this way:
[development-practices.md](development-practices.md).

## Tests

```bash
ctest --test-dir build/mac --output-on-failure --parallel 8       # every test (the full tier); add -LE slow for the smoke tier
build/mac/tests/voice_bench                           # CPU cost per voice
VS_RENDER_DIR=/some/dir build/mac/tests/VintageSynthTests "[.render]"   # audition WAV + spectrogram
```

- **Unit tests** (Catch2) cover oscillator aliasing and pitch, filter cutoff, slope and self-oscillation,
  envelope and LFO timing, sample-accurate MIDI, determinism, the arpeggiator and sequencer, the
  effects, parameters and their text, presets and banks, state, and the editor (models, pictures, no
  allocation while painting, accessibility inventory).
- **Test tiers:** a test case that takes 1 s or longer carries the Catch2 tag `[slow]` (ctest label `slow`).
  `ctest -LE slow` is the quick *smoke* tier, plain `ctest` the *full* tier (the gate); `scripts/preflight.sh
  --quick` runs smoke. Tests run in parallel (`scripts/test-jobs.sh`, `VS_TEST_JOBS=<n>` overrides); a test
  tagged `[serial]` runs alone.
- **Render regression** (ctest label `render`) compares rendered audio features with golden references.
- **host_smoke** loads the built `.vst3` the way a DAW does and checks identity, parameters, rendering at
  44.1/48/96 kHz and state save/restore (`host_smoke --profile vintage|bside <bundle>`; ctest runs
  `host_smoke` and `host_smoke_bside`).
- **BSideTests** (`tests/bside/`) test Exitium B-Side's shell: the skeleton contract, parameters,
  programs, state, bypass, the guard, the arpeggiator and no allocation in `processBlock`; and its
  part (`PartTests`, `PartAliasTests`, and the two independent reviews' own tests in
  `tests/bside/review/`): parameter mappings read back from the chip, block-length independence,
  latency, idle and settled starts, structural switches, the Shared filter and the alias gate at the
  part's output. `part_bench` measures the part against its CPU gates.
- **bside_unit** and **bside_trace** (ctest labels `bside`, `trace`) test the B-Side chip model as a
  library: the digital core replays the committed reference data (`tests/bside/reference/`: register
  traces with the reference emulator's digital state and audio features,
  `docs/bside-oracle-adapter.md`) without a mismatch; the rendering is held to its alias budgets.
- **pluginval** at strictness 10 and the **VST3 validator** run on each bundle in the local gate
  (macOS, with the editor tests) and in CI on macOS, Windows x64 and Linux x86_64 (without them):
  `pluginval --strictness-level 10 --validate-in-process "<path>/Exitium Vintage Synth.vst3"`.

## CI and security

- `build` workflow, **started by hand only** (verification is local-first: `scripts/preflight.sh`):
  macOS universal, Windows x64 and ARM64, Linux x86_64 and ARM64 builds with unit tests and the VST3
  host smoke test; pluginval on macOS, Windows x64 and Linux x86_64; the VST3 validator; merged
  Windows and Linux bundles; load tests of the Linux x86_64 build in several distributions; a Linux
  job that runs the tests under AddressSanitizer and UBSan. Ninja and a compiler cache keep it fast.
  With the input `release=true` (and `targets=all`) it builds and validates both plugins, then packs and verifies
  the six release zips (three per plugin), loads each in a host and creates a draft release; only that last job can write
  to the repository's releases, and it never publishes.
- `security` workflow: [Trivy](https://trivy.dev) scans the repository for vulnerable dependencies,
  committed secrets and misconfigurations on every push to `main`, on pull requests and weekly.
- GitHub code scanning (CodeQL, default setup) analyses the C++, Python and workflow code on pushes
  and pull requests.
- Dependabot keeps GitHub Actions (pinned by commit SHA) and the JUCE and Catch2 submodules up to date.
- `main` is protected: changes arrive through pull requests only.
