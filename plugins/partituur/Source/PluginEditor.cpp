// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

using namespace partituur;
namespace ui = shibui::colours;

static constexpr int gap = 8, rowsPerColumn = numParts / 2;

static juce::String keyName (int fifths)
{
    static constexpr std::array names { "Cb", "Gb", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#", "G#", "D#", "A#" };
    return juce::String (names[(size_t) fifths + 7]) + " / " + names[(size_t) fifths + 10] + "m";
}

PartituurEditor::PartituurEditor (PartituurProcessor& p)
    : AudioProcessorEditor (p), partituurProcessor (p), notesSeen (p.getNoteCount())
{
    setLookAndFeel (&look);

    for (size_t i = 0; i < templates.size(); ++i)
    {
        templates[i].setButtonText (partituur::templates[i].name);
        templates[i].setTooltip (i < 3 ? "The parts of Divisi, on the same channels." : "Sets the parts. Part 1 listens to channel 1, and so on.");
        templates[i].onClick = [this, i]
        {
            partituurProcessor.edit ([i] (Settings& s) { applyTemplate (s, (int) i); });
            refresh();
        };
    }
    for (int i = 0; i < numParts; ++i)
    {
        auto& row = rows[(size_t) i];
        row.instrument.setTooltip ("The instrument of part " + juce::String (i + 1) + ".");
        row.instrument.onClick = [this, i] { showInstruments (i); };
        row.channel.setTooltip ("The MIDI channel that this part listens to, when THIS COPY WRITES is ALL CHANNELS.");
        row.channel.onClick = [this, i]
        {
            juce::StringArray items;
            for (int c = 1; c <= 16; ++c)
                items.add ("Channel " + juce::String (c));
            showMenu (rows[(size_t) i].channel, items, shownSettings.parts[(size_t) i].channel - 1, [this, i] (int c)
            {
                partituurProcessor.edit ([i, c] (Settings& s) { s.parts[(size_t) i].channel = c + 1; });
            });
        };
    }

    key.setTooltip ("Key signature. AUTO finds it from the notes.");
    key.onClick = [this]
    {
        juce::StringArray items { "Auto" };
        for (int k = -7; k <= 7; ++k)
            items.add (keyName (k) + (k == 0 ? juce::String() : "   " + juce::String (std::abs (k)) + (k < 0 ? "b" : "#")));
        showMenu (key, items, shownSettings.key == Settings::autoKey ? 0 : shownSettings.key + 8, [this] (int i)
        {
            partituurProcessor.edit ([i] (Settings& s) { s.key = i == 0 ? Settings::autoKey : i - 8; });
        });
    };
    shortest.setTooltip ("The shortest note in the score. Choose a longer one for a simpler score.");
    shortest.onClick = [this]
    {
        showMenu (shortest, { "1/8", "1/16", "1/32" }, shownSettings.shortest == 8 ? 0 : shownSettings.shortest == 16 ? 1 : 2, [this] (int i)
        {
            partituurProcessor.edit ([i] (Settings& s) { s.shortest = 8 << i; });
        });
    };
    ignore.setTooltip ("Notes under this key are keyswitches and stay out of the score.");
    ignore.onClick = [this]
    {
        juce::StringArray items { "Off" };
        for (int n = 1; n <= 60; ++n)
            items.add (juce::MidiMessage::getMidiNoteName (n, true, true, 3));
        showMenu (ignore, items, shownSettings.ignoreBelow, [this] (int i) { partituurProcessor.edit ([i] (Settings& s) { s.ignoreBelow = i; }); });
    };
    const auto toggle = [this] (juce::TextButton& button, bool Settings::* member, const char* tooltip)
    {
        button.setTooltip (tooltip);
        button.onClick = [this, member] { partituurProcessor.edit ([member] (Settings& s) { s.*member = ! (s.*member); }); refresh(); };
    };
    toggle (triplets, &Settings::triplets, "Finds triplets by itself. Turn it off if you see triplets that you did not play.");
    toggle (rests, &Settings::fewRests, "FEW: short gaps between notes are not written. EXACT: every gap is a rest.");
    toggle (dynamics, &Settings::dynamics, "Writes pp to ff, from how hard you play.");

    link.setTooltip ("Copies with the same letter write one score together. Give every copy its own part.");
    link.onClick = [this]
    {
        showMenu (link, { "Off", "A", "B", "C", "D" }, partituurProcessor.getLinkLetter(), [this] (int i) { partituurProcessor.setLinkLetter (i); });
    };
    writes.setTooltip ("ALL CHANNELS: every MIDI channel is a part. Or choose the one part that this copy writes.");
    writes.onClick = [this]
    {
        juce::StringArray items { "All channels" };
        for (int i = 0; i < numParts; ++i)
            items.add (juce::String (i + 1) + "  " + partName (i));
        showMenu (writes, items, shownPart, [this] (int i) { setParameter ("writes", (float) i); });
    };
    listen.setTooltip ("ON: writes along while your song plays. OFF: leaves the score as it is.");
    listen.onClick = [this] { setParameter ("listen", isShownListening ? 0.0f : 1.0f); refresh(); };
    clear.setTooltip ("Removes all notes from the score. Click twice.");
    clear.onClick = [this]
    {
        if (clearTicks > 0)
            partituurProcessor.clear();
        clearTicks = clearTicks > 0 ? 0 : 90;
        refresh();
    };
    save.setTooltip ("Saves a MusicXML file for MuseScore, Dorico, Sibelius or Finale. The name of the file is the title.");
    save.onClick = [this] { chooseFile(); };
    open.setTooltip ("Opens the saved file in the program that your Mac uses for MusicXML.");
    open.onClick = [this] { file.startAsProcess(); };

    for (auto& button : templates)
        addAndMakeVisible (button);
    for (auto& row : rows)
    {
        addAndMakeVisible (row.instrument);
        addAndMakeVisible (row.channel);
    }
    for (auto* button : { &key, &shortest, &triplets, &rests, &dynamics, &ignore, &link, &writes, &listen, &clear, &save, &open })
        addAndMakeVisible (*button);

    readScore();
    refresh();
    setSize (760, 588);
    startTimerHz (30);
}

PartituurEditor::~PartituurEditor() { setLookAndFeel (nullptr); }

juce::String PartituurEditor::partName (int i) const { return instruments[(size_t) shownSettings.parts[(size_t) i].instrument].name; }

void PartituurEditor::setParameter (const char* id, float value)
{
    auto* parameter = partituurProcessor.parameters.getParameter (id);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    parameter->endChangeGesture();
}

void PartituurEditor::showMenu (juce::Component& target, const juce::StringArray& items, int current, std::function<void (int)> choose)
{
    juce::PopupMenu menu;
    for (int i = 0; i < items.size(); ++i)
        menu.addItem (i + 1, items[i], true, i == current);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [safe = juce::Component::SafePointer<PartituurEditor> (this), action = std::move (choose)] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
        {
            action (chosen - 1);
            safe->refresh();
        }
    });
}

