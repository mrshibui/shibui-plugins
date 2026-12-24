// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

BandrecorderEditor::Look::Look()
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

void BandrecorderEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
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

void BandrecorderEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

BandrecorderEditor::Control::Control (BandrecorderEditor& editor, const char* id, const char* text, const char* tip)
    : parameter (*editor.recorder.parameters.getParameter (id)), caption (text), attachment (editor.recorder.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor] { editor.repaint(); };
    editor.addAndMakeVisible (slider);
}

BandrecorderEditor::BandrecorderEditor (BandrecorderProcessor& p)
    : AudioProcessorEditor (p), recorder (p), speedAttachment (p.parameters, "speed", speedMenu)
{
    setLookAndFeel (&look);

    static constexpr const char* specs[8][3] {
        { "drive",   "DRIVE",   "How loud the sound goes onto the tape: from clean to thick and squeezed. The loudness stays about the same." },
        { "valve",   "VALVE",   "The valves in the machine: a rounder, fuller tone." },
        { "warmth",  "WARMTH",  "Fuller bass and softer treble. 100 % suits the tape speed; at 0 % the tone stays flat." },
        { "hiss",    "HISS",    "Tape hiss. It fades away 2 seconds after the last sound." },
        { "wow",     "WOW",     "Slow pitch movement, as the largest deviation. Tracks with the same settings move together." },
        { "flutter", "FLUTTER", "Fast pitch movement, as the largest deviation." },
        { "mix",     "MIX",     "Balance with the original. With wow or flutter on, less than 100 % sounds like a chorus." },
        { "output",  "OUTPUT",  "Volume after everything else." } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i][0], specs[i][1], specs[i][2]);

    presetMenu.setTitle ("Preset");
    presetMenu.setTextWhenNothingSelected ("Own setting");
    presetMenu.onChange = [this] { recorder.applyPreset (presetMenu.getSelectedId() - 1); repaint(); };
    speedMenu.setTitle ("Tape speed");
    for (auto* menu : { &presetMenu, &speedMenu })
        addAndMakeVisible (menu);

    setSize (640, 428);
    timerCallback();
    startTimerHz (30);
}

BandrecorderEditor::~BandrecorderEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void BandrecorderEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    display = area.removeFromTop (148);
    picture = display.withTrimmedLeft (264).reduced (10, 8);
    auto menus = display.reduced (14, 18).withWidth (236);
    for (auto* menu : { &presetMenu, &speedMenu })
        menu->setBounds (menus.removeFromTop (58).withTrimmedTop (18).withHeight (27));

    area.removeFromTop (14);
    auto left = area.removeFromLeft ((area.getWidth() - 28) / 2);
    auto right = area.withTrimmedLeft (28);
    for (size_t i = 0; i < 4; ++i)
    {
        controls[i]->slider.setBounds (left.removeFromTop (48).withTrimmedTop (18).withHeight (26));
        controls[i + 4]->slider.setBounds (right.removeFromTop (48).withTrimmedTop (18).withHeight (26));
    }
}

void BandrecorderEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("BANDRECORDER", content.withHeight (30), juce::Justification::centredLeft);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (11.0f, 0.12f));
    g.drawText ("WARM TAPE FOR A WHOLE TRACK", content.withHeight (30), juce::Justification::centredRight);

    shibui::LookAndFeel::drawDisplay (g, display);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    for (const auto& [menu, text] : std::initializer_list<std::pair<const juce::ComboBox*, const char*>> {
             { &presetMenu, "PRESET" }, { &speedMenu, "TAPE SPEED" } })
        g.drawText (text, menu->getBounds().translated (0, -17).withHeight (16), juce::Justification::centredLeft);
    auto area = picture.toFloat();
    drawMeter (g, area.removeFromBottom (34.0f));
    drawReels (g, area);

    for (const auto& control : controls)
    {
        const auto caption = control->slider.getBounds().translated (0, -18).withHeight (18);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control->caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (ui::orange);
        g.drawText (control->parameter.getCurrentValueAsText() + " " + control->parameter.getLabel(), caption, juce::Justification::centredRight);
    }
}

