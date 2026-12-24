# Bandrecorder

![The plug-in window](screenshot.png)

*Bandrecorder* is Dutch for tape recorder. It gives a whole track the warmth of tape: soft saturation, a fuller bass, a
softer top and a very light pitch movement. It is subtle by design. For an old record or radio, use
[Archive Sound](https://github.com/mrshibui/shibui-plugins) instead.

Start with a preset, then turn the knobs. Double-click a slider to go back to its starting value.

- **Tape speed**: 7.5, 15 or 30 inches per second. Slower is darker and warmer, and its treble saturates sooner. Faster
  is cleaner and more open.
- **Drive**: how loud the sound goes onto the tape. The meter shows the level; at 0 the distortion is about 1 %. The
  loudness of the track stays about the same, so you can judge the sound itself.
- **Valve**: even harmonics of the valves in the machine, for a rounder tone.
- **Warmth** (0 to 200 %): the bass bump and treble loss of the tape speed. At 0 % the tone stays flat.
- **Hiss**: off in most presets. It fades 2 seconds after the last sound, so that a bounce ends.
- **Wow** (up to 0.5 %) and **Flutter** (up to 0.3 %): slow and fast pitch movement. The value is the largest deviation.
- **Mix**: balance with the original. With wow or flutter on, a mix below 100 % sounds like a chorus.
- **Output**: volume at the end, -24 to +12 dB.

The pitch movement follows the position in your project. Tracks with the same tape speed, wow and flutter move together,
as on one multitrack machine, and every bounce moves in the same way. For separate machines, give each track another
setting.

The plug-in delays the sound by about 4 ms, which wow and flutter need. Logic and Live compensate for this. After the
last sound the output becomes completely silent.

The numbers for each tape speed are estimates for a well-kept studio machine, not measurements of a real one. They are
at the top of [TapeMachine.h](Source/TapeMachine.h).

## In Logic Pro

Click an **Audio FX** slot and choose Audio Units > Shibui > Bandrecorder.

## In Ableton Live

Drag Bandrecorder from **Plug-Ins > VST3 > Shibui** to an audio track, or put it after an instrument.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Archive Sound is not released yet.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