void PartituurEditor::showInstruments (int part)
{
    const auto current = shownSettings.parts[(size_t) part].instrument;
    juce::PopupMenu menu;
    menu.addItem (1, "Off", true, current == 0);
    for (int i = 1; i < numInstruments; ++i)
    {
        if (juce::String (instruments[(size_t) i].family) != instruments[(size_t) i - 1].family)
            menu.addSeparator();
        menu.addItem (i + 1, instruments[(size_t) i].name, true, i == current);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (rows[(size_t) part].instrument),
                        [safe = juce::Component::SafePointer<PartituurEditor> (this), part] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
        {
            safe->partituurProcessor.edit ([part, chosen] (Settings& s) { s.parts[(size_t) part].instrument = chosen - 1; });
            safe->refresh();
        }
    });
}

void PartituurEditor::chooseFile()
{
    const auto start = file != juce::File() ? file : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Score.musicxml");
    chooser = std::make_unique<juce::FileChooser> ("Save the score", start, "*.musicxml");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<PartituurEditor> (this)] (const juce::FileChooser& c)
    {
        if (safe == nullptr || c.getResult() == juce::File())
            return;
        auto target = c.getResult();
        if (! target.hasFileExtension ("musicxml;xml"))
            target = target.getSiblingFile (target.getFileName() + ".musicxml");
        const auto ok = safe->partituurProcessor.save (target);
        if (ok)
            safe->file = target;
        safe->isWarning = ! ok;
        safe->message = ok ? "SAVED " + target.getFileName() : "COULD NOT SAVE " + target.getFileName();
        safe->refresh();
    });
}

