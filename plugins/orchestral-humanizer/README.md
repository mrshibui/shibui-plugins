# Orchestral Humanizer

![The plug-in window](screenshot.png)

Notes that sit exactly on the grid make an orchestra sound like a machine. This plug-in lets the whole orchestra slowly
pull ahead and fall back by a few milliseconds, like players who listen to each other. It was made with Spitfire's BBC Symphony Orchestra
in mind, and works with any instrument that takes MIDI.

Choose a section to start from: **Strings**, **Woodwinds**, **Brass** or **Percussion**. The buttons only set the
sliders. They are subtle on purpose: only Drift is on, 4 to 8 ms, and all sections move together. Nothing happens at
random and nothing gets louder or softer. Libraries with real players already vary from note to note, and more on top
soon sounds untidy. For dry or mechanical samples the other sliders are there, all at 0 to begin with.

| Control | What it does |
| --- | --- |
| Timing | How far each note may be early or late, at random |
| Velocity | How much louder or softer each note may be, at random |
| Drift | How far the whole section slowly pulls ahead and falls back |
| Swell | How far velocity slowly rises and falls |
| Breath | Length of one breath in beats, for Drift, Swell and CC 1 Swell |
| CC 1 Swell | The same swell for long notes. Works on tracks that send CC 1 themselves; nothing is made up |
| Keyswitches below | Notes under this key are left alone. Set it just above your highest keyswitch |
| Together | How much of Timing and Velocity all copies share. Higher keeps a full orchestra tighter |
| Take | Another take is another performance. On **free** it is different every time |
| Dirigent | Follows the arc of the Dirigent plug-in with this letter. *Off*: plays by itself |
| Arc | How much softer and stiller it gets where that arc is low. 0% is nothing |

## Set the track delay to -60 ms

A plug-in can't play a note before it arrives. To let notes come early as well as late, everything is delayed by 60 ms
on average, whatever the settings. Set the track delay to **-60 ms** to cancel that out:

- Logic Pro: select the track, then Track inspector > **Delay**. Set the unit to milliseconds.
- Ableton Live: the **Track Delay** of the track with your instrument. On the track with the plug-in it does nothing.

Does the track already have a negative delay for slow samples? Add the two together. Let the music start in bar 2, so
that the first notes have room. Bypass the plug-in while you play in a part, because then you do feel the 60 ms.

## Good to know

- The same place in the song gets the same variation every time, so a bounce sounds like the playback.
- Dirigent is a plug-in with one arc of tension for the whole song. At full tension everything is as you set it. Where
  the arc is low, notes are softer and Timing, Velocity, Drift, Swell and CC 1 Swell do less.
- Tracks with the same Take and Breath rise and fall together. Beyond what Together makes them share, each has players of
  its own. On **free** they share nothing. A duplicated track plays exactly like the
  original; give it another Take.
- Overlapping notes keep overlapping and separate notes stay separate, so legato transitions stay as you wrote them.
- Controllers, program changes and keyswitches are not delayed, so an articulation is ready before its note.

## In Logic Pro

Click the **MIDI FX** slot of a software instrument track and choose Audio Units > Shibui > Orchestral Humanizer.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound that passes MIDI on:

1. Put Orchestral Humanizer on the MIDI track with your notes.
2. Make a second MIDI track with your orchestral instrument. Under **MIDI From** choose the first track, and in the box
   below it **Orchestral Humanizer**. Set Monitor to **In**.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
