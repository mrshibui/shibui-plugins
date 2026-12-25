// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class TuneCheckerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TuneCheckerEditor (TuneCheckerProcessor&);
    ~TuneCheckerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();
    void refreshPorts();
    void paintTuner (juce::Graphics&, juce::Rectangle<int>);
    void paintVoices (juce::Graphics&, juce::Rectangle<int>);
    juce::Colour colourFor (double cents) const;

    TuneCheckerProcessor& checker;
    struct Look final : shibui::LookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        juce::Font getLabelFont (juce::Label&) override { return monoFont (13.0f); }
    } look;

    juce::Slider limit, reference;
    juce::ComboBox output, channel;
    juce::TextButton check { "CHECK VOICES" }, clear { "CLEAR" };
    juce::AudioProcessorValueTreeState::SliderAttachment limitAttachment, referenceAttachment;

    std::vector<recall::Port> outputs;
    tune::Engine::View view;
    double shownLimit = 0.0;
    juce::Rectangle<int> tuner, voices;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TuneCheckerEditor)
};
