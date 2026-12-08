# Third-party components

Third-party components: [JUCE](https://juce.com) (AGPLv3), Catch2 (BSL-1.0, tests only), the
Steinberg VST3 SDK as bundled with JUCE (MIT), and the Inter typeface embedded in the editor, which
keeps its own licence (SIL Open Font License 1.1; `resources/fonts/inter/OFL.txt`, source and
checksums in `resources/fonts/inter/SOURCE.txt`). CI uses pluginval (GPLv3), the VST3 SDK validator (MIT),
Trivy (Apache-2.0), ccache and sccache as separate tools; none of them is linked into or shipped
with the plugin.

The full licence texts ship in every release zip as `THIRD-PARTY.txt`
(`resources/release/`).
