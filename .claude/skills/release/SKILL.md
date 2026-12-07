---
name: release
description: Version bump, the release run that packs the per-platform zips and creates a draft release, publishing, and (later) code signing and installers. Use for any packaging or distribution task.
---

# Release

Signing secrets live in CI secrets or the user's keychain. Never ask for them in chat and never
write them to files. Ask the user to configure them, under "What I need from you".
Publishing a release is outward-facing: **confirm with the user before tagging or uploading.**

## How a release is made today (no signing, no installers; owner decision 2026-11-19)

Contract: `docs/architecture.md` section 10. One release holds both plugins (from 0.10.0; 0.9.0 was
Vintage only): **six zips**, one per plugin and platform, and `SHA256SUMS.txt` (seven assets). A zip
is `Exitium-Vintage-Synth-<v>-<macOS|Windows|Linux>.zip` or `Exitium-B-Side-<v>-<...>.zip` and holds
one plugin: a plain `.vst3` bundle, `LICENSE.txt`, `THIRD-PARTY.txt`, `SOURCE.txt`, `INSTALL.txt`.
Both plugins are a public beta (each `INSTALL.txt` and the release notes say so, in words that name no release). A plugin's identity (class
IDs, bundle identifier) is frozen once released: `resources/release/IDENTITY.txt` (Vintage, frozen
since 0.9.0) and `IDENTITY-BSIDE.txt` (frozen since 0.10.0) are what the packer holds
every bundle against, and the packer refuses a zip that carries the other plugin's identifiers.

1. **Version and notes:** `project(VERSION x.y.z)` in `CMakeLists.txt`, the version string in
   `scripts/dev-host.sh`, and a section `## [x.y.z]` in `CHANGELOG.md` (its text becomes the
   release notes). Merge through a pull request; the local gate must pass.
2. **Release run** (the orchestrator, with the owner's go-ahead):
   `gh workflow run build.yml --ref main -f targets=all -f release=true`. It builds and tests
   all five targets for both plugins (a release run validates exactly what a normal run does),
   packs the six zips (`scripts/package-release.sh pack --product vintage|bside ...`), verifies each,
   unpacks both zips of macOS, Windows x64 and Linux x86_64 on clean runners and loads each plugin
   (`host_smoke --profile vintage|bside`), and creates a **draft** release `vx.y.z` with the six zips
   and `SHA256SUMS.txt`. The text of the draft is `resources/release/RELEASE-NOTES-HEADER.md` and the
   `CHANGELOG.md` section. It refuses to run if the tag or a published release exists, or if the
   repository is not public.
3. **Check the draft:** download the zips, `shasum -a 256 -c SHA256SUMS.txt`,
   `scripts/package-release.sh verify --license LICENSE <zip>` for each (the product is read from the
   zip's top-level folder).
4. **Owner:** installs both plugins from the zips following only their `INSTALL.txt`, then publishes the draft
   (publishing creates the tag). A defect that needs a code change: delete the draft, fix, run
   step 2 again.
5. **After publishing:** update `README.md` (the version in the first paragraph), `docs/installing.md`, `docs/roadmap.md`, `SECURITY.md`
   (supported versions), the changelog header and `docs/status.md`.

The texts of the zips are templates in `resources/release/` (`@PRODUCT@`, `@BUNDLE@`, `@SLUG@` and the
other placeholders, one set for both plugins; the public-beta paragraph of both plugins is `BETA-NOTE.txt`, the uninstall sentence names the plugin's own folder of saved sounds (`@SOUNDS@`) and
B-Side's third-party remark is a marked block in `THIRD-PARTY.txt`). The local gate (`scripts/preflight.sh`,
step `mac`) packs both bundles and runs the verifier's self-test for each, so the packer is exercised on
every full gate.

## Later: signing and installers

Steps 3 and 4 below apply only once the owner has signing identities.

1. **Version:** bump `project(VERSION x.y.z)` in `CMakeLists.txt` and update `CHANGELOG.md`.
2. **Full validation:** run the `validate-plugin` skill on all targets; a dispatched CI run with
   `targets=all` must be green.
3. **macOS:**
   ```bash
   codesign --force --options runtime --timestamp \
     --sign "Developer ID Application: <TEAM>" "<bundle>.vst3"
   productbuild ... --sign "Developer ID Installer: <TEAM>" VintageSynth.pkg
   xcrun notarytool submit VintageSynth.pkg --keychain-profile "<profile>" --wait
   xcrun stapler staple VintageSynth.pkg
   spctl -a -vvv -t install VintageSynth.pkg
   ```
   Install path: `/Library/Audio/Plug-Ins/VST3/`.
4. **Windows:** sign each `.vst3` DLL (x64 and ARM64) and the installer with Authenticode
   (Azure Trusted Signing or an EV certificate), using a timestamp server. Install to
   `C:\Program Files\Common Files\VST3\`.
5. **Smoke test:** do a clean install on a fresh machine or VM for each platform. Load the plugin in
   at least one host per architecture, and reload a session saved with the previous release.
6. **AGPLv3 compliance:** the release notes link to the exact source tag. Include `LICENSE` in
   both installers.
   **Font licence (SIL OFL 1.1):** the editor embeds the Inter typeface; ship its licence text
   `resources/fonts/inter/OFL.txt` with every binary (in the plugin bundle's resources and/or the
   installer, next to `LICENSE`). The OFL requires the licence to accompany the font.
7. **Tag and publish:** only after the user confirms.
