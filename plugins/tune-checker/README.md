# Tune Checker

![The plug-in window](screenshot.png)

Analogue synths drift while they warm up. Tune Checker listens to the synth on its audio track and shows how far each
note is off. It can also play eight notes on the synth and measure all eight voices at once, because in a synth such as
the **Behringer PRO-800** every voice can drift on its own.

## While you play

Put the plug-in on the audio track of the synth, first in the row, and turn on input monitoring. The sound passes
through unchanged.

Play single notes. After about half a second the note is judged: green is within the **limit**, red is further off. You
choose the limit yourself; it starts at 5 cents (a hundredth of a semitone is one cent). The window keeps the last eight
notes and the one that was furthest off. **Pitch of the A** is for when you do not tune to 440 Hz.

Chords, vibrato and glides are not judged. A bent note is, if you hold it still.

## Check voices

1. Choose a plain sound on the synth that holds as long as the key is down: one oscillator, no vibrato, no Unison, no
   arpeggiator and no tuning per note.
2. Choose the MIDI port **to the synth** and its channel. The plug-in talks to the port itself, because an audio effect
   cannot send MIDI in Logic.
3. Press **Check voices** and do not play for about six seconds.

You hear one note, and then eight different notes together. Eight held notes need eight voices, so every voice is
measured once, whatever the order in which the synth uses them.

- **Voices differ from the rest:** press TUNE on the synth. On the PRO-800 a short press calibrates everything, a long
  press is a faster round for changes in temperature.
- **The voices agree, but the synth is high or low:** turn MASTER TUNE.
- **Fewer than eight voices heard:** the sound dies away, Unison or the arpeggiator is on, or a voice is switched off or
  broken.

The columns are in the order of the notes, from low to high. They are **not** the voice numbers of the synth: the next
check may show the same voice in another column. For tuning that makes no difference, as TUNE does all voices.

The check only sends notes. It does not change the sound or the memory of the synth.

## Limits

- The check needs a synth with at least eight voices. With more than eight, it measures eight of them.
- Only the pitch of the oscillators is measured, not the tuning of the filter. The measured notes sound around C4 to A#4
  (523 to 932 Hz); a voice can be right there and still be off in another octave.
- With two oscillators that are slightly apart you see the middle of the two.
- A voice that is more than about 45 cents away from the others is shown as silent.
- The plug-in cannot press TUNE for you: no MIDI message for that is documented.

## Status

Tested with a simulated synth. **Not tested yet with a real PRO-800, in Logic Pro or in Ableton Live.**

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

`Source/Pitch.h` measures pitch, without JUCE. `tests/FakeSynth.h` is a synth with eight voices that are each a little
off; it can hand out its voices in the two ways of the open [GliGli firmware](https://github.com/gligli/p600fw) for the
Prophet-600. How the PRO-800 does it is not documented.

Behringer is a trademark of its owner, who has nothing to do with this plug-in.
