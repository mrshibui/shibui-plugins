// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PatternFile.h"
#include <iostream>

using namespace kringloop;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MemoryBlock save (KringloopProcessor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return block;
}
static void load (KringloopProcessor& p, const juce::MemoryBlock& b) { p.setStateInformation (b.getData(), (int) b.getSize()); }

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    {
        auto doc = makeDefaultDocument();
        for (size_t i = 0; i < patternPresets().size() && i < numScenes; ++i)
            doc.scenes[i] = makeScene (patternPresets()[i]);
        doc.scenes[2].rings[1].solo = true;
        doc.scenes[2].rings[1].nudgeMs = -12;
        doc.scenes[2].rings[1].steps[0].ratchet = 4;
        check (songFromText ("A2 b8,C", doc) && doc.songLength == 3 && doc.song[1] == SongEntry { 1, 8 }, "order of scenes from text");
        check (songToText (doc) == "A2 B8 C", "order of scenes to text");
        const auto before = doc;
        check (! songFromText ("A2 X", doc) && ! songFromText ("A0", doc) && ! songFromText ("A99", doc) && doc == before, "wrong order of scenes is refused");
        doc.songOn = true;

        auto copy = makeDefaultDocument();
        copy.seed = doc.seed;
        auto active = 0;
        check (fromJson (toJson (doc, 3, 100.0), copy, active) && copy == doc && active == 3, "a file keeps everything");
        check (! fromJson ("hello", copy, active) && ! fromJson ("{\"a\":1}", copy, active) && copy == doc, "another file is refused");

        // A file as the web version writes it: a working copy that is in no scene, and steps in the long form.
        const juce::String web = R"({"bpm":90,"rings":[{"mode":"polyrhythm","length":3,"pulses":3,"rotation":0,"swing":0.58,"channel":5,"note":40,"sound":"click","scale":"off",
            "steps":[{"on":true,"velocity":0.8,"probability":0.5,"ratchet":2,"cond":"1:3","degree":0},[1,45,100,1,0,2],[0,80,100,1,0,0]]}],
            "scenes":[null,null],"activeScene":null,"song":{"on":false,"entries":[]}})";
        check (fromJson (web, copy, active) && active == 0, "a file of the web version opens");
        const auto& ring = copy.scenes[0].rings[0];
        check (ring.polyrhythm && ring.length == 3 && ring.swing == 58 && ring.channel == 5 && ring.sound == click
                   && ring.steps[0] == Step { 1, 80, 50, 2, 3, 0 } && ring.steps[1] == Step { 1, 45, 100, 1, 0, 2 }, "with the right steps");

        auto file = toMidiFile (doc.scenes[0], 124.0, 1);
        auto notes = 0;
        for (int t = 0; t < file.getNumTracks(); ++t)
            for (const auto* e : *file.getTrack (t))
                notes += e->message.isNoteOn();
        check (file.getNumTracks() == 5 && notes > 60, "MIDI file with one track per ring");
        juce::MemoryOutputStream out;
        juce::MidiFile again;
        check (file.writeTo (out, 1), "MIDI file can be written");
        juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
        check (again.readFrom (in) && again.getNumTracks() == 5, "and read back");
    }
    const auto turnOff = [] (Document& d) { d.scenes[0].rings[0].steps[0].on = 0; };
    {
        KringloopProcessor a, b;
        const auto start = a.getDocument();
        a.edit ("x", turnOff);
        check (! (a.getDocument() == start), "edit");
        a.undo();
        check (a.getDocument() == start && a.canRedo(), "undo");
        a.redo();
        a.selectScene (4);
        load (b, save (a));
        check (b.getDocument() == a.getDocument() && b.getScene() == 4, "the project keeps the pattern and the scene");
    }
    {
        KringloopProcessor a, b, c;
        a.edit ("x", turnOff);
        a.setLinkLetter (1);
        const auto pattern = a.getDocument();
        b.setLinkLetter (1);
        c.setLinkLetter (2);
        check (b.getDocument() == pattern && ! (c.getDocument() == pattern), "a linked copy takes over the pattern, another letter does not");
        const auto older = save (b);
        b.edit ("y", [] (Document& d) { d.scenes[0].rings[1].note = 77; });
        a.selectScene (2);
        check (a.getDocument().scenes[0].rings[1].note == 77 && b.getScene() == 2, "changes reach the linked copies");

        // The same project opened again. One copy was saved just before the last change.
        const auto newer = save (a);
        {
            KringloopProcessor other;      // still open: joins the live link and keeps the newest pattern
            load (other, older);
            check (other.getDocument().scenes[0].rings[1].note == 77, "an older copy does not overwrite a newer one");
        }
        for (auto* p : { &a, &b })
            p->setLinkLetter (0);
        check (a.getDocument() == b.getDocument(), "after unlinking both keep the pattern");
        KringloopProcessor d, e;
        load (d, older);
        load (e, newer);
        check (d.getLinkLetter() == 1 && d.getDocument().scenes[0].rings[1].note == 77 && d.getScene() == 2, "after reopening the newest pattern wins");
        e.edit ("z", [] (Document& doc) { doc.scenes[3].rings[0].note = 5; });
        check (d.getDocument().scenes[3].rings[0].note == 5, "and the copies are linked again");
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
