// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

// The twelve notes, with how far each one is from equal temperament. Drag a bar to make a tuning of your own.
class NoteBars final : public juce::Component, public juce::SettableTooltipClient
{
public:
    NoteBars (StemmingProcessor&, const shibui::LookAndFeel&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void refresh();                       // paints when something changed

private:
    int noteAt (int x) const { return juce::jlimit (0, 11, x * 12 / juce::jmax (1, getWidth())); }
    static double scaleFor (const stemming::Cents&);

    StemmingProcessor& stemmingProcessor;
    const shibui::LookAndFeel& look;
    stemming::Cents shown {};
    std::uint32_t shownSounding = 0;
    int shownKey = 0, dragged = 0;
    double startCents = 0.0, dragScale = 25.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NoteBars)
};

class StemmingEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit StemmingEditor (StemmingProcessor&);
    ~StemmingEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Status
    {
        juce::String text;
        bool warning;
        bool operator== (const Status&) const = default;
    };

    void timerCallback() override;
    void refresh();
    void set (const juce::String& id, float value);
    Status describeStatus() const;
    void showFileMenu();
    void loadFile();
    void saveFile (bool forLive);

    StemmingProcessor& stemmingProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<juce::TextButton, stemming::numPresets + 1> tunings;
    std::array<juce::TextButton, 3> methods;
    juce::TextButton file { "FILE" }, help;
    NoteBars bars;
    juce::Slider key, pitch, lineRange, chordRange;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> attachments;
    std::unique_ptr<juce::FileChooser> chooser;

    int shownTuning = 0, shownKey = 0;
    stemming::Method shownMethod = stemming::Method::oneLine;
    juce::String shownName;
    Status shownStatus {};
    juce::Rectangle<int> status, description;
    const bool inLive;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemmingEditor)
};
