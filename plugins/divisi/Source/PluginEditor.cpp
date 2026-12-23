// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

using namespace divisi;
namespace ui = shibui::colours;

static juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

static constexpr int nameWidth = 116, roleWidth = 64, channelWidth = 56, gap = 8;

//==============================================================================
void RangeStrip::paint (juce::Graphics& g)
{
    const auto s = divisiProcessor.getSettings().sections[(size_t) section];
    const auto width = (float) getWidth();
    const auto active = s.role != Role::off;
    shibui::LookAndFeel::drawDisplay (g, getLocalBounds());

    g.setColour (ui::lcdDim.withAlpha (0.22f));
    for (int c = 24; c <= highest; c += 12)
        g.fillRect (xOf ((float) c, width), 2.0f, 1.0f, (float) getHeight() - 4.0f);

    const auto left = xOf ((float) juce::jmax (lowest, s.low), width);
    const auto right = xOf ((float) juce::jmin (highest, s.high) + 1.0f, width);
    const auto bar = juce::Rectangle<float>::leftTopRightBottom (left, 6.0f, right, (float) getHeight() - 6.0f);
    g.setColour (ui::teal.withAlpha (active ? 0.16f : 0.05f));
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (ui::teal.withAlpha (active ? 0.8f : 0.25f));
    g.fillRect (bar.withWidth (2.0f));
    g.fillRect (bar.withLeft (bar.getRight() - 2.0f));

    if (dragging != 0 || isMouseOver())
    {
        g.setFont (font);
        g.setColour (ui::orange);
        const auto text = bar.reduced (6.0f, 0.0f);
        g.drawText (noteName (s.low), text, juce::Justification::centredLeft, false);
        g.drawText (noteName (s.high), text, juce::Justification::centredRight, false);
    }
    for (int note = lowest; note <= highest; ++note)
        if (divisiProcessor.isShown (section, note))
        {
            g.setColour (ui::lcd);
            g.fillRoundedRectangle (juce::Rectangle<float> (8.0f, (float) getHeight() - 12.0f)
                                        .withCentre ({ xOf ((float) note + 0.5f, width), (float) getHeight() * 0.5f }), 2.0f);
        }
}

void RangeStrip::mouseMove (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    repaint();
}

void RangeStrip::mouseDown (const juce::MouseEvent& e)
{
    const auto s = divisiProcessor.getSettings().sections[(size_t) section];
    const auto middle = 0.5f * (xOf ((float) s.low, (float) getWidth()) + xOf ((float) s.high + 1.0f, (float) getWidth()));
    dragging = e.position.x < middle ? -1 : 1;
}

void RangeStrip::mouseDrag (const juce::MouseEvent& e)
{
    const auto note = juce::jlimit (lowest, highest, lowest + (int) std::floor (e.position.x / (float) getWidth() * (float) (highest - lowest + 1)));
    divisiProcessor.edit ([&] (Settings& settings)
    {
        auto& s = settings.sections[(size_t) section];
        if (dragging < 0)
            s.low = juce::jmin (note, s.high);
        else
            s.high = juce::jmax (note, s.low);
    });
    repaint();
}

