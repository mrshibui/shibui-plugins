// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class RandomizerEditor final : public juce::AudioProcessorEditor, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit RandomizerEditor (RandomizerProcessor&);
    ~RandomizerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Look final : shibui::LookAndFeel
    {
        Look();
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    } look;

    // One parameter: a knob or a switch, with its name and value.
    class Cell final : public juce::Component
    {
    public:
        Cell (RandomizerEngine&, const Look&, randomizer::Key);
        void show (std::optional<int>);
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        const Look& look;
        const randomizer::Parameter& parameter;
        juce::Slider knob;
        struct Switch final : juce::Button
        {
            Switch() : Button ({}) {}
            void paintButton (juce::Graphics&, bool, bool) override;
        } button;
    };

    struct GroupControls
    {
        juce::Rectangle<int> heading;
        juce::TextButton lock { "LOCK" }, renew { "NEW" };
    };

    using Engine = RandomizerEngine;

    void timerCallback() override;
    void refresh();
    void refreshPorts();
    void fill (juce::ComboBox&, const std::vector<recall::Port>&, const recall::Port& chosen);
    void set (const std::function<void (Engine::Settings&)>&);
    void act (Engine::Action, int argument = 0);

    int getNumRows() override { return (int) numbers.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    juce::String getNameForRow (int) override;
    int selectedFind() const;
    void askName();
    void importFile();
    void exportFile();

    Engine& engine;
    std::vector<std::unique_ptr<Cell>> cells;
    std::array<GroupControls, randomizer::numGroups> groups;
    std::vector<std::pair<juce::Rectangle<int>, const char*>> headings, captions;

    juce::TextButton newSound { "NEW SOUND" }, vary { "VARY" }, back { "BACK" }, forward { "FORWARD" }, keep { "KEEP" },
                     breed { "BREED" }, resend { "SEND" }, rename { "RENAME" }, remove { "DELETE" }, load { "IMPORT" }, save { "EXPORT" };
    juce::ComboBox profile, amount, when, autoBars, autoAction, output, input, channel;
    juce::ToggleButton sendOnOpen { "Send when the project opens" };
    juce::ListBox list;
    juce::TooltipWindow tooltips { this };
    std::unique_ptr<juce::FileChooser> chooser;

    Engine::View view;
    std::vector<int> numbers;             // the find on each row
    std::vector<recall::Port> outputs, inputs;
    juce::String notice;                  // about a file, until the next action
    juce::Rectangle<int> display, findsHeading;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RandomizerEditor)
};