//==============================================================================
void PartituurEditor::readScore()
{
    seenRevision = partituurProcessor.getRevision();
    take = partituurProcessor.getTake();
    const auto settings = partituurProcessor.getSettings();
    const auto score = Notator::write (take, settings);

    counts = {};
    for (auto& notes : notesOf)
        notes.clear();
    for (const auto& n : take.notes)
        if (const auto part = partOf (settings, n.source); part >= 0 && n.pitch >= settings.ignoreBelow && settings.parts[(size_t) part].instrument != 0)
        {
            ++counts[(size_t) part];
            notesOf[(size_t) part].push_back (&n);
        }

    message = {};
    isWarning = false;
    if (score.withoutPart > 0)
    {
        isWarning = true;
        message = juce::String (score.withoutPart) + (score.withoutPart == 1 ? " NOTE" : " NOTES")
            + (score.strayChannel > 0 ? " ON CHANNEL " + juce::String (score.strayChannel) + " WITHOUT A PART" : juce::String (" OF A PART THAT IS OFF"));
    }
    if (score.bars.empty())
    {
        summary = {};
        from = to = 0;
        return;
    }
    const auto& first = score.bars.front();
    const auto& last = score.bars.back();
    from = first.start / (double) quarter;
    to = (last.start + last.length) / (double) quarter;
    summary = (first.number == last.number ? "BAR " + juce::String (first.number) : "BARS " + juce::String (first.number) + "-" + juce::String (last.number))
        + "   " + juce::String (score.notes) + (score.notes == 1 ? " NOTE   " : " NOTES   ") + keyName (score.fifths)
        + "   " + juce::String (first.num) + "/" + juce::String (first.den) + "   " + juce::String (juce::roundToInt (first.bpm)) + " BPM";
}

void PartituurEditor::refresh()
{
    shownSettings = partituurProcessor.getSettings();
    shownPart = juce::roundToInt (partituurProcessor.parameters.getRawParameterValue ("writes")->load());
    shownLetter = partituurProcessor.getLinkLetter();
    isShownListening = partituurProcessor.parameters.getRawParameterValue ("listen")->load() > 0.5f;

    for (int i = 0; i < numParts; ++i)
    {
        const auto& part = shownSettings.parts[(size_t) i];
        rows[(size_t) i].instrument.setButtonText (part.instrument == 0 ? "OFF" : partName (i).toUpperCase());
        rows[(size_t) i].instrument.setColour (juce::TextButton::textColourOffId, part.instrument == 0 ? ui::muted.withAlpha (0.6f) : ui::textSoft);
        rows[(size_t) i].channel.setButtonText ("CH " + juce::String (part.channel));
        rows[(size_t) i].channel.setEnabled (part.instrument != 0);
        rows[(size_t) i].channel.setAlpha (part.instrument != 0 && shownPart == 0 ? 1.0f : 0.4f);
    }
    key.setButtonText (shownSettings.key == Settings::autoKey ? juce::String ("AUTO") : keyName (shownSettings.key));
    shortest.setButtonText ("1/" + juce::String (shownSettings.shortest));
    triplets.setButtonText (shownSettings.triplets ? "ON" : "OFF");
    rests.setButtonText (shownSettings.fewRests ? "FEW" : "EXACT");
    dynamics.setButtonText (shownSettings.dynamics ? "ON" : "OFF");
    ignore.setButtonText (shownSettings.ignoreBelow == 0 ? juce::String ("OFF") : juce::MidiMessage::getMidiNoteName (shownSettings.ignoreBelow, true, true, 3));
    link.setButtonText (shownLetter == 0 ? juce::String ("OFF") : juce::String::charToString ((juce::juce_wchar) ('A' + shownLetter - 1)));
    writes.setButtonText (shownPart == 0 ? juce::String ("ALL CHANNELS") : partName (shownPart - 1).toUpperCase());
    listen.setButtonText (isShownListening ? "ON" : "OFF");
    clear.setButtonText (clearTicks > 0 ? "SURE?" : "CLEAR");
    save.setButtonText ("SAVE SCORE");
    save.setEnabled (summary.isNotEmpty());
    save.setAlpha (summary.isNotEmpty() ? 1.0f : 0.4f);
    open.setButtonText ("OPEN");
    open.setEnabled (file.existsAsFile());
    open.setAlpha (open.isEnabled() ? 1.0f : 0.4f);
    repaint();
}