//==============================================================================
DivisiEditor::DivisiEditor (DivisiProcessor& p)
    : AudioProcessorEditor (p), divisiProcessor (p), shownSettings (p.getSettings()), chordsSeen (p.getChordCount())
{
    setLookAndFeel (&look);

    for (size_t i = 0; i < families.size(); ++i)
    {
        families[i].setButtonText (divisi::families[i].name);
        families[i].setTooltip ("Sets the sections and their ranges.");
        families[i].onClick = [this, i]
        {
            divisiProcessor.edit ([i] (Settings& s) { s.family = (int) i; s.sections = divisi::families[i].values; });
            refresh();
        };
        addAndMakeVisible (families[i]);
    }

    for (int i = 0; i < numSections; ++i)
    {
        auto& row = rows[(size_t) i];
        row.role.setTooltip ("PART: gets its own notes. 8VB: doubles the lowest note an octave down. OFF: silent.");
        row.role.onClick = [this, i]
        {
            divisiProcessor.edit ([i] (Settings& s)
            {
                auto& role = s.sections[(size_t) i].role;
                role = role == Role::part ? Role::below : (role == Role::below ? Role::off : Role::part);
            });
            refresh();
        };
        row.channel.setTooltip ("MIDI channel of this section.");
        row.channel.onClick = [this, i]
        {
            juce::StringArray items;
            for (int c = 1; c <= 16; ++c)
                items.add ("Channel " + juce::String (c));
            showMenu (rows[(size_t) i].channel, items, shownSettings.sections[(size_t) i].channel - 1, [this, i] (int c)
            {
                divisiProcessor.edit ([i, c] (Settings& s) { s.sections[(size_t) i].channel = c + 1; });
            });
        };
        row.range = std::make_unique<RangeStrip> (p, look.monoFont (10.0f), i);
        row.range->setTooltip ("Range of this section. Drag an end to change it.");
        addAndMakeVisible (row.role);
        addAndMakeVisible (row.channel);
        addAndMakeVisible (*row.range);
    }

    doubling.setTooltip ("With fewer notes than sections: DOUBLE lets sections play together, REST keeps some silent.");
    doubling.onClick = [this] { divisiProcessor.edit ([] (Settings& s) { s.doubleNotes = ! s.doubleNotes; }); refresh(); };
    maxNotes.setTooltip ("Most notes that one section may play at a time. What is left over is not played.");
    maxNotes.onClick = [this]
    {
        showMenu (maxNotes, { "1", "2", "3", "4" }, shownSettings.maxNotes - 1, [this] (int i)
        {
            divisiProcessor.edit ([i] (Settings& s) { s.maxNotes = i + 1; });
        });
    };
    link.setTooltip ("Copies with the same letter share all settings, except PLAYS.");
    link.onClick = [this]
    {
        showMenu (link, { "Off", "A", "B", "C", "D" }, divisiProcessor.getLinkLetter(), [this] (int i) { divisiProcessor.setLinkLetter (i); });
    };
    plays.setTooltip ("Send all sections, each on its own channel, or only one.");
    plays.onClick = [this]
    {
        juce::StringArray items { "All sections" };
        for (int i = 0; i < numSections; ++i)
            items.add (sectionName (i));
        auto* parameter = divisiProcessor.parameters.getParameter ("plays");
        showMenu (plays, items, juce::roundToInt (parameter->convertFrom0to1 (parameter->getValue())), [parameter] (int i)
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) i));
            parameter->endChangeGesture();
        });
    };
    for (auto* button : { &doubling, &maxNotes, &link, &plays })
        addAndMakeVisible (*button);

    const auto setUp = [this] (juce::Slider& slider, const char* title, const char* tooltip, int maximum, int value)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange (0.0, maximum, 1.0);
        slider.setDoubleClickReturnValue (true, value);
        slider.setTitle (title);
        slider.setTooltip (tooltip);
        addAndMakeVisible (slider);
    };
    setUp (window, "Chord window", "Notes this close together are one chord. All notes are delayed by this time.",
           DivisiProcessor::maxWindowMs, makeDefaults().windowMs);
    setUp (keyswitches, "Keyswitches below", "Notes under this key go to all sections, to switch articulations.",
           DivisiProcessor::maxKeyswitch, makeDefaults().keyswitchesBelow);
    refresh();
    window.onValueChange = [this] { divisiProcessor.edit ([this] (Settings& s) { s.windowMs = (int) window.getValue(); }); refresh(); };
    keyswitches.onValueChange = [this] { divisiProcessor.edit ([this] (Settings& s) { s.keyswitchesBelow = (int) keyswitches.getValue(); }); refresh(); };

    setSize (760, 480);
    startTimerHz (30);
}

DivisiEditor::~DivisiEditor() { setLookAndFeel (nullptr); }

juce::String DivisiEditor::sectionName (int i) const
{
    return divisi::families[(size_t) shownSettings.family].sections[(size_t) i];
}

void DivisiEditor::showMenu (juce::Component& target, const juce::StringArray& items, int current, std::function<void (int)> choose)
{
    juce::PopupMenu menu;
    for (int i = 0; i < items.size(); ++i)
        menu.addItem (i + 1, items[i], true, i == current);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [safe = juce::Component::SafePointer<DivisiEditor> (this), choose = std::move (choose)] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
        {
            choose (chosen - 1);
            safe->refresh();
        }
    });
}

void DivisiEditor::refresh()
{
    shownSettings = divisiProcessor.getSettings();
    for (int i = 0; i < numSections; ++i)
    {
        const auto& section = shownSettings.sections[(size_t) i];
        rows[(size_t) i].role.setButtonText (section.role == Role::part ? "PART" : (section.role == Role::below ? "8VB" : "OFF"));
        rows[(size_t) i].channel.setButtonText ("CH " + juce::String (section.channel));
    }
    doubling.setButtonText (shownSettings.doubleNotes ? "DOUBLE" : "REST");
    maxNotes.setButtonText ("MAX " + juce::String (shownSettings.maxNotes));
    window.setValue (shownSettings.windowMs, juce::dontSendNotification);
    keyswitches.setValue (shownSettings.keyswitchesBelow, juce::dontSendNotification);

    const auto letter = divisiProcessor.getLinkLetter();
    link.setButtonText (letter == 0 ? juce::String ("LINK OFF") : "LINK " + juce::String::charToString ((juce::juce_wchar) ('A' + letter - 1)));
    const auto part = juce::roundToInt (divisiProcessor.parameters.getRawParameterValue ("plays")->load());
    plays.setButtonText (part == 0 ? juce::String ("ALL SECTIONS") : sectionName (part - 1));
    repaint();
}

