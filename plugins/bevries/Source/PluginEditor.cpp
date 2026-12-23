// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

BevriesEditor::Look::Look()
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

void BevriesEditor::Look::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted, bool down)
{
    shibui::LookAndFeel::drawButtonBackground (g, button, colour, highlighted, down);
    if (button.getToggleState())
    {
        g.setColour (ui::teal.withAlpha (0.22f));
        g.fillRoundedRectangle (button.getLocalBounds().toFloat().reduced (1.0f), 3.0f);
        g.setColour (ui::teal);
        g.fillRect (button.getLocalBounds().reduced (6, 0).removeFromBottom (4).withHeight (2));
    }
}

void BevriesEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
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

void BevriesEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

BevriesEditor::Control::Control (BevriesEditor& editor, const char* id, const char* text, const char* tip)
    : parameter (*editor.bevries.parameters.getParameter (id)), caption (text), attachment (editor.bevries.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor] { editor.repaint(); };
    editor.addAndMakeVisible (slider);
}

BevriesEditor::BevriesEditor (BevriesProcessor& p)
    : AudioProcessorEditor (p), bevries (p),
      freezeAttachment (p.parameters, "freeze", freeze),
      followAttachment (p.parameters, "follow", follow),
      replaceAttachment (p.parameters, "replace", replace)
{
    setLookAndFeel (&look);

    static constexpr const char* specs[11][3] {
        { "moment",    "MOMENT",     "How much of the sound before the button the cloud roams through. 0: one single instant." },
        { "movement",  "MOVEMENT",   "0 %: completely still. 100 %: a restless mist." },
        { "width",     "WIDTH",      "Spreads the cloud between left and right." },
        { "octave",    "OCTAVE UP",  "Adds the same cloud one octave higher." },
        { "lowCut",    "LOW CUT",    "Takes the lows out of the cloud, not out of your input." },
        { "highCut",   "HIGH CUT",   "Takes the highs out of the cloud, not out of your input." },
        { "fadeIn",    "FADE IN",    "How long the cloud takes to appear, and to change over to a new moment." },
        { "fadeOut",   "FADE OUT",   "How long the cloud takes to go after you switch Freeze off." },
        { "endsAfter", "ENDS AFTER", "The cloud is silent this long after the last sound that came in, so a bounce ends too." },
        { "mix",       "MIX",        "0 %: only the input. 50 %: input and cloud both at full level. 100 %: only the cloud." },
        { "output",    "OUTPUT",     "Volume after everything else." } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i][0], specs[i][1], specs[i][2]);

    freeze.setClickingTogglesState (true);
    freeze.setTooltip ("Holds the sound you just heard. In silence it waits for the next sound.");
    follow.setTooltip ("While Freeze is on, every new note or chord takes over from the last one.");
    replace.setTooltip ("Your input is silent as long as the cloud is held.");

    for (size_t i = 0; i < presets.size(); ++i)
        presetMenu.addItem (presets[i].name, (int) i + 1);
    presetMenu.setTitle ("Preset");
    presetMenu.setTextWhenNothingSelected ("Own setting");
    presetMenu.onChange = [this] { bevries.applyPreset (presetMenu.getSelectedId() - 1); repaint(); };

    for (auto* c : std::initializer_list<juce::Component*> { &freeze, &follow, &replace, &presetMenu })
        addAndMakeVisible (c);

    setSize (640, 472);
    timerCallback();
    startTimerHz (30);
}

BevriesEditor::~BevriesEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void BevriesEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    auto header = area.removeFromTop (30);
    presetMenu.setBounds (header.removeFromRight (220).withSizeKeepingCentre (220, 26));

    area.removeFromTop (12);
    display = area.removeFromTop (96);
    freeze.setBounds (display.getX() + 14, display.getY() + 14, 150, 68);

    area.removeFromTop (14);
    auto left = area.removeFromLeft ((area.getWidth() - 28) / 2);
    auto right = area.withTrimmedLeft (28);
    const auto next = [] (juce::Rectangle<int>& column) { return column.removeFromTop (48).withTrimmedTop (18).withHeight (26); };
    for (size_t i = 0; i < 6; ++i)
        controls[i]->slider.setBounds (next (left));
    for (size_t i = 6; i < 11; ++i)
        controls[i]->slider.setBounds (next (right));
    auto switches = right.removeFromTop (48).withTrimmedTop (12).withHeight (26);
    follow.setBounds (switches.removeFromLeft (142));
    replace.setBounds (switches);
}

void BevriesEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("BEVRIES", content.withHeight (30), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    drawCloud (g, display.withTrimmedLeft (178).reduced (14, 10).toFloat());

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

// The partials of the held moment, low on the left and high on the right.
void BevriesEditor::drawCloud (juce::Graphics& g, juce::Rectangle<float> area) const
{
    using State = FreezeEngine::State;
    const auto state = bevries.engine.currentState();
    const auto left = bevries.engine.secondsUntilEnd();
    const auto seconds = [] (float s) { return juce::String (juce::roundToInt (std::ceil (s))) + " s"; };

    auto line = area.removeFromTop (14.0f);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (state == State::frozen ? ui::lcd : ui::lcdDim);
    g.drawText (state == State::frozen ? "HOLDING" : state == State::waiting ? "WAITING FOR SOUND" : state == State::ending ? "FADING OUT" : "READY",
                line, juce::Justification::centredLeft);
    // Without input the time runs out; show it once that is clearly so.
    if (state == State::frozen && left < bevries.currentSettings().endsAfterSeconds - 1.0)
        g.drawText ("ENDS IN " + seconds (left), line, juce::Justification::centredRight);

    const auto base = area.getBottom() - 1.0f, height = area.getHeight() - 8.0f;
    const auto width = area.getWidth() / (float) FreezeEngine::numBands;
    g.setColour (ui::lcdDim.withAlpha (0.35f));
    g.fillRect (area.getX(), base, area.getWidth(), 1.0f);
    g.setColour (state == State::frozen ? ui::lcd : ui::lcdDim);
    for (int i = 0; i < FreezeEngine::numBands; ++i)
    {
        const auto db = juce::Decibels::gainToDecibels (bevries.engine.bandLevel (i), -100.0f);
        const auto size = juce::jlimit (0.0f, height, height * (db + 72.0f) / 66.0f);
        if (size > 0.5f)
            g.fillRect (area.getX() + (float) i * width, base - size, width - 1.0f, size);
    }
}

void BevriesEditor::timerCallback()
{
    repaint (display);
    if (ticks++ % 3 != 0)
        return;
    const auto id = bevries.findMatchingPreset() + 1;   // 0 shows "Own setting"
    if (id != presetMenu.getSelectedId() && ! presetMenu.isPopupActive())
        presetMenu.setSelectedId (id, juce::dontSendNotification);
}
