// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class BevriesEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BevriesEditor (BevriesProcessor&);
    ~BevriesEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // The shared look, plus a lit state for the Freeze button and a menu in the colours of the display.
    struct Look final : shibui::LookAndFeel
    {
        Look();
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int) override { return displayFont (14.0f, 0.14f); }
        void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    };

    struct Control
    {
        Control (BevriesEditor&, const char* id, const char* caption, const char* tip);
        juce::RangedAudioParameter& parameter;
        juce::String caption;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    void timerCallback() override;
    void drawCloud (juce::Graphics&, juce::Rectangle<float>) const;

    BevriesProcessor& bevries;
    Look look;
    juce::TooltipWindow tooltips { this };

    std::array<std::unique_ptr<Control>, 11> controls;   // six in the left column, five in the right
    juce::TextButton freeze { "FREEZE" };
    juce::ToggleButton follow { "Follow attacks" }, replace { "Mute input" };
    juce::ComboBox presetMenu;
    juce::AudioProcessorValueTreeState::ButtonAttachment freezeAttachment, followAttachment, replaceAttachment;

    juce::Rectangle<int> display;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BevriesEditor)
};
