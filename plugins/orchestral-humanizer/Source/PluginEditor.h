// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class HumanizerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit HumanizerEditor (HumanizerProcessor&);
    ~HumanizerEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Control
    {
        const char* id;
        const char* caption;
        const char* unit;
        const char* tooltip;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void drawNotes (juce::Graphics&, juce::Rectangle<int>);

    HumanizerProcessor& humanizerProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<Control, 11> controls;
    std::array<juce::TextButton, sectionPresets.size()> sections;

    juce::Rectangle<int> display;
    std::array<float, HumanizerProcessor::numDots> glow {};
    juce::uint32 notesSeen;
    float noteLight = 0.0f;
    conductor::Follower::Status arcStatus = conductor::Follower::Status::off;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HumanizerEditor)
};
