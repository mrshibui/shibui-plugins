# Shibui Plugins

Free, open source audio and MIDI plug-ins for Logic Pro (Audio Unit) and Ableton Live (VST3) on macOS.
Downloads and explanation: [music-tools.shibui.nl](https://music-tools.shibui.nl).

| Plug-in | What it does |
| --- | --- |
| [MIDI Loop Guard](plugins/midi-loop-guard) | Stops doubled MIDI notes caused by MIDI loops |
| [Orchestral Humanizer](plugins/orchestral-humanizer) | Lets the timing of orchestral parts breathe |
| [Archive Sound](plugins/archive-sound) | Makes a track sound like a 78 rpm record, an old radio or a newsreel |
| [Total Recall](plugins/total-recall) | Keeps the sound of a Roland JV-1080 or Behringer PRO-800 in your project |
| [Kringloop](plugins/kringloop) | Polyrhythmic step sequencer with four rings |
| [Divisi](plugins/divisi) | Divides the chords you play over the sections of an orchestra |
| [Tape Loop](plugins/tape-loop) | A long tape loop that wears out with every repeat |
| [Canon](plugins/canon) | Repeats a melody later, higher, lower or mirrored, as extra voices |
| [Adem](plugins/adem) | Draws swelling dynamics (CC 1 and CC 11) under your notes |
| [Dirigent](plugins/dirigent) | Draws one arc of tension that Adem and Orchestral Humanizer follow |
| [Articulation](plugins/articulation) | Chooses legato, long, short or pizzicato from the way you play |
| [Bevries](plugins/bevries) | Holds a moment of your sound as an endless cloud |
| [Kamer](plugins/kamer) | Puts a dry sound in an old room or plays it through an old loudspeaker |
| [Schaduw](plugins/schaduw) | Lays a second instrument softly under your melody |
| [Harmonie](plugins/harmonie) | Puts fitting chords under your melody |
| [Stemming](plugins/stemming) | Plays synths and samplers in meantone, just and other tunings |
| [Bandrecorder](plugins/bandrecorder) | Gives a whole track the warmth and gentle pitch movement of a tape recorder |
| [Ruimteplan](plugins/ruimteplan) | Gives every section of the orchestra its own place on the stage |
| [Partituur](plugins/partituur) | Writes what you play as sheet music for MuseScore, Dorico and others |
| [JV-1080 Editor](plugins/jv1080-editor) | Edits the sounds of a Roland JV-1080, with automation for every control |
| [Pro-800 Randomizer](plugins/pro800-randomizer) | Finds new sounds for the Behringer PRO-800 while your project plays |
| [Pro-800 Editor](plugins/pro800-editor) | Edits the sounds of a Behringer PRO-800, with automation for every control |
| [Morph](plugins/morph) | Morphs a Roland JV-1080 or Behringer PRO-800 from one sound to another, in time with your project |

## Build

You need macOS, Xcode or its Command Line Tools, and CMake 3.24 or later. JUCE is downloaded for you.

```bash
cmake -B build
cmake --build build -j 8
ctest --test-dir build
scripts/install.sh     # sign ad hoc and copy to ~/Library/Audio/Plug-Ins
scripts/package.sh     # sign ad hoc and make a zip per plug-in in dist/
```

The result is a universal binary for Apple Silicon and Intel. There is no Apple notarisation, so people who
download a zip have to release the plug-in once. Each plug-in's README explains how.

## Layout

- `plugins/<name>/`: one folder per plug-in, with its own README and version number.
- `shared/`: look and feel, fonts, the correction of Logic's first notes, and the arc that plug-ins share.
- `third_party/`: code by others, with its licence.
- `cmake/`, `scripts/`, `.github/`: build settings, signing, packaging and automatic builds.
- `tests/`: tests that run without a host.

GitHub builds and tests the plug-ins that a change on `main` or in a pull request touches (`scripts/changed-plugins.sh`).
Other builds are started by hand: Actions, Build, Run workflow. To build a few plug-ins yourself, add
`-DSHIBUI_PLUGINS="canon;morph"` to the first command. Releases are built on a Mac with `scripts/package.sh`.

## Licence

The code in this repository is licensed under the [GNU GPL, version 3](LICENSE).

The plug-ins are built with [JUCE](https://juce.com) 9, used under the GNU AGPL, version 3. Section 13 of the GPL
allows that combination; for a plug-in as a whole, the AGPL's section 13 on network use applies as well. The VST3 SDK
is included with JUCE. The fonts Michroma and JetBrains Mono are under the SIL Open Font License (see `shared/fonts`).

The code in `third_party/mts-esp` is by ODDSound, under the permissive licence next to it.

VST is a registered trademark of Steinberg Media Technologies GmbH.
