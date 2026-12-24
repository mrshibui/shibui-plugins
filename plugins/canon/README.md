# Canon

![The plug-in window](screenshot.png)

Play one melody and hear it come back later, higher, lower or upside down, in up to three extra voices, as in a round or
a canon. Canon makes no sound: it sends MIDI notes to your instruments. It follows the tempo of your DAW.

- **Voice 1** is the melody as you play it. Switch it off to hear only the other voices.
- **Later:** how long after you a voice comes in, from 0 to 32 beats. A beat is a quarter note, so one bar of 4/4 is
  4 beats.
- **Higher or lower:** in steps of the scale, so every voice stays in your key. In C major, +4 makes a G of a C, and a B
  of an E. Choose the scale *Chromatic* to shift in semitones. Notes outside the scale keep their distance to it.
- **Mirror:** turns the melody upside down. Where you go up, this voice goes down as many steps. *Mirror around* is the
  note that stays in its place.
- **Velocity:** softer or louder than you play.
- **PRESETS** set the voices, from a simple round to a mirror canon in four voices. Your key and scale stay as they are.

The display shows what sounded on the left and what is still to come on the right.

Good to know:

- When you stop the DAW or jump to another place, the voices that are still to come are dropped. At the edge of a loop
  they carry on.
- When two voices play the same key of one instrument, the key is struck again, and it sounds until the last voice lets go.
- The voices end later than your melody. Make your bounce long enough for the last one.

## In Logic Pro

Load an instrument on the track first. Logic does not run MIDI FX on a track without one.

**One instrument:** click the **MIDI FX** slot of a software instrument track and choose Audio Units > Shibui > Canon.

**An instrument per voice** (Logic Pro 11.1 or later):

1. In Canon choose **CHANNELS: One per voice**. Voice 1 now sends on MIDI channel 1, voice 2 on channel 2, and so on.
   Pitch bend and controllers such as the modulation wheel come along with each voice.
2. Make a software instrument track for each voice. In the Track inspector choose the track with Canon under
   **Internal MIDI In > Instrument Input**, and set **MIDI In Channel** to the number of the voice.
3. Turn on **I** (input monitoring) on those tracks to hear them, and mute the track with Canon.

Don't use **Record MIDI to Track Here** below Canon: the regions on that track then skip Canon.

**Bounce with an instrument per voice:** in a normal bounce Logic plays the voices on the other tracks 140 to 185 ms late.
There are two ways around it:

- Choose **Mode: Realtime** in the Bounce window.
- Or record the voices first: record-enable their tracks and record. Then turn off both **R** and **I** on those tracks,
  or you hear every note twice.

With one instrument, on the track with Canon itself, every bounce is on time.

Apple explains this under
[Route MIDI internally](https://support.apple.com/guide/logicpro/route-midi-internally-software-instrument-lgcp1efa7c4d/mac).

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound:

1. Put Canon on the MIDI track with your melody.
2. Make a second MIDI track with your instrument. Under **MIDI From** choose the first track, and in the box below it
   **Canon**. Set Monitor to **In**.

**An instrument per voice:** Live merges all MIDI channels of a plug-in into one. So use a copy of Canon per voice:

1. Set up your voices in the first Canon, then duplicate its track with the melody in it, once for every extra voice.
2. Choose **PLAYS: Voice 1** in the first copy, **PLAYS: Voice 2** in the second, and so on.
3. Give every copy its own instrument track, as above.

The copies are separate: change the melody or the settings in one, and you have to do the same in the others.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
