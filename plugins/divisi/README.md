# Divisi

![The plug-in window](screenshot.png)

Play a chord, and every section of the orchestra gets its own note: the top note goes to the first violins, the next one
to the second violins, and so on down to the basses. Without this, every section plays the whole chord and the orchestra
sounds far too thick. It was made with Spitfire's BBC Symphony Orchestra in mind, but has not been tested with it
yet. It works with any instrument that takes MIDI.

Choose **Strings**, **Woodwinds** or **Brass** to set five sections with their ranges. The ranges are the usual ones for
these instruments; drag the ends of a bar to match your own library.

| Control | What it does |
| --- | --- |
| PART / 8VB / OFF | *PART*: the section gets notes of its own. *8VB*: it doubles the lowest note an octave down, or at the same pitch when that is too low or would be a keyswitch. *OFF*: it does not play |
| CH | MIDI channel of the section |
| Range bar | The section only gets notes inside its range. The lights are the notes it plays now |
| Chord window | Notes this close together are one chord. Everything is delayed by this time |
| Keyswitches below | Notes under this key go to all sections at once, to switch articulations |
| Too few notes | *DOUBLE*: sections play together, so everybody has a note. *REST*: some sections are silent |
| Notes per section | Most notes that one section plays at a time |
| Link copies | Copies with the same letter share all settings, except *This copy plays* |
| This copy plays | All sections, each on its own channel, or only one |

## How it divides

- Voices never cross: a section higher in the list never plays below one that is lower in the list. The basses (8VB)
  follow the lowest note.
- A section only plays several notes when the other sections are busy or can't reach them.
- A note that sounds stays where it is, also when you let go of other keys. So you can play a melody over a held chord,
  and overlapping notes in the melody stay in one section, for legato.
- Sections that play a note together can part when you add a note.
- A note that no section can play is left out. The display tells you.

## Set the track delay

The plug-in has to wait for the whole chord before it can divide it, so everything is late by the chord window, 30 ms to
begin with. A **track delay** of -30 ms cancels that out:

- *Logic, a copy per section*: on every track that has Divisi.
- *Logic, one copy*: on the tracks of the sections, after you have recorded their parts.
- *Ableton Live*: on the track with the chords. On the instrument tracks it does nothing.

Are your chords exactly on the grid? Then set the chord window to 0: there is no delay, and nothing to correct.

## In Logic Pro

Load an instrument on every track that has Divisi. Logic does not run MIDI FX on a track without one.

**A copy per section:**

1. Make a software instrument track for each section, and click its **MIDI FX** slot: Audio Units > Shibui > Divisi.
2. Choose **LINK A** in every copy, and set *This copy plays* to the section of that track.
3. Put the same chords on every track, or select all the tracks and record-enable them to play them together.

**One copy** (Logic Pro 11.1 or later): the chords are on one track, and each section sends on its own channel.

1. Put Divisi on the software instrument track with the chords. Leave *This copy plays* at *All sections*.
2. Make a software instrument track for each section. In the Track inspector choose the track with the chords under
   **Internal MIDI In > Instrument Input**, and set **MIDI In Channel** to the channel of the section.
3. Turn on **I** (input monitoring) on the tracks of the sections to hear them, and turn the volume of the first track
   down.
4. Record-enable the tracks of the sections and record their parts before you bounce. In a bounce without recorded parts
   the sections are late, and not evenly.

Don't use **Record MIDI to Track Here** below Divisi on the track with the chords: the regions on that track then skip
Divisi.

Apple explains this under
[Route MIDI internally](https://support.apple.com/guide/logicpro/route-midi-internally-software-instrument-lgcp1efa7c4d/mac).

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound. Live also merges all MIDI channels
of a plug-in into one, so use a copy for each section:

1. Make a MIDI track with your chords.
2. Make a MIDI track with Divisi for each section. Under **MIDI From** choose the track with the chords, and set Monitor
   to **In**. Choose **LINK A** in every copy, and set *This copy plays* to its section.
3. Make a MIDI track with your instrument for each section. Under **MIDI From** choose the track with its Divisi, and in
   the box below it **Divisi**. Set Monitor to **In**.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
