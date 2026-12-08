# Exitium Vintage Synth and Exitium B-Side

Two software instruments in VST3 format, by **Exitium**, for macOS, Windows and Linux. Both are
free and open source (AGPLv3) and are released as a public beta: version 0.10.0.

**[Download](https://github.com/romuaa/vintage-synth/releases)** · [Install](docs/installing.md) ·
[Screenshots](docs/screenshots.md) · [Demo video](https://youtu.be/IdVCa7lpVsQ) (Vintage Synth, about 5 minutes)

## Exitium Vintage Synth

An analog-style polyphonic synthesizer in the style of the classic 80s flagship polys, with our
own naming and design.

![The Sound page of Exitium Vintage Synth: two oscillators, the filter curve and the signal path](docs/images/sound.png)

- Two parts (Lower and Upper) of 16 voices each, played as Whole, Dual or Split.
- Two oscillators with hard sync and cross-modulation, a resonant low-pass filter, two envelopes
  and an LFO per voice.
- Arpeggiator and 16-step sequencer in time with the host; chorus, delay and reverb.
- 64 factory programs, your own programs and banks, and an editor with a page per purpose.

All features: [docs/vintage-synth.md](docs/vintage-synth.md).

## Exitium B-Side

A polyphonic chip synth, modelled on a classic 3-voice sound chip from early-1980s home computers.

![The Oscillators page of Exitium B-Side](docs/images/bside-oscillators.png)

- Two parts of 16 chip voices each, played as Whole, Dual or Split.
- Three oscillators per voice with sync and ring modulation, and the chip's filter, in two chip
  models.
- A table per sound: steps that change waveform, pitch, pulse width, envelope and filter while a
  note plays.
- The same arpeggiator, sequencer and effects as Vintage Synth, and 64 factory programs.

All features: [docs/b-side.md](docs/b-side.md).

## Download and install

| OS | Architectures | Format |
|---|---|---|
| macOS 11+ | Universal (Apple silicon + Intel) | VST3 |
| Windows 10/11 | x64 and ARM64 in one bundle | VST3 |
| Linux | x86_64 and ARM64 in one bundle (glibc 2.35 or newer) | VST3 |

Each plugin has its own zip per platform on the [releases page](https://github.com/romuaa/vintage-synth/releases); you do not need both.
Unpack the zip and copy the plugin into your VST3 folder, as the `INSTALL.txt` inside says. There
are no installers and no code signing yet. Until v1.0 the parameters and the saved-state format
may still change. More: [docs/installing.md](docs/installing.md).

## Build from source

You need CMake 3.28 or newer, a C++20 compiler and, on macOS, Ninja.

```bash
git clone --recurse-submodules https://github.com/romuaa/vintage-synth.git
cd vintage-synth
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/mac --parallel
```

This is the macOS build; it produces both plugins. Windows, Linux, the plugin host for trying a
build, and the checks to run before you push: [docs/building.md](docs/building.md).

## Documentation

| Topic | Where |
|---|---|
| Features of each plugin | [docs/vintage-synth.md](docs/vintage-synth.md), [docs/b-side.md](docs/b-side.md) |
| Pictures of every editor page | [docs/screenshots.md](docs/screenshots.md) |
| Downloading and installing | [docs/installing.md](docs/installing.md) |
| Building, the plugin host, the local gate | [docs/building.md](docs/building.md) |
| Tests, CI and security | [docs/testing.md](docs/testing.md) |
| Milestones so far | [docs/roadmap.md](docs/roadmap.md) |
| What changed in each release | [CHANGELOG.md](CHANGELOG.md) |
| Where the project stands, open tasks | [docs/status.md](docs/status.md), [TODO.md](TODO.md) |
| What lives where in the repository | [docs/layout.md](docs/layout.md) |
| Contracts, decisions, lessons learned | [docs/architecture.md](docs/architecture.md), [docs/decisions.md](docs/decisions.md), [docs/engineering-notes.md](docs/engineering-notes.md) |

## How this project is developed

A human owner directs AI coding agents: the owner makes the product decisions and approves every
merge and release; agents write, test and review the code. The repository is also meant as a
worked example of AI-assisted development with automated testing and CI/CD. What we do and why:
[docs/development-practices.md](docs/development-practices.md).

Contributions are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md). To report a security problem,
see [SECURITY.md](SECURITY.md).

## License

Copyright © Exitium. Licensed under the **GNU Affero General Public License v3.0**; see
[LICENSE](LICENSE). Built with [JUCE](https://juce.com) (AGPLv3). Every binary release comes with
its complete source code. Third-party components: [docs/third-party.md](docs/third-party.md).

VST is a registered trademark of Steinberg Media Technologies GmbH.
