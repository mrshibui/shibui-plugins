// SPDX-License-Identifier: GPL-3.0-only
// Tests of saving, bypass and the window. Usage for a picture of the window: stemming_processor_tests <output.png>
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include <iostream>

using namespace stemming;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MidiBuffer process (StemmingProcessor& p, juce::MidiBuffer midi = {}, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 512);
    bypassed ? p.processBlockBypassed (audio, midi) : p.processBlock (audio, midi);
    return midi;
}

static juce::MidiBuffer one (const juce::MidiMessage& m)
{
    juce::MidiBuffer midi;
    midi.addEvent (m, 0);
    return midi;
}

static juce::MidiMessage noteOn (int key) { return juce::MidiMessage::noteOn (1, key, (juce::uint8) 80); }

static void prepare (StemmingProcessor& p)
{
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
}

static void set (StemmingProcessor& p, const juce::String& id, float value)
{
    auto* parameter = p.parameters.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

static int drawWindow (const juce::File& file, float method)
{
    StemmingProcessor p;
    prepare (p);
    set (p, "method", method);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
    for (const auto key : { 60, 64, 67 })
        process (p, one (noteOn (key)));
    juce::Timer::callAfterDelay (400, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
    juce::MessageManager::getInstance()->runDispatchLoop();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

static bool near (double a, double b) { return std::abs (a - b) < 0.06; }     // a parameter has steps of 0.1

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return drawWindow (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])),
                           argc > 2 ? juce::String (argv[2]).getFloatValue() : 1.0f);

    {
        StemmingProcessor a, b;
        check (a.getTuningName() == "MEANTONE 1/4" && a.getSettings().method == Method::oneLine && a.getSettings().range == 2
               && near (a.getPitch(), 440), "It starts with quarter-comma meantone, one line, a range of 2 and 440 Hz");
        set (a, "key", 2);
        set (a, "pitch", 415);
        set (a, "method", 1);
        set (a, "lineRange", 7);
        set (a, "chordRange", 24);
        Cents own {};
        for (size_t i = 0; i < 12; ++i)
            own[i] = (double) i * 8.0 - 44.0;
        a.setOwnTuning ("My file", own);
        juce::MemoryBlock state;
        a.getStateInformation (state);
        b.setStateInformation (state.getData(), (int) state.getSize());
        const auto same = [&]
        {
            auto ok = b.getTuning() == ownTuning && b.getKey() == 2 && near (b.getPitch(), 415) && b.getTuningName() == "My file"
                      && b.getSettings() == a.getSettings() && b.getSettings().range == 24 && b.getSettings().method == Method::chords;
            for (size_t i = 0; i < 12; ++i)
                ok = ok && near (b.getCents()[i], own[i]);
            return ok;
        };
        check (same(), "Saving and opening keeps all settings");
        b.setStateInformation ("nonsense", 8);
        check (same(), "Damaged settings are ignored");
        check (near (b.getFrequencies()[69], 415 * std::exp2 (own[9] / 1200)), "The A for MTS-ESP is right");
    }
    {
        StemmingProcessor p;
        const auto before = p.getCents();
        p.setOwnNote (4, 12.0);
        auto ok = p.getTuning() == ownTuning && near (p.getCents()[4], 12);
        for (size_t i = 0; i < 12; ++i)
            ok = ok && (i == 4 || near (p.getCents()[i], before[i]));
        check (ok, "Changing one note of a preset keeps the others");
    }
    {
        StemmingProcessor p;
        prepare (p);
        const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
        const auto press = [&editor] (const juce::String& text)
        {
            for (auto* child : editor->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == text)
                {
                    button->onClick();
                    return true;
                }
            return false;
        };
        auto ok = true;
        for (int i = 0; i < numPresets; ++i)
            ok = press (presets()[(size_t) i].name) && p.getTuning() == i && ok;
        check (ok && press ("OWN") && p.getTuning() == ownTuning, "The buttons choose the tuning");
        check (press ("CHORDS (MPE)") && p.getSettings().method == Method::chords && p.getSettings().range == 48
               && press ("MTS-ESP") && p.getSettings().method == Method::session
               && press ("ONE LINE") && p.getSettings().method == Method::oneLine && p.getSettings().range == 2, "The buttons choose the method");
    }
    {
        StemmingProcessor p;
        prepare (p);
        process (p, one (noteOn (60)));
        check (p.getSoundingNotes() == 1, "The window hears about the note");
        auto off = 0, centred = 0;
        for (const auto event : process (p, {}, true))
        {
            off += event.getMessage().isNoteOff();
            centred += event.getMessage().isPitchWheel() && event.getMessage().getPitchWheelValue() == 8192;
        }
        check (off == 1 && centred == 1, "Bypass ends the note and puts the bend back");
        check (process (p, one (noteOn (60)), true).getNumEvents() == 1, "and lets new notes through as they are");
        check (process (p, one (juce::MidiMessage::noteOff (1, 60))).getNumEvents() == 1, "A note that began in bypass still ends");
    }
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<StemmingProcessor> (defaults, changing, first, true);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
