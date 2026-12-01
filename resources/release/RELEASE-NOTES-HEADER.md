**Two plugins, one zip per plugin and platform.** `Exitium-Vintage-Synth-<version>-<platform>.zip` holds Exitium Vintage Synth, and `Exitium-B-Side-<version>-<platform>.zip` holds Exitium B-Side (a chip synth). Take the zip for your platform (macOS, Windows or Linux) of the plugin you want; you do not need both plugins. `SHA256SUMS.txt` lists the checksum of every zip.

**Exitium B-Side is a beta in this, its first release.** Its parameters and its saved state can still change before 1.0.0, so a session saved now may not load unchanged in a later version. Exitium Vintage Synth is a public beta as well: its parameter IDs and state format also freeze only at 1.0.0.

**No installers, no developer signature.** These builds are not signed with a developer certificate and not notarised (the macOS bundles carry only a local ad-hoc signature). Unpack the zip for your platform and follow its `INSTALL.txt`; it explains the one-time step that this needs on macOS and Windows.

**Experimental:** the Windows ARM64 and Linux ARM64 parts of the Windows and Linux bundles are not performance-tuned. Windows ARM64 is built, unit-tested and load-tested, but not run through pluginval or the VST3 validator. Linux ARM64 is built, unit-tested and run through the VST3 validator, but not through pluginval. macOS (universal), Windows x64 and Linux x86_64 are the fully checked builds.

The complete source for each zip is named in its `SOURCE.txt`.

