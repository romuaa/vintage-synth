# Downloading and installing

Both plugins are VST3 instruments. Download the zip for your plugin and platform from the
[releases page](https://github.com/romuaa/vintage-synth/releases) (0.10.1, a public beta). You do not need both plugins.

| OS | Architectures | Format |
|---|---|---|
| macOS 11+ | Universal (Apple silicon + Intel) | VST3 |
| Windows 10/11 | x64 and ARM64 in one bundle | VST3 |
| Linux | x86_64 and ARM64 in one bundle (glibc 2.35 or newer) | VST3 |

## What a release holds

- One zip per plugin and platform: `Exitium-Vintage-Synth-<version>-<platform>.zip` and
  `Exitium-B-Side-<version>-<platform>.zip`, plus `SHA256SUMS.txt`. Release 0.9.0 holds Exitium
  Vintage Synth only.
- You unpack the zip and copy the plugin into your VST3 folder. There are no installers and no
  code signing yet.
- Each zip carries an `INSTALL.txt` for its platform (folders, the unsigned-plugin warning,
  uninstall), the licence, a `SOURCE.txt` that names the exact commit, and `THIRD-PARTY.txt`.

## Good to know

- Until v1.0 the parameter set and the saved-state format may still change.
- The Windows ARM64 and Linux ARM64 parts of the merged bundles are experimental: built and
  unit-tested, but not run through pluginval and not tuned.
- On Linux the plugin needs glibc 2.35 or newer, libfontconfig and libfreetype.
- Releases 0.10.0 and 0.10.1 were tried by hand on macOS; 0.9.0 in Cubase and Reaper on macOS, Windows 11 and
  Linux.

How the zips are made and checked: [architecture.md](architecture.md) section 10 and
`scripts/package-release.sh` (`pack`, `verify`, `sums`, `selftest`). A release is the `build`
workflow started by hand with `-f targets=all -f release=true`; it ends in a draft GitHub release
that the owner publishes.
