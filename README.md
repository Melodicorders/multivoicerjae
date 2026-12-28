# multivoicerjae
by Minjae Lee and Ivan Tang

attempting to create the best open-source multivoicer on the internet


[The multivoicer feature on Tim Henson's signature plug-in](https://www.youtube.com/watch?v=XdOYL8ClK7I) is pretty cool. 
There's no shortage of online attempts to replicate this from amateur hobbyists to other companies releasing plug-ins with comparable features. 
[Jacob Collier's harmonizer](https://www.youtube.com/shorts/tQd7N55E5nE) is an electric part of his [live performances](https://www.youtube.com/watch?v=yxsfV3vGweQ) and does something comparable for the human voice. 
There exist [plugins which focus on the multi-voicer functionality](https://www.waves.com/plugins/waves-harmony#tab-tech-specs|tab-sys-req), while [others have it as part of a diverse suite of vocal tools](https://izotope.com/products/vocalsynth?srsltid=AY6E963egL6ksnCQPsZAKajr-YcQt2g-gnycdCqeLtQwVXnK8Z7D_PZ4&tab=features).
To our knowledge, there isn't an open-source equivalent that replicates some of the dandiest features of these diverse plugins. We hope to fill this gap. 
The author suffers from excessive academic writing syndrome, where everything is a nail for the ``background-lit gap-contribution framework" hammer, but cannot think of a more concise way to frame the justification of this project. 

## changelog

* \[0.0.1 - 261227\] implemented pitch correction, the actual multivoicer, follow amount, dynamic panning, variable note slide speed, tone control, pad w/ minimum feature panel. due to state-saving, pads are recorded on a separate MIDI track. 

## to-do / ideas / suggestions
the following classifications are really stupid and arbitrary but it makes sense to me
### musical
* \[WIP\] full feature pad panel, a la Collier
* multiple modes for pitch correction
* dynamic harmonization (e.g., add a third/sixth to my voice in addition to the MIDI notes I play) with savable presets
* alt modes: beatbox mode - automatic sidechaining, stable volume for humming, automatic arpeggiation, chord tone-specific effects
* detune button to offset all notes
* alternate tunings, with potentially selective pitch correction (e.g., Raag Shuddha Kalyan)
* various forms of procedural accompaniment (e.g., octave runs up for the highest note of a big chord that follows a prolonged dominant)
### technical
* bug tracker
* ensuring all DAWs are supported
* Mac / Linux support
* support for diverse MIDI controller features
* user-defined and packaged presets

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
