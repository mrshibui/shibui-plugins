// SPDX-License-Identifier: GPL-3.0-only
// Usage: ruimteplan_preview <output.png>
//        ruimteplan_preview --linked                   checks copies that share the stage
//        ruimteplan_preview --play <seating number, or 0 for no plug-in> <output.wav> <code>=<input.wav> ...
//                                                      plays every file from its seat, such as V1=violins.wav
#include "PluginEditor.h"
#include <iostream>

using Copies = std::vector<std::unique_ptr<RuimteplanProcessor>>;

static juce::File fileFrom (const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile (path); }

static int sectionFrom (const juce::String& code)
{
    for (size_t i = 0; i < sections.size(); ++i)
        if (code == sections[i].code)
            return (int) i;
    return -1;
}

static int drawWindow (const juce::File& file)
{
    Copies copies;
    for (const auto* code : { "V2", "V1", "VA", "VC", "CB", "FL", "OB", "HN", "TP", "TB", "TI", "HP" })
    {
        copies.push_back (std::make_unique<RuimteplanProcessor>());
        copies.back()->chooseSection (sectionFrom (code));
    }
    copies[0]->set ("source", 1.0f);
    copies[0]->takeSeat (1);
    copies[3]->takeSeat (1);
    copies[4]->takeSeat (1);
    copies[11]->takeSeat (1);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { copies[0]->createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

static int play (int seating, const juce::File& output, const juce::StringArray& inputs)
{
    juce::WavAudioFormat wav;
    juce::AudioBuffer<float> mix;
    double sampleRate = 48000.0;
    for (const auto& input : inputs)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader {
            wav.createReaderFor (fileFrom (input.fromFirstOccurrenceOf ("=", false, false)).createInputStream().release(), true) };
        const auto section = sectionFrom (input.upToFirstOccurrenceOf ("=", false, false));
        if (reader == nullptr || section < 0)
            return 1;
        sampleRate = reader->sampleRate;
        const auto length = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> audio (2, length);
        reader->read (&audio, 0, length, 0, true, true);
        if (seating > 0)
        {
            RuimteplanProcessor processor;
            processor.chooseSection (section);
            processor.takeSeat (seating - 1);
            processor.setRateAndBufferSizeDetails (sampleRate, 512);
            processor.prepareToPlay (sampleRate, 512);
            for (int start = 0; start < length; start += 512)
            {
                juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, start, juce::jmin (512, length - start));
                juce::MidiBuffer midi;
                processor.processBlock (block, midi);
            }
        }
        if (mix.getNumSamples() < length)
            mix.setSize (2, length, true, true);
        for (int c = 0; c < 2; ++c)
            mix.addFrom (c, 0, audio, c, 0, length);
    }
    output.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = output.createOutputStream();
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (24));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (mix, 0, mix.getNumSamples()) ? 0 : 1;
}

//======================================================================================================
static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << "\n";
    failures += ok ? 0 : 1;
}

static int checkLinked()
{
    const auto isAt = [] (RuimteplanProcessor& p, Seat seat)
    { return std::abs (p.value ("x") - seat.x) < 0.05f && std::abs (p.value ("depth") - seat.depth) < 0.05f; };

    auto first = std::make_unique<RuimteplanProcessor>();
    first->chooseSection (0);
    check (isAt (*first, sections[0].modern), "a section takes its seat");
    first->set ("hall", 3.0f);
    first->set ("decay", 70.0f);

    auto second = std::make_unique<RuimteplanProcessor>();
    check (juce::roundToInt (second->value ("hall")) == 3 && std::abs (second->value ("decay") - 70.0f) < 0.1f, "a new copy joins the others in their hall");
    second->chooseSection (1);
    check (first->findSeating() == 0, "both in the modern seating");
    first->forAll ([] (RuimteplanProcessor& p) { p.takeSeat (1); });
    check (isAt (*second, sections[1].antiphonal) && second->findSeating() == 1, "one window moves the others");
    RuimteplanProcessor third;
    third.chooseSection (3);
    check (isAt (third, sections[3].antiphonal), "a new section follows the seating of the others");

    third.set ("link", 0.0f);
    first->setForAll ("hall", 1.0f);
    check (juce::roundToInt (second->value ("hall")) == 1 && juce::roundToInt (third.value ("hall")) == 3, "a copy without link keeps its own hall");
    first->set ("x", 3.0f);
    check (first->findSeating() == -1, "somebody who moved makes it an own seating");

    // A recorded section stays untouched until it moves.
    second->chooseSection (1);
    second->takeSeat (0);
    second->set ("source", 1.0f);
    check (StageEngine::isOnSeat (second->currentSettings()) && second->getTailLengthSeconds() < 0.1, "a recorded section on its seat has no hall of ours");
    second->takeSeat (1);
    check (! StageEngine::isOnSeat (second->currentSettings()), "and moves from there");

    // The window, also while another copy disappears and with the menus as the user sees them.
    const std::unique_ptr<juce::AudioProcessorEditor> editor { second->createEditor() };
    juce::StringArray shown;
    for (auto* child : editor->getChildren())
        if (const auto* menu = dynamic_cast<juce::ComboBox*> (child))
            shown.add (menu->getText().isEmpty() ? menu->getTextWhenNothingSelected() : menu->getText());
    check (shown.joinIntoString (", ") == "Violins 2, Recorded on its seat, Own seating, Concert hall", "the menus show " + shown.joinIntoString (", "));
    first.reset();
    editor->createComponentSnapshot (editor->getLocalBounds());
    check (second->findSeating() == 1, "a copy that is removed leaves the stage");

    // Dragging with the mouse in the window of one copy moves the section of another.
    third.set ("link", 1.0f);
    for (auto* child : editor->getChildren())
        if (auto* stage = dynamic_cast<StageView*> (child))
        {
            const auto metre = (float) stage->getWidth() / 22.0f;
            const auto at = [&] (float x, float depth)
            { return juce::Point<float> ((float) stage->getWidth() * 0.5f + x * metre, (float) stage->getHeight() - (depth + 3.9f) * metre); };
            const auto event = [&] (juce::Point<float> p)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier,
                                         0.0f, 0.0f, 0.0f, 0.0f, 0.0f, stage, stage, now, p, now, 1, true);
            };
            const auto seat = sections[3].antiphonal;
            stage->mouseDown (event (at (seat.x, seat.depth)));
            stage->mouseDrag (event (at (0.0f, 11.0f)));
            stage->mouseUp (event (at (0.0f, 11.0f)));
            check (isAt (third, { 0.0f, 11.0f }), "dragging moves another section");
            stage->mouseDown (event (at (0.0f, 11.0f)));
            stage->mouseDrag (event (at (30.0f, -30.0f)));
            stage->mouseUp (event (at (30.0f, -30.0f)));
            check (isAt (third, { 10.0f, 0.5f }), "and stops at the edge of the stage");
        }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << "\n";
    return failures == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray arguments;
    for (int i = 1; i < argc; ++i)
        arguments.add (juce::String::fromUTF8 (argv[i]));
    if (arguments[0] == "--linked") return checkLinked();
    if (arguments[0] == "--play" && arguments.size() > 3)
    {
        const auto seating = arguments[1].getIntValue();
        const auto output = fileFrom (arguments[2]);
        arguments.removeRange (0, 3);
        return play (juce::jlimit (0, (int) seatings.size(), seating), output, arguments);
    }
    if (arguments.size() == 1) return drawWindow (fileFrom (arguments[0]));
    return 2;
}
