// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"
#include <deque>
#include <functional>

class SchaduwEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SchaduwEditor (SchaduwProcessor&);
    ~SchaduwEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void update();                           // takes in the played notes; the timer calls it

private:
    using State = juce::AudioProcessorValueTreeState;

    struct Look final : shibui::LookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (12.5f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
    };

    struct Row
    {
        juce::String caption;
        std::function<juce::String (int)> describe;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        std::unique_ptr<State::SliderAttachment> attachment;
        juce::Rectangle<int> captionArea, valueArea;
    };

    struct ShownNote { bool shadow; int note; double begin, end; };

    void timerCallback() override { update(); }
    void showPresets();
    void drawNotes (juce::Graphics&, juce::Rectangle<int>) const;

    SchaduwProcessor& schaduwProcessor;
    Look look;
    juce::TooltipWindow tooltips { this, 600 };

    juce::ToggleButton on { "Shadow" };
    std::unique_ptr<State::ButtonAttachment> onAttachment;
    juce::TextButton presetButton { "PRESETS" };
    juce::ComboBox follow, plays, channel;
    std::vector<std::unique_ptr<State::ComboBoxAttachment>> comboAttachments;
    std::array<Row, 9> rows;                 // five about which notes, then four about the sound

    juce::Rectangle<int> display;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;
    std::deque<ShownNote> notes;
    double time = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SchaduwEditor)
};
