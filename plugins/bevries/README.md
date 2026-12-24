# Bevries

![The plug-in window](screenshot.png)

Holds a moment of your sound as an endless cloud, for drones, pads under a melody and transitions. *Bevries* is Dutch
for *freeze*. The cloud is not a loop: it has no seam and no repeat.

Start with a preset, play something and press **Freeze**. Double-click a slider to go back to its starting value. The
display shows the partials that are held, low on the left and high on the right.

- **Freeze**: holds the sound you just heard, about the last third of a second. So in an automation lane, put it a
  little after the start of a chord, not on it. In silence it waits for the next sound. Switch it off and on again for
  a new moment.
- **Follow attacks**: while Freeze is on, every new note or chord takes over from the last one.
- **Mute input**: your input is silent as long as the cloud is held, so that time seems to stand still.
- **Moment** (0 to 2 seconds): how much of the sound before the button the cloud roams through.
- **Movement**: 0 % is completely still, 100 % a restless mist.
- **Width**: spreads the cloud between left and right, also when your sound is mono.
- **Octave up**: adds the same cloud one octave higher.
- **Low cut** (20 to 1000 Hz) and **High cut** (500 Hz to 20 kHz): for the cloud only, at 12 dB per octave.
- **Fade in** (0.05 to 20 seconds): also the time it takes to change over to a new moment.
- **Fade out** (0.05 to 30 seconds): after you switch Freeze off.
- **Ends after** (5 to 600 seconds): the cloud is silent this long after the last sound that came in, so that a bounce
  also ends. As long as sound comes in, it goes on. Set it longer than the drone you want to record.
- **Mix**: 0 % is only the input, 50 % gives input and cloud both at full level, 100 % is only the cloud.
- **Output**: volume at the end, -24 to +12 dB.

When you stop your DAW, the cloud fades out in 2 seconds. If you start again with Freeze still on, it takes the first new
sound. The plug-in adds no latency.

## In Logic Pro

Click an **Audio FX** slot and choose Audio Units > Shibui > Bevries.

A bounce with the tail included can last until **Ends after** has passed. Lower it, or automate Freeze, for a shorter one.

## In Ableton Live

Drag Bevries from **Plug-Ins > VST3 > Shibui** to an audio track, or put it after an instrument. On a return track, set
**Mix** to 100 %.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
