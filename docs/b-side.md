# Exitium B-Side: features

A polyphonic chip synth, modelled on a classic 3-voice sound chip from early-1980s home computers.
It is its own plugin and shares the common engine code with Exitium Vintage Synth. Released since
0.10.0 (2026-12-04) as a public beta. Pictures of every editor page: [screenshots.md](screenshots.md).
The factory programs: [bside-factory-sounds.md](bside-factory-sounds.md).

![The Oscillators page of Exitium B-Side](images/bside-oscillators.png)

## The instrument

- **Two parts:** Lower and Upper, each with 16 chip voices, played as Whole, Dual or Split.
- **Per voice:** three oscillators (triangle, saw, pulse, noise and their combined waveforms) with
  sync and ring modulation, each with its own loudness envelope, and the chip's filter.
- **Two chip models,** Model A and Model B, with variations. Model A costs about twice the CPU of
  Model B.
- **A table per sound:** steps that change waveform, pitch, pulse width, envelope and filter while
  a note plays. It is written as text on the Table page, which shows mistakes as you type.
- **Shared with Vintage Synth:** the arpeggiator and 16-step sequencer, chorus, delay and reverb,
  programs and banks, MIDI Program Change.
- **64 factory programs** (`presets/bside/factory`).

## The editor

Seven pages:

| Page | What it holds |
|---|---|
| Oscillators | Wave, tuning and loudness envelope of each of the three oscillators |
| Filter + Chip | The filter curve, what goes through the filter, the chip model |
| Table | Step speed, what the table plays, and the table text with its mistakes |
| Play | Keys and how each part is played |
| Arp + Seq | Arpeggiator and step sequencer |
| Effects | Chorus, delay and reverb |
| Browser | Programs, tones and banks |

Good to know:

- A control whose value the sound's table writes shows a small "set by table" badge beside its
  label and a line under it with the table's value, for a note at middle C played at full
  velocity. A cutoff that the table only sweeps says "the table moves it from here".
- The cutoff is shown in Hz for the chosen chip model. A host may show the old Hz until it redraws
  after you change the model or variation. On Model A a higher number can give a lower Hz.
