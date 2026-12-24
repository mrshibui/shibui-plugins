// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "Presets.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static float value (CanonProcessor& p, const char* id) { return p.parameters.getRawParameterValue (id)->load(); }
static void set (CanonProcessor& p, const char* id, float v)
{
    auto* parameter = p.parameters.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (v));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    {
        CanonProcessor a, b;
        a.applyPreset (5);
        check (value (a, "voice4On") > 0.5f && value (a, "voice4Mirror") > 0.5f && juce::roundToInt (value (a, "voice4Shift")) == -7
                   && juce::approximatelyEqual (value (a, "voice4Delay"), 12.0f), "a preset sets the voices");
        set (a, "key", 9);
        set (a, "scale", 2);
        juce::MemoryBlock state;
        a.getStateInformation (state);
        b.setStateInformation (state.getData(), (int) state.getSize());
        auto same = true;
        for (auto* p : a.getParameters())
            if (auto* q = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                same = same && juce::approximatelyEqual (q->getValue(), b.parameters.getParameter (q->paramID)->getValue());
        check (same, "the project keeps every setting");
        set (a, "scale", 0);
        a.applyPreset (3);
        check (juce::roundToInt (value (a, "voice2Shift")) == 7 && juce::roundToInt (value (a, "voice3Shift")) == -12, "presets fit a chromatic scale");
        set (a, "scale", 9);
        a.applyPreset (2);
        check (juce::roundToInt (value (a, "voice2Shift")) == 5 && juce::roundToInt (value (a, "voice3Shift")) == -5, "and a pentatonic one");
    }
    check (CanonProcessor::describeShift (0, 7) == "same" && CanonProcessor::describeShift (4, 7) == "+4 (5th)"
               && CanonProcessor::describeShift (-7, 7) == "-7 (1 oct)" && CanonProcessor::describeShift (9, 7) == "+9 (1 oct + 3rd)"
               && CanonProcessor::describeShift (7, 12) == "+7", "names of the steps");
    {
        CanonProcessor p;
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 3);
        p.processBlock (audio, midi);
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 9);
        p.processBlockBypassed (audio, midi);
        auto first = juce::String();
        for (const auto e : midi)
            first << (e.getMessage().isNoteOn() ? "+" : "-") << e.getMessage().getNoteNumber() << " ";
        check (first == "-60 +64 ", "bypass ends the voices and lets your notes through");
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
