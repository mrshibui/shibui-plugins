# Pro-800 Randomizer

![The plug-in window](screenshot.png)

Finds new sounds for the **Behringer PRO-800** while your Logic or Live project plays, and keeps your finds in the
project. This is the plug-in version of [pro800.shibui.nl](https://pro800.shibui.nl): the same random sounds, with the
same rules that keep a sound audible and tame.

## Use

1. At the bottom right, choose the MIDI port **to** the synth and the **channel** the PRO-800 listens to.
2. Start your project and press **New sound**. Again, and again.
3. Something you like? Press **Keep**. It is now in the list of finds. Save your project.

A new sound replaces the one you are editing on the synth. Presets in its memory are never overwritten. To put a find in
the synth itself, save it there as a preset.

| Control | What it does |
| --- | --- |
| New sound | A random sound of the chosen kind: Any, Bass, Lead, Pluck, Pad or FX |
| Vary | Changes this sound: subtle, medium or wild |
| Back, Forward | Through the sounds you heard since the project opened |
| Breed | A child of two of your finds, chosen at random |
| Lock, New (per part) | Lock keeps that part when you press New sound or Vary. New renews only that part |
| Change at | At once, or at the next beat or bar while the project plays |
| Auto | A new sound or a variation every 1, 2, 4, 8 or 16 bars. Back and Forward turn it off, so you can keep a sound that just went by |
| Finds | Click to play. Up to 64 per project. Import and Export use the favorites file of the web version |

All 42 knobs and switches work too. Choose the port **from** the synth, and the window follows what you turn on the
PRO-800 itself.

When you open the project, the plug-in sends the current sound. Is the synth still off? It keeps trying for 15 minutes.
Turn **Send when the project opens** off if you use [Total Recall](../total-recall) for the same synth, or a second copy
of this plug-in: they would replace each other's sound.

## Automation

- **Find** (0 to 64): plays the find with that number, so one track can change sound during the song. A find keeps its
  number when you delete another one. Live records the finds you click. Logic 12 does not: draw the points on the
  automation line of Find yourself, or drag them to the right number.
- **New Sound** and **Vary**: work as buttons, also for a MIDI controller.

A sound takes about 0.15 seconds to send. Notes that are playing at that moment change along.

## Where to put it

The plug-in talks to the MIDI port itself. It does not matter which track it is on, and audio and MIDI pass through
unchanged.

- **Logic Pro:** the **MIDI FX** slot of the track with your External Instrument: Audio Units > Shibui >
  Pro-800 Randomizer. Without an instrument on that track, Logic does not run the plug-in: the buttons work, but
  Auto, automation and Change at do not.
- **Ableton Live:** an audio effect after your External Instrument, or on any other track: Plug-Ins > VST3 > Shibui.

## The synth

- MIDI CC Mode on the PRO-800 has to include RX. For following its knobs it has to include TX as well.
- The plug-in sends the 42 sound parameters that have a documented controller, and turns unison off. The rest stays as
  it is on the synth: LFO shape and range, keyboard tracking, the arpeggiator. The volume is never sent.
- The filter's envelope amount has its zero in the middle: 64 is none, and below that the envelope closes the filter.
- The web version sends "LFO to pulse width" as CC 75 and "LFO to filter" as CC 76. The manual and
  [measurements by others](https://github.com/steinachim/pro800_manager_plugin/blob/main/docs/Pro800CCMessages.md) have
  them the other way round, and a real PRO-800 does too, so the plug-in follows those. Import and Export take this into account: a sound from the
  web version sends the same controllers here, so it sounds the same, but the two switches can have changed places.

## Status

The part that makes and sends the sounds was tested on a real PRO-800 over MIDI: 24 new sounds in a row all arrived and
could be heard, and the preset in its memory stayed the same.

Tested with the same synth in Logic Pro 12 and Ableton Live 12: new sounds, keeping finds and playing them again (the
recordings sound the same), Auto on the bar, automation of Find, and opening a saved project, which sends the sound
again. Recording automation works in Live only, see above. **Not yet tested:** following the knobs of a real PRO-800.

Not in the plug-in, but in the web version: the test sequences, Morph and Drift.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

`Source/Sound.h` is a port of the web version's `core.js`; `tests/WebSounds.h` holds sounds made by the web version, and
the test compares them. The connection to the MIDI port is shared with Total Recall.

Behringer is a trademark of its owner, who has nothing to do with this plug-in.
