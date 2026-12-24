// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

ArchiveSoundEditor::Look::Look()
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

void ArchiveSoundEditor::Look::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted, bool down)
{
    shibui::LookAndFeel::drawButtonBackground (g, button, colour, highlighted, down);
    if (button.getToggleState())
    {
        g.setColour (ui::teal);
        g.fillRect (button.getLocalBounds().reduced (6, 0).removeFromBottom (4).withHeight (2));
    }
}

void ArchiveSoundEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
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

void ArchiveSoundEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

ArchiveSoundEditor::Control::Control (ArchiveSoundEditor& editor, const char* id, const char* text, const char* tip)
    : parameter (*editor.archive.parameters.getParameter (id)), caption (text), attachment (editor.archive.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor] { editor.repaint(); };
    editor.addAndMakeVisible (slider);
}

ArchiveSoundEditor::ArchiveSoundEditor (ArchiveSoundProcessor& p)
    : AudioProcessorEditor (p), archive (p),
      mediumAttachment (*p.parameters.getParameter ("medium"), [this] (float value)
                        {
                            record.setToggleState (value < 0.5f, juce::dontSendNotification);
                            radio.setToggleState (value >= 0.5f && value < 1.5f, juce::dontSendNotification);
                            film.setToggleState (value >= 1.5f, juce::dontSendNotification);
                        }),
      monoAttachment (p.parameters, "mono", mono)
{
    setLookAndFeel (&look);

    static constexpr const char* specs[14][3] {
        { "lowCut",  "LOW CUT",  "Removes the bass, as old equipment did." },
        { "highCut", "HIGH CUT", "Removes the treble, as old equipment did." },
        { "horn",    "HORN",     "Resonances of a gramophone horn or a small speaker." },
        { "drive",   "DRIVE",    "Distortion of a recording that was cut too loud." },
        { "compression", "COMPRESSION", "Loud parts down and quiet parts up, as radio stations and film studios did." },
        { "wear",    "WEAR",     "Damage to the sound itself: lost detail, a sagging level and a grain that follows the music." },
        { "mix",     "MIX",      "Balance between the original and the archive sound." },
        { "noise",   "NOISE",    "78 rpm: surface noise. Radio and film: hiss and hum." },
        { "crackle", "CRACKLE",  "78 rpm: ticks, pops and scratches. Radio: bursts of static. Film: ticks from dust." },
        { "blend",   "BLEND",    "At 100 % noise and crackle go through the same equipment as the music. At 0 % they lie on top." },
        { "wow",     "WOW",      "Slow pitch movement, once per turn of the record. The value is the largest deviation." },
        { "flutter", "FLUTTER",  "Fast pitch movement. The value is the largest deviation." },
        { "room",    "ROOM",     "The hall or living room in which the old equipment plays." },
        { "output",  "OUTPUT",   "Volume after everything else." } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i][0], specs[i][1], specs[i][2]);

    record.onClick = [this] { mediumAttachment.setValueAsCompleteGesture (0.0f); };
    radio.onClick  = [this] { mediumAttachment.setValueAsCompleteGesture (1.0f); };
    film.onClick   = [this] { mediumAttachment.setValueAsCompleteGesture (2.0f); };
    record.setTooltip ("Noise and wow of a 78 rpm record.");
    radio.setTooltip ("Noise and drift of a radio.");
    film.setTooltip ("Noise of the sound track beside an old film.");
    mono.setTooltip ("Adds left and right together. The noise follows.");

    for (size_t i = 0; i < presets.size(); ++i)
        presetMenu.addItem (presets[i].name, (int) i + 1);
    presetMenu.setTitle ("Preset");
    presetMenu.setTextWhenNothingSelected ("Own setting");
    presetMenu.onChange = [this] { archive.applyPreset (presetMenu.getSelectedId() - 1); repaint(); };

    for (auto* c : std::initializer_list<juce::Component*> { &record, &radio, &film, &mono, &presetMenu })
        addAndMakeVisible (c);
    mediumAttachment.sendInitialUpdate();

    setSize (640, 520);
    timerCallback();
    startTimerHz (10);
}

