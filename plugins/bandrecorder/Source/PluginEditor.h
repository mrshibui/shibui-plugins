// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class BandrecorderEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BandrecorderEditor (BandrecorderProcessor&);
    ~BandrecorderEditor() override;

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
        Control (BandrecorderEditor&, const char* id, const char* caption, const char* tip);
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
    void drawReels (juce::Graphics&, juce::Rectangle<float>) const;
    void drawMeter (juce::Graphics&, juce::Rectangle<float>) const;

    BandrecorderProcessor& recorder;
    Look look;
    juce::TooltipWindow tooltips { this };

    std::array<std::unique_ptr<Control>, 8> controls;   // left column first, then the right column
    Menu presetMenu { presets }, speedMenu { TapeMachine::speeds };
    juce::AudioProcessorValueTreeState::ComboBoxAttachment speedAttachment;

    juce::Rectangle<int> display, picture;
    std::array<float, 2> shownDb { -90.0f, -90.0f };
    float turn = 0.0f;   // of the reels, in radians

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BandrecorderEditor)
};
