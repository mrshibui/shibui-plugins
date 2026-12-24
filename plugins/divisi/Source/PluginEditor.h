// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

// The range of a section on a piano roll of one line, with the notes that sound now. Drag an end to change the range.
class RangeStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    RangeStrip (DivisiProcessor& p, const juce::Font& f, int s) : divisiProcessor (p), font (f), section (s) {}

    static constexpr int lowest = 21, highest = 108;       // the keys of a piano
    static float xOf (float pitch, float width) { return (pitch - (float) lowest) / (float) (highest - lowest + 1) * width; }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = 0; repaint(); }

private:
    DivisiProcessor& divisiProcessor;
    juce::Font font;
    int section, dragging = 0;         // -1 = low end, 1 = high end
};

class DivisiEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DivisiEditor (DivisiProcessor&);
    ~DivisiEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::TextButton role, channel;
        std::unique_ptr<RangeStrip> range;
    };

    void timerCallback() override;
    void refresh();
    void showMenu (juce::Component& target, const juce::StringArray& items, int current, std::function<void (int)> choose);
    juce::String sectionName (int) const;

    DivisiProcessor& divisiProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<juce::TextButton, divisi::families.size()> families;
    std::array<Row, divisi::numSections> rows;
    juce::TextButton doubling, maxNotes, link, plays;
    juce::Slider window, keyswitches;

    divisi::Settings shownSettings;
    int shownPart = 0, shownLetter = 0;
    juce::Rectangle<int> axis, status;
    juce::uint32 chordsSeen;
    float light = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DivisiEditor)
};
