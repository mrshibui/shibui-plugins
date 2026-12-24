# Kamer

![The plug-in window](screenshot.png)

*Kamer* is Dutch for room. It puts a dry sound in an old room, with or without an old loudspeaker in between.

Start with a preset, then choose another room or loudspeaker and turn the knobs. Double-click a slider to go back to
its starting value.

- **Room**: front parlour, brick cellar, stairwell, bathhouse, music hall, picture palace, concert hall, village church
  or railway station.
- **Loudspeaker**: valve radio, gramophone horn, cinema horn, station announcer, megaphone, telephone or pocket
  transistor. The loudspeaker stands in the room and is mono; the room around it stays stereo.
- **Distance**: from right beside the sound (0 %) to only the room (100 %).
- **Size** (50 to 150 %): a smaller or larger room, with the same decay time.
- **Decay** (25 to 200 %): how long the room sounds on. The display shows the time in seconds.
- **Damping**: carpets, curtains and people.
- **Pre-delay** (0 to 150 ms): time before the room answers.
- **Character**: resonances of the loudspeaker.
- **Drive**: distortion, also without a loudspeaker.
- **Width**: stereo width of the room.
- **Mix**: balance with the original. **Output**: volume at the end, -24 to +12 dB.

On a send (a bus in Logic, a return track in Live), set Distance and Mix to 100 %.

For a record or a radio with noise, put [Archive Sound](https://github.com/mrshibui/shibui-plugins) before Kamer.

The plug-in has no latency. When the room has died away it is completely silent, so a bounce ends.

## Where the sound comes from

There are no recordings in this plug-in. The rooms and loudspeakers are calculated from estimates for a typical room or
loudspeaker of its kind; none is a copy of a real place or device. All the numbers are in
[Spaces.h](Source/Spaces.h): the measurements of the room, decay times for bass, middle and treble, and the
resonances. The first reflections follow from the measurements (image sources), the rest comes from a network of 16
delays.

## In Logic Pro

Click an **Audio FX** slot and choose Audio Units > Shibui > Kamer.

## In Ableton Live

Drag Kamer from **Plug-Ins > VST3 > Shibui** to an audio track, or put it after an instrument.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Archive Sound is not released yet.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
