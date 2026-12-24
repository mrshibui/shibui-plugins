// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

TapeLoopEditor::Look::Look()
{
    setColour (juce::ComboBox::textColourId, ui::lcd);
    setColour (juce::PopupMenu::backgroundColourId, ui::faceBottom);
    setColour (juce::PopupMenu::textColourId, ui::textSoft);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ui::teal.withAlpha (0.2f));
    setColour (juce::PopupMenu::highlightedTextColourId, ui::text);
    setColour (juce::TooltipWindow::backgroundColourId, ui::ear);
    setColour (juce::TooltipWindow::textColourId, ui::text);
    setColour (juce::TooltipWindow::outlineColourId, ui::muted);
}

void TapeLoopEditor::Look::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted, bool down)
{
    shibui::LookAndFeel::drawButtonBackground (g, button, colour, highlighted, down);
    if (button.getToggleState())
    {
        g.setColour (ui::teal);
        g.fillRect (button.getLocalBounds().reduced (6, 0).removeFromBottom (4).withHeight (2));
    }
}

void TapeLoopEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff0a1512));
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (box.hasKeyboardFocus (true) ? ui::teal : ui::lcdDim.withAlpha (0.5f));
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
    juce::Path arrow;
    const auto x = (float) width - 16.0f, y = (float) height * 0.5f;
    arrow.startNewSubPath (x - 4.0f, y - 2.0f);
    arrow.lineTo (x, y + 2.0f);
    arrow.lineTo (x + 4.0f, y - 2.0f);
    g.setColour (ui::lcd);
    g.strokePath (arrow, juce::PathStrokeType (1.5f));
}

void TapeLoopEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

TapeLoopEditor::Control::Control (TapeLoopEditor& editor, const char* id, const char* text, const char* tip)
    : parameter (*editor.tape.parameters.getParameter (id)), caption (text), attachment (editor.tape.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor] { editor.repaint(); };
    editor.addAndMakeVisible (slider);
}

TapeLoopEditor::TapeLoopEditor (TapeLoopProcessor& p)
    : AudioProcessorEditor (p), tape (p),
      syncAttachment (*p.parameters.getParameter ("sync"), [this] (float value) { showSync (value >= 0.5f); }),
      recordAttachment (p.parameters, "record", record)
{
    setLookAndFeel (&look);

    static constexpr const char* specs[11][3] {
        { "length",    "LOOP",       "Length of the tape, in the tempo of your project." },
        { "seconds",   "LOOP",       "Length of the tape in seconds." },
        { "repeats",   "REPEATS",    "How many times a sound comes round before it is gone. Wear makes it go sooner." },
        { "endsAfter", "ENDS AFTER", "The tape is silent this long after the last sound that came in, so a bounce ends too." },
        { "mix",       "MIX",        "0 %: only the input. 50 %: input and tape both at full level. 100 %: only the tape." },
        { "output",    "OUTPUT",     "Volume after everything else." },
        { "dulling",   "DULLING",    "Treble that is lost on every pass." },
        { "dropouts",  "DROPOUTS",   "Bare spots on the tape. They stay in place and get deeper on every pass." },
        { "wobble",    "WOBBLE",     "Unsteady speed. It adds up on every pass." },
        { "hiss",      "HISS",       "Tape noise that is added on every pass." },
        { "drive",     "DRIVE",      "Distortion of a tape that is recorded too loud, a little more on every pass." } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i][0], specs[i][1], specs[i][2]);

    bars.onClick = [this] { syncAttachment.setValueAsCompleteGesture (1.0f); };
    free.onClick = [this] { syncAttachment.setValueAsCompleteGesture (0.0f); };
    erase.onClick = [this] { tape.engine.requestErase(); };
    bars.setTooltip ("The loop follows the tempo of your project.");
    free.setTooltip ("The loop has a length in seconds.");
    erase.setTooltip ("Wipes everything that is on the tape.");
    record.setTooltip ("Off: new sound stays off the tape, so you can play along with the loop.");

    for (size_t i = 0; i < presets.size(); ++i)
        presetMenu.addItem (presets[i].name, (int) i + 1);
    presetMenu.setTitle ("Preset");
    presetMenu.setTextWhenNothingSelected ("Own setting");
    presetMenu.onChange = [this] { tape.applyPreset (presetMenu.getSelectedId() - 1); repaint(); };

    for (auto* c : std::initializer_list<juce::Component*> { &bars, &free, &erase, &record, &presetMenu })
        addAndMakeVisible (c);
    syncAttachment.sendInitialUpdate();

    setSize (640, 424);
    timerCallback();
    startTimerHz (30);
}

TapeLoopEditor::~TapeLoopEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void TapeLoopEditor::showSync (bool synced)
{
    bars.setToggleState (synced, juce::dontSendNotification);
    free.setToggleState (! synced, juce::dontSendNotification);
    controls[0]->slider.setVisible (synced);
    controls[1]->slider.setVisible (! synced);
    repaint();
}

void TapeLoopEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    auto header = area.removeFromTop (30);
    record.setBounds (header.removeFromRight (96).withSizeKeepingCentre (96, 26));
    header.removeFromRight (14);
    free.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 26));
    header.removeFromRight (4);
    bars.setBounds (header.removeFromRight (74).withSizeKeepingCentre (74, 26));

    area.removeFromTop (12);
    display = area.removeFromTop (96);
    presetMenu.setBounds (display.getX() + 14, display.getY() + 28, 200, 26);
    erase.setBounds (display.getX() + 14, display.getY() + 62, 104, 22);

    area.removeFromTop (14);
    auto left = area.removeFromLeft ((area.getWidth() - 28) / 2);
    auto right = area.withTrimmedLeft (28);
    const auto next = [] (juce::Rectangle<int>& column) { return column.removeFromTop (48).withTrimmedTop (18).withHeight (26); };
    const auto loop = next (left);
    controls[0]->slider.setBounds (loop);
    controls[1]->slider.setBounds (loop);
    for (size_t i = 2; i < 6; ++i)
        controls[i]->slider.setBounds (next (left));
    for (size_t i = 6; i < 11; ++i)
        controls[i]->slider.setBounds (next (right));
}

void TapeLoopEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("TAPE LOOP", content.withHeight (30), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    g.drawText ("PRESET", display.reduced (14, 8).withHeight (16), juce::Justification::centredLeft);
    drawTape (g, display.withTrimmedLeft (232).reduced (14, 14).toFloat());

    for (const auto& control : controls)
    {
        if (! control->slider.isVisible())
            continue;
        const auto caption = control->slider.getBounds().translated (0, -18).withHeight (18);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control->caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (ui::orange);
        g.drawText ((control->parameter.getCurrentValueAsText() + " " + control->parameter.getLabel()).trim(), caption, juce::Justification::centredRight);
    }
}

// The loop as a belt that runs past the head at the top. The bars show how loud each part of the tape is.
void TapeLoopEditor::drawTape (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto belt = area.reduced (7.0f);
    const auto radius = belt.getHeight() * 0.5f, straight = belt.getWidth() - belt.getHeight();
    const auto arc = juce::MathConstants<float>::pi * radius, total = 2.0f * (straight + arc);

    // A point on the belt and the direction outwards, clockwise from the middle of the top (0 to 1).
    const auto along = [&] (float t)
    {
        using Pair = std::pair<juce::Point<float>, juce::Point<float>>;
        auto s = (t - std::floor (t)) * total;
        const auto cx = belt.getCentreX(), cy = belt.getCentreY(), half = straight * 0.5f;
        if (s < half)
            return Pair { { cx + s, belt.getY() }, { 0.0f, -1.0f } };
        s -= half;
        if (s < arc)
        {
            const juce::Point<float> out { std::sin (s / radius), -std::cos (s / radius) };
            return Pair { juce::Point<float> { cx + half, cy } + out * radius, out };
        }
        s -= arc;
        if (s < straight)
            return Pair { { cx + half - s, belt.getBottom() }, { 0.0f, 1.0f } };
        s -= straight;
        if (s < arc)
        {
            const juce::Point<float> out { -std::sin (s / radius), std::cos (s / radius) };
            return Pair { juce::Point<float> { cx - half, cy } + out * radius, out };
        }
        return Pair { { cx - half + (s - arc), belt.getY() }, { 0.0f, -1.0f } };
    };

    g.setColour (ui::lcdDim.withAlpha (0.35f));
    g.drawRoundedRectangle (belt, radius, 1.0f);

    const auto turn = tape.engine.turn();
    g.setColour (ui::lcd);
    for (int i = 0; i < TapeEngine::numCells; ++i)
    {
        const auto db = juce::Decibels::gainToDecibels (tape.engine.cellLevel (i), -60.0f);
        const auto size = juce::jlimit (0.0f, 7.0f, 7.0f * (db + 48.0f) / 48.0f);
        if (size <= 0.0f)
            continue;
        const auto [point, out] = along (turn - ((float) i + 0.5f) / (float) TapeEngine::numCells);
        g.drawLine ({ point - out * size, point + out * size }, 1.5f);
    }

    g.setColour (ui::orange);   // the head
    g.fillRect (juce::Rectangle<float> (2.0f, 20.0f).withCentre ({ belt.getCentreX(), belt.getY() }));

    const auto settings = tape.currentSettings();
    const auto middle = belt.reduced (radius * 0.6f, 12.0f);
    g.setFont (look.monoFont (16.0f));
    g.setColour (ui::lcd);
    g.drawText (juce::String (settings.loopSeconds, settings.loopSeconds < 10.0 ? 2 : 1) + " s",
                middle.withTrimmedBottom (middle.getHeight() * 0.42f), juce::Justification::centred);
    g.setFont (look.monoFont (10.0f));
    g.setColour (ui::lcdDim);
    g.drawText ("tail " + juce::String (juce::roundToInt (TapeEngine::tailSeconds (settings))) + " s",
                middle.withTrimmedTop (middle.getHeight() * 0.58f), juce::Justification::centred);
}

void TapeLoopEditor::timerCallback()
{
    repaint (display);
    if (ticks++ % 3 != 0)
        return;
    const auto id = tape.findMatchingPreset() + 1;   // 0 shows "Own setting"
    if (id != presetMenu.getSelectedId() && ! presetMenu.isPopupActive())
        presetMenu.setSelectedId (id, juce::dontSendNotification);
}
