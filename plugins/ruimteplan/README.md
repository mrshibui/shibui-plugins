# Ruimteplan

![The plug-in window](screenshot.png)

*Ruimteplan* is Dutch for a floor plan. It gives every section of the orchestra its own place on the stage: left or
right, near or far, narrow or wide, all in the same hall.

1. Put Ruimteplan on the track of each section, after the instrument.
2. Choose the **Section**. It takes its seat.
3. Choose the **Sound**: *Dry*, or *Recorded on its seat* (see below).
4. Drag sections on the stage. Scroll for the width; double-click to go back to the seat.

All copies in one program see each other. In any window you can move every section, choose another **Seating** for the
whole orchestra, or change the hall. Every copy saves its own settings with the project. Turn **Link sections** off for a
track that should stay out of this. Copies only see each other when the host runs them in the same process.

- **Position, Depth, Width:** metres on the stage. Further back is softer, duller, narrower and has more hall. Twice as
  far is 6 dB less direct sound against the hall.
- **Players:** makes one voice, such as a mono synth, sound like several. Disappears in mono, so nothing gets hollow.
- **Hall, Hall level, Decay:** the hall is the same for all linked sections. The first reflections follow from the place of
  each section, the rest is shared by everybody.
- **Air:** how much distance dulls the sound. 100 % is natural.
- **Output:** volume at the end, -24 to +12 dB.

**Seatings:** *Modern* has all violins on the left and the cellos on the right. *Antiphonal* has the first and second
violins opposite each other, with the cellos and basses on the left.

The plug-in has no latency and does not delay sections that sit further back, so the orchestra stays in time. When the
hall has died away it is completely silent, so a bounce ends.

## BBC Symphony Orchestra and other libraries that already have a place

BBC Symphony Orchestra was recorded with every section on its seat in the studio of the orchestra. The place, the
distance and the hall are in the recording. A second place on top of that sounds twice as far and pulls the hall askew.

Choose **Recorded on its seat** for such a library. The plug-in then only applies the difference:

- On its own seat the sound passes unchanged, sample for sample. No extra hall either.
- If you move the section, the sound turns along to the new place. The recorded hall stays on both sides.
- Further back adds distance and some hall. Further forward makes it louder and brighter, but the hall in the recording
  stays: it cannot be taken away.

This also lets you put the second violins opposite the first: choose *Antiphonal*.

The dashed line starts at the seat where the plug-in thinks the recording was made. The strings follow
[Spitfire's description](https://www.spitfireaudio.com/cdn/shop/files/BBCSOPro_Manual_v4_96703953-4d7b-4d52-bdc8-a7b176ed342c.pdf);
the metres and the seats of the other sections are estimates. If a section sounds from somewhere else, drag it to where
you hear it and click **Seat is here**. Then move it.

Leave the pan control of the library in the middle. In BBC Symphony Orchestra Professional you can also use only the
*Close Wide* microphones, which are spread over the whole width and have little hall. Choose *Dry* for those.

## Where the sound comes from

There are no recordings in this plug-in. The halls are calculated from estimates for a typical hall of its kind; none is a
copy of a real place. All seats and measurements are in [Stage.h](Source/Stage.h).

## In Logic Pro

Click an **Audio FX** slot after the instrument and choose Audio Units > Shibui > Ruimteplan. On a mono track choose
Mono > Stereo.

## In Ableton Live

Drag Ruimteplan from **Plug-Ins > VST3 > Shibui** to the track, after the instrument.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Not tested with BBC Symphony Orchestra itself.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