ArchiveSoundEditor::~ArchiveSoundEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void ArchiveSoundEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    auto header = area.removeFromTop (30);
    mono.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 26));
    header.removeFromRight (14);
    film.setBounds (header.removeFromRight (74).withSizeKeepingCentre (74, 26));
    header.removeFromRight (4);
    radio.setBounds (header.removeFromRight (74).withSizeKeepingCentre (74, 26));
    header.removeFromRight (4);
    record.setBounds (header.removeFromRight (74).withSizeKeepingCentre (74, 26));

    area.removeFromTop (12);
    display = area.removeFromTop (96);
    presetMenu.setBounds (display.getX() + 14, display.getY() + 36, 200, 28);

    area.removeFromTop (14);
    auto left = area.removeFromLeft ((area.getWidth() - 28) / 2);
    auto right = area.withTrimmedLeft (28);
    for (size_t i = 0; i < 7; ++i)
    {
        controls[i]->slider.setBounds (left.removeFromTop (48).withTrimmedTop (18).withHeight (26));
        controls[i + 7]->slider.setBounds (right.removeFromTop (48).withTrimmedTop (18).withHeight (26));
    }
}

void ArchiveSoundEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("ARCHIVE SOUND", content.withHeight (30), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    g.drawText ("PRESET", display.reduced (14, 12).withHeight (16), juce::Justification::centredLeft);
    drawCurve (g, display.withTrimmedLeft (232).reduced (12, 10).toFloat());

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

// The band that is left, from 20 Hz to 20 kHz.
void ArchiveSoundEditor::drawCurve (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto labels = area.removeFromBottom (14.0f);
    const auto xOf = [&] (double hz) { return area.getX() + area.getWidth() * (float) (std::log10 (hz / 20.0) / 3.0); };
    const auto yOf = [&] (double db) { return juce::jmap ((float) juce::jlimit (-36.0, 15.0, db), -36.0f, 15.0f, area.getBottom(), area.getY()); };

    g.setFont (look.monoFont (9.0f));
    for (const auto& [hz, name] : std::initializer_list<std::pair<double, const char*>> { { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        g.setColour (ui::lcdDim.withAlpha (0.25f));
        g.fillRect (xOf (hz), area.getY(), 1.0f, area.getHeight());
        g.setColour (ui::lcdDim);
        g.drawText (name, labels.withWidth (30.0f).withCentre ({ xOf (hz), labels.getCentreY() }), juce::Justification::centred);
    }
    g.setColour (ui::lcdDim.withAlpha (0.25f));
    g.fillRect (area.getX(), yOf (0.0), area.getWidth(), 1.0f);

    const auto settings = archive.currentSettings();
    juce::Path curve;
    for (int x = 0; x <= (int) area.getWidth(); ++x)
    {
        const auto hz = 20.0 * std::pow (10.0, 3.0 * x / area.getWidth());
        const juce::Point<float> point { area.getX() + (float) x, yOf (ArchiveEngine::toneDecibels (settings, hz, 96000.0)) };
        x == 0 ? curve.startNewSubPath (point) : curve.lineTo (point);
    }
    auto fill = curve;
    fill.lineTo (area.getBottomRight());
    fill.lineTo (area.getBottomLeft());
    fill.closeSubPath();
    g.setColour (ui::teal.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (ui::lcd);
    g.strokePath (curve, juce::PathStrokeType (1.6f));
}

void ArchiveSoundEditor::timerCallback()
{
    const auto id = archive.findMatchingPreset() + 1;   // 0 shows "Own setting"
    if (id != presetMenu.getSelectedId() && ! presetMenu.isPopupActive())
        presetMenu.setSelectedId (id, juce::dontSendNotification);
}
