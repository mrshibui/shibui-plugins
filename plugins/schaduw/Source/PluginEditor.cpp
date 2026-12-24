// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"
#include "Presets.h"

namespace ui = shibui::colours;
using namespace schaduw;

static constexpr double secondsShown = 8.0, unfinished = 1.0e9;

static juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

SchaduwEditor::SchaduwEditor (SchaduwProcessor& p) : AudioProcessorEditor (p), schaduwProcessor (p)
{
    look.setColour (juce::ComboBox::backgroundColourId, ui::display);
    look.setColour (juce::ComboBox::outlineColourId, juce::Colours::black);
    look.setColour (juce::ComboBox::textColourId, ui::lcd);
    look.setColour (juce::ComboBox::arrowColourId, ui::lcdDim);
    look.setColour (juce::PopupMenu::backgroundColourId, ui::faceBottom);
    look.setColour (juce::PopupMenu::textColourId, ui::textSoft);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff2b3038));
    look.setColour (juce::PopupMenu::highlightedTextColourId, ui::text);
    setLookAndFeel (&look);

    onAttachment = std::make_unique<State::ButtonAttachment> (p.parameters, "on", on);
    on.setTooltip ("Switches the shadow on and off. Automate it to let the second instrument join in a part of your piece.");
    addAndMakeVisible (on);
    presetButton.onClick = [this] { showPresets(); };
    addAndMakeVisible (presetButton);

    const auto addCombo = [this] (juce::ComboBox& box, const char* id, const char* title, const char* tip)
    {
        box.addItemList (schaduwProcessor.parameters.getParameter (id)->getAllValueStrings(), 1);
        box.setTitle (title);
        box.setTooltip (tip);
        comboAttachments.push_back (std::make_unique<State::ComboBoxAttachment> (schaduwProcessor.parameters, id, box));
        box.onChange = [this] { repaint(); };
        addAndMakeVisible (box);
    };
    addCombo (follow, "follow", "Follows", "Which note of a chord gets the shadow. With the highest or lowest note the shadow is a single voice.");
    addCombo (plays, "plays", "Plays", "Shadow only: for the track of the second instrument. Melody and shadow: for one track that sends to both.");
    addCombo (channel, "channel", "Shadow channel", "The MIDI channel of the shadow. With Melody and shadow, give the second instrument a channel of its own.");

    const auto note = [] (int v) { return noteName (v); };
    const auto percent = [] (int v) { return juce::String (v) + "%"; };
    const auto milliseconds = [] (int v) { return juce::String (v) + " ms"; };
    const auto setRow = [&] (size_t index, const char* id, const char* caption, std::function<juce::String (int)> describe, const char* tip)
    {
        auto& row = rows[index];
        row.caption = caption;
        row.describe = std::move (describe);
        row.attachment = std::make_unique<State::SliderAttachment> (p.parameters, id, row.slider);
        row.slider.setTitle (caption);
        row.slider.setTooltip (tip);
        row.slider.onValueChange = [this] { repaint(); };
        addAndMakeVisible (row.slider);
    };
    setRow (0, "low", "From", note, "The lowest note that gets a shadow.");
    setRow (1, "high", "To", note, "The highest note that gets a shadow.");
    setRow (2, "margin", "Margin", [] (int v) { return v == 0 ? juce::String ("off") : juce::String (v) + " st"; },
            "When your melody goes only this far outside the range, the shadow stays with it. So one low note makes no hole.");
    setRow (3, "fromVelocity", "From velocity", [] (int v) { return v == 1 ? juce::String ("all") : juce::String (v); },
            "The shadow only joins in when you play at least this loud.");
    setRow (4, "skip", "Skip fast notes", [] (int v) { return v == 0 ? juce::String ("off") : juce::String (v) + " ms"; },
            "No new shadow this soon after the last one. In a fast run the shadow plays only some of the notes.");
    setRow (5, "shift", "Pitch", [] (int v) { return SchaduwProcessor::describeShift (v); }, "Higher or lower than you play, in semitones. 12 is an octave.");
    setRow (6, "later", "Later", milliseconds, "How long after you the shadow comes in. It also needs this time to hear which note of a chord is the highest.");
    setRow (7, "velocity", "Velocity", percent, "How hard the shadow plays, compared to you.");
    setRow (8, "dynamics", "Dynamics", percent, "How far the shadow follows CC 1, CC 2 and CC 11, which set the loudness in most orchestral libraries.");

    schaduwProcessor.readNews ([] (const auto&) {});    // left over from before this window was open
    setSize (900, 520);
    update();
    startTimerHz (30);
}

