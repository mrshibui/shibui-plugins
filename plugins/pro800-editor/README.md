# Pro-800 Editor

![The plug-in window](screenshot.png)

All 63 controls of a **Behringer PRO-800** sound in one window, inside Logic and Live, also the ones that are hidden in
the menus of the synth. Your sound is saved in the project, and every control can be automated.

## Use

1. At the bottom, choose the MIDI port **to** the synth and the port **from** the synth.
2. Press **Get** to read the preset that is selected on the synth, or choose another one with the preset button and the
   arrows next to it. The channel is found by itself.
3. Turn controls. With **Live** on, every change goes to the synth at once.
4. Save your project. With **Send on open** on, the sound goes back to the synth when the project opens. Is the synth
   still off? The plug-in keeps trying for 15 minutes.

| Button | What it does |
| --- | --- |
| Preset, < and > | Loads a preset on the synth and shows it here. *Read all names* in the menu fills in the names |
| Get | Reads the selected preset, **as it is stored** |
| Send | Makes the synth equal to the window |
| Save | Stores the sound as a preset in the synth, with a name. Asks first if there is a preset already, and checks the result |
| New | A plain sound to start from |
| Open, Export | A preset as a .syx file. From a file with a whole bank you choose one |
| Undo, Redo | Up to 200 steps, until the project closes |

Only **Save** changes the memory of the synth. Loading and sending replace the sound you are editing on it.

## Good to know about the PRO-800

- **It cannot report changes that you did not save.** After turning its knobs, save the preset on the synth before you
  press Get. Or let the plug-in follow the knobs: set MIDI CC Mode on the synth to TX RX and leave **Follow knobs** on.
- MIDI CC Mode has to include RX, or the synth ignores the controls.
- Changes go as MIDI CC, in 128 steps. A stored preset is finer. So when a project opens, the plug-in first lets the
  synth select the preset, if that is still the same, and then sends only what you changed. If the preset is gone or
  different, all controls are sent. That is close, but not exact.
- Tuning per note, the unison pattern and the arpeggiator mode have no CC. They stay as they are in the preset, also when
  you save it under another number, but you cannot change them here.
- A preset with Unison may sound louder and fuller as soon as the synth receives any CC, also without this plug-in.

## Automation

- **Logic Pro:** choose the parameter under the plug-in's name on the track, or choose Touch or Latch and move the
  control in the window.
- **Ableton Live:** unfold the device, press **Configure** and move the controls that you want to automate.
- Only the latest value of a control is sent, so fast automation does not lag behind.

## Where to put it

The plug-in talks to the MIDI port itself, so it does not matter which track it is on. Audio and MIDI pass through
unchanged.

- **Logic Pro:** the **MIDI FX** slot of the track with your External Instrument: Audio Units > Shibui > Pro-800 Editor.
- **Ableton Live:** an audio effect after your External Instrument: Plug-Ins > VST3 > Shibui.

Keep it to one plug-in at a time that sends sounds to the same PRO-800. [Total Recall](../total-recall), the
[Pro-800 Randomizer](../pro800-randomizer) and this one would overwrite each other's sound.

## Status

Tested with a real PRO-800 in Logic 12 and Live 12: reading and loading presets, moving controls, recording and playing
automation, and getting the sound back when a project opens. **Not yet tested** on a real synth: Save, and following its
knobs. Keep a backup of the presets you care about before you use Save.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

- `Source/Sound.h` is the table of controls: the place of each one in a stored preset, and its controller.
- `Source/Engine` remembers what the synth has and sends what differs. The protocol and the MIDI connection come from
  Total Recall.
- `tests/FakeSynth.h` stands in for the synth, without MIDI ports. `tests/Hardware.cpp` is for a real one, by hand.

The preset format follows [samstaton/pro800](https://github.com/samstaton/pro800) and
[steinachim/pro800_manager_plugin](https://github.com/steinachim/pro800_manager_plugin).

Behringer is a trademark of its owner, who has nothing to do with this plug-in.
