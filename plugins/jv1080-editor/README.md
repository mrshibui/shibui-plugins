# JV-1080 Editor

![The plug-in window](screenshot.png)

The editor of [jv1080edit.shibui.nl](https://jv1080edit.shibui.nl) for the **Roland JV-1080**, inside Logic and Live.
Your sound is saved in the project, and every control of the patch can be automated.

## Use

1. **To JV** is the MIDI port to the synth, **From JV** the port that comes back from it. **Unit** is the unit number of
   the synth (System > MIDI, 17 from the factory). System > MIDI > Rx.Exc has to be on.
2. Press **Get** to read the sound that the synth is playing, or start with **New** or **Open** (.syx or .mid).
3. Move controls. With **Live** on, every change goes to the synth at once.
4. Save your project. With **On open** on, the sound goes back to the synth when the project opens. Is the synth still
   off? The plug-in keeps trying for 15 minutes.

Everything goes to the temporary memory of the synth. A stored USER sound only changes when you press **Write user**.

## Automation

- The 59 common controls and 128 controls for each of the four tones are parameters, such as *T1 Cutoff* for tone 1.
- **Logic Pro:** turn on automation for the track with your External Instrument and choose the parameter under the
  plug-in's name. Or choose Touch or Latch and move the control in the window.
- **Ableton Live:** unfold the device, press **Configure** and move the controls that you want to automate.
- Fast automation is thinned out: only the latest value is sent, at most about 40 messages per second. More does not fit
  through a MIDI cable next to your notes.
- Automating the EFX type does not reset the 12 EFX values, as choosing a type in the window does.
- Performance settings (levels, channels and so on of the 16 parts) are edited and saved, but are not parameters.

## More parts at once

Use one copy of the plug-in for each part: choose **Performance**, then **Edit patch** in the row of the part. That copy
then edits, automates and restores the patch of that part. One extra copy can keep the performance itself; when the
project opens, it goes first.

## Where to put it

The plug-in talks to the MIDI port itself, so it does not matter which track it is on. Audio and MIDI pass through
unchanged.

- **Logic Pro:** the **MIDI FX** slot of the track with your External Instrument: Audio Units > Shibui > JV-1080 Editor.
- **Ableton Live:** an audio effect after your External Instrument: Plug-Ins > VST3 > Shibui.

Do not use it together with [Total Recall](https://github.com/mrshibui/shibui-plugins) on the same JV-1080: both would
send their own sound when the project opens.

## Good to know

- A bounce with a hardware synth has to run in real time. That holds for the automation too.
- Undo in the window forgets its steps when you close the window. The sound and the file list stay; the file list until
  you close the project.
- In the web version, changes made with Live off are never sent by themselves. Here they are sent when you turn Live on.

## Status

Tested on 24 December 2026 with a real JV-1080, in Logic Pro 12 and Ableton Live 12: reading a patch, moving controls,
recording and playing automation, and getting the sound back when the project opens. Outside a DAW, also with the real
synth: all 40 EFX types, every control at its lowest and highest value, and a performance with separate parts.
Not tested on hardware: **Get user** and **Write user**. Keep a backup of the USER sounds you care about.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

- `web/` is the window: the web editor 2.6.0, with `bridge.js` in place of Web MIDI. `web/core.js` describes every
  parameter. After a change there, run `node tools/make-schema.js`; it writes `Source/Schema.gen.h` for the C++ side.
- `Source/SyncEngine` remembers what the synth has and sends what differs. The connection comes from Total Recall.
- `tests/SimulatedJv.h` stands in for the hardware behind virtual MIDI ports. `tests/WindowTest.mm` uses the real window.
- `tests/HardwareCheck.cpp` (target `jv1080_editor_hardware`) is for a real JV-1080: backup, compare, restore and test.

Roland and JV-1080 are trademarks of Roland Corporation, which has nothing to do with this plug-in.
