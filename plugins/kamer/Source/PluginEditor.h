// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class KamerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KamerEditor (KamerProcessor&);
    ~KamerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // The shared look, plus menus in the colours of the display.
    struct Look final : shibui::LookAndFeel
    {
        Look();
        void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    };

    struct Control
    {
        Control (KamerEditor&, const char* id, const char* caption, const char* tip);
        juce::RangedAudioParameter& parameter;
        juce::String caption;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    struct Menu : juce::ComboBox
    {
        template <typename List> explicit Menu (const List& list)
        {
            for (size_t i = 0; i < list.size(); ++i)
                addItem (list[i].name, (int) i + 1);
        }
    };

    void timerCallback() override;
    void drawFloorPlan (juce::Graphics&, juce::Rectangle<float>) const;

    KamerProcessor& kamer;
    Look look;
    juce::TooltipWindow tooltips { this };

    std::array<std::unique_ptr<Control>, 10> controls;   // left column first, then the right column
    Menu presetMenu { presets }, roomMenu { rooms }, speakerMenu { speakers };
    juce::AudioProcessorValueTreeState::ComboBoxAttachment roomAttachment, speakerAttachment;

    juce::Rectangle<int> display;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KamerEditor)
};
