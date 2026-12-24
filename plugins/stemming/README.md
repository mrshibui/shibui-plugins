# Stemming

![The plug-in window](screenshot.png)

*Stemming* is Dutch for tuning. The plug-in lets synths and samplers play in the tunings from before the piano as we know
it, or in one of your own. It does not make sound itself: it changes the pitch of your notes on their way to the
instrument.

| Tuning | What it is |
| --- | --- |
| Equal | Every key the same: what you are used to |
| Pythagorean | Middle Ages. Pure fifths, bright and restless thirds |
| Meantone 1/4 | Renaissance and early baroque. Pure major thirds, in the keys around the home note only |
| Meantone 1/6 | Baroque. Milder, with more usable keys |
| Werckmeister III, Kirnberger III | Baroque. Every key can be used, and each has its own colour |
| Vallotti, Young | 18th century. Milder versions of that |
| Just | Pure chords on the home note, its fourth and its fifth. Other chords can be sour |
| Harmonics | The overtones 16 to 30 of the home note |
| Rast | Arabic: the third and the seventh a quarter tone lower. An approximation in quarter tones |
| Own | Drag the bars, or load a [Scala](https://www.huygens-fokker.org/scala/) file with 12 notes |

**Home note** is the note the tuning is built on: choose the key of your piece. **Pitch of the A** goes from 410 to 470 Hz;
many baroque ensembles use 415. The A always gets exactly this pitch.

## Three methods, because instruments differ

There is no single way that every instrument understands. Try them in this order:

| Method | How it works | For |
| --- | --- | --- |
| **MTS-ESP** | Instruments look up the tuning themselves, on every track at once. Chords are fine. | Surge XT, Dexed, Pianoteq, Serum 2, Arturia, u-he, Vienna Symphonic Library and [others](https://oddsound.com/usingmtsesp.php) |
| **Chords (MPE)** | Every note goes to a MIDI channel of its own, with its own pitch bend. | Logic: instruments with MPE. Turn on MPE in the instrument, with a bend range of 48 |
| **One line** | Pitch bend on the channel of the note. Of a chord only the last note is in tune. | Melodies, on any instrument with pitch bend, also a hardware synth. Set the bend range of the instrument to 2 |

For MTS-ESP the free library of ODDSound has to be on your Mac. The **Download** button in the window takes you to it:
`libMTSMac_v1.03.pkg`. One Stemming in the project is enough, on any track. The notes themselves go through unchanged.

## Which instruments do not work?

- **Spitfire BBC Symphony Orchestra**, and other instruments in Spitfire's own player: as far as we can tell, no method
  works. The [manual](https://support.spitfireaudio.com/en/articles/16390288-bbc-symphony-orchestra-core-user-manual) has
  nothing on pitch bend, MPE or tuning per note. You can only set the pitch of the whole orchestra, with *Master Tuning*
  (A = 440 or 432 Hz) or the *Tune* knob. For an orchestra in an old tuning, Vienna Symphonic Library is on ODDSound's
  list of MTS-ESP instruments.
- **Kontakt** libraries: only One line, and only if the maker of the library left pitch bend on. Many orchestral
  libraries have it off.
- **Chords on a synth with neither MPE nor MTS-ESP**, such as a Roland JV-1080 or Behringer PRO-800 on one MIDI channel:
  only melodies. The JV-1080 has a tuning per note of its own, *Scale Tune*, up to 63 cents. You can type the numbers from
  the Stemming window there, for all tunings that stay within it.
- **Drums and sound effects** should not go through Stemming: every key there is another sound.

**Logic's own instruments** can also do without this plug-in: File > Project Settings > Tuning has several of these
tunings, for the whole project.

## In Logic Pro

1. Load an instrument on a software instrument track. Logic does not run MIDI FX on a track without an instrument.
2. Click the **MIDI FX** slot: Audio Units > Shibui > Stemming. Put it last, below other MIDI FX.
3. Choose a method. The line at the bottom of the window says what to set in the instrument.

In ES2, Retro Synth and Sculpture, MPE is called *MIDI Mono Mode*: choose *On (Common Base Channel 1)* and a pitch range of
48.

## In Ableton Live

Live 12 has tunings of its own, and they work for chords on Live's instruments and on plug-ins with MPE. So the easiest
way is **File > Save for Ableton Live 12**, and then load that `.ascl` file in Live under Tunings. Remove Stemming
afterwards, or the tuning counts twice.

For plug-ins with **MTS-ESP**, put Stemming on any MIDI track. Nothing has to be routed.

For **One line**, VST3 has no MIDI effect type, so the plug-in is an instrument without sound:

1. Make a MIDI track with Stemming, and put your notes on it.
2. Make a MIDI track with your instrument. Under **MIDI From** choose the first track, and in the box below it
   **Stemming**. Set Monitor to **In**.

**Chords (MPE)** does not work in Live: it merges the MIDI channels of a plug-in into one.

## Good to know

- Use one method at a time for an instrument. Two together tune it twice.
- Pitch wheel, pedal and pressure still work. With Chords, notes that come from an MPE keyboard lose their own bends.
- In One line the end of a note bends along with the next one, by a few cents.
- MTS-ESP is not exact to the sample. If you automate the tuning, do it a moment before the notes.

## Tested

In Logic Pro 12 and Ableton Live 12, on a Mac with Apple Silicon. One line is checked in both. MTS-ESP, Chords (MPE)
and hardware synths are not tested yet.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.

## For developers

`Source/Tuning.h` has the tunings and Scala files, `Source/Retuner.h` the bends, both without JUCE. MTS-ESP is by
[ODDSound](https://github.com/ODDSound/MTS-ESP); see `third_party/mts-esp`.
