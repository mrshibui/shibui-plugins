// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

using namespace articulation;
namespace ui = shibui::colours;

static juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

static constexpr int gap = 8, keyWidth = 250;

ArticulationEditor::ArticulationEditor (ArticulationProcessor& p)
    : AudioProcessorEditor (p), articulationProcessor (p), lastNote (p.getLastNote())
{
    setLookAndFeel (&look);

    for (size_t i = 0; i < families.size(); ++i)
    {
        families[i].setButtonText (articulation::families[i].name);
        families[i].setTooltip ("Sets the keyswitches for these instruments of BBC Symphony Orchestra.");
        families[i].onClick = [this, i] { chooseFamily ((int) i); };
        addAndMakeVisible (families[i]);
    }
    for (int way = 0; way < numWays; ++way)
    {
        auto& button = keys[(size_t) way];
        button.setTooltip ("The articulation for notes played like this. With OFF, the plug-in takes what comes closest.");
        button.onClick = [this, way] { chooseKey (way); };
        addAndMakeVisible (button);
    }

    const auto setUp = [this] (juce::Slider& slider, const char* id, const char* title, const char* tooltip)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setTitle (title);
        slider.setTooltip (tooltip);
        addAndMakeVisible (slider);
        attachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*articulationProcessor.parameters.getParameter (id), slider));
        slider.onValueChange = [this] { refresh(); };
    };
    setUp (shortMs, "shortMs", "Short up to", "Longest short note. All notes are delayed by this time, except in LIVE.");
    setUp (veryShortMs, "veryShortMs", "Very short up to", "Longest very short note.");
    setUp (softBelow, "softBelow", "Soft below", "Short notes with a velocity under this are SHORT & SOFT.");
    setUp (firstKey, "firstKey", "First keyswitch", "The first keyswitch of the instrument: C-2 in BBC Symphony Orchestra, unless you moved it.");

    timing.setTooltip ("LOOK AHEAD: hears how long a note is before it plays it, so everything is delayed. "
                       "LIVE: no delay, but it expects each note to be as long as the last one.");
    timing.onClick = [this] { set ("live", shownSettings.live ? 0 : 1); };
    lineStart.setTooltip ("What a held note on its own gets. LEGATO lets the next note join it; LONG suits separate notes.");
    lineStart.onClick = [this] { set ("legatoStart", shownSettings.legatoStart ? 0 : 1); };
    addAndMakeVisible (timing);
    addAndMakeVisible (lineStart);

    refresh();
    setSize (760, 492);
    startTimerHz (30);
}

ArticulationEditor::~ArticulationEditor() { setLookAndFeel (nullptr); }

void ArticulationEditor::set (const juce::String& id, int value)
{
    auto* parameter = articulationProcessor.parameters.getParameter (id);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) value));
    parameter->endChangeGesture();
    refresh();
}

void ArticulationEditor::chooseFamily (int family)
{
    set ("family", family);
    for (size_t way = 0; way < numWays; ++way)
        set (ArticulationProcessor::keyIds[way], articulation::families[(size_t) family].keys[way]);
}

void ArticulationEditor::chooseKey (int way)
{
    juce::PopupMenu menu;
    const auto current = shownSettings.keys[(size_t) way];
    menu.addItem (1, "Off", true, current < 0);
    menu.addSeparator();
    for (int i = 0; i < numKeyswitches; ++i)
        menu.addItem (i + 2, describeKey (i), true, i == current);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (keys[(size_t) way]),
                        [safe = juce::Component::SafePointer<ArticulationEditor> (this), way] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
            safe->set (ArticulationProcessor::keyIds[(size_t) way], chosen - 2);
    });
}

juce::String ArticulationEditor::describeKey (int offset) const
{
    if (offset < 0)
        return "OFF";
    const auto* name = articulation::families[(size_t) shownFamily].articulations[(size_t) offset];
    return noteName (shownSettings.firstKey + offset) + "  " + (name != nullptr ? juce::String (name) : "Keyswitch " + juce::String (offset + 1));
}

void ArticulationEditor::refresh()
{
    shownSettings = articulationProcessor.getSettings();
    shownFamily = articulationProcessor.getFamily();
    for (size_t way = 0; way < numWays; ++way)
        keys[way].setButtonText (describeKey (shownSettings.keys[way]));
    timing.setButtonText (shownSettings.live ? "LIVE" : "LOOK AHEAD");
    lineStart.setButtonText (shownSettings.legatoStart ? "LEGATO" : "LONG");
    repaint();
}

