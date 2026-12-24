// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"
#include "Presets.h"

namespace ui = shibui::colours;
using namespace canon;

static const std::array<juce::Colour, numVoices> voiceColours { ui::lcd, ui::orange, juce::Colour (0xff7fb2ff), juce::Colour (0xffe58acb) };
static constexpr double beatsBack = 8.0, beatsAhead = 16.0;

static juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
static juce::String describeDelay (double beats)
{
    const auto text = juce::approximatelyEqual (beats, std::floor (beats)) ? juce::String ((int) beats)
                                                                          : juce::String (beats, 2).trimCharactersAtEnd ("0");
    return text + (juce::approximatelyEqual (beats, 1.0) ? " beat" : " beats");
}

CanonEditor::CanonEditor (CanonProcessor& p) : AudioProcessorEditor (p), canonProcessor (p)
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

    presetButton.onClick = [this] { showPresets(); };
    addAndMakeVisible (presetButton);

    const auto addCombo = [this] (juce::ComboBox& box, const char* id, const char* title, const char* tip)
    {
        box.addItemList (canonProcessor.parameters.getParameter (id)->getAllValueStrings(), 1);
        box.setTitle (title);
        box.setTooltip (tip);
        comboAttachments.push_back (std::make_unique<State::ComboBoxAttachment> (canonProcessor.parameters, id, box));
        addAndMakeVisible (box);
    };
    addCombo (key, "key", "Key", "The key of your piece. Shifted and mirrored voices stay in it.");
    addCombo (scale, "scale", "Scale", "The scale of your piece. Chromatic: a step is a semitone.");
    addCombo (channels, "channels", "Channels", "One per voice: voice 1 sends on MIDI channel 1, voice 2 on channel 2, and so on. For Logic, to give every voice its own instrument.");
    addCombo (plays, "plays", "Plays", "Which voices this copy of the plug-in plays. For Ableton Live: one copy per instrument.");
    scale.onChange = [this] { repaint(); };

    axis.setTitle ("Mirror around");
    axis.setTooltip ("A mirrored voice goes down as far as you go up from this note.");
    axisAttachment = std::make_unique<State::SliderAttachment> (p.parameters, "axis", axis);
    axis.onValueChange = [this] { repaint(); };
    addAndMakeVisible (axis);

    for (int v = 0; v < numVoices; ++v)
    {
        auto& row = rows[(size_t) v];
        const auto name = "Voice " + juce::String (v + 1), id = "voice" + juce::String (v + 1);
        row.on.setButtonText (name);
        row.onAttachment = std::make_unique<State::ButtonAttachment> (p.parameters, id + "On", row.on);
        addAndMakeVisible (row.on);
        if (v == 0)
        {
            row.on.setTooltip ("The melody as you play it. Switch it off to hear only the other voices.");
            continue;
        }
        const auto addSlider = [&] (juce::Slider& s, std::unique_ptr<State::SliderAttachment>& attachment, const char* what, const char* tip)
        {
            attachment = std::make_unique<State::SliderAttachment> (p.parameters, id + what, s);
            s.setTitle (name + " " + what);
            s.setTooltip (tip);
            s.onValueChange = [this] { repaint(); };
            addAndMakeVisible (s);
        };
        addSlider (row.delay, row.delayAttachment, "Delay", "How much later this voice comes in, in quarter notes.");
        addSlider (row.shift, row.shiftAttachment, "Shift", "Higher or lower, in steps of the scale. Double-click for the default.");
        addSlider (row.level, row.levelAttachment, "Velocity", "Softer or louder than you play.");
        row.mirrorAttachment = std::make_unique<State::ButtonAttachment> (p.parameters, id + "Mirror", row.mirror);
        row.mirror.setTitle (name + " mirror");
        row.mirror.setTooltip ("Turns the melody upside down: up becomes down.");
        addAndMakeVisible (row.mirror);
    }

    canonProcessor.readNews ([] (const auto&) {});      // left over from before this window was open
    setSize (900, 500);
    update();
    startTimerHz (30);
}

