# Changelog

## [0.0.2 - 261229] candidate

0.0.2 adds automatic harmony voices, effects for every group of voices, and a memory that plays back every knob as you turned it. It is a candidate: it becomes 0.0.2 once it passes the stress test in Waveform.

### Opening a 0.0.1 project

Settings and saved pads load. Check these:

- **Panning** opens in the new Standard shape. For the old one, choose Custom with From = your old “Pan starts at”, Floor 0 and Slope = Width / 3.
- **Tone** is now the low-pass under Effects, MIDI, where an old setting appears. Pad tone is dropped.
- **Detune** is gone for MIDI and pad, so old values are ignored.
- **Automation** of the level knobs, Scale and “Pan starts at” must be redrawn, because their ranges changed.

### Added

#### Song memory

- **Every knob plays back as you turned it.** What you turn while recording is saved in the project at its moment, a knob you ride included. It plays from anywhere and exports the same. In 0.0.1 the whole song used each knob’s final position.
- **Three rules** decide where a turn counts. While recording, it holds until the next part recorded earlier. While a recorded part plays, it changes the stretch between that knob’s two nearest changes. While stopped, it waits for Play or Record.
- **In the window,** knobs follow the song, a white dot marks each one that changes, and a line counts the changes and can clear them.
- **Waveform’s own automation wins** over the memory for the setting it moves.

#### Auto, a new group of voices

- Up to six voices at an interval from you, as far as two octaves up or down. They count in the scale, or in semitones in Chromatic.
- For each voice: pan, level, 1 to 3 copies, a delay of 0 to 400 ms, and a lamp that silences it.
- An interval wheel opens beside a voice when you rest the mouse on its interval.
- 16 built-in voicings, plus your own, saved for every project.
- Quantize holds each voice on the exact note of its interval. Spread and Delay range scale all six at once.
- Auto sings with your keys and over a caught pad, but never inside it.

#### Effects

- **Microphone strip,** ahead of everything: gate, compressor, de-esser, drive, high-pass, low-pass, low boost and high boost.
- **One strip each for MIDI, Auto and Pad:** formant, drive, both filters, both boosts and chorus.
- **Three drive models:** Tape, Tube and Clip.
- **One shared room** with a send for You, MIDI, Auto and Pad, a decay of 0.3 to 6 s and a tone control. Exports include its tail.

#### Tune

- Amount, Vibrato and Stickiness join Speed.
- 14 scales instead of 3, one of them your own.
- A key wheel, ordered by fifths or by semitones.
- Tuning to the keys you hold, instead of the scale.
- A4 from 400 to 480 Hz, for every voice.

#### Playing

- **Slide limit:** 1 or 2 semitones, one step of the scale, 5, 12, or none. A voice with farther to go starts that close and slides the rest.
- **Learn** teaches the plugin your lowest key, for keyboards that transpose by themselves.
- **Pan shapes:** Standard, Custom and Choir. Choir gives every key three voices and stays balanced.

### Changed

- **Window:** three columns, read from what comes in to what goes out. Lit arrows show the way of the sound. It is now 1320 × 800, up from 1080 × 560.
- **Levels:** four faders with meters, for You, MIDI, Auto and Pad. A fader is silent at −40 dB, where it used to be −60.
- **Values:** click any value to type a number.
- **Command keys:** Catch, Let go and Transpose are drawn as the left end of a piano, without note names.
- **Pads** also keep the chorus and room they were caught with.
- **Names:** Harmony is now MIDI, Copies per key is Voices per key, and Catch length is Loop. The pad’s fade in and fade out are Attack and Release.
- **Presets:** Dark choir is now Dark slide, and Choir replaces Detuned stack.

### Removed

- Detune, for MIDI and pad. It is kept for later.
- Pad tone. The pad’s own low-pass does its work.

### Fixed

- **Tuning:** voices made from a steady note were up to 33 cents out of tune. They are now within 0.05.
- **Pads that were lost:** a pad caught before its chord, or let go within about 0.3 s, was never saved.
- **Pads that came early:** one caught before you sang played back at the click instead of at your voice.

### Known limits

- **Time in seconds:** saved settings, and pads caught with a click, stay at their time in seconds. Moving clips or changing the tempo does not move them.
- **Flat automation:** a Waveform curve that stays on a setting’s current value goes unnoticed until it moves.
- **Load:** at 96 kHz, 12 notes in Choir with a pad and all effects use most of a 64-sample buffer.
- **Untested:** Waveform itself on Windows. Tests ran under Wine and in Waveform’s open-source engine on Linux. The file is not signed.

## [0.0.1 - 261227]

implemented pitch correction, the actual multivoicer, follow amount, dynamic panning, variable note slide speed, tone control, pad w/ minimum feature panel. due to state-saving, pads are recorded on a separate MIDI track.
