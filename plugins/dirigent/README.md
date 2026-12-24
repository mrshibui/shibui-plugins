# Dirigent

![The plug-in window](screenshot.png)

Every section can breathe on its own and the orchestra still sounds like separate tracks. Dirigent (Dutch for
*conductor*) gives them one line to follow. You draw the tension of the whole song: where it is calm, where it builds
and where the climax is. [Adem](../adem) and [Orchestral Humanizer](../orchestral-humanizer) follow that arc on every
track, so the orchestra grows and relaxes together.

Dirigent makes no sound and leaves the audio alone.

## Start

1. Put Dirigent on the **stereo output** (Logic Pro) or the **Main track** (Ableton Live). One is enough.
2. Set **Length** to the number of bars of your song.
3. In Adem and in Orchestral Humanizer, set **Dirigent** to **A** on every track that should follow.
4. Choose a shape and draw. The top right corner counts the plug-ins that follow.

Click in the arc to add a point, drag to move it, double-click to remove it. There is room for 32 points. For a
sudden drop, put two points close together.

| Shape | What the song does |
| --- | --- |
| Arch | Builds to a climax at two thirds and calms down |
| Build | Grows all the way to the end |
| Two peaks | A first climax, a rest, and a larger one |
| Farewell | Starts full and slowly dies away |

| Control | What it does |
| --- | --- |
| Length | Length of the song in bars, from bar 1. The arc stretches along |
| Beats per bar | In quarter notes: 4 for 4/4, 3 for 3/4 and for 6/8. The window warns when the song differs |
| Group | The letter that others follow. Use another letter for a second arc, or for a second open song |
| Conduct | *Off*: everyone plays as without an arc. Handy to compare |

## What the others do with it

| | Where the arc is low | Where it is high |
| --- | --- | --- |
| Adem | Swells stay near the low end of your CC range | Swells reach the top and start from higher |
| Orchestral Humanizer | Notes are softer and move less | Everything as you set it |

**Arc** in those plug-ins sets how much they do with it. At 0% they ignore it. Nobody goes outside the limits that you
set: Adem stays within its CC ranges, and the arc never makes the Humanizer play louder than you wrote.

## Good to know

- The arc belongs to a place in the song, so a bounce sounds like the playback, and you can start anywhere.
- The other plug-ins save the arc with the project. When Dirigent is not loaded they go on with the last one they saw,
  and show *saved* instead of *live*. To let go of the arc for good, set Dirigent to *off* there.
- A new plug-in starts with Dirigent *off*, and then plays exactly as it did before.
- In a song that changes from 3/4 to 4/4, the bar numbers in the window are only right up to the change. The arc itself
  goes on counting quarter notes.
- The plug-ins find each other through a small file in `/tmp/nl.shibui.conductor-<user number>`, because a host can run
  each of them in a process of its own. Nothing leaves your computer.
- Logic keeps a plug-in alive after you close its project. If another program then says that the group is taken, quit
  Logic or choose another group.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Orchestral Humanizer is not released yet, so for now
only Adem follows the arc.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
