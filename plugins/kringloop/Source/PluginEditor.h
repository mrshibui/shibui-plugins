// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "RingView.h"

class KringloopEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KringloopEditor (KringloopProcessor&);
    ~KringloopEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // One line per ring: select, mute, solo, dice, mutate.
    struct Strip final : juce::Component
    {
        Strip (KringloopEditor&, int index);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override { editor.selectRing (index); }

        KringloopEditor& editor;
        const int index;
        juce::TextButton mute { "M" }, solo { "S" }, dice { "DICE" }, mutate { "MUTATE" };
    };

    // Drag this to a track: the pattern as a MIDI file, one track per ring.
    struct MidiDrag final : juce::TextButton
    {
        explicit MidiDrag (KringloopEditor& e) : TextButton ("DRAG MIDI"), editor (e) {}
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent& e) override { dragging = false; TextButton::mouseUp (e); }
        KringloopEditor& editor;
        bool dragging = false;
    };

    struct ScenePad final : juce::TextButton
    {
        void clicked (const juce::ModifierKeys& mods) override { if (onPress) onPress (mods.isPopupMenu()); }
        std::function<void (bool menu)> onPress;
    };

    void timerCallback() override;
    void refresh();
    void selectRing (int);
    kringloop::Ring& ringIn (kringloop::Document& doc) const { return doc.scenes[(size_t) scene].rings[(size_t) selected]; }
    void editRing (const juce::String& key, const std::function<void (kringloop::Ring&)>&);
    void dice (int ring);
    void mutate (int ring);
    void showPresets();
    void showSceneMenu (int pad);
    void openFile();
    void saveFile();
    void songEdited();

    KringloopProcessor& kringloop;
    struct Look final : shibui::LookAndFeel
    {
        juce::Font getComboBoxFont (juce::ComboBox&) override { return monoFont (12.5f); }
        juce::Font getPopupMenuFont() override { return monoFont (13.0f); }
    };
    Look look;
    juce::TooltipWindow tooltips { this, 600 };

    kringloop::Document document;
    kringloop::RingView rings;
    int scene = 0, selected = 0;
    std::uint32_t shownRevision = 0;
    KringloopProcessor::Display display {};

    juce::TextButton presets { "PRESETS" }, open { "OPEN" }, save { "SAVE" }, undo { "UNDO" }, redo { "REDO" };
    MidiDrag midiDrag { *this };
    std::array<juce::TextButton, 6> tools;
    std::array<std::unique_ptr<Strip>, kringloop::numRings> strips;

    struct Row { juce::String name; juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox }; juce::Rectangle<int> area; };
    std::array<Row, 5> rows;
    juce::ComboBox mode, sound, channel, note, scale;

    std::array<ScenePad, kringloop::numScenes> pads;
    juce::ToggleButton song { "Song" };
    juce::TextEditor songText;
    juce::ComboBox output, link;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> outputAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KringloopEditor)
};
