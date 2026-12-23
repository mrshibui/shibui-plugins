# Archive Sound

![The plug-in window](screenshot.png)

Makes a track sound like a 78 rpm record or an old radio: a narrow band, noise, crackle, unsteady pitch, mono.

Start with a preset, then turn the knobs. Double-click a slider to go back to its starting value.

- **78 RPM / RADIO**: the kind of noise. A record has surface noise, ticks, pops and scratches that return on every
  turn. A radio has static and a little mains hum. It also sets the speed of the wow.
- **Mono**: adds left and right together. Switched off, each side gets its own noise.
- **Low cut** (20 to 1000 Hz) and **High cut** (1.5 to 16 kHz): the band that is left, at 24 dB per octave.
- **Horn**: the resonances of a gramophone horn or a small speaker.
- **Drive**: distortion.
- **Noise** and **Crackle**: these sound while your DAW plays, or while sound comes in. They end 10 seconds after the last sound, so that a bounce also ends. A stopped project is silent.
- **Wow** (up to 1.5 %) and **Flutter** (up to 0.5 %): slow and fast pitch movement. The value is the largest deviation.
- **Mix**: balance with the original. With wow or flutter on, a mix below 100 % sounds like a chorus.
- **Output**: volume at the end, -24 to +12 dB.

The plug-in delays the sound by 4 ms, which wow and flutter need. Logic and Live compensate for this.

## In Logic Pro

Click an **Audio FX** slot and choose Audio Units > Shibui > Archive Sound.

## In Ableton Live

Drag Archive Sound from **Plug-Ins > VST3 > Shibui** to an audio track, or put it after an instrument.

## Install

See [INSTALL.txt](INSTALL.txt), which is also in the download.