CanonEditor::~CanonEditor() { setLookAndFeel (nullptr); }

void CanonEditor::showPresets()
{
    juce::PopupMenu menu;
    for (size_t i = 0; i < presets.size(); ++i)
        menu.addItem ((int) i + 1, presets[i].name);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
                        [safe = juce::Component::SafePointer (this)] (int chosen)
    {
        if (safe != nullptr && chosen > 0)
            safe->canonProcessor.applyPreset (chosen - 1);
    });
}

void CanonEditor::resized()
{
    captions.clear();
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 14);
    presetButton.setBounds (area.removeFromTop (34).removeFromRight (96).reduced (0, 3));
    area.removeFromTop (8);
    display = area.removeFromTop (170);
    area.removeFromTop (14);

    auto global = area.removeFromTop (46);
    const auto place = [&] (int width, const char* name, juce::Component& c)
    {
        auto cell = global.removeFromLeft (width).withTrimmedRight (12);
        captions.emplace_back (cell.removeFromTop (14), name);
        cell.removeFromTop (3);
        c.setBounds (cell.withHeight (26));
    };
    place (84, "KEY", key);
    place (186, "SCALE", scale);
    place (250, "MIRROR AROUND", axis);
    place (150, "CHANNELS", channels);
    global.setWidth (global.getWidth() + 12);
    place (global.getWidth(), "PLAYS", plays);
    area.removeFromTop (16);

    auto heads = area.removeFromTop (16);
    heads.removeFromLeft (120);
    captions.emplace_back (heads.removeFromLeft (222), "LATER");
    captions.emplace_back (heads.removeFromLeft (250), "HIGHER OR LOWER");
    heads.removeFromLeft (92);
    captions.emplace_back (heads, "VELOCITY");

    for (auto& row : rows)
    {
        row.area = area.removeFromTop (34);
        auto line = row.area;
        row.on.setBounds (line.removeFromLeft (120).withSizeKeepingCentre (120, 26));
        row.delay.setBounds (line.removeFromLeft (222).withTrimmedRight (92));
        row.shift.setBounds (line.removeFromLeft (250).withTrimmedRight (120));
        row.mirror.setBounds (line.removeFromLeft (92).withSizeKeepingCentre (92, 26));
        row.level.setBounds (line.withTrimmedLeft (10).withTrimmedRight (48));
    }
}

void CanonEditor::update()
{
    canonProcessor.readNews ([this] (const CanonProcessor::NoteNews& n)
    {
        switch (n.what)
        {
            case Engine::News::begins:
                notes.push_back ({ n.voice, n.note, n.beat, 1.0e9 });
                break;
            case Engine::News::ends:
                for (auto i = notes.rbegin(); i != notes.rend(); ++i)
                    if (i->voice == n.voice && i->note == n.note && i->end > 1.0e8)
                    {
                        i->end = n.beat;
                        break;
                    }
                break;
            case Engine::News::cleared:
                std::erase_if (notes, [&n] (const ShownNote& s) { return s.voice == n.voice && s.begin >= n.beat; });
                for (auto& s : notes)
                    if (s.voice == n.voice)
                        s.end = juce::jmin (s.end, n.beat);
                break;
        }
    });
    const auto now = canonProcessor.getBeat();
    if (now < beat)                          // the host started the plug-in anew
        std::erase_if (notes, [now] (const ShownNote& s) { return s.begin > now + 40.0; });
    std::erase_if (notes, [now] (const ShownNote& s) { return s.end < now - beatsBack; });
    if (! juce::approximatelyEqual (std::exchange (beat, now), now))
        repaint (display);
}

