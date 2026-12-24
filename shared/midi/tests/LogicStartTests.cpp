// SPDX-License-Identifier: GPL-3.0-only
#include "LogicStart.h"
#include <iostream>
#include <vector>

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

struct Host
{
    shibui::LogicStart start;
    double rate = 44100.0, bpm = 120.0;
    std::vector<std::pair<int, int>> heard;   // time in samples since the first block, note (negative for a note off)

    // Plays blocks from startSample in the song. Each event: block, place in the block, note.
    void play (int startSample, int blockSize, int numBlocks, std::vector<std::array<int, 3>> events, bool playing = true)
    {
        heard.clear();
        for (int block = 0; block < numBlocks; ++block)
        {
            juce::MidiBuffer midi;
            for (const auto& e : events)
                if (e[0] == block)
                    midi.addEvent (e[2] > 0 ? juce::MidiMessage::noteOn (1, e[2], (juce::uint8) 80) : juce::MidiMessage::noteOff (1, -e[2]), e[1]);
            juce::AudioPlayHead::PositionInfo info;
            info.setIsPlaying (playing);
            info.setBpm (bpm);
            info.setPpqPosition ((startSample + block * blockSize) * bpm / (60.0 * rate));
            start.align (info, rate, midi, blockSize);
            for (const auto event : midi)
                heard.push_back ({ block * blockSize + event.samplePosition, event.getMessage().isNoteOn() ? event.getMessage().getNoteNumber() : -event.getMessage().getNoteNumber() });
        }
    }
    void stop() { play (0, 256, 1, {}, false); }
    bool is (std::vector<std::pair<int, int>> expected) const { return heard == expected; }
};
}

int main()
{
    Host host;
    host.play (-528, 2048, 2, { { 0, 0, 72 }, { 0, 1942, -72 }, { 1, 51, 74 } });
    check (host.is ({ { 528, 72 }, { 1942, -72 }, { 2099, 74 } }), "playing from bar 1 as Logic does it: only the first note moves");
    host.stop();
    host.play (-395, 2048, 1, { { 0, 0, 72 } });
    check (host.is ({ { 395, 72 } }), "a bounce, after an earlier start");
    host.stop();
    host.play (4 * 22050 - 528, 512, 3, { { 0, 0, -60 }, { 0, 0, 60 }, { 0, 100, 64 }, { 1, 10, 67 }, { 1, 40, 69 } });
    check (host.is ({ { 528, -60 }, { 528, 60 }, { 528, 64 }, { 528, 67 }, { 552, 69 } }), "blocks shorter than the wait, order kept");
    host.stop();
    host.play (0, 2048, 1, { { 0, 0, 72 }, { 0, 5, 74 } });
    check (host.is ({ { 0, 72 }, { 5, 74 } }), "a start exactly on the beat");
    host.stop();
    host.play (3000, 2048, 1, { { 0, 0, 72 } });
    check (host.is ({ { 0, 72 } }), "a start with no beat just ahead");
    host.play (22050 - 300, 2048, 1, { { 0, 0, 72 } });
    check (host.is ({ { 0, 72 } }), "while playing on nothing moves");
    host.stop();
    host.play (-528, 128, 2, { { 0, 0, 72 } });
    const auto silent = host.heard.empty();
    host.play (0, 128, 1, { { 0, 3, -72 } }, false);
    check (silent && host.is ({ { 0, 72 }, { 3, -72 } }), "stopping before the beat loses nothing");
    check (shibui::LogicStart::samplesToGrid (-0.02, 0.0, 44100.0) == 0 && shibui::LogicStart::samplesToGrid (NAN, 120.0, 44100.0) == 0, "no tempo, no place");
    return failures != 0;
}
