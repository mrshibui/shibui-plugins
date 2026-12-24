// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class PartituurEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PartituurEditor (PartituurProcessor&);
    ~PartituurEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Row { juce::TextButton instrument, channel; };

    void timerCallback() override;
    void refresh();
    void readScore();
    void drawOverview (juce::Graphics&, juce::Rectangle<int>) const;
    void showMenu (juce::Component& target, const juce::StringArray& items, int current, std::function<void (int)> choose);
    void showInstruments (int part);
    void setParameter (const char* id, float value);
    void chooseFile();
    juce::String partName (int) const;

    PartituurProcessor& partituurProcessor;
    shibui::LookAndFeel look;
    juce::TooltipWindow tooltips { this };

    std::array<juce::TextButton, partituur::templates.size()> templates;
    std::array<Row, partituur::numParts> rows;
    juce::TextButton key, shortest, triplets, rests, dynamics, ignore, link, writes, listen, clear, save, open;
    std::unique_ptr<juce::FileChooser> chooser;

    // What the display shows. The score is only worked out again when something changed, twice a second at most.
    partituur::Settings shownSettings;
    partituur::Take take;
    std::array<int, partituur::numParts> counts {};
    std::array<std::vector<const partituur::Note*>, partituur::numParts> notesOf;
    juce::String summary, message;
    bool isWarning = false, isShownListening = true;
    double from = 0, to = 0;                    // the bars of the score, in quarter notes
    std::uint64_t seenRevision = 0;
    int ticksToWait = 0, clearTicks = 0, shownPart = 0, shownLetter = 0;
    juce::File file;

    juce::Rectangle<int> display;
    juce::uint32 notesSeen;
    float light = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartituurEditor)
};