//==============================================================================
void ArticulationEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    auto top = area.removeFromTop (30);
    const auto width = (top.getWidth() - ((int) families.size() - 1) * gap) / (int) families.size();
    for (auto& button : families)
    {
        button.setBounds (top.removeFromLeft (width));
        top.removeFromLeft (gap);
    }
    area.removeFromTop (12);

    for (size_t way = 0; way < numWays; ++way)
    {
        rows[way] = area.removeFromTop (34).withTrimmedBottom (4);
        keys[way].setBounds (rows[way].withLeft (rows[way].getRight() - keyWidth));
    }
    area.removeFromTop (8);
    status = area.removeFromTop (30);
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    const auto place = [&] (juce::Component& left, juce::Component& right, int height)
    {
        auto line = area.removeFromTop (height);
        line.removeFromTop (22);
        left.setBounds (line.removeFromLeft (column));
        right.setBounds (line.removeFromRight (column));
    };
    place (shortMs, veryShortMs, 50);
    place (softBelow, firstKey, 50);
    place (timing, lineStart, 50);
}

void ArticulationEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("ARTICULATION", content.withHeight (30), juce::Justification::centredLeft);

    static constexpr const char* names[] { "OVERLAPPING", "HELD", "SHORT", "VERY SHORT", "SHORT & SOFT" };
    const juce::String hints[] { "single line", shownSettings.legatoStart ? "chords" : "not overlapping",
                                 "up to " + juce::String (shownSettings.shortMs) + " ms",
                                 "up to " + juce::String (juce::jmin (shownSettings.shortMs, shownSettings.veryShortMs)) + " ms",
                                 "velocity under " + juce::String (shownSettings.softBelow) };
    for (size_t way = 0; way < numWays; ++way)
    {
        const auto row = rows[way];
        const auto off = shownSettings.keys[way] < 0;
        shibui::LookAndFeel::drawLed (g, { (float) row.getX() + 8.0f, (float) row.getCentreY() }, ui::teal, lights[way]);
        g.setFont (look.monoFont (13.0f));
        g.setColour (off ? ui::muted.withAlpha (0.6f) : ui::text);
        g.drawText (names[way], row.withTrimmedLeft (26), juce::Justification::centredLeft);
        g.setFont (look.monoFont (11.0f));
        g.setColour (ui::muted.withAlpha (off ? 0.6f : 1.0f));
        g.drawText (hints[way], row.withTrimmedLeft (150), juce::Justification::centredLeft);
    }

    shibui::LookAndFeel::drawDisplay (g, status);
    const auto screen = status.reduced (12, 0);
    g.setFont (look.monoFont (12.0f, 0.06f));
    g.setColour (lastNote.way == numWays ? ui::amber : ui::lcdDim);
    g.drawText (lastNote.way < 0 ? juce::String ("PLAY SOMETHING")
                                 : (lastNote.way == numWays ? juce::String ("KEYSWITCH HELD BY HAND")
                                                            : "LAST NOTE " + juce::String (lastNote.lengthMs) + " ms  VELOCITY " + juce::String (lastNote.velocity)),
                screen, juce::Justification::centredLeft);
    g.setColour (ui::lcd);
    g.drawText (shownSettings.live ? juce::String ("NO DELAY") : "SET TRACK DELAY TO -" + juce::String (Engine::delayMs (shownSettings)) + " ms",
                screen, juce::Justification::centredRight);

    const auto caption = [&] (const juce::Component& control, const char* text, const juce::String& value)
    {
        const auto area = control.getBounds().translated (0, -20).withHeight (18);
        g.setFont (look.monoFont (11.0f, 0.08f));
        g.setColour (ui::muted);
        g.drawText (text, area, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (ui::orange);
        g.drawText (value, area, juce::Justification::centredRight);
    };
    caption (shortMs, "SHORT UP TO", juce::String (shownSettings.shortMs) + " ms");
    caption (veryShortMs, "VERY SHORT UP TO", juce::String (shownSettings.veryShortMs) + " ms");
    caption (softBelow, "SOFT UNDER VELOCITY", shownSettings.softBelow == 0 ? juce::String ("off") : juce::String (shownSettings.softBelow));
    caption (firstKey, "FIRST KEYSWITCH", noteName (shownSettings.firstKey));
    caption (timing, "TIMING", {});
    caption (lineStart, "HELD NOTE ON ITS OWN", {});
}

void ArticulationEditor::paintOverChildren (juce::Graphics& g)
{
    const auto family = (size_t) shownFamily;
    if (shownSettings.keys == articulation::families[family].keys)
    {
        g.setColour (ui::teal);
        g.drawRoundedRectangle (families[family].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
    }
}

void ArticulationEditor::timerCallback()
{
    const auto note = articulationProcessor.getLastNote();
    for (size_t way = 0; way < numWays; ++way)
    {
        // The last choice keeps glowing.
        const auto isLast = note.way == (int) way;
        const auto target = isLast ? 0.45f : 0.0f;
        const auto before = lights[way];
        lights[way] = isLast && note.count != lastNote.count ? 1.0f : juce::jmax (target, before - 0.08f);
        if (! juce::approximatelyEqual (before, lights[way]))
            repaint (rows[way].withWidth (24));
    }
    if (note.count != lastNote.count || note.lengthMs != lastNote.lengthMs || note.way != lastNote.way)
        repaint (status);
    lastNote = note;

    if (! (articulationProcessor.getSettings() == shownSettings) || articulationProcessor.getFamily() != shownFamily)
        refresh();      // the host can change things too
}
