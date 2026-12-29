# Roadmap

What is planned next and where the project stands today: [status.md](status.md) and
[`TODO.md`](../TODO.md). This page lists the milestones so far.

## Exitium Vintage Synth

| Milestone | Scope | Status |
|---|---|---|
| M0 | Project skeleton, CI, build for all targets | Done |
| M1 | Single-part voice engine | Done |
| M2 | Polyphony: 16 voices, Poly/Unison/Solo, portamento, voice stealing, velocity, bend range | Done |
| M3 | Bi-timbral: Upper part, Whole/Dual/Split | Done |
| M4 | Arpeggiator and 16-step sequencer | Done |
| M5 | Chorus, delay and reverb | Done |
| M6 | Presets, patch banks, 64 factory programs, golden-render regression tests | Done |
| M7 | Custom UI | Done (M7a–M7f); final category colours and a top-bar redesign deferred |
| M8 | Hardening and the first release (0.9.0, a public beta: unsigned zips, no installers; signing and installers later) | Done: 0.9.0 published on 2026-11-20; 0.10.0 on 2026-12-04; 0.10.1 (bug fixes and the new saving) on 2026-12-29 |

## Exitium B-Side

| B-Side step | Scope | Status |
|---|---|---|
| S1 | Plugin shell, patch tables, trace formats, tables in presets | Done |
| S2a | Chip digital core, exact against the reference per cycle | Done |
| S2b | Own combined-waveform tables (fitted, never copied); band-limited waveform rendering | Done |
| S2c | Patch program engine | Done |
| S2 rest | Render cost step, parameters | Done; Model A costs about twice Model B and has its own CPU gate since S4; alias follow-up step done (narrow pulses, exact sync ratios) |
| S3 | Filter and output path | Done |
| S4 | Polyphony, wiring into the plugin, factory programs | Done (S4a the part, S4b the factory programs and their level rule) |
| First release | Product name in both editors, the bank of 64, the editor, packaging, release 0.10.0 | Done: published on 2026-12-04 |

Next for B-Side: S5 (its contract comes first).
