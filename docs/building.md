# Building from source

Requirements: CMake ≥ 3.28, a C++20 compiler (Xcode on macOS, Visual Studio 2022 or newer on Windows), and
Ninja on macOS (`brew install cmake ninja`).

```bash
git clone --recurse-submodules https://github.com/romuaa/vintage-synth.git
cd vintage-synth
# (already cloned? run: git submodule update --init --recursive)
```

**macOS (universal binary):**

```bash
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/mac --parallel
```

The plugin is at `build/mac/VintageSynth_artefacts/Release/VST3/Exitium Vintage Synth.vst3`. Copy it to
`~/Library/Audio/Plug-Ins/VST3/` to use it in a DAW.

**Two plugins.** The same build also produces **Exitium B-Side** at
`build/mac/BSide_artefacts/Release/VST3/Exitium B-Side.vst3`. `-DVS_BUILD_BSIDE=OFF` builds only
Exitium Vintage Synth and its tests. Build one plugin with
`cmake --build build/mac --target VintageSynth_VST3` or `--target BSide_VST3`.

**Windows:**

```bat
cmake -S . -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release --parallel
```

Use `-A ARM64` for Windows on ARM. Run the tests with `ctest --test-dir build/win-x64 -C Release`.
Copy the `.vst3` to `C:\Program Files\Common Files\VST3\`. CI builds both and merges them into one bundle.

**Linux (x86_64):**

```bash
sudo apt install build-essential cmake ninja-build libasound2-dev libjack-jackd2-dev ladspa-sdk \
  libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev libxi-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
mkdir -p ~/.vst3 && cp -r "build/VintageSynth_artefacts/Release/VST3/Exitium Vintage Synth.vst3" ~/.vst3/
```

The Linux build links the C++ runtime statically; at run time it needs glibc 2.35 or newer,
libfontconfig and libfreetype. CI builds it on Ubuntu 22.04 and load-tests the x86_64 build in
containers of several distributions (Ubuntu, Debian, Fedora, Arch). The ARM64 build is built and
tested in CI too, and locally in a container on every change; it is not performance-tuned for small boards.
The release was tried by hand in Reaper on an Arch-based distribution.

Developers on a Mac with Docker can run `scripts/linux-check.sh` before pushing: it builds and tests
with GCC in a native Linux ARM64 container (`--sanitize` for the AddressSanitizer/UBSan run).

## Try it in a plugin host

`scripts/dev-host.sh` (macOS) builds the plugin and JUCE's AudioPluginHost (about 2 minutes the first
time on Apple silicon) and opens the host with MIDI Input → Exitium Vintage Synth → Audio Output already wired.
`scripts/dev-host.sh --plugin bside` does the same for Exitium B-Side (`--plugin vintage` is the default).

- Open the editor: double-click the plugin's node ("Exitium Vintage Synth" or "Exitium B-Side").
- Play without a MIDI keyboard: the on-screen piano at the bottom of the host window (mouse, or the
  computer keys A W S E D F T G Y H U J K; Z and X shift the octave). A hardware keyboard also works.
- Audio device and buffer size: Options > Audio Settings. macOS may ask for microphone permission
  because the host opens the default input; denying is fine.
- Flags: `--build-only`, `--no-build`, `--debug`, `--wait` (stay attached to the host), and `--install` (also copies the plugin to
  `~/Library/Audio/Plug-Ins/VST3/`; the only option that writes outside the repository).
- The host keeps its settings in `~/Library/Preferences/Juce Audio Plugin Host.settings`.

What to check by hand: [docs/ui-test-checklist.md](ui-test-checklist.md).

## Before you push

Run `scripts/preflight.sh --quick` while working and `scripts/preflight.sh` before you push (needs
CMake, Ninja and Docker; the first run downloads pluginval, the VST3 validator sources and a scanner
image into `~/Library/Caches/vs-preflight/`). It builds and tests both macOS universal plugins, runs
pluginval and the VST3 validator on each bundle, the sanitizers, the Linux ARM64 container build, a
security scan and repository checks (`VS_PREFLIGHT_PLUGINS=vintage` or `bside` limits pluginval and the
validator to one plugin while iterating; the hand-over run always covers both). `scripts/preflight.sh --clean` removes what it cached. Windows and Linux
x86_64 are confirmed by a manually started CI run. The `mac` step also packs the macOS release zip
from the Vintage bundle it just validated, verifies the zip and loads the unpacked bundle in a host.

Tests and CI: [testing.md](testing.md).
