# Exitium Vintage Synth: features

A bi-timbral, analog-style polyphonic synthesizer: two oscillators per voice, subtractive, in the
style of the classic 80s flagship polys, with our own naming and design. Pictures of every editor
page: [screenshots.md](screenshots.md). The factory programs: [factory-sounds.md](factory-sounds.md).

![The Sound page of Exitium Vintage Synth: two oscillators, the filter curve and the signal path](images/sound.png)

- **Two parts:** Lower and Upper, each a complete 16-voice synth. Whole (one sound), Dual (both
  layered, up to 32 voices) or Split (bass below, lead above, movable split point), with balance,
  pan per part and stereo output.

- **16 voices** with Poly, Unison (2–16 voices with detune) and Solo modes, click-free voice stealing,
  sustain pedal, portamento (always or legato), velocity to level and filter, bend range up to an
  octave, mod wheel vibrato. 32 voices use about 5 % of one CPU core at 48 kHz.

- **Two VCOs:** sine, triangle, saw, square, pulse and noise on both. VCO-1 range 32'–1', VCO-2 16'–2'.
  Hard sync (VCO-1 to VCO-2) and exponential cross-mod at audio rate. VCO-2 Lo Freq mode turns it into a
  second, sync-capable LFO. PWM from LFO, ENV-1 or manual. Pitch modulation from LFO and ENV-1.
- **Filters:** non-resonant high-pass, then a 4-pole resonant low-pass (−24 or −12 dB/oct) that
  self-oscillates. Cutoff modulation from ENV-1 or ENV-2, LFO, and keyboard follow.
- **VCA** with level and four-step LFO tremolo depth.
- **Two ADSR envelopes** with analog-style curves and keyboard-follow for times. ENV-1 can be inverted.
- **LFO:** sine, triangle, saw, square, random (sample and hold) and noise, with delayed fade-in.
- **Vintage amount:** 0 is exactly clean; turning it up adds per-voice tuning offsets, slow pitch drift,
  and filter and envelope tolerances. Deterministic, so renders repeat exactly.
- **Sound quality:** anti-aliased oscillators (measured aliasing ≤ −113 dB up to a 5 kHz fundamental),
  2× oversampling in real time and 4× when rendering offline. Latency (5 to 8 samples) is reported to the host.
- **Output:** 6 dB of fixed headroom and a soft limiter (on by default, ceiling −12 … 0 dB, no added
  latency, never above the current (smoothed) ceiling) so that heavy chords and effect settings do
  not clip.

- **Arpeggiator and 16-step sequencer** in time with the host: patterns up, down, up + down, random
  and as played over 1 to 4 octaves; steps with pitch, velocity, rest and tie; rate from 1/4 to 1/32
  with triplets, gate, swing and hold; on the Lower part, the Upper part or both.
- **Effects:** chorus (two modes), delay with ping-pong, and reverb, shared by both parts.
- **Programs and banks:** 64 factory programs in a browser with categories and search; your own
  programs, bank files to load and save, and loading only the sound of one part ("tone") into
  Lower or Upper. MIDI Program Change selects programs.
- **Editor:** one page per purpose (Sound, Envelopes, LFO, Play with a playable keyboard, Arp + Seq,
  Effects, Browser), pictures drawn from the real envelope, LFO, filter and arpeggiator code, help
  text for every control, live host automation, 75 to 200 % size. See
  [docs/screenshots.md](screenshots.md).
