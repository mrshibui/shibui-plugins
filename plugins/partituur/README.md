# Partituur

![The plug-in window](screenshot.png)

Writes along while your song plays, and saves it as sheet music. The file is MusicXML, which MuseScore, Dorico, Sibelius
and Finale can open. Partituur knows the five parts of [Divisi](../divisi), so the chords you play become a score with a
staff for each section. The MIDI itself goes through unchanged.

1. Choose **STRINGS**, **WOODWINDS**, **BRASS**, **ORCHESTRA** or **PIANO**, or pick an instrument for each part.
2. Start your song, or play along with it. The display shows what is written.
3. Click **SAVE SCORE**. The name of the file becomes the title.

| Control | What it does |
| --- | --- |
| Instrument, CH | A part, and the MIDI channel it listens to. The number next to it counts its notes |
| Key | *AUTO* finds the key signature from the notes, or choose one |
| Shortest note | An eighth, sixteenth or thirty-second |
| Triplets | Finds triplets by itself |
| Rests | *FEW*: short gaps between notes are not written. *EXACT*: every gap is a rest |
| Dynamics | Writes *pp* to *ff* from how hard you play |
| Ignore below | Notes under this key are keyswitches and stay out of the score |
| Link | Copies with the same letter write one score together |
| This copy writes | All channels, each to its own part, or one part |
| Listen | *OFF* leaves the score as it is |
| Clear | Removes all notes. Click twice |

## Good to know

- It only writes while your song runs, because it needs the bars and the tempo of Logic or Live. Use the click, or play
  on the grid.
- Playing a passage again replaces it, from the start of the passage to where you stop. If you only listen back and
  nothing comes in, the score stays.
- The score starts at the first bar with a note and has the bar numbers of your song. Notes before the first bar of the
  song are left out.
- The chord window of Divisi makes notes 30 ms late. Partituur finds such a fixed delay and takes it out.
- Put Partituur straight after Divisi, before plug-ins that change timing or loudness, such as the Orchestral Humanizer.
- The score is saved with your project. Clarinets, horns and other transposing instruments are written the usual way.
- What it does not do: slurs, pedal marks, drum notation, grace notes, and more than two voices on a staff. Three or
  more independent lines become chords with ties.

## In Logic Pro

Load an instrument on the track. Logic does not run MIDI FX on a track without one.

**One track with Divisi on ALL SECTIONS:** put Partituur in the MIDI FX slot below Divisi. Every section has its own
channel, so *This copy writes* stays on ALL CHANNELS.

**A track for each section:** put Partituur below Divisi on every track. Choose **LINK A** in every copy, and set *This
copy writes* to the section of that track. Save the score from any of them.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound. Live also merges all MIDI channels
into one. With one copy, all sections would end up in the first part. So use a copy for each section:

1. Set up Divisi with a track for each section, as its README explains.
2. Make a MIDI track with Partituur for each section. Under **MIDI From** choose the track with its Divisi, and in the box
   below it **Divisi**. Set Monitor to **In**.
3. Choose **LINK A** in every copy, and set *This copy writes* to its section.
4. Play the song and save the score from any of the copies.

For a single instrument, such as a piano, one copy is enough.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
