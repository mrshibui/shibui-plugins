# Kringloop

![The plug-in window](screenshot.png)

A step sequencer with four rings that turn at different speeds, for polyrhythms and polymeters. It is the plug-in
version of [kringloop.shibui.nl](https://kringloop.shibui.nl). Kringloop makes no sound: it sends MIDI notes to your
instruments. It follows the tempo, the position and the start and stop of your DAW, and your patterns are saved in the
project.

- **Rings:** 1 to 16 steps each. *Polymeter*: every step is a sixteenth, so rings of different lengths drift apart and
  meet again. *Polyrhythm*: one turn is one 4/4 bar, whatever the number of steps.
- **Steps:** choose a tool and click or drag on the rings: on/off, velocity, chance, ratchet (1 to 4 repeats), turns
  (`1:4` plays on the first of every four turns) and pitch in a scale.
- **Per ring:** number of steps, Euclidean hits, rotation, swing, timing, MIDI channel, note and scale, mute, solo, and
  DICE and MUTATE for new ideas. Changing steps, hits or rotation puts the hits back on their Euclidean places.
- **Scenes A to H:** eight patterns. During playback a scene starts on the next bar. *Scene* is also a parameter, so you
  can automate it. Right-click a scene to copy or clear it.
- **Song:** plays the scenes in a fixed order from bar 1 of the project. `A2 B8 C` is two bars A, eight bars B and four
  bars C.
- **OPEN and SAVE** use the same files as the web version.
- **DRAG MIDI:** drag the button to a track to place the scene there as MIDI, one part per ring on tracks below or next
  to each other. If Logic asks to import tempo information, choose **No**.

Chance is a throw of the dice per place in the song. If you start at the same place, you hear the same notes, so a bounce
sounds like playback. Every pass through a loop is a new throw. Kringloop counts in bars of four beats, also when the
project has another time signature.

## In Logic Pro

Load an instrument on the track first. Logic does not run MIDI FX on a track without one, so Kringloop stays silent and
its counter does not move.

**One instrument, such as a drum kit:** click the **MIDI FX** slot of a software instrument track and choose
Audio Units > Shibui > Kringloop. Give each ring its own note.

**An instrument per ring** (Logic Pro 11.1 or later): each ring sends on its own channel, 1 to 4 to begin with.

1. Put Kringloop on a software instrument track. Click the thin empty MIDI FX strip just below Kringloop and choose
   **Record MIDI to Track Here**. Use an instrument such as ES2 on this track. With Klopfgeist the track does not show up
   in step 2.
2. Make a software instrument track for each ring. In the Track inspector choose the first track under
   **Internal MIDI In > MIDI to Track**.
3. Set **MIDI In Channel** of each track to the channel of its ring.
4. Turn on input monitoring (**I**) on each of these tracks. Otherwise only the selected track plays.
5. Mute the first track, because its own instrument plays all rings. The other tracks keep playing.

**Bounce with Mode: Realtime** when each ring has its own instrument. In Logic 12 an offline bounce, which *Automatic* also
gave in our test, places the notes on the receiving tracks 140 to 185 ms late. A realtime bounce is right to within 2 ms.
Or place the rings on their tracks with DRAG MIDI, mute Kringloop and bounce as you like. An instrument on the same track
as Kringloop is on time in both modes.

Turn off **Include Audio Tail** for an offline bounce. Otherwise Kringloop plays on for about a minute after the end.

Apple explains this under
[Route MIDI internally](https://support.apple.com/guide/logicpro/route-midi-internally-software-instrument-lgcp1efa7c4d/mac).

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound:

1. Put Kringloop on a MIDI track.
2. Make a second MIDI track with your instrument. Under **MIDI From** choose the first track, and in the box below it
   **Kringloop**. Set Monitor to **In**.

**An instrument per ring:** Live merges all MIDI channels of a plug-in into one. So use a copy of Kringloop per ring:

1. In the first Kringloop choose **LINK: A**.
2. Put Kringloop on a second MIDI track, choose **LINK: A** there too, and **PLAYS: Ring 2**. It takes over the pattern.
   Set the first copy to **Ring 1**. Do the same for rings 3 and 4.
3. Give every copy its own instrument track, as above.

Linked copies share one pattern: a change in one window changes them all. Linking replaces the pattern of the copy that
joins. Copies can only link within one program.

## If nothing plays

The text next to the name in the window says what your DAW does with the plug-in:

- `bar 1.1`: it is playing.
- `DAW is stopped, press play`: the plug-in works, but the DAW is not playing.
- `switched off`: the plug-in is bypassed. Logic shows the next line instead.
- `not called by the DAW`: the DAW does not run the plug-in at the moment. In Logic that is normal a few seconds after you stop,
  on a track that is not selected. If it stays like this during playback in Logic, put an instrument on the track and check that the plug-in is on. If both are right, save the project, close it and open it again.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
