// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class ArchiveSoundEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ArchiveSoundEditor (ArchiveSoundProcessor&);
    ~ArchiveSoundEditor() override;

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
        Control (ArchiveSoundEditor&, const char* id, const char* caption, const char* tip);
        juce::RangedAudioParameter& parameter;
        juce::String caption;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    void timerCallback() override;
    void drawCurve (juce::Graphics&, juce::Rectangle<float>) const;

    ArchiveSoundProcessor& archive;
    Look look;
    juce::TooltipWindow tooltips { this };

    std::array<std::unique_ptr<Control>, 14> controls;   // left column first, then the right column
    juce::TextButton record { "78 RPM" }, radio { "RADIO" }, film { "FILM" };
    juce::ToggleButton mono { "Mono" };
    juce::ComboBox presetMenu;
    juce::ParameterAttachment mediumAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment monoAttachment;

    juce::Rectangle<int> display;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArchiveSoundEditor)
};
