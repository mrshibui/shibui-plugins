// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

// The arc, to draw in. Click to add a point, drag to move it, double-click to remove it.
class ArcView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ArcView (DirigentProcessor&, const shibui::LookAndFeel&);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    void change (const ArcPoints&);      // as one step for undo()
    void undo();
    bool canUndo() const { return ! history.empty(); }

private:
    juce::Rectangle<float> field() const;
    juce::Point<float> toScreen (ArcPoint) const;
    ArcPoint toArc (juce::Point<float>) const;
    int findPoint (juce::Point<float>) const;
    void remember (const ArcPoints&);
    void tellHost();

    DirigentProcessor& processor;
    const shibui::LookAndFeel& look;
    std::vector<ArcPoints> history;
    ArcPoints before;
    int dragged = -1, hovered = -1;
    bool wasAdded = false;
};

class DirigentEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DirigentEditor (DirigentProcessor&);
    ~DirigentEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;

    struct Control
    {
        const char* id;
        const char* caption;
        const char* unit;
        const char* tooltip;
        juce::Slider slider;
        std::unique_ptr<State::SliderAttachment> attachment;
    };

    void timerCallback() override;

    DirigentProcessor& dirigentProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    ArcView arc;
    std::array<Control, 3> controls;
    juce::ToggleButton conduct;
    std::unique_ptr<State::ButtonAttachment> conductAttachment;
    std::array<juce::TextButton, 4> presets;
    juce::TextButton undo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DirigentEditor)
};
