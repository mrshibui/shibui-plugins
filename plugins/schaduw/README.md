# Schaduw

![The plug-in window](screenshot.png)

Lays a second instrument softly under your melody: a flute that plays along with the high notes of the violins, a horn an
octave lower, or a double bass under the bass line. *Schaduw* is Dutch for shadow. It makes no sound itself: it sends MIDI
notes to the second instrument.

Put Schaduw on the track of the **second** instrument and give that track the same melody. Only the shadow comes out.

| Control | What it does |
| --- | --- |
| Shadow | Switches the shadow on and off. Automate it to let the second instrument join in one part of your piece |
| Follows | *Highest note* or *Lowest note* of what you play, as a single legato voice, or *Every note* |
| Plays | *Shadow only*, or *Melody and shadow* when one track sends to both instruments |
| Shadow channel | MIDI channel of the shadow |
| From, To | The notes that get a shadow, as you play them |
| Margin | How many semitones the melody may go outside that range before the shadow stops. The shadow never starts there |
| From velocity | The shadow only joins in when you play at least this loud |
| Skip fast notes | No new shadow this soon after the last one, so in a fast run it plays only some of the notes |
| Pitch | Higher or lower than you play, in semitones |
| Later | How long after you the shadow comes in |
| Velocity | How hard the shadow plays, compared to you |
| Dynamics | How far it follows CC 1, CC 2 and CC 11, which set the loudness of long notes in most orchestral libraries |
| PRESETS | Set everything except *Plays*, *Shadow channel* and the switch |

Good to know:

- With *Highest note* or *Lowest note*, Schaduw uses the time under *Later* to hear the whole chord. Do you play your chords
  loosely? Then make *Later* 30 ms.
- In a legato melody going down, the shadow of a new note starts when you let go of the note before it.
- *Dynamics* only changes controllers that are on the track. Without CC 1 or CC 11, long notes in many libraries are as loud
  as the second instrument itself is set.
- The pedal, pitch bend and other controllers come along. Volume (CC 7), pan (CC 10) and program changes do not: those
  belong to the second instrument. With *Shadow only*, notes without a shadow are dropped, and so are keyswitches.

## In Logic Pro

Load the second instrument first. Logic does not run MIDI FX on a track without an instrument.

1. Make a software instrument track for the second instrument. Click its **MIDI FX** slot: Audio Units > Shibui > Schaduw.
2. Shift-Option-drag the region with your melody to that track. This makes an alias, which follows every change in the
   original. Apple explains this under
   [Create MIDI aliases](https://support.apple.com/en-lb/guide/logicpro/lgcpf7c0cea3/10.7/mac/11.0).

To play both live, select both tracks and record-enable them.

**One copy for both** (Logic Pro 11.1 or later): put Schaduw on the melody track, choose **PLAYS: Melody and shadow** and
**SHADOW CHANNEL: Channel 2**. Then route its MIDI to a track for each instrument, with **MIDI In Channel** 1 and 2, as Apple
explains under
[Route MIDI internally](https://support.apple.com/guide/logicpro/route-midi-internally-software-instrument-lgcp1efa7c4d/mac).

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound, on a track of its own:

1. Make a MIDI track with Schaduw. Under **MIDI From** choose the track with your melody. Set Monitor to **In**.
2. Make a MIDI track with the second instrument. Under **MIDI From** choose the track with Schaduw, and in the box below it
   **Schaduw**. Set Monitor to **In**.

Leave **PLAYS** on *Shadow only*: Live merges all MIDI channels of a plug-in into one.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
