// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class ArticulationEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ArticulationEditor (ArticulationProcessor&);
    ~ArticulationEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();
    void set (const juce::String& id, int value);
    void chooseFamily (int);
    void chooseKey (int way);
    juce::String describeKey (int offset) const;

    ArticulationProcessor& articulationProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<juce::TextButton, articulation::families.size()> families;
    std::array<juce::TextButton, articulation::numWays> keys;
    juce::Slider shortMs, veryShortMs, softBelow, firstKey;
    juce::TextButton timing, lineStart;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> attachments;

    articulation::Settings shownSettings;
    int shownFamily = 0;
    ArticulationProcessor::LastNote lastNote {};
    std::array<juce::Rectangle<int>, articulation::numWays> rows;
    std::array<float, articulation::numWays> lights {};
    juce::Rectangle<int> status;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArticulationEditor)
};