//==============================================================================
void DivisiEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    auto top = area.removeFromTop (30);
    const auto width = (top.getWidth() - 2 * gap) / 3;
    for (auto& button : families)
    {
        button.setBounds (top.removeFromLeft (width));
        top.removeFromLeft (gap);
    }
    area.removeFromTop (12);

    for (auto& row : rows)
    {
        auto line = area.removeFromTop (34).withTrimmedBottom (4);
        line.removeFromLeft (nameWidth);
        row.role.setBounds (line.removeFromLeft (roleWidth));
        line.removeFromLeft (gap);
        row.channel.setBounds (line.removeFromLeft (channelWidth));
        line.removeFromLeft (gap);
        row.range->setBounds (line);
        axis = line;
    }
    axis = area.removeFromTop (14).withLeft (axis.getX());
    area.removeFromTop (6);
    status = area.removeFromTop (30);
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    auto line = area.removeFromTop (50);
    line.removeFromTop (22);
    window.setBounds (line.removeFromLeft (column));
    keyswitches.setBounds (line.removeFromRight (column));

    line = area.removeFromTop (48);
    line.removeFromTop (20);
    const auto quarter = (line.getWidth() - 3 * gap) / 4;
    for (auto* button : { &doubling, &maxNotes, &link, &plays })
    {
        button->setBounds (line.removeFromLeft (quarter));
        line.removeFromLeft (gap);
    }
}

void DivisiEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("DIVISI", header, juce::Justification::centredLeft);
    const auto cell = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, ui::teal, light);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("NOTE", cell.withTrimmedLeft (20), juce::Justification::centredLeft);

    for (int i = 0; i < numSections; ++i)
    {
        const auto& row = rows[(size_t) i];
        const auto name = row.role.getBounds().withX (content.getX()).withWidth (nameWidth - 6);
        g.setFont (look.monoFont (13.0f));
        g.setColour (shownSettings.sections[(size_t) i].role == Role::off ? ui::muted.withAlpha (0.6f) : ui::text);
        g.drawText (sectionName (i), name, juce::Justification::centredLeft);
    }

    g.setFont (look.monoFont (10.0f));
    g.setColour (ui::muted);
    for (int c = 24; c <= RangeStrip::highest; c += 12)
        g.drawText (noteName (c), juce::Rectangle<float> (30.0f, 12.0f).withCentre (
            { (float) axis.getX() + RangeStrip::xOf ((float) c + 0.5f, (float) axis.getWidth()), (float) axis.getCentreY() }),
            juce::Justification::centred, false);

    shibui::LookAndFeel::drawDisplay (g, status);
    const auto screen = status.reduced (12, 0);
    const auto leftOut = divisiProcessor.getLeftOut();
    g.setFont (look.monoFont (12.0f, 0.06f));
    g.setColour (leftOut > 0 ? ui::amber : ui::lcdDim);
    g.drawText (leftOut > 0 ? juce::String (leftOut) + (leftOut == 1 ? " NOTE" : " NOTES") + " LEFT OUT: NO SECTION CAN PLAY IT"
                            : juce::String ("ALL NOTES HAVE A SECTION"), screen, juce::Justification::centredLeft);
    g.setColour (ui::lcd);
    g.drawText (shownSettings.windowMs == 0 ? juce::String ("NO DELAY")
                                            : "SET TRACK DELAY TO -" + juce::String (shownSettings.windowMs) + " ms",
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
    caption (window, "CHORD WINDOW", juce::String (shownSettings.windowMs) + " ms");
    caption (keyswitches, "KEYSWITCHES BELOW", shownSettings.keyswitchesBelow == 0 ? juce::String ("off") : noteName (shownSettings.keyswitchesBelow));
    caption (doubling, "TOO FEW NOTES", {});
    caption (maxNotes, "NOTES PER SECTION", {});
    caption (link, "LINK COPIES", {});
    caption (plays, "THIS COPY PLAYS", {});
}

void DivisiEditor::paintOverChildren (juce::Graphics& g)
{
    for (size_t i = 0; i < families.size(); ++i)
        if (shownSettings.family == (int) i && shownSettings.sections == divisi::families[i].values)
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (families[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
}

void DivisiEditor::timerCallback()
{
    const auto count = divisiProcessor.getChordCount();
    const auto before = light;
    light = count != chordsSeen ? 1.0f : juce::jmax (0.0f, light - 0.12f);

    if (count != chordsSeen || ! juce::approximatelyEqual (before, light))
        repaint (shibui::LookAndFeel::rackContent (getLocalBounds()).withHeight (50).getUnion (status));
    chordsSeen = count;
    for (auto& row : rows)
        row.range->repaint();

    // Linked copies and the host can change things too.
    const auto part = juce::roundToInt (divisiProcessor.parameters.getRawParameterValue ("plays")->load());
    const auto letter = divisiProcessor.getLinkLetter();
    if (part != shownPart || letter != shownLetter || ! (divisiProcessor.getSettings() == shownSettings))
    {
        shownPart = part;
        shownLetter = letter;
        refresh();
    }
}
