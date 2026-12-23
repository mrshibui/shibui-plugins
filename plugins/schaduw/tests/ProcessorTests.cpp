// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include "Presets.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    {
        SchaduwProcessor p;
        const auto s = p.readSettings();
        const schaduw::Settings d;
        check (s.on && ! s.melodyToo && s.channel == -1 && s.follow == d.follow && s.low == d.low && s.high == d.high && s.margin == d.margin
                   && juce::approximatelyEqual (s.laterMs, d.laterMs) && std::abs (s.velocity - d.velocity) < 0.001
                   && std::abs (s.dynamics - d.dynamics) < 0.001, "the defaults");
        p.applyPreset (0);
        const auto first = p.readSettings();
        check (first.low == s.low && first.high == s.high && first.margin == s.margin && first.shift == s.shift
                   && std::abs (first.velocity - s.velocity) < 0.001 && std::abs (first.dynamics - s.dynamics) < 0.001, "the first preset is the default");
    }
    auto exact = true;
    for (size_t i = 0; i < schaduw::presets.size(); ++i)
    {
        SchaduwProcessor a;
        a.applyPreset ((int) i);
        const auto s = a.readSettings();
        const auto& p = schaduw::presets[i];
        exact = exact && s.follow == p.follow && s.low == p.low && s.high == p.high && s.margin == p.margin && s.fromVelocity == p.fromVelocity
             && juce::roundToInt (s.skipMs) == p.skipMs && s.shift == p.shift && juce::roundToInt (s.laterMs) == p.laterMs
             && juce::roundToInt (s.velocity * 100.0) == p.velocity && juce::roundToInt (s.dynamics * 100.0) == p.dynamics;
    }
    check (exact, "every preset sets every value");
    {
        SchaduwProcessor a, b;
        auto step = 0.0f;
        for (auto* p : a.getParameters())
            p->setValueNotifyingHost (step = std::fmod (step + 0.37f, 1.0f));
        juce::MemoryBlock state;
        a.getStateInformation (state);
        b.setStateInformation (state.getData(), (int) state.getSize());
        auto same = true;
        for (int i = 0; i < a.getParameters().size(); ++i)
            same = same && a.getParameters()[i]->getCurrentValueAsText() == b.getParameters()[i]->getCurrentValueAsText();
        check (same, "the project keeps every setting");
        const char junk[] = "not a project";
        b.setStateInformation (junk, sizeof (junk));
        check (a.getParameters()[4]->getCurrentValueAsText() == b.getParameters()[4]->getCurrentValueAsText(), "damaged data changes nothing");
    }
    check (SchaduwProcessor::describeShift (0) == "same pitch" && SchaduwProcessor::describeShift (-12) == "-12 (1 oct)"
               && SchaduwProcessor::describeShift (7) == "+7", "names of the pitch");
    {
        SchaduwProcessor p;
        p.setRateAndBufferSizeDetails (48000.0, 4800);
        p.prepareToPlay (48000.0, 4800);
        juce::AudioBuffer<float> audio (2, 4800);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 76, (juce::uint8) 100), 3);
        p.processBlock (audio, midi);
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 9);
        p.processBlockBypassed (audio, midi);
        juce::String heard;
        for (const auto e : midi)
            heard << (e.getMessage().isNoteOn() ? "+" : "-") << e.getMessage().getNoteNumber() << " ";
        check (heard == "-76 +64 ", "bypass ends the shadow and lets your notes through");
    }
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<SchaduwProcessor> (defaults, changing, first);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
