# Articulation

![The plug-in window](screenshot.png)

Just play, and the plug-in chooses the articulation: legato, long, short or pizzicato. It sends the keyswitch for it just
ahead of each note. It is set up for Spitfire's BBC Symphony Orchestra, and works with any instrument that has keyswitches.

| You play | Strings | Woodwinds | Brass | Discover |
| --- | --- | --- | --- | --- |
| **Overlapping**: a single line in which each note begins before the last one ends | Legato | Legato | Legato | off |
| **Held**: chords, and notes over a chord | Long | Long | Long | Long |
| **Short**: up to 150 ms | Staccato | Tenuto | off | off |
| **Very short**: up to 80 ms | Spiccato | Staccatissimo | Staccatissimo | Spiccato |
| **Short & soft**: with a velocity under 50 | Pizzicato | off | off | Pizzicato |

All of this can be changed. Click an articulation to choose another one, or *Off*: the plug-in then takes what comes
closest. The notes of a chord always get the same articulation.

| Control | What it does |
| --- | --- |
| Strings / Woodwinds / Brass / Discover | Sets the keyswitches. *Discover* is the free edition of BBC Symphony Orchestra; for its woodwinds and brass, set *Short & soft* to Off |
| Short up to, Very short up to | Longest short and very short note. The display shows how long your last note was |
| Soft under velocity | Short notes under this velocity are *Short & soft*. In a row of short notes it takes a clear difference to change |
| First keyswitch | C-2 (MIDI note 0) in BBC Symphony Orchestra, unless you dragged the keyswitches to another place |
| Timing | *Look ahead* or *Live*, see below |
| Held note on its own | *Legato*: so that the next note can join it. *Long*: better for separate notes |

**Choose yourself:** hold a keyswitch, on your keyboard or as a note in the region, and all notes get that articulation
until you let go. That is how you get a tremolo in the middle of a phrase.

## Look ahead or live

You can only hear that a note is short when it ends. With **Look ahead** the plug-in waits for that, so everything is
late by *Short up to* plus 5 ms: 155 ms to begin with. Set the **track delay** of the instrument track to the value in
the display to cancel that out. Use this for playback.

With **Live** the notes are 2 ms late, too little to feel. The plug-in then expects each note to be as long as the one
before it, so the first note after a change can be wrong. Record with Live, and switch to Look ahead to play it back.

## In Logic Pro

1. Load BBC Symphony Orchestra, or another instrument, on a software instrument track. Logic does not run MIDI FX on a
   track without an instrument.
2. Click the **MIDI FX** slot: Audio Units > Shibui > Articulation.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound.

1. Make a MIDI track with Articulation, and put your notes on it.
2. Make a MIDI track with your orchestra. Under **MIDI From** choose the first track, and in the box below it
   **Articulation**. Set Monitor to **In**.

## Where the keyswitches come from

Spitfire's manuals list the articulations of
[Professional](https://www.spitfireaudio.com/cdn/shop/files/BBCSOPro_Manual_v4_96703953-4d7b-4d52-bdc8-a7b176ed342c.pdf)
and [Core](https://www.spitfireaudio.com/cdn/shop/files/BBCSOCore_Manual_v4_b0bf6f10-c2df-4799-bef6-d0a73ef95d24.pdf), but
not their keys. [Spitfire's help page for Discover](https://support.spitfireaudio.com/en/articles/11815966-keyswitching-in-bbc-symphony-orchestra-discover)
says that the keyswitches begin at C-2, and Simon Lehmann's
[articulation sets for Logic](https://github.com/simonlehmann/logic-pro-articulation-sets-for-bbc-symphony-orchestra)
have the same order from MIDI note 0. A few instruments have other lists: the cimbasso has no legato, for example, so
there everything is one key lower. The red keys in the BBC Symphony Orchestra window show what yours has.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. The keyswitches come from the documentation below and
are not tested with BBC Symphony Orchestra itself.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
