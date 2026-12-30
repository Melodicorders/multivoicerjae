# multivoicerjae
by Minjae Lee and Ivan Tang,

who are attempting to create the best open-source multivoicer on the internet


[The multivoicer feature on Tim Henson's signature plug-in](https://www.youtube.com/watch?v=XdOYL8ClK7I) is pretty cool. 
There's no shortage of online attempts to replicate this from amateur hobbyists to other companies releasing plug-ins with comparable features. 
[Jacob Collier's harmonizer](https://www.youtube.com/shorts/tQd7N55E5nE) is an electric part of his [live performances](https://www.youtube.com/watch?v=yxsfV3vGweQ) and does something comparable for the human voice. 
There exist [plugins which focus on the multi-voicer functionality](https://www.waves.com/plugins/waves-harmony#tab-tech-specs|tab-sys-req), while [others have it as part of a diverse suite of vocal tools](https://izotope.com/products/vocalsynth?srsltid=AY6E963egL6ksnCQPsZAKajr-YcQt2g-gnycdCqeLtQwVXnK8Z7D_PZ4&tab=features).
To our knowledge, there isn't an open-source equivalent that replicates some of the dandiest features of these diverse plugins with a high attention to musicianship. We hope to fill this gap. 
The author suffers from excessive academic writing syndrome, where everything is a nail for the "background-lit gap-contribution framework" hammer, but cannot think of a more concise way to frame the justification of this project. 

## download

grab the latest zip from [Releases](https://github.com/Melodicorders/multivoicerjae/releases) (no release published yet lol).

## install

copy the `Multivoicer.vst3` folder into `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW.

## build from source

you need [Git](https://git-scm.com/), [CMake](https://cmake.org/) 3.15 or later, and a C++17 compiler (on Windows: Visual Studio with "Desktop development with C++"). the first configure downloads [DPF](https://github.com/DISTRHO/DPF), so you need to be online.

```sh
git clone https://github.com/Melodicorders/multivoicerjae.git
cd multivoicerjae
cmake -B build
cmake --build build --config Release
```

the plugin lands in `build/bin/Multivoicer.vst3`.

- **Windows:** 0.0.2 is a candidate: its CMake build has not been confirmed on Windows yet, and it has not been tested in Waveform on Windows
- **Mac:** compiles on Apple Silicon, not yet tested in a DAW. copy to `~/Library/Audio/Plug-Ins/VST3/`
- **Linux:** _TODO: untested; needs OpenGL and X11 development packages_

### specs n stuff
this was developed for [Waveform Free by Tracktion](https://www.tracktion.com/products/waveform-free), but should work for any Windows PC capable of running VST3. 

system: 

| | Minimum | Recommended |
|---|---|---|
| **OS** | Windows 64-bit | Windows 11 |
| **Host** | VST3, with audio and MIDI into the same plugin | Tracktion Waveform |
| **Processor** | 4 cores, about 2018 or later | Faster single core |
| **Memory** | 8 GB | 16 GB |
| **Graphics** | Integrated, OpenGL 2 | - |
| **Screen** | 1920×1080 | Larger |
| **Audio interface** | ASIO, 48 kHz, 128 samples | ASIO, 48 kHz, 64 samples |
| **Keyboard** | Any MIDI keyboard | 88 keys |
| **Monitoring** | Closed headphones | - |

on a keyboard with fewer than 88 keys, you can set different command keys

plugin performance stuff:

Windows:

- **Format:** VST3, 64-bit, about 2 MB on disk
- **Memory:** about 26 MB per instance, plus the window
- **Window:** 1320×800, shrinks to 60%
- **Input:** one voice at a time, 75 to 900 Hz

Mac: 

WIP

Linux: 

WIP

for reference, on the Windows version of this plugin running on one 2.1 GHz server core, in 64-sample blocks, we noted the following performance:

| Use | 44.1 kHz | 96 kHz |
|---|---|---|
| 4 notes, no effects | 2% | 4% |
| 4 notes, 4 Auto voices, all effects | 4% | 9% |
| 4 notes in Choir, pad, all effects | 6% | 14% |
| 12 notes in Choir, pad, 6 Auto voices, all effects | 19% | 42% |

## features
we hope to make an awesome plug-in that WE as musicians would want to use (and transparently, we have been using it already). 
the main secondary focus of this software is live performance though: we want curious and confident musicians to be able to use this without needing crazy amounts of tech setup. we thus prioritized intuitiveness and seamlessness for the UI/UX.

* MIDI harmony: your voice sings every key you hold, with 1 to 3 voices per key. Chord changes re-attack or slide with variable timing, and you can limit how far a slide goes
* Auto harmony: up to six voices at an interval from you, in the scale (which you can set!) or in semitones. Each has its own pan, level, copies and delay. speaking of which:
* Voicings: 16 are built in, and you can save your own for every project
* Vowel pad: one press catches the vowel and chord you're singing and holds them while you play over it. 
* Pitch correction: speed, amount, vibrato and stickiness, tuned to one of 14 scales or to the keys you hold. Pitch correction currently supports justly tuned thirds in triads in root position lock to pure thirds and fifths above a fixed root, and correction follows them.
* Effects: a full strip on the microphone and one each for MIDI, Auto and Pad, plus one shared room.
* Dynamic panning in stereo space: voices spread wider as they rise, in three shapes, one of them a balanced choir.
* Song memory: knobs turned and pads caught while recording play back and export as you performed them.
* Hands-on control: the three lowest piano keys (yes, the keys, even after transposition) catch, let go and transpose.

## changelog

see [CHANGELOG.md](CHANGELOG.md)

## to-do / ideas / suggestions
the following classifications are really stupid and arbitrary but it makes sense to me
### musical
* support for negative slope for pan space (i.e., max pan gets narrower as pitch grows)
* auto mix, where each chord is intelligently mixed with 
* alt modes: beatbox mode - automatic sidechaining, stable volume for humming, automatic arpeggiation, chord tone-specific effects
* detune button to offset all notes
* alternate tunings, with potentially selective pitch correction (e.g., Raag Shuddha Kalyan)
* various forms of procedural accompaniment (e.g., octave runs up for the highest note of a big chord that follows a prolonged dominant)
### technical
* bug tracker / suggestion box
* auto harmonies not consistently showing up when replaying
* ensuring all DAWs are supported
* Mac / Linux support
* support for diverse MIDI controller features
* user-defined and packaged presets
* manual / how-to??

below is boilerplate so read at your own peril. tl;dr don't profit off of this!

## Permission

This project is free software under the GNU General Public License, version 3 or later. You may use, study, modify, share, and sell it. If you distribute it, modified or not, you must do so under the GPL, provide the corresponding source, and keep the copyright and license notices. Private use and private modification carry no such obligation. It comes with no warranty.

## Contributing

Contributions are welcome through issues and pull requests. Unless you state otherwise, anything you submit for inclusion is licensed under the same terms as the project. Submit only work you have the right to license.

## Third-Party Material

Dependencies and bundled third-party files remain under their own licenses.

## License

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.

SPDX-License-Identifier: GPL-3.0-or-later

The full text is in [LICENSE](LICENSE).

## AI Assistance

Portions of this code were written with Claude (Anthropic) and reviewed by
the maintainers, who take responsibility for it.
