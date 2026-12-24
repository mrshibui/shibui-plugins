// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class TotalRecallEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TotalRecallEditor (TotalRecallProcessor&);
    ~TotalRecallEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();
    void refreshPorts();
    static void fill (juce::ComboBox&, const std::vector<recall::Port>&, const recall::Port& chosen);

    TotalRecallProcessor& recallProcessor;
    struct Look final : shibui::LookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
    } look;

    juce::ComboBox synth, unit, output, input;
    juce::TextButton store { "STORE" }, send { "SEND" };
    juce::ToggleButton sendOnOpen { "Send when the project opens" };

    std::vector<recall::Port> outputs, inputs;
    RecallEngine::View view;
    juce::Rectangle<int> display;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TotalRecallEditor)
};
