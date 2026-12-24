// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

KamerEditor::Look::Look()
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

void KamerEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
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

void KamerEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

KamerEditor::Control::Control (KamerEditor& editor, const char* id, const char* text, const char* tip)
    : parameter (*editor.kamer.parameters.getParameter (id)), caption (text), attachment (editor.kamer.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor] { editor.repaint(); };
    editor.addAndMakeVisible (slider);
}

KamerEditor::KamerEditor (KamerProcessor& p)
    : AudioProcessorEditor (p), kamer (p),
      roomAttachment (p.parameters, "room", roomMenu), speakerAttachment (p.parameters, "speaker", speakerMenu)
{
    setLookAndFeel (&look);

    static constexpr const char* specs[10][3] {
        { "distance",  "DISTANCE",  "From right beside the sound to far away. At 100 % you hear only the room." },
        { "size",      "SIZE",      "Makes the room smaller or larger. The decay time stays the same." },
        { "decay",     "DECAY",     "How long the room sounds on. 100 % is the time that suits the room." },
        { "damping",   "DAMPING",   "Carpets, curtains and people: a duller and shorter sound." },
        { "preDelay",  "PRE-DELAY", "Time between the sound and the answer of the room." },
        { "character", "CHARACTER", "Resonances of the loudspeaker. At 0 % only its narrow band is left." },
        { "drive",     "DRIVE",     "Distortion, as if the loudspeaker is turned up too far. Also works without a loudspeaker." },
        { "width",     "WIDTH",     "Stereo width of the room. At 0 % the room is mono." },
        { "mix",       "MIX",       "Balance between the original and the sound in the room." },
        { "output",    "OUTPUT",    "Volume after everything else." } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i][0], specs[i][1], specs[i][2]);

    presetMenu.setTitle ("Preset");
    presetMenu.setTextWhenNothingSelected ("Own setting");
    presetMenu.onChange = [this] { kamer.applyPreset (presetMenu.getSelectedId() - 1); repaint(); };
    roomMenu.setTitle ("Room");
    roomMenu.onChange = [this] { repaint(); };
    speakerMenu.setTitle ("Loudspeaker");
    speakerMenu.onChange = [this] { repaint(); };
    for (auto* menu : { &presetMenu, &roomMenu, &speakerMenu })
        addAndMakeVisible (menu);

    setSize (640, 494);
    timerCallback();
    startTimerHz (10);
}

KamerEditor::~KamerEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void KamerEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    display = area.removeFromTop (166);
    auto menus = display.reduced (14, 10).withWidth (236);
    for (auto* menu : { &presetMenu, &roomMenu, &speakerMenu })
        menu->setBounds (menus.removeFromTop (49).withTrimmedTop (18).withHeight (27));

    area.removeFromTop (14);
    auto left = area.removeFromLeft ((area.getWidth() - 28) / 2);
    auto right = area.withTrimmedLeft (28);
    for (size_t i = 0; i < 5; ++i)
    {
        controls[i]->slider.setBounds (left.removeFromTop (48).withTrimmedTop (18).withHeight (26));
        controls[i + 5]->slider.setBounds (right.removeFromTop (48).withTrimmedTop (18).withHeight (26));
    }
}

void KamerEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("KAMER", content.withHeight (30), juce::Justification::centredLeft);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (11.0f, 0.12f));
    g.drawText ("OLD ROOMS AND LOUDSPEAKERS", content.withHeight (30), juce::Justification::centredRight);

    shibui::LookAndFeel::drawDisplay (g, display);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    for (const auto& [menu, text] : std::initializer_list<std::pair<const juce::ComboBox*, const char*>> {
             { &presetMenu, "PRESET" }, { &roomMenu, "ROOM" }, { &speakerMenu, "LOUDSPEAKER" } })
        g.drawText (text, menu->getBounds().translated (0, -17).withHeight (16), juce::Justification::centredLeft);
    drawFloorPlan (g, display.withTrimmedLeft (268).reduced (12, 10).toFloat());

    for (const auto& control : controls)
    {
        const auto caption = control->slider.getBounds().translated (0, -18).withHeight (18);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control->caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (control->slider.isEnabled() ? ui::orange : ui::muted);
        g.drawText (control->parameter.getCurrentValueAsText() + " " + control->parameter.getLabel(), caption, juce::Justification::centredRight);
    }
}