void PartituurEditor::timerCallback()
{
    const auto count = partituurProcessor.getNoteCount();
    const auto before = light;
    light = count != notesSeen ? 1.0f : juce::jmax (0.0f, light - 0.12f);
    if (! juce::approximatelyEqual (before, light))
        repaint (shibui::LookAndFeel::rackContent (getLocalBounds()).withHeight (50));
    notesSeen = count;

    auto changed = clearTicks > 0 && --clearTicks == 0;
    if (ticksToWait > 0)
        --ticksToWait;
    else if (partituurProcessor.getRevision() != seenRevision)
    {
        readScore();
        ticksToWait = 15;
        changed = true;
    }
    // Linked copies and the host can change things too.
    changed = changed || shownPart != juce::roundToInt (partituurProcessor.parameters.getRawParameterValue ("writes")->load())
        || isShownListening != (partituurProcessor.parameters.getRawParameterValue ("listen")->load() > 0.5f)
        || shownLetter != partituurProcessor.getLinkLetter();
    if (changed)
        refresh();
}

//==============================================================================
void PartituurEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    const auto share = [] (juce::Rectangle<int> line, std::initializer_list<juce::Component*> components)
    {
        const auto count = (int) components.size();
        const auto width = (line.getWidth() - (count - 1) * gap) / count;
        for (auto* c : components)
        {
            c->setBounds (line.removeFromLeft (width));
            line.removeFromLeft (gap);
        }
    };
    share (area.removeFromTop (30), { &templates[0], &templates[1], &templates[2], &templates[3], &templates[4] });
    area.removeFromTop (12);

    auto parts = area.removeFromTop (rowsPerColumn * 28);
    const auto column = (parts.getWidth() - 20) / 2;
    for (int i = 0; i < numParts; ++i)
    {
        auto line = juce::Rectangle<int> (parts.getX() + (i < rowsPerColumn ? 0 : column + 20), parts.getY() + (i % rowsPerColumn) * 28, column, 24);
        line.removeFromLeft (26);
        rows[(size_t) i].instrument.setBounds (line.removeFromLeft (176));
        line.removeFromLeft (gap);
        rows[(size_t) i].channel.setBounds (line.removeFromLeft (56));
    }
    area.removeFromTop (8);
    display = area.removeFromTop (124);
    area.removeFromTop (8);

    auto line = area.removeFromTop (50);
    line.removeFromTop (20);
    share (line, { &key, &shortest, &triplets, &rests, &dynamics, &ignore });
    line = area.removeFromTop (52);
    line.removeFromTop (22);
    link.setBounds (line.removeFromLeft (64));
    line.removeFromLeft (gap);
    writes.setBounds (line.removeFromLeft (190));
    line.removeFromLeft (gap);
    listen.setBounds (line.removeFromLeft (76));
    line.removeFromLeft (gap);
    share (line, { &clear, &save, &open });
}

