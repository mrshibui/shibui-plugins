# Shibui Plugins

Free, open source audio and MIDI plug-ins for Logic Pro (Audio Unit) and Ableton Live (VST3) on macOS.
Downloads and explanation: [music-tools.shibui.nl](https://music-tools.shibui.nl).

| Plug-in | What it does |
| --- | --- |
| [MIDI Loop Guard](plugins/midi-loop-guard) | Stops doubled MIDI notes caused by MIDI loops |
| [Total Recall](plugins/total-recall) | Keeps the sound of a Roland JV-1080 or Behringer PRO-800 in your project |
| [Pro-800 Randomizer](plugins/pro800-randomizer) | Finds new sounds for the Behringer PRO-800 while your project plays |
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
- `shared/`: look and feel, and fonts.
- `cmake/`, `scripts/`, `.github/`: build settings, signing, packaging and automatic builds.
- `tests/`: tests that run without a host.

A tag such as `midi-loop-guard-v0.1.0` makes GitHub build that plug-in and prepare a draft release.

## Licence

The code in this repository is licensed under the [GNU GPL, version 3](LICENSE).

The plug-ins are built with [JUCE](https://juce.com) 9, used under the GNU AGPL, version 3. Section 13 of the GPL
allows that combination; for a plug-in as a whole, the AGPL's section 13 on network use applies as well. The VST3 SDK
is included with JUCE. The fonts Michroma and JetBrains Mono are under the SIL Open Font License (see `shared/fonts`).

VST is a registered trademark of Steinberg Media Technologies GmbH.
