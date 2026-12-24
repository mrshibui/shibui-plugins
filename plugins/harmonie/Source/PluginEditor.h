// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class HarmonieEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit HarmonieEditor (HarmonieProcessor&);
    ~HarmonieEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;

    struct Choice
    {
        const char* id;
        const char* caption;
        const char* tooltip;
        juce::TextButton button;
    };
    struct Control
    {
        const char* id;
        const char* caption;
        const char* unit;
        const char* tooltip;
        juce::Slider slider;
        std::unique_ptr<State::SliderAttachment> attachment;
    };
    struct Switch
    {
        const char* id;
        const char* caption;
        const char* tooltip;
        juce::ToggleButton button;
        std::unique_ptr<State::ButtonAttachment> attachment;
    };

    void timerCallback() override;
    void refresh();
    void drawChords (juce::Graphics&, juce::Rectangle<int>);
    void drawKeyboard (juce::Graphics&, juce::Rectangle<int>);
    void chooseChord (int degree);
    void showMenu (juce::Component& target, juce::PopupMenu&, const juce::String& id);

    HarmonieProcessor& harmonieProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<juce::TextButton, stylePresets.size()> presets;
    std::array<Choice, 5> choices;
    std::array<juce::TextButton, harmonie::numDegrees> chords;
    std::array<Control, 6> controls;
    std::array<Switch, 4> switches;

    harmonie::Settings settings;
    HarmonieProcessor::Shown shown;
    juce::Rectangle<int> display;
    float noteLight = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonieEditor)
};
