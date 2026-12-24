// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

// The stage from above, with every linked section. The conductor is at the bottom, as you see an orchestra.
class StageView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StageView (RuimteplanProcessor&);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::Point<float> toScreen (float x, float depth) const;
    float metre() const { return (float) getWidth() / 22.0f; }
    juce::Rectangle<float> shapeOf (const RuimteplanProcessor&) const;
    RuimteplanProcessor* find (juce::Point<float>);      // this section first, then the others from front to back
    bool isAlive (RuimteplanProcessor*);
    void drawSection (juce::Graphics&, RuimteplanProcessor&) const;

    RuimteplanProcessor& own;
    RuimteplanProcessor* dragged = nullptr;              // only used after isAlive()
    juce::Point<float> grip;
};

class RuimteplanEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RuimteplanEditor (RuimteplanProcessor&);
    ~RuimteplanEditor() override;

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
        Control (RuimteplanEditor&, const char* id, const char* caption, const char* tip, bool shared);
        juce::RangedAudioParameter& parameter;
        juce::String caption;
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    void timerCallback() override;

    RuimteplanProcessor& plan;
    Look look;
    juce::TooltipWindow tooltips { this };
    StageView stageView;
    std::array<std::unique_ptr<Control>, 8> controls;    // row by row
    juce::ComboBox sectionMenu, sourceMenu, seatingMenu, hallMenu;
    juce::ToggleButton linkButton { "Link sections" };
    juce::AudioProcessorValueTreeState::ButtonAttachment linkAttachment;
    juce::TextButton seatButton { "SEAT IS HERE" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RuimteplanEditor)
};