SchaduwEditor::~SchaduwEditor() { setLookAndFeel (nullptr); }

void SchaduwEditor::showPresets()
{
    juce::PopupMenu menu;
    for (size_t i = 0; i < presets.size(); ++i)
        menu.addItem ((int) i + 1, presets[i].name);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
                        [safe = juce::Component::SafePointer (this)] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
            safe->schaduwProcessor.applyPreset (chosen - 1);
    });
}

void SchaduwEditor::resized()
{
    captions.clear();
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 14);
    auto top = area.removeFromTop (34);
    presetButton.setBounds (top.removeFromRight (96).reduced (0, 3));
    top.removeFromRight (20);
    on.setBounds (top.removeFromRight (110).withSizeKeepingCentre (110, 26));
    area.removeFromTop (8);
    display = area.removeFromTop (176);
    area.removeFromTop (14);

    auto line = area.removeFromTop (46);
    const auto width = (line.getWidth() - 2 * 20) / 3;
    const auto place = [&] (const char* name, juce::Component& c)
    {
        auto cell = line.removeFromLeft (width);
        line.removeFromLeft (20);
        captions.emplace_back (cell.removeFromTop (14), name);
        cell.removeFromTop (3);
        c.setBounds (cell.withHeight (26));
    };
    place ("FOLLOWS", follow);
    place ("PLAYS", plays);
    place ("SHADOW CHANNEL", channel);
    area.removeFromTop (18);

    auto left = area.removeFromLeft ((area.getWidth() - 40) / 2), right = area.withTrimmedLeft (40);
    const auto column = [&] (juce::Rectangle<int> c, const char* title, size_t first, size_t last)
    {
        captions.emplace_back (c.removeFromTop (16), title);
        c.removeFromTop (2);
        for (auto i = first; i < last; ++i)
        {
            auto r = c.removeFromTop (32);
            rows[i].captionArea = r.removeFromLeft (124);
            rows[i].valueArea = r.removeFromRight (84).withTrimmedLeft (8);
            rows[i].slider.setBounds (r);
        }
    };
    column (left, "WHICH NOTES", 0, 5);
    column (right, "THE SHADOW", 5, rows.size());
}

void SchaduwEditor::update()
{
    schaduwProcessor.readNews ([this] (const SchaduwProcessor::NoteNews& n)
    {
        const auto shadow = n.what == Engine::News::shadowBegins || n.what == Engine::News::shadowEnds;
        if (n.what == Engine::News::begins || n.what == Engine::News::shadowBegins)
        {
            if (! notes.empty() && n.time < notes.back().begin - 1.0)
                notes.clear();               // the host started the plug-in anew
            notes.push_back ({ shadow, n.note, n.time, unfinished });
            return;
        }
        for (auto i = notes.rbegin(); i != notes.rend(); ++i)
            if (i->shadow == shadow && i->note == n.note && i->end >= unfinished)
            {
                i->end = n.time;
                break;
            }
    });
    const auto now = schaduwProcessor.getTime();
    std::erase_if (notes, [now] (const ShownNote& s) { return s.end < now - secondsShown || s.begin > now + 1.0; });
    if (! juce::approximatelyEqual (std::exchange (time, now), now))
        repaint (display);
}

