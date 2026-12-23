// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class AdemEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AdemEditor (AdemProcessor&);
    ~AdemEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;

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
    void drawSwell (juce::Graphics&, juce::Rectangle<int>);

    AdemProcessor& ademProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<Control, 11> controls;
    std::array<Switch, 4> switches;
    std::array<juce::TextButton, shapePresets.size()> presets;

    juce::Rectangle<int> display;
    float noteLight;
    std::pair<conductor::Follower::Status, float> arcShown { conductor::Follower::Status::off, -1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdemEditor)
};