// The room from above, with the sound on the left, the listener on the right and the first reflections in between.
void KamerEditor::drawFloorPlan (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto settings = kamer.currentSettings();
    const auto& room = rooms[(size_t) settings.room];
    const auto length = (float) (room.length * settings.size), width = (float) (room.width * settings.size), height = (float) (room.height * settings.size);

    const auto text = area.removeFromBottom (16.0f);
    const auto metres = [] (float v) { return v < 10.0f ? juce::String (v, 1) : juce::String (juce::roundToInt (v)); };
    g.setFont (look.monoFont (11.0f));
    g.setColour (ui::lcdDim);
    g.drawText (metres (length) + " x " + metres (width) + " x " + metres (height) + " m", text, juce::Justification::centredLeft);
    g.setColour (ui::lcd);
    g.drawText (juce::String (RoomEngine::decayTimes (settings).mid, 1) + " s", text, juce::Justification::centredRight);

    // Small rooms are drawn smaller, but not to scale: a station is thirty times as long as a cellar.
    area = area.withTrimmedBottom (8.0f).reduced (1.0f);
    const auto fit = juce::jmin (area.getWidth() / length, area.getHeight() / width);
    const auto shrink = juce::jmap (std::log (juce::jlimit (2.0f, 135.0f, length)), std::log (2.0f), std::log (135.0f), 0.55f, 1.0f);
    const auto plan = juce::Rectangle<float> (length * fit * shrink, width * fit * shrink).withCentre (area.getCentre());

    g.setColour (ui::teal.withAlpha (0.08f));
    g.fillRect (plan);
    const juce::Point<float> listener { plan.getX() + plan.getWidth() * 0.86f, plan.getY() + plan.getHeight() * 0.47f };
    const auto away = juce::jmap ((float) settings.distance, 0.08f, 0.74f);
    const juce::Point<float> source { listener.x - plan.getWidth() * away, plan.getY() + plan.getHeight() * 0.53f };

    const auto roomLevel = (float) std::sin (settings.distance * juce::MathConstants<double>::halfPi);
    const auto reflection = [&] (juce::Point<float> mirrored, bool vertical, float wall)
    {
        const auto t = vertical ? (wall - mirrored.y) / (listener.y - mirrored.y) : (wall - mirrored.x) / (listener.x - mirrored.x);
        const auto bounce = mirrored + (listener - mirrored) * t;
        juce::Path path;
        path.startNewSubPath (source);
        path.lineTo (bounce);
        path.lineTo (listener);
        g.strokePath (path, juce::PathStrokeType (1.0f));
    };
    g.setColour (ui::lcd.withAlpha (0.12f + 0.4f * roomLevel));
    reflection ({ source.x, 2.0f * plan.getY() - source.y }, true, plan.getY());
    reflection ({ source.x, 2.0f * plan.getBottom() - source.y }, true, plan.getBottom());
    reflection ({ 2.0f * plan.getX() - source.x, source.y }, false, plan.getX());
    reflection ({ 2.0f * plan.getRight() - source.x, source.y }, false, plan.getRight());
    g.setColour (ui::orange.withAlpha (1.0f - 0.95f * (float) settings.distance));
    g.drawLine ({ source, listener }, 1.6f);

    g.setColour (ui::lcd);
    g.drawRect (plan, 1.6f);

    if (settings.speaker == 0)
    {
        g.setColour (ui::orange);
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (source));
    }
    else
    {
        juce::Path horn;   // a small loudspeaker, facing the listener
        horn.addRectangle (source.x - 6.0f, source.y - 3.5f, 5.0f, 7.0f);
        horn.addQuadrilateral (source.x - 1.0f, source.y - 3.5f, source.x + 6.0f, source.y - 8.0f,
                               source.x + 6.0f, source.y + 8.0f, source.x - 1.0f, source.y + 3.5f);
        g.setColour (ui::orange);
        g.fillPath (horn);
    }
    g.setColour (ui::display);
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (listener));
    g.setColour (ui::lcd);
    g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (listener), 1.8f);
}

void KamerEditor::timerCallback()
{
    const auto id = kamer.findMatchingPreset() + 1;   // 0 shows "Own setting"
    if (id != presetMenu.getSelectedId() && ! presetMenu.isPopupActive())
        presetMenu.setSelectedId (id, juce::dontSendNotification);

    auto& character = controls[5]->slider;
    if (const auto hasSpeaker = speakerMenu.getSelectedId() > 1; character.isEnabled() != hasSpeaker)
    {
        character.setEnabled (hasSpeaker);
        repaint();
    }
}
