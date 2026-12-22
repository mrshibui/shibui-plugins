// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class LoopGuardEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit LoopGuardEditor (LoopGuardProcessor&);
    ~LoopGuardEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String describeLastBlocked() const;

    LoopGuardProcessor& guardProcessor;
    shibui::LookAndFeel look;

    juce::Slider window { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::ToggleButton noteOff { "Note Off" }, cc { "CC, same value" };
    juce::TextButton reset { "RESET" };
    juce::AudioProcessorValueTreeState::SliderAttachment windowAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment noteOffAttachment, ccAttachment;

    juce::Rectangle<int> display;
    juce::uint32 blockedSeen, midiSeen, countOffset = 0;
    float blockedLight = 0.0f, midiLight = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopGuardEditor)
};