void CanonEditor::drawNotes (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto r = area.toFloat();
    const auto perBeat = r.getWidth() / (float) (beatsBack + beatsAhead);
    const auto nowX = r.getX() + perBeat * (float) beatsBack;

    g.setColour (ui::lcdDim.withAlpha (0.5f));
    g.fillRect (nowX, r.getY(), 1.0f, r.getHeight());
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::lcdDim);
    g.drawText ("NOW", juce::Rectangle<float> (nowX + 5.0f, r.getY(), 40.0f, 12.0f), juce::Justification::centredLeft);
    if (notes.empty())
    {
        g.setFont (look.monoFont (13.0f));
       #if JucePlugin_IsMidiEffect
        const char* hint = "Play a melody. The other voices appear on the right.\nIn Logic the track needs an instrument.";
       #else
        const char* hint = "Play a melody. The other voices appear on the right.\nLet a second track with an instrument take its MIDI from here.";
       #endif
        g.drawFittedText (hint, area.withTrimmedLeft (area.getWidth() / 3 + 16), juce::Justification::centredLeft, 3);
        return;
    }

    auto low = 127, high = 0;
    for (const auto& n : notes)
    {
        low = juce::jmin (low, n.note);
        high = juce::jmax (high, n.note);
    }
    const auto middle = (float) (low + high) * 0.5f, span = (float) juce::jmax (24, high - low + 3);
    const auto rowHeight = r.getHeight() / span;

    juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (area);
    for (const auto& n : notes)
    {
        const auto x = nowX + perBeat * (float) (n.begin - beat);
        const auto end = n.end > 1.0e8 ? juce::jmax (n.begin, beat) : n.end;
        const auto bar = juce::Rectangle<float> (x, r.getCentreY() - ((float) n.note - middle + 0.5f) * rowHeight,
                                                 juce::jmax (3.0f, perBeat * (float) (end - n.begin) - 1.0f), juce::jmin (9.0f, juce::jmax (3.0f, rowHeight - 1.0f)));
        const auto sounds = n.begin <= beat && n.end > beat;
        g.setColour (voiceColours[(size_t) n.voice].withAlpha (sounds ? 1.0f : n.begin > beat ? 0.4f : 0.65f));
        g.fillRoundedRectangle (bar, 1.5f);
    }
}

void CanonEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 14);
    g.setColour (ui::text);
    g.setFont (look.displayFont (17.0f, 0.12f));
    g.drawText ("CANON", content.withHeight (34), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    drawNotes (g, display.reduced (10, 8));

    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::muted);
    for (const auto& [area, text] : captions)
        g.drawText (text, area, juce::Justification::centredLeft);

    const auto scaleSize = scales[(size_t) juce::jmax (0, scale.getSelectedItemIndex())].size;
    g.setFont (look.monoFont (10.5f));
    g.setColour (ui::orange);
    g.drawText (noteName (juce::roundToInt (axis.getValue())), axis.getBounds().translated (0, -17).withHeight (14), juce::Justification::centredRight);
    for (int v = 0; v < numVoices; ++v)
    {
        const auto& row = rows[(size_t) v];
        g.setColour (voiceColours[(size_t) v]);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, 18.0f).withCentre ({ (float) row.area.getX() - 9.0f, (float) row.area.getCentreY() }), 2.0f);
        g.setFont (look.monoFont (12.0f));
        if (v == 0)
        {
            g.setColour (ui::muted);
            g.drawText ("the melody as you play it", row.area.withTrimmedLeft (128), juce::Justification::centredLeft);
            continue;
        }
        g.setColour (ui::orange);
        const auto right = [&] (const juce::Slider& s, int width) { return s.getBounds().withX (s.getRight() + 8).withWidth (width); };
        g.drawText (describeDelay (row.delay.getValue()), right (row.delay, 80), juce::Justification::centredLeft);
        g.drawText (CanonProcessor::describeShift (juce::roundToInt (row.shift.getValue()), scaleSize), right (row.shift, 112), juce::Justification::centredLeft);
        g.drawText (juce::String (juce::roundToInt (row.level.getValue())) + "%", right (row.level, 40), juce::Justification::centredLeft);
    }
}
