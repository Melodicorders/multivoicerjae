# Changelog

* \[0.0.1 - 261229\] first version tracked in this repo. it covers two rounds of development from before the code was committed here.
  * implemented pitch correction, the actual multivoicer, follow amount, dynamic panning, variable note slide speed, tone control, pad w/ minimum feature panel. due to state-saving, pads are recorded on a separate MIDI track.
  * implemented various new pitch correction settings including A4 != 440 and root position triad justly tuned thirds, automatic harmonizer to set intervals with presets, vocal chain effects (pre and post multivoicing, separate panels per mode) of \{drive, basic passes and boost, chorus\}, reverb. major UI changes, including scale visualization permitting circle-of-fifths or semitonal mode for viewing. massively overhauled dynamic panning system, internal retuning model, pad panel features, settings for sliding. more work on better models of state saving for replaying and exporting.