void SchaduwEditor::drawNotes (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto s = schaduwProcessor.readSettings();
    const auto from = juce::jmin (s.low, s.high), to = juce::jmax (s.low, s.high);
    auto lowest = from, highest = to;
    for (const auto& n : notes)
    {
        lowest = juce::jmin (lowest, n.note);
        highest = juce::jmax (highest, n.note);
    }
    lowest = juce::jmax (0, lowest - 3);
    highest = juce::jmin (127, juce::jmax (highest + 3, lowest + 30));

    area.removeFromLeft (30);                // for the names of the notes
    const auto r = area.toFloat();
    const auto rowHeight = r.getHeight() / (float) (highest - lowest + 1);
    const auto yOf = [&] (float note) { return r.getBottom() - (note - (float) lowest + 1.0f) * rowHeight; };   // top of the row

    // The notes that get a shadow.
    const auto strength = s.on ? 1.0f : 0.4f;
    const juce::Rectangle<float> range (r.getX(), yOf ((float) to), r.getWidth(), (float) (to - from + 1) * rowHeight);
    g.setColour (ui::orange.withAlpha (0.045f * strength));
    g.fillRect (range.expanded (0.0f, (float) s.margin * rowHeight).getIntersection (r));
    g.setColour (ui::orange.withAlpha (0.07f * strength));
    g.fillRect (range);
    g.setColour (ui::orange.withAlpha (0.45f * strength));
    g.fillRect (range.withHeight (1.0f));
    g.fillRect (range.withTop (range.getBottom() - 1.0f));
    g.setFont (look.monoFont (10.0f));
    g.setColour (ui::orange.withAlpha (strength));
    const auto label = [&] (int note, float y)
    {
        g.drawText (noteName (note), juce::Rectangle<float> (r.getX() - 30.0f, juce::jlimit (r.getY(), r.getBottom() - 12.0f, y - 6.0f), 28.0f, 12.0f),
                    juce::Justification::centredLeft);
    };
    label (to, range.getY());
    if (range.getHeight() > 14.0f)
        label (from, range.getBottom());

    // Say what is wrong rather than staying silent.
    juce::String message;
    if (! s.on)
        message = "The shadow is off.";
    else if (Engine::hidden (s))
        message = "The shadow plays the same keys as the melody, so you can't hear it.\nChoose a SHADOW CHANNEL or another Pitch.";
    else if (notes.empty())
       #if JucePlugin_IsMidiEffect
        message = "Play your melody on the track of the second instrument.\nIn Logic the track needs an instrument.";
       #else
        message = "Send your melody to this track.\nLet a second track with an instrument take its MIDI from here.";
       #endif

    {
        juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (area);
        const auto perSecond = r.getWidth() / (float) secondsShown;
        for (const auto shadow : { false, true })
            for (const auto& n : notes)
            {
                if (n.shadow != shadow)
                    continue;
                const auto x = r.getRight() - perSecond * (float) (time - n.begin);
                const auto end = r.getRight() - perSecond * (float) (time - juce::jmin (time, n.end));
                const auto height = juce::jlimit (3.0f, 9.0f, rowHeight - 1.0f);
                auto bar = juce::Rectangle<float> (x, yOf ((float) n.note) + (rowHeight - height) * 0.5f, juce::jmax (3.0f, end - x - 1.0f), height);
                const auto alpha = n.end > time ? 1.0f : 0.65f;
                g.setColour ((shadow ? ui::orange : ui::lcd).withAlpha (alpha));
                if (shadow)                  // just under the melody, like a shadow
                    bar = bar.withHeight (juce::jmax (2.5f, height * 0.5f)).translated (0.0f, height * 0.85f);
                g.fillRoundedRectangle (bar, 1.5f);
            }
    }
    if (message.isNotEmpty())
    {
        g.setFont (look.monoFont (13.0f));
        g.setColour (Engine::hidden (s) && s.on ? ui::amber : ui::lcdDim);
        g.drawFittedText (message, area.withTrimmedLeft (16), juce::Justification::centredLeft, 3);
    }
}

void SchaduwEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 14);
    g.setColour (ui::text);
    g.setFont (look.displayFont (17.0f, 0.12f));
    g.drawText ("SCHADUW", content.withHeight (34), juce::Justification::centredLeft);

    auto legend = content.withHeight (34).withTrimmedLeft (190);
    g.setFont (look.monoFont (11.0f));
    for (const auto& [name, colour] : { std::pair { "melody", ui::lcd }, std::pair { "shadow", ui::orange } })
    {
        auto item = legend.removeFromLeft (84);
        g.setColour (colour);
        g.fillRoundedRectangle (item.removeFromLeft (14).withSizeKeepingCentre (14, 4).toFloat(), 2.0f);
        g.setColour (ui::muted);
        g.drawText (name, item.withTrimmedLeft (7), juce::Justification::centredLeft);
    }

    shibui::LookAndFeel::drawDisplay (g, display);
    drawNotes (g, display.reduced (10, 8));

    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::muted);
    for (const auto& [area, text] : captions)
        g.drawText (text, area, juce::Justification::centredLeft);

    g.setFont (look.monoFont (12.0f));
    for (const auto& row : rows)
    {
        g.setColour (ui::textSoft);
        g.drawText (row.caption, row.captionArea, juce::Justification::centredLeft);
        g.setColour (ui::orange);
        g.drawText (row.describe (juce::roundToInt (row.slider.getValue())), row.valueArea, juce::Justification::centredLeft);
    }
}
