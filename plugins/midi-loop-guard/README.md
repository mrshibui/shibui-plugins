# MIDI Loop Guard

![The plug-in window](screenshot.png)

Some synths send incoming MIDI straight back out. If your DAW listens to that synth, every note arrives twice, a few
milliseconds apart. MIDI Loop Guard lets the first one through and blocks the copy.

- **Window** (1 to 50 ms, default 10): a note that repeats on the same channel within this time is blocked.
- **Note Off** (on by default): blocks doubled Note Offs too. A note that still sounds always gets its Note Off, so
  notes do not hang.
- **CC, same value** (off by default): blocks a controller that repeats its last value. Data entry, RPN and NRPN are
  left alone.

Pitch bend, aftertouch, program changes and SysEx are not filtered.

Do you play fast repeated notes or flams on one key? Keep the window short. Not sure which synth causes the loop? The
[MIDI Loop Checker](https://loop-checker.shibui.nl) finds it.

## In Logic Pro

Click the **MIDI FX** slot of a software instrument track and choose Audio Units > Shibui > MIDI Loop Guard.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound that passes MIDI on:

1. Put MIDI Loop Guard on a MIDI track and choose your keyboard under **MIDI From**. Set Monitor to **In**.
2. Make a second MIDI track with your instrument. Under **MIDI From** choose the first track, and in the box below it
   **MIDI Loop Guard**. Set Monitor to **In**.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
