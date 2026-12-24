# Adem

![The plug-in window](screenshot.png)

A long note from a sample library stays exactly as loud as it began, and no real player does that. Adem (Dutch for
*breath*) draws the dynamics for you: long notes swell and die away, and short notes share one longer line. It moves
CC 1 (dynamics) and CC 11 (expression), the controllers that Spitfire's BBC Symphony Orchestra listens to, and works
with any instrument that uses them.

Choose a shape to start from. The buttons only set the controls. The values are starting points, so trust your ears.

| Shape | What you hear |
| --- | --- |
| Swell | Grows to the middle and dies away |
| Crescendo | Grows, and stays loud until the note ends |
| Diminuendo | Starts loud and dies away, on every note |
| Waves | Like Swell, but a long note keeps swelling |

| Control | What it does |
| --- | --- |
| Length | How long one swell takes, in beats of the song |
| Peak | Where the top is. 0% starts loud, 100% only grows |
| Velocity | How much lower the top is for a softly played note |
| Fade | How long it takes to fall back after the last note |
| CC 1 low, high | Dynamics at the ends and at the top of a swell |
| CC 11 low, high | The same for expression |
| Keyswitches below | Notes under this key never start a swell. Set it just above your highest keyswitch |
| Every note | *On*: each note starts a new swell. *Off*: short notes share one |
| Repeat | *On*: a note longer than the swell swells again. *Off*: it stays soft |
| CC 1, CC 11 | Which controllers are sent |
| Dirigent | Follows the arc of the Dirigent plug-in with this letter. *Off*: plays by itself |
| Arc | How much that arc does here. 0% is nothing |

## Good to know

- **Set Length to your long notes.** A plug-in can't know how long a note will last when it starts. With whole notes in
  4/4, 4 beats fits. A note that ends earlier fades from where it is.
- A new note starts a new swell when the last one is almost done, or after a rest of more than a quarter of a beat.
  Nothing jumps: a swell always starts from where the controllers are.
- **Your own movements win.** Move the modulation wheel during a phrase, or draw CC 1 in the track, and Adem leaves
  CC 1 alone until the next phrase. The window then says BY TRACK. A value from before the first note is only a start.
- Every MIDI channel breathes on its own.
- Notes pass unchanged and nothing is delayed, so no track delay is needed.
- Short articulations such as spiccato usually follow velocity. Adem is meant for the long ones.

## Together with Dirigent

[Dirigent](https://github.com/mrshibui/shibui-plugins) holds one arc of tension for the whole song. Where it is low,
swells stay near your low values. At a climax they reach the top and start from higher. Everything stays between your
low and high. The window shows *live* when Dirigent is there, and *saved* when it goes on with the last arc it saw.

## Together with Divisi and Orchestral Humanizer

Use this order: **Divisi, Adem, Orchestral Humanizer**. Every section then breathes with its own notes, and *CC 1 Swell*
in the Humanizer makes each swell a little different.

## In Logic Pro

Click the **MIDI FX** slot of a software instrument track and choose Audio Units > Shibui > Adem. Load an instrument on
the track as well, because Logic does not run MIDI FX on a track without one. Several plug-ins play from top to bottom.

## In Ableton Live

VST3 has no MIDI effect type, so in Live the plug-in is an instrument without sound that passes MIDI on:

1. Put Adem on the MIDI track with your notes.
2. Make a second MIDI track with your orchestral instrument. Under **MIDI From** choose the first track, and in the box
   below it **Adem**. Set Monitor to **In**.

Use a recent version of Live 11 or 12. Older versions did not pass on controllers from VST3 plug-ins.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. Not tested with BBC Symphony Orchestra itself.
Orchestral Humanizer is not released yet.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
