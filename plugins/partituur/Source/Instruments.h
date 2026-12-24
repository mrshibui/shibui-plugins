// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

namespace partituur
{

inline constexpr int numParts = 16;

enum class Clef : int { treble, bass, alto, treble8 };      // treble8 sounds an octave lower than it looks

struct Instrument
{
    const char* name;           // in the score
    const char* shortName;
    const char* family;         // instruments of one family next to each other get a bracket
    Clef clef;
    int chromatic, diatonic;    // from written to sounding, without the octaves
    int octaves;
    int staves;
    int program;                // General MIDI, 1 to 128
    const char* sound;          // standard sound name of MusicXML
};

// In score order. Projects save the index, so add new ones at the end.
inline constexpr std::array instruments {
    Instrument { "Off", "", "", Clef::treble, 0, 0, 0, 1, 1, "" },
    Instrument { "Piccolo", "Picc.", "Woodwinds", Clef::treble, 0, 0, 1, 1, 73, "wind.flutes.flute.piccolo" },
    Instrument { "Flutes", "Fl.", "Woodwinds", Clef::treble, 0, 0, 0, 1, 74, "wind.flutes.flute" },
    Instrument { "Oboes", "Ob.", "Woodwinds", Clef::treble, 0, 0, 0, 1, 69, "wind.reed.oboe" },
    Instrument { "Cor Anglais", "C. A.", "Woodwinds", Clef::treble, -7, -4, 0, 1, 70, "wind.reed.english-horn" },
    Instrument { "Clarinets in Bb", "Cl.", "Woodwinds", Clef::treble, -2, -1, 0, 1, 72, "wind.reed.clarinet.bflat" },
    Instrument { "Bass Clarinet in Bb", "B. Cl.", "Woodwinds", Clef::treble, -2, -1, -1, 1, 72, "wind.reed.clarinet.bass" },
    Instrument { "Bassoons", "Bsn.", "Woodwinds", Clef::bass, 0, 0, 0, 1, 71, "wind.reed.bassoon" },
    Instrument { "Contrabassoon", "Cbsn.", "Woodwinds", Clef::bass, 0, 0, -1, 1, 71, "wind.reed.contrabassoon" },
    Instrument { "Horns in F", "Hn.", "Brass", Clef::treble, -7, -4, 0, 1, 61, "brass.french-horn" },
    Instrument { "Trumpets in Bb", "Tpt.", "Brass", Clef::treble, -2, -1, 0, 1, 57, "brass.trumpet.bflat" },
    Instrument { "Trombones", "Tbn.", "Brass", Clef::bass, 0, 0, 0, 1, 58, "brass.trombone" },
    Instrument { "Bass Trombone", "B. Tbn.", "Brass", Clef::bass, 0, 0, 0, 1, 58, "brass.trombone.bass" },
    Instrument { "Tuba", "Tba.", "Brass", Clef::bass, 0, 0, 0, 1, 59, "brass.tuba" },
    Instrument { "Timpani", "Timp.", "Percussion", Clef::bass, 0, 0, 0, 1, 48, "drum.timpani" },
    Instrument { "Glockenspiel", "Glock.", "Percussion", Clef::treble, 0, 0, 2, 1, 10, "pitched-percussion.glockenspiel" },
    Instrument { "Xylophone", "Xyl.", "Percussion", Clef::treble, 0, 0, 1, 1, 14, "pitched-percussion.xylophone" },
    Instrument { "Harp", "Hp.", "Harp", Clef::treble, 0, 0, 0, 2, 47, "pluck.harp" },
    Instrument { "Celesta", "Cel.", "Keyboards", Clef::treble, 0, 0, 1, 2, 9, "keyboard.celesta" },
    Instrument { "Piano", "Pno.", "Piano", Clef::treble, 0, 0, 0, 2, 1, "keyboard.piano" },
    Instrument { "Soprano", "S.", "Choir", Clef::treble, 0, 0, 0, 1, 53, "voice.soprano" },
    Instrument { "Alto", "A.", "Choir", Clef::treble, 0, 0, 0, 1, 53, "voice.alto" },
    Instrument { "Tenor", "T.", "Choir", Clef::treble8, 0, 0, -1, 1, 53, "voice.tenor" },
    Instrument { "Bass Voice", "B.", "Choir", Clef::bass, 0, 0, 0, 1, 53, "voice.bass" },
    Instrument { "Violins 1", "Vln. 1", "Strings", Clef::treble, 0, 0, 0, 1, 49, "strings.violin" },
    Instrument { "Violins 2", "Vln. 2", "Strings", Clef::treble, 0, 0, 0, 1, 49, "strings.violin" },
    Instrument { "Violas", "Vla.", "Strings", Clef::alto, 0, 0, 0, 1, 49, "strings.viola" },
    Instrument { "Cellos", "Vc.", "Strings", Clef::bass, 0, 0, 0, 1, 49, "strings.cello" },
    Instrument { "Double Basses", "Db.", "Strings", Clef::bass, 0, 0, -1, 1, 44, "strings.contrabass" },
    Instrument { "Guitar", "Gtr.", "Guitar", Clef::treble8, 0, 0, -1, 1, 25, "pluck.guitar.nylon-string" },
    Instrument { "Bass Guitar", "Bass", "Bass", Clef::bass, 0, 0, -1, 1, 34, "pluck.bass.electric" },
    Instrument { "Melody", "Mel.", "Melody", Clef::treble, 0, 0, 0, 1, 1, "keyboard.piano" },
};
inline constexpr int numInstruments = (int) instruments.size();

struct Template
{
    const char* name;
    std::array<int, numParts> parts;       // instruments; part 1 listens to channel 1, and so on
};

// The first three have the parts of Divisi, on the same channels.
inline constexpr std::array<Template, 5> templates {{
    { "STRINGS", { 24, 25, 26, 27, 28 } },
    { "WOODWINDS", { 2, 3, 5, 7, 8 } },
    { "BRASS", { 10, 9, 11, 12, 13 } },
    { "ORCHESTRA", { 2, 3, 5, 7, 9, 10, 11, 13, 14, 17, 24, 25, 26, 27, 28 } },
    { "PIANO", { 19 } },
}};

} // namespace partituur