// Two reels, with the tape running past the heads below them.
void BandrecorderEditor::drawReels (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto radius = area.getHeight() * 0.5f - 4.0f;
    const std::array<juce::Point<float>, 2> centres { juce::Point<float> { area.getCentreX() - radius - 24.0f, area.getY() + radius + 1.0f },
                                                      juce::Point<float> { area.getCentreX() + radius + 24.0f, area.getY() + radius + 1.0f } };
    const auto tapeY = area.getBottom() - 1.0f;
    const auto heads = juce::Rectangle<float> (44.0f, 9.0f).withCentre ({ area.getCentreX(), tapeY - 5.0f });

    for (size_t i = 0; i < centres.size(); ++i)
    {
        const auto centre = centres[i];
        const auto circle = [centre] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (centre); };
        const auto wound = radius * (i == 0 ? 0.88f : 0.66f);
        g.setColour (ui::orange.withAlpha (0.28f));
        g.fillEllipse (circle (wound));
        g.setColour (ui::display);
        g.fillEllipse (circle (radius * 0.36f));
        g.setColour (ui::lcd);
        g.drawEllipse (circle (radius), 1.6f);
        g.drawEllipse (circle (radius * 0.36f), 1.2f);
        g.fillEllipse (circle (2.5f));
        for (int spoke = 0; spoke < 3; ++spoke)
        {
            const auto angle = turn * (i == 0 ? 0.75f : 1.0f) + (float) spoke * juce::MathConstants<float>::twoPi / 3.0f;
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.36f, angle), centre.getPointOnCircumference (radius, angle) }, 2.4f);
        }
        juce::Path tape;
        tape.startNewSubPath (centre.x + (i == 0 ? -wound : wound), centre.y);
        tape.lineTo (centre.x + (i == 0 ? -radius * 0.8f : radius * 0.8f), tapeY);
        tape.lineTo (area.getCentreX(), tapeY);
        g.setColour (ui::orange.withAlpha (0.8f));
        g.strokePath (tape, juce::PathStrokeType (1.4f));
    }
    g.setColour (ui::lcdDim);
    g.fillRoundedRectangle (heads, 2.0f);
}

// Level on tape. Right of 0 the tape audibly squeezes the sound.
void BandrecorderEditor::drawMeter (juce::Graphics& g, juce::Rectangle<float> area) const
{
    area.removeFromTop (9.0f);
    constexpr float lowest = -24.0f, highest = 12.0f;
    const auto xOf = [&] (float db) { return area.getX() + area.getWidth() * (juce::jlimit (lowest, highest, db) - lowest) / (highest - lowest); };
    const auto scale = area.removeFromBottom (12.0f);
    g.setFont (look.monoFont (9.5f));
    for (const auto db : { -20, -10, 0, 6 })
    {
        g.setColour (db > 0 ? ui::amber : ui::lcdDim);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (30.0f, 12.0f).withCentre ({ xOf ((float) db), scale.getCentreY() }),
                    juce::Justification::centred);
    }
    for (const auto level : shownDb)
    {
        const auto bar = area.removeFromTop (5.0f);
        area.removeFromTop (1.0f);
        g.setColour (ui::lcdDim.withAlpha (0.25f));
        g.fillRect (bar);
        g.setColour (ui::lcd);
        g.fillRect (bar.withRight (xOf (juce::jmin (0.0f, level))));
        g.setColour (ui::amber);
        g.fillRect (bar.withLeft (xOf (0.0f)).withRight (juce::jmax (xOf (0.0f), xOf (level))));
    }
}

void BandrecorderEditor::timerCallback()
{
    const auto id = recorder.findMatchingPreset() + 1;   // 0 shows "Own setting"
    if (id != presetMenu.getSelectedId() && ! presetMenu.isPopupActive())
        presetMenu.setSelectedId (id, juce::dontSendNotification);

    const auto running = recorder.running.load();
    if (running)
        turn = std::fmod (turn + 0.045f * (float) (1 << recorder.currentSettings().speed), 4.0f * juce::MathConstants<float>::twoPi);
    auto changed = running;
    for (size_t c = 0; c < shownDb.size(); ++c)
    {
        const auto now = running ? recorder.meterDb[c].load() : -90.0f;
        changed = changed || ! juce::exactlyEqual (now, shownDb[c]);
        shownDb[c] = now;
    }
    if (changed)
        repaint (picture);
}
