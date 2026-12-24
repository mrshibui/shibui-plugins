# Total Recall

![The plug-in window](screenshot.png)

A software synth comes back exactly as you left it when you open a project. A hardware synth does not. Total Recall
keeps the sound of your **Roland JV-1080** or **Behringer PRO-800** inside the Logic or Live project, and sends it back
to the synth when you open that project.

## Use

1. Choose your synth, the MIDI port **to** the synth and the port **from** the synth. For the JV-1080, also set the
   unit number (on the synth: System > MIDI, 17 from the factory).
2. Make your sound on the synth and press **Store**.
3. Save your project.

Next time the project opens, the sound goes back by itself. Is the synth still off? The plug-in keeps trying for 15
minutes. You can also press **Send**, or turn **Send when the project opens** off.

Sending replaces the sound that is being edited on the synth at that moment. Presets in its memory are never
overwritten.

Use one Total Recall for each synth. Two of them on the same synth would replace each other's sound.

## What it keeps

**Roland JV-1080**

- In Patch mode: the current patch, with your edits, also if you did not save it on the synth.
- In Performance mode: the performance, the patches of all 15 parts and the rhythm set, with your edits. Sending this
  takes about 11 seconds.
- Not in GM mode, and not the system settings.
- System > MIDI > Rx.Exc has to be on.

**Behringer PRO-800**

- The PRO-800 cannot report a sound that you are still editing, only presets in its memory. **Save your sound as a
  preset on the synth first**, then press Store.
- If that preset is still the same when the project opens, the synth selects it again. That is exact.
- If the preset was changed or erased since, Total Recall sends the stored values as MIDI CC. That is close, but not
  exact: CC has 128 steps, and there is no CC for the unison pattern, tuning per note, arpeggiator mode and name.
  For this, MIDI CC Mode on the synth has to include RX.
- A preset with Unison may sound louder and fuller after such a copy. Two presets on the test synth did so as soon as
  the synth received any CC, also without this plug-in.
- Behringer does not publish this protocol. The plug-in follows what others measured with firmware 1.4.6, except
  for the envelope speeds (CC 62 and 72): others found them reversed, but on the PRO-800 used for testing, also with
  1.4.6, they were not.

## Where to put it

The plug-in talks to the MIDI port itself. It does not matter which track it is on, and audio and MIDI pass through
unchanged.

- **Logic Pro:** the **MIDI FX** slot of the track with your External Instrument: Audio Units > Shibui > Total Recall.
- **Ableton Live:** an audio effect after your External Instrument, or on any other track: Plug-Ins > VST3 > Shibui.

Why not through the host? Live does not pass SysEx from a plug-in on to a synth, and a host does not bring the synth's
answer back to the plug-in. Without that answer there is nothing to store.

## Status

Tested on 24 December 2026 with a real JV-1080 and PRO-800 on a MOTU Express 128, in Logic Pro 12 and Ableton Live 12:
the sound comes back when the project opens. JV-1080 patches and performances were read back and are identical. A
recalled PRO-800 preset sounds the same in a recording. The copy through MIDI CC comes close (on average about
1 dB per half octave or less, for the six copies measured). Keep a backup of sounds you care about.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

`Source/Jv1080.h` and `Source/Pro800.h` hold the two protocols, without JUCE. `tests/SimulatedSynths.h` stands in for
the hardware. PRO-800 protocol notes: [samstaton/pro800](https://github.com/samstaton/pro800) and
[steinachim/pro800_manager_plugin](https://github.com/steinachim/pro800_manager_plugin).

Roland and Behringer are trademarks of their owners, who have nothing to do with this plug-in.
