// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class MorphEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MorphEditor (MorphProcessor&);
    ~MorphEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();
    void refreshPorts();
    void showPosition();
    static void fill (juce::ComboBox&, const std::vector<recall::Port>&, const recall::Port& chosen);

    MorphProcessor& morphProcessor;
    struct Look final : shibui::LookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (12.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
    } look;

    juce::Slider slider;
    juce::TextButton storeA { "STORE A" }, storeB { "STORE B" }, swap { "SWAP" }, go { "GO" }, send { "SEND" };
    juce::ComboBox moves, bars, curve, pitch, synth, unit, part, output, input, speed;
    juce::ToggleButton sendOnOpen { "Send on opening" };

    std::vector<recall::Port> outputs, inputs;
    MorphEngine::View view;
    juce::Rectangle<int> display;
    double shownPosition = -1.0;
    int ticks = 0;
    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphEditor)
};
