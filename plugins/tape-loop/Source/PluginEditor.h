// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class TapeLoopEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TapeLoopEditor (TapeLoopProcessor&);
    ~TapeLoopEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // The shared look, plus a lit state for buttons that stay down and a menu in the colours of the display.
    struct Look final : shibui::LookAndFeel
    {
        Look();
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
        void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    };

    struct Control
    {
        Control (TapeLoopEditor&, const char* id, const char* caption, const char* tip);
        juce::RangedAudioParameter& parameter;
        juce::String caption;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    void timerCallback() override;
    void showSync (bool synced);
    void drawTape (juce::Graphics&, juce::Rectangle<float>) const;

    TapeLoopProcessor& tape;
    Look look;
    juce::TooltipWindow tooltips { this };

    std::array<std::unique_ptr<Control>, 11> controls;   // loop in bars, loop in seconds, rest of the left column, right column
    juce::TextButton bars { "TEMPO" }, free { "SECONDS" }, erase { "ERASE TAPE" };
    juce::ToggleButton record { "Record" };
    juce::ComboBox presetMenu;
    juce::ParameterAttachment syncAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment recordAttachment;

    juce::Rectangle<int> display;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeLoopEditor)
};
