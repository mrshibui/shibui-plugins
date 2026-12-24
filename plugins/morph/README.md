# Morph

![The plug-in window](screenshot.png)

Changes your **Roland JV-1080** or **Behringer PRO-800** slowly from one sound into another, in time with your project.
Both sounds are saved in the project.

## Use

1. Choose your synth and the MIDI ports **to** and **from** it. For the JV-1080 also choose the **place** (Patch mode,
   or a part of the performance) and the **unit** number (on the synth: System > MIDI, 17 from the factory).
2. Play the first sound on the synth and press **Store A**. Choose another sound and press **Store B**. On the PRO-800
   a sound has to be saved as a preset first: it cannot report a sound that you are still editing.
3. Move the slider, or press **Go**. Go morphs to the other side in the number of bars that you chose, and starts at the
   next bar. Press it again on the way to turn back.
4. Save your project. The sound goes back to the synth when you open it.

Only the sound that is being edited on the synth changes. Presets in its memory are never overwritten. Did you choose
another sound on the synth in the meantime? Press **Send** to bring the morph back.

## Settings

| | |
| --- | --- |
| Moves | **By hand** (slider, Go and automation), or **With the song**: from A to B and back, always the same at the same bar |
| A to B in | 1 to 64 bars, 8 to start with |
| Curve | **Smooth** starts and ends gently. **Straight** is even |
| Pitch | When the tuning differs: **Jumps** at one moment, or **Glides** bit by bit. On the JV-1080 that is in semitones, for each new note |
| MIDI speed | **Calm** leaves more room for notes, **Fast** makes quick morphs smoother |

Automation: **Morph** (0 to 100 %) is the slider and **Go** is the button.

## What glides and what does not

Levels, filter, envelopes, LFO speed, sends and so on glide. A waveform, a filter type or an effect type cannot: there is
nothing in between. The plug-in hides those changes where it can:

- **JV-1080:** a patch has four tones. Where possible the tones of B get places that A does not use, and then the two
  patches simply cross fade. That works best when A and B together use at most four tones. In a place
  that both need, new notes get the wave of B from one moment on. The places do that one after the other. Only when the
  filter type differs does such a place fall silent for a moment.
- **PRO-800:** the same with the two oscillators.
- The orange marks in the window show where this happens. On the PRO-800 with only one oscillator you hear a short gap there.
- When an effect type differs, that effect fades out and in again halfway. If the whole patch runs through the effect, you
  hear a short gap.

Good to know:

- **Held notes on the JV-1080:** volume, filter, pan, fine tuning and effects follow at once. The wave and the semitone stay
  as they were when the note began; the next note has the new ones.
- A silent moment is only for a morph that moves. When it stands still there, or you close the project, the sound comes back.
- Tones of B are switched on from the start, silently, so that a chord you hold takes part in the whole morph. That uses
  voices of the JV-1080: count both patches together.
- In a performance, the JV-1080 can use the effects of the performance instead of those of the patch. Those do not morph.
- **PRO-800:** controllers have 128 steps, so a slow filter sweep with much resonance can be heard as steps. The envelope
  speeds and everything without a controller stay as in A. MIDI CC Mode has to include RX.
- **PRO-800 with Unison:** the synth plays more voices as soon as it gets a controller, so such a preset becomes louder and
  thicker than it was stored. That is the synth itself (firmware 1.4.6), and also happens without Morph.

## How fast

A MIDI cable is slow, and the synth needs a pause after each message.

| | JV-1080 | PRO-800 |
| --- | --- | --- |
| Pause: Calm, Normal, Fast | 40, 20, 10 ms | 10, 5, 3 ms |
| Messages per second at Normal | 30 to 40 | about 200 |

- When a morph is faster than that, the plug-in sends what differs most and skips steps in between. It always arrives at the end.
- Calculated for the JV-1080 at Normal, with patches that differ in almost everything: up to two tones each keep up in
  4 seconds, four tones each need 16 seconds or more.
- A note that has to wait for a message on the same cable comes 11 (Calm), 14 (Normal) or 19 ms (Fast) late at most.
- If the JV-1080 shows "MIDI buffer full", choose Calm.

## Where to put it

The plug-in talks to the MIDI port itself. It does not matter which track it is on, and audio and MIDI pass through
unchanged.

- **Logic Pro:** the **MIDI FX** slot of the track with your External Instrument: Audio Units > Shibui > Morph. Without an
  instrument on that track Logic does not run the plug-in: the slider and Go work, but not automation or With the song.
- **Ableton Live:** an audio effect after your External Instrument, or on any other track: Plug-Ins > VST3 > Shibui.

A bounce with a hardware synth has to run in real time. Do not use Morph together with Total Recall, the JV-1080 Editor or
the Pro-800 Randomizer for the same sound on the same synth: they would replace each other's changes.

## Status

Tested on a Mac with a real JV-1080 (Patch mode and a part of a performance) and a real PRO-800 (firmware 1.4.6). On the
JV-1080 every value arrived. The PRO-800 cannot be read back; recordings differed 1 to 4 dB from the presets, most with
other envelope speeds.

- **Ableton Live 12**, with both synths: reopening a project, and automation of Morph.
- **Logic Pro 12:** loading a preset of the plug-in with both synths, and With the song on the PRO-800. **Not yet tested:**
  reopening a project, automation, and Go and the Store buttons.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download. macOS only.

## For developers

- `Source/Lanes.h` describes how one value gets from A to B. `JvMorph.h` and `ProMorph.h` make the plan for each synth and
  choose the next message. `MorphClock.h` is the position in time. None of these need JUCE.
- `Source/MorphEngine` remembers what the synth has and sends what differs most. Reading a sound and the connection to the
  port come from Total Recall.
- `tests/Hardware.cpp` tries the engine on a real JV-1080. It puts the sound of the synth back at the end.
- The pauses follow the JV-1010 manual (packets about 20 ms apart) and
  [jv2080-max-for-live](https://github.com/tgoelles/jv2080-max-for-live) (10 ms on a JV-2080). Controllers of the PRO-800:
  [pro800_manager_plugin](https://github.com/steinachim/pro800_manager_plugin).

Roland and Behringer are trademarks of their owners, who have nothing to do with this plug-in.
