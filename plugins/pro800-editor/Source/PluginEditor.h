// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

class Pro800Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Pro800Editor (Pro800Processor&);
    ~Pro800Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Look final : shibui::LookAndFeel
    {
        Look();
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (13.0f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    } look;

    // One control: a knob, a switch, or a button that opens a list.
    class Cell final : public juce::Component
    {
    public:
        Cell (Pro800Processor&, const Look&, Pro800Parameter&);
        void show (int value);
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        void choose (int value);
        void showList();

        struct Knob final : juce::Slider
        {
            juce::String getTextFromValue (double v) override { return Pro800Parameter::textFor (*control, (int) v); }
            const p8::Control* control = nullptr;
        };
        struct Button final : juce::Button
        {
            explicit Button (const Look& l) : juce::Button ({}), look (l) {}
            void paintButton (juce::Graphics&, bool, bool) override;
            const Look& look;
            juce::String text;       // empty for a switch
        };

        Pro800Processor& plugin;
        const Look& look;
        Pro800Parameter& parameter;
        Knob knob;
        Button button;
        int value = -1;
    };

    void timerCallback() override;
    void refresh();
    void refreshPorts();
    void set (const std::function<void (p8::Settings&)>&);
    void load (int number);
    void step (int direction);
    void showPresets();
    void askWhereToSave();
    void saveTo (int number, const juce::String& name);
    void openFile();
    void use (const p8::StoredPreset&, const juce::String& fileName);
    void saveFile();
    static void fill (juce::ComboBox&, const std::vector<recall::Port>&, const recall::Port& chosen);

    Pro800Processor& plugin;
    p8::Engine& engine;
    std::vector<std::unique_ptr<Cell>> cells;
    std::vector<std::pair<juce::Rectangle<int>, const char*>> headings, captions;

    juce::TextButton previous { "<" }, preset { "PRESET" }, next { ">" }, get { "GET" }, send { "SEND" }, save { "SAVE" },
                     fresh { "NEW" }, open { "OPEN" }, saveAs { "EXPORT" }, undo { "UNDO" }, redo { "REDO" };
    juce::ComboBox output, input, channel;
    juce::ToggleButton live { "Live" }, follow { "Follow knobs" }, sendOnOpen { "Send on open" };
    juce::TooltipWindow tooltips { this };
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<recall::Port> outputs, inputs;
    std::optional<p8::Settings> settingsShown;
    p8::Sound sound;
    p8::Engine::Status status;
    bool isEdited = false;
    juce::Rectangle<int> display;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Pro800Editor)
};
