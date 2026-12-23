// SPDX-License-Identifier: GPL-3.0-only
// Tests of saving, bypass and the window. Usage for a picture of the window: articulation_processor_tests <output.png>
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MidiBuffer process (ArticulationProcessor& p, juce::MidiBuffer midi = {}, bool bypassed = false)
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

static void prepare (ArticulationProcessor& p)
{
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
}

static int drawWindow (const juce::File& file)
{
    ArticulationProcessor p;
    prepare (p);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
    process (p, one (noteOn (60)));
    for (int i = 0; i < 10; ++i)
        process (p);
    process (p, one (juce::MidiMessage::noteOff (1, 60)));
    for (int i = 0; i < 30; ++i)
        process (p);
    juce::Timer::callAfterDelay (300, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });   // lets the lamps light up
    juce::MessageManager::getInstance()->runDispatchLoop();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return drawWindow (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])));

    {
        ArticulationProcessor a, b;
        check (a.getSettings() == articulation::Settings(), "The parameters start at the default settings");
        const std::pair<const char*, int> changes[] { { "family", 2 }, { "firstKey", 12 }, { "legatoKey", -1 }, { "longKey", 23 }, { "shortKey", 7 },
            { "veryShortKey", 8 }, { "softShortKey", 9 }, { "shortMs", 333 }, { "veryShortMs", 44 }, { "softBelow", 99 }, { "live", 1 }, { "legatoStart", 0 } };
        for (const auto& [id, value] : changes)
        {
            auto* parameter = a.parameters.getParameter (id);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) value));
        }
        const articulation::Settings wanted { 12, { -1, 23, 7, 8, 9 }, 333, 44, 99, true, false };
        check (a.getSettings() == wanted, "Every parameter reaches its setting");
        juce::MemoryBlock state;
        a.getStateInformation (state);
        b.setStateInformation (state.getData(), (int) state.getSize());
        check (b.getSettings() == wanted && b.getFamily() == 2, "Saving and opening keeps all settings");
        b.setStateInformation ("nonsense", 8);
        check (b.getSettings() == wanted, "Damaged settings are ignored");
    }
    {
        ArticulationProcessor p;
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
        auto all = true;
        for (size_t i = 0; i < articulation::families.size(); ++i)
            all = press (articulation::families[i].name) && all
                  && p.getFamily() == (int) i && p.getSettings().keys == articulation::families[i].keys;
        check (all, "The buttons at the top set the keyswitches");
        check (press ("LOOK AHEAD") && p.getSettings().live && press ("LIVE") && ! p.getSettings().live, "The timing button works");
        check (press ("LEGATO") && ! p.getSettings().legatoStart, "The button for a held note works");
    }
    {
        ArticulationProcessor p;
        prepare (p);
        auto ons = 0, offs = 0;
        const auto count = [&] (const juce::MidiBuffer& midi)
        {
            for (const auto event : midi)
            {
                ons += event.getMessage().isNoteOn();
                offs += event.getMessage().isNoteOff();
            }
        };
        count (process (p, one (noteOn (60))));
        for (int i = 0; i < 20; ++i)
            count (process (p));
        check (ons == 2 && p.getLastNote().way == articulation::legato && p.getLastNote().count == 1, "The window hears about the note");
        count (process (p, {}, true));
        check (offs == 2, "Bypass ends the note and the keyswitch");
        check (process (p, one (noteOn (60)), true).getNumEvents() == 1, "and lets new notes through as they are");
        check (process (p, one (juce::MidiMessage::noteOff (1, 60))).getNumEvents() == 0, "After bypass the delay is back");
        auto late = 0;
        for (int i = 0; i < 20; ++i)
            late += process (p).getNumEvents();
        check (late == 1, "and a note that began in bypass still ends");
    }
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<ArticulationProcessor> (defaults, changing, first);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
