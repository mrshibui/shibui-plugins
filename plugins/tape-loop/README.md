# Tape Loop

![The plug-in window](screenshot.png)

A long tape loop. What you play goes round and comes back, and with every pass the tape gets duller, less steady and
more damaged, until nothing is left.

Start with a preset, then turn the knobs. Double-click a slider to go back to its starting value. The display shows the
tape running past the head; the bars are the sound that is on it.

- **Tempo / Seconds**: a loop of 1 beat to 16 bars in the tempo of your project, or of 0.2 to 60 seconds. A loop in
  bars that would be longer than 60 seconds is halved until it fits.
- **Record**: switch it off to keep new sound off the tape and play along with the loop.
- **Loop**: the length of the tape.
- **Repeats** (1 to 60): how many times a sound comes round before it has dropped by 60 dB. Wear makes it go sooner.
- **Ends after** (5 to 300 seconds): the tape falls silent this long after the last sound that came in, with a fade-out.
  With few repeats it ends sooner. A loop always comes round at least once.
- **Mix**: 0 % is only the input, 50 % gives input and tape both at full level, 100 % is only the tape (for a send or bus).
- **Output**: volume at the end, -24 to +12 dB.

The right-hand column is the wear. It is added again on every pass:

- **Dulling**: loss of treble, and a little of the lowest bass.
- **Dropouts**: bare spots on the tape. They stay in the same place, so they get deeper. Every copy of the plug-in has
  its own spots, which are saved in your project.
- **Wobble**: unsteady speed.
- **Hiss**: tape noise. It starts with the first sound, not before.
- **Drive**: distortion of a tape that is recorded too loud.

With all five at zero, every repeat is an exact copy, only softer.

**Erase tape** wipes the loop. Stopping your DAW does the same, with a fade-out of 2 seconds, so that a new start does
not begin with old sound. An instrument that rings on after Stop does not start the tape again. You can play along while
the DAW stands still: the tape records again once the input has been quiet for a second, and its hiss then stops at
**Ends after**. The plug-in adds no latency.

## In Logic Pro

Click an **Audio FX** slot and choose Audio Units > Shibui > Tape Loop.

A bounce with the tail included lasts until the tape is silent. Lower **Ends after** for a shorter one.

## In Ableton Live

Drag Tape Loop from **Plug-Ins > VST3 > Shibui** to an audio track, or put it after an instrument. On a return track,
set **Mix** to 100 %.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
