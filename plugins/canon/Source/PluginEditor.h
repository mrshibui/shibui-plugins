// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"
#include <deque>

class CanonEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CanonEditor (CanonProcessor&);
    ~CanonEditor() override;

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

    struct VoiceRow
    {
        juce::ToggleButton on, mirror { "Mirror" };
        juce::Slider delay { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox },
                     shift { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox },
                     level { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        std::unique_ptr<State::ButtonAttachment> onAttachment, mirrorAttachment;
        std::unique_ptr<State::SliderAttachment> delayAttachment, shiftAttachment, levelAttachment;
        juce::Rectangle<int> area;
    };

    struct ShownNote { int voice, note; double begin, end; };

    void timerCallback() override { update(); }
    void showPresets();
    void drawNotes (juce::Graphics&, juce::Rectangle<int>) const;

    CanonProcessor& canonProcessor;
    Look look;
    juce::TooltipWindow tooltips { this, 600 };

    juce::TextButton presetButton { "PRESETS" };
    std::array<VoiceRow, canon::numVoices> rows;
    juce::ComboBox key, scale, channels, plays;
    juce::Slider axis { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::vector<std::unique_ptr<State::ComboBoxAttachment>> comboAttachments;
    std::unique_ptr<State::SliderAttachment> axisAttachment;

    juce::Rectangle<int> display;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;
    std::deque<ShownNote> notes;
    double beat = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CanonEditor)
};