void PartituurEditor::drawOverview (juce::Graphics& g, juce::Rectangle<int> bounds) const
{
    auto used = 0;
    for (const auto& p : shownSettings.parts)
        used += p.instrument != 0;
    if (used == 0 || to <= from)
        return;
    const auto area = bounds.toFloat();
    const auto lane = area.getHeight() / (float) used;
    const auto x = [&] (double position) { return area.getX() + (float) ((position - from) / (to - from)) * area.getWidth(); };

    auto y = area.getY();
    for (int p = 0; p < numParts; ++p)
    {
        if (shownSettings.parts[(size_t) p].instrument == 0)
            continue;
        const auto& notes = notesOf[(size_t) p];
        auto low = 127, high = 0;
        for (const auto* n : notes)
        {
            low = juce::jmin (low, (int) n->pitch);
            high = juce::jmax (high, (int) n->pitch);
        }
        g.setColour (ui::lcdDim.withAlpha (0.2f));
        g.fillRect (area.getX(), y + lane - 1.0f, area.getWidth(), 1.0f);
        g.setColour (shownPart == 0 || shownPart == p + 1 ? ui::lcd : ui::lcdDim);
        for (const auto* n : notes)
        {
            const auto level = high == low ? 0.5f : (float) (high - n->pitch) / (float) (high - low);
            const auto thickness = juce::jlimit (1.0f, 3.0f, lane * 0.2f);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (area.getX(), x (n->start)), 0.0f,
                                                                    juce::jmin (area.getRight(), juce::jmax (x (n->start) + 1.0f, x (n->start + n->length) - 1.0f)), thickness)
                            .withY (y + 1.0f + level * (lane - 3.0f - thickness)));
        }
        y += lane;
    }
}

void PartituurEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("PARTITUUR", header, juce::Justification::centredLeft);
    const auto cell = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, ui::teal, light);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("NOTE", cell.withTrimmedLeft (20), juce::Justification::centredLeft);

    for (int i = 0; i < numParts; ++i)
    {
        const auto& row = rows[(size_t) i];
        const auto on = shownSettings.parts[(size_t) i].instrument != 0;
        g.setFont (look.monoFont (12.0f));
        g.setColour (shownPart == i + 1 ? ui::teal : (on ? ui::textSoft : ui::muted.withAlpha (0.5f)));
        g.drawText (juce::String (i + 1), row.instrument.getBounds().withX (row.instrument.getX() - 26).withWidth (20), juce::Justification::centredLeft);
        if (counts[(size_t) i] > 0)
        {
            g.setColour (ui::orange);
            g.drawText (juce::String (counts[(size_t) i]), row.channel.getBounds().withX (row.channel.getRight()).withWidth (44), juce::Justification::centredRight);
        }
    }

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (12, 8);
    const auto top = screen.removeFromTop (18);
    g.setFont (look.monoFont (12.0f, 0.04f));
    if (summary.isEmpty())
    {
        g.setColour (ui::lcdDim);
        g.drawText (isShownListening ? "START YOUR SONG AND PLAY: THE SCORE IS WRITTEN ALONG" : "LISTEN IS OFF: NOTHING IS WRITTEN", display, juce::Justification::centred);
        if (message.isNotEmpty())
        {
            g.setColour (isWarning ? ui::amber : ui::lcd);
            g.drawText (message, top, juce::Justification::centredLeft);
        }
    }
    else
    {
        g.setColour (ui::lcd);
        g.drawText (summary, top, juce::Justification::centredLeft);
        g.setColour (isWarning ? ui::amber : ui::lcdDim);
        const auto wide = look.monoFont (12.0f, 0.04f);
        const auto room = top.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (wide, summary)) + 16);
        g.setFont (look.monoFont (11.0f));
        g.drawText (message, room, juce::Justification::centredRight, true);
        drawOverview (g, screen.withTrimmedTop (4));
    }

    const auto caption = [&] (const juce::Component& control, const char* text)
    {
        g.setFont (look.monoFont (10.0f, 0.06f));
        g.setColour (ui::muted);
        g.drawText (text, control.getBounds().translated (0, -19).withHeight (17), juce::Justification::centredLeft, false);
    };
    caption (key, "KEY");
    caption (shortest, "SHORTEST NOTE");
    caption (triplets, "TRIPLETS");
    caption (rests, "RESTS");
    caption (dynamics, "DYNAMICS");
    caption (ignore, "IGNORE BELOW");
    caption (link, "LINK");
    caption (writes, "THIS COPY WRITES");
    caption (listen, "LISTEN");
}

void PartituurEditor::paintOverChildren (juce::Graphics& g)
{
    for (size_t i = 0; i < templates.size(); ++i)
    {
        Settings s;
        applyTemplate (s, (int) i);
        if (shownSettings.parts == s.parts)
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (templates[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
    }
}
