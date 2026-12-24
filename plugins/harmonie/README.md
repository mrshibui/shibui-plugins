# Harmonie

![The plug-in window](screenshot.png)

Play a melody, and Harmonie (Dutch for *harmony*) puts a fitting chord under every note, in the key you choose. It looks
at the chord before, so the chords lead somewhere: the voices move little, the dominant goes home, and parallel fifths
are avoided. Made to work with [Divisi](https://github.com/mrshibui/shibui-plugins), which deals the chord to the
sections of an orchestra, but any instrument that plays chords will do.

**Set KEY and SCALE first.** The plug-in can't guess them. Then choose a style. The buttons only set the controls.

| Style | What you get |
| --- | --- |
| Chorale | Four voices with a new chord on every note |
| Cinematic | Wide ninth chords that change with the bar, while the melody moves above them |
| Jazz | Close seventh chords that follow the melody |
| Organum | Bare parallel fifths and octaves, as in the Middle Ages |

| Control | What it does |
| --- | --- |
| New chord | *Every note*, or at most one in every beat, two beats or bar. The first note of a bar then decides its chord. Only a note from outside the scale does not wait |
| Chords | *Fifths*, *Triads*, *Sevenths* or *Ninths* |
| Spacing | How far the notes are apart: *Close*, *Open* or *Wide* |
| Under C, D, E... | The chord for that note of the scale. *Auto* chooses by what came before |
| Voices | How many notes sound together, the melody included |
| Motion | Low: keeps the chord as long as it fits. High: another chord on every note |
| Chord velocity | How loud the chord is, compared with the melody |
| Lowest note | The chord never goes below this note. Under a low melody there are fewer voices |
| Overlap | When you play legato, the old notes sound this long into the new chord |
| Keyswitches below | Notes under this key pass without a chord |
| Hold | *On*: a note that is also in the next chord goes on. *Off*: every note is struck again |
| One line | *On*: a new melody note ends the one before. *Off*: your notes keep their length |
| Borrow | *On*: a melody note from outside the key gets a chord from outside the key, such as D major for F sharp in C. *Off*: the chord before it goes on |
| Melody | *Off*: sends only the chord, for example when a soloist plays the melody |

## Good to know

- Nothing is delayed, so no track delay is needed.
- Play one note at a time. Of notes struck together, the highest is the melody and the others just pass.
- *Minor* has a major chord on five, as most music in minor does. *Natural minor* does not.
- **The song changes key?** Automate *Key* and *Scale*, and put the change just before the first note of the new key.
- **You want another chord somewhere?** Choose it yourself under that note, or automate it for one bar.
- The chords depend on what came before. Start playback halfway, and the first chords can differ from those in the
  whole song. What you hear from the beginning is what you get when you bounce from the beginning.
- C3 is middle C, as in Logic Pro and Ableton Live.

## Together with Divisi, Adem and Orchestral Humanizer

Use this order: **Harmonie, Divisi, Adem, Orchestral Humanizer**. Four voices suit the five sections of Divisi: the
melody goes to the first violins, the chord to the second violins, violas and celli, and the basses double the lowest
note.

- One copy of Divisi per section? Then every track needs its own Harmonie with the same settings and the same melody.
  Copies that hear the same notes from the same place in the song choose the same chords.
- Keep *Overlap* below the *Chord window* of Divisi (20 and 30 ms to begin with). The sections then play legato, and
  every section still gets one note.

## In Logic Pro

Click the **MIDI FX** slot of a software instrument track and choose Audio Units > Shibui > Harmonie. Load an instrument
on the track as well, because Logic does not run MIDI FX on a track without one. Several plug-ins play from top to
bottom.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound that passes MIDI on:

1. Put Harmonie on the MIDI track with your melody.
2. Make a second MIDI track with your instrument. Under **MIDI From** choose the first track, and in the box below it
   **Harmonie**. Set Monitor to **In**.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Orchestral Humanizer is not released yet.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
