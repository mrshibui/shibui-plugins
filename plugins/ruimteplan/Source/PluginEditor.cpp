// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

//======================================================================================================
StageView::StageView (RuimteplanProcessor& p) : own (p)
{
    setTitle ("Stage");
    setDescription ("The orchestra from above. The sliders Position, Depth and Width do the same.");
}

juce::Point<float> StageView::toScreen (float x, float depth) const
{
    return { (float) getWidth() * 0.5f + x * metre(), (float) getHeight() - (depth + 3.9f) * metre() };
}

juce::Rectangle<float> StageView::shapeOf (const RuimteplanProcessor& p) const
{
    return juce::Rectangle<float> (juce::jmax (1.5f, p.value ("width")) * metre(), 1.35f * metre())
        .withCentre (toScreen (p.value ("x"), p.value ("depth")));
}

RuimteplanProcessor* StageView::find (juce::Point<float> at)
{
    if (shapeOf (own).expanded (3.0f).contains (at))
        return &own;
    RuimteplanProcessor* found = nullptr;
    own.forAll ([&] (RuimteplanProcessor& p)
    {
        if (&p != &own && shapeOf (p).contains (at) && (found == nullptr || p.value ("depth") < found->value ("depth")))
            found = &p;
    });
    return found;
}

bool StageView::isAlive (RuimteplanProcessor* wanted)
{
    auto alive = false;
    own.forAll ([&] (RuimteplanProcessor& p) { alive = alive || &p == wanted; });
    return alive;
}

void StageView::mouseMove (const juce::MouseEvent& e)
{
    auto* p = find (e.position);
    setMouseCursor (p != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (p == nullptr ? juce::String()
                             : sections[(size_t) p->getSection()].name + (p->getTrackName().isEmpty() ? juce::String() : " (" + p->getTrackName() + ")")
                                   + ": drag to move, scroll for the width, double-click to go back to the seat.");
}

void StageView::mouseDown (const juce::MouseEvent& e)
{
    dragged = find (e.position);
    if (dragged == nullptr)
        return;
    grip = toScreen (dragged->value ("x"), dragged->value ("depth")) - e.position;
    for (const auto* id : { "x", "depth" })
        dragged->parameters.getParameter (id)->beginChangeGesture();
}

void StageView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged == nullptr || ! isAlive (dragged))
        return;
    const auto at = e.position + grip;
    const auto move = [this] (const char* id, float value)
    {
        auto* parameter = dragged->parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };
    move ("x", (at.x - (float) getWidth() * 0.5f) / metre());
    move ("depth", ((float) getHeight() - at.y) / metre() - 3.9f);
    repaint();
}

void StageView::mouseUp (const juce::MouseEvent&)
{
    if (dragged != nullptr && isAlive (dragged))
        for (const auto* id : { "x", "depth" })
            dragged->parameters.getParameter (id)->endChangeGesture();
    dragged = nullptr;
}

void StageView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto* p = find (e.position))
    {
        p->set ("x", p->value ("seatX"));
        p->set ("depth", p->value ("seatDepth"));
        p->set ("width", p->value ("seatWidth"));
        repaint();
    }
}

void StageView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (auto* p = find (e.position))
    {
        p->set ("width", juce::jlimit (0.0f, 14.0f, p->value ("width") + 4.0f * wheel.deltaY));
        repaint();
    }
}

void StageView::drawSection (juce::Graphics& g, RuimteplanProcessor& p) const
{
    const auto mine = &p == &own;
    const auto colour = mine ? ui::orange : ui::lcd;
    const auto shape = shapeOf (p);
    const auto corner = shape.getHeight() * 0.5f;
    const auto settings = p.currentSettings();

    if (settings.recorded && ! StageEngine::isOnSeat (settings))   // where the recording was made
    {
        const auto seat = toScreen (p.value ("seatX"), p.value ("seatDepth"));
        g.setColour (colour.withAlpha (0.6f));
        const float dashes[] { 4.0f, 4.0f };
        g.drawDashedLine ({ seat, shape.getCentre() }, dashes, 2, 1.0f);
        g.drawEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (seat), 1.2f);
    }
    g.setColour (ui::display);
    g.fillRoundedRectangle (shape, corner);
    g.setColour (colour.withAlpha ((mine ? 0.3f : 0.12f) + 0.5f * std::sqrt (p.getLevel())));
    g.fillRoundedRectangle (shape, corner);
    g.setColour (colour);
    g.drawRoundedRectangle (shape, corner, mine ? 2.0f : 1.2f);

    const auto section = (size_t) p.getSection();
    auto text = juce::String (sections[section].code);
    if (section == somethingElse && p.getTrackName().isNotEmpty())
        text = p.getTrackName().substring (0, 6);
    g.setColour (ui::text);
    g.setFont (static_cast<shibui::LookAndFeel&> (getLookAndFeel()).monoFont (12.0f));
    g.drawText (text, shape.expanded (12.0f, 0.0f), juce::Justification::centred, false);
}

void StageView::paint (juce::Graphics& g)
{
    shibui::LookAndFeel::drawDisplay (g, getLocalBounds());
    g.reduceClipRegion (getLocalBounds().reduced (2));

    // Distance to the microphones, every five metres.
    const auto microphones = toScreen (0.0f, -3.0f);
    g.setFont (static_cast<shibui::LookAndFeel&> (getLookAndFeel()).monoFont (10.0f));
    for (int metres = 5; metres <= 20; metres += 5)
    {
        const auto r = (float) metres * metre();
        g.setColour (ui::lcdDim.withAlpha (0.28f));
        g.drawEllipse (juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (microphones), 1.0f);
        g.setColour (ui::lcdDim);
        g.drawText (juce::String (metres) + " m", juce::Rectangle<float> (36.0f, 12.0f).withCentre ({ microphones.x, microphones.y - r - 7.0f }),
                    juce::Justification::centred, false);
    }
    g.setColour (ui::lcdDim);
    g.drawRoundedRectangle (juce::Rectangle<float> (1.4f * metre(), 0.9f * metre()).withCentre (toScreen (0.0f, -0.6f)), 2.0f, 1.0f);
    g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (toScreen (0.0f, -0.6f)));
    for (const auto& at : { juce::Point<float> (-0.6f, -3.0f), { 0.0f, -2.7f }, { 0.6f, -3.0f } })
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (toScreen (at.x, at.y)));
    g.drawText ("CONDUCTOR", juce::Rectangle<float> (90.0f, 12.0f).withCentre (toScreen (-3.4f, -0.6f)), juce::Justification::centredRight, false);
    g.drawText ("MICROPHONES", juce::Rectangle<float> (90.0f, 12.0f).withCentre (toScreen (-3.4f, -3.0f)), juce::Justification::centredRight, false);

    // Seats that nobody uses yet.
    std::array<bool, sections.size()> taken {};
    own.forAll ([&] (RuimteplanProcessor& p) { taken[(size_t) p.getSection()] = true; });
    const auto seating = (size_t) juce::jmax (0, own.findSeating());
    for (size_t i = 0; i < somethingElse; ++i)
        if (! taken[i])
        {
            const auto seat = sections[i].*seatings[seating].seat;
            g.setColour (ui::lcdDim.withAlpha (0.75f));
            g.drawText (sections[i].code, juce::Rectangle<float> (30.0f, 14.0f).withCentre (toScreen (seat.x, seat.depth)), juce::Justification::centred, false);
        }

    own.forAll ([&] (RuimteplanProcessor& p) { if (&p != &own) drawSection (g, p); });
    drawSection (g, own);
}

//======================================================================================================
RuimteplanEditor::Look::Look()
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

void RuimteplanEditor::Look::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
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

void RuimteplanEditor::Look::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (24));
    label.setFont (getComboBoxFont (box));
}

RuimteplanEditor::Control::Control (RuimteplanEditor& editor, const char* id, const char* text, const char* tip, bool shared)
    : parameter (*editor.plan.parameters.getParameter (id)), caption (text), attachment (editor.plan.parameters, id, slider)
{
    slider.setTitle (parameter.getName (40));
    slider.setTooltip (tip);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.onValueChange = [&editor, this, id, shared]
    {
        // Only what the user does here goes to the other sections, not automation.
        if (shared && (slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (true)))
            editor.plan.forAll ([&] (RuimteplanProcessor& p) { if (&p != &editor.plan) p.set (id, (float) slider.getValue()); });
        editor.repaint();
    };
    editor.addAndMakeVisible (slider);
}

RuimteplanEditor::RuimteplanEditor (RuimteplanProcessor& p)
    : AudioProcessorEditor (p), plan (p), stageView (p), linkAttachment (p.parameters, "link", linkButton)
{
    setLookAndFeel (&look);
    addAndMakeVisible (stageView);

    struct Spec { const char *id, *caption, *tip; bool shared; };
    static constexpr Spec specs[8] {
        { "x",          "POSITION", "Metres left (-) or right of the middle of the stage.", false },
        { "depth",      "DEPTH",    "Metres behind the conductor. Further back is softer, duller, narrower and has more hall.", false },
        { "width",      "WIDTH",    "Metres of stage that the section fills.", false },
        { "players",    "PLAYERS",  "Makes one voice, such as a mono synth, sound like several players. Only for a dry sound.", false },
        { "hallAmount", "HALL LEVEL", "How much you hear of the hall. The same for all linked sections.", true },
        { "decay",      "DECAY",    "How long the hall sounds on. The same for all linked sections.", true },
        { "air",        "AIR",      "How much distance dulls the sound. 100 % is natural.", false },
        { "output",     "OUTPUT",   "Volume after everything else.", false } };
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i] = std::make_unique<Control> (*this, specs[i].id, specs[i].caption, specs[i].tip, specs[i].shared);

    const auto fill = [this] (juce::ComboBox& menu, const char* title, const char* tip, const juce::StringArray& names)
    {
        menu.addItemList (names, 1);
        menu.setTitle (title);
        menu.setTooltip (tip);
        addAndMakeVisible (menu);
    };
    const auto names = [] (const auto& list)
    {
        juce::StringArray result;
        for (const auto& item : list)
            result.add (item.name);
        return result;
    };
    fill (sectionMenu, "Section", "What plays on this track. It takes its seat straight away.", names (sections));
    fill (sourceMenu, "Sound", "Recorded on its seat: for libraries such as BBC Symphony Orchestra, which already have the place and the hall. "
                               "Nothing changes until you move the section.", { "Dry", "Recorded on its seat" });
    fill (seatingMenu, "Seating", "Puts all linked sections on their seats.", names (seatings));
    fill (hallMenu, "Hall", "The hall around the orchestra. The same for all linked sections.", names (halls));
    seatingMenu.setTextWhenNothingSelected ("Own seating");

    sectionMenu.onChange = [this] { plan.chooseSection (sectionMenu.getSelectedItemIndex()); };
    sourceMenu.onChange = [this] { plan.set ("source", (float) sourceMenu.getSelectedItemIndex()); };
    seatingMenu.onChange = [this]
    {
        if (const auto seating = seatingMenu.getSelectedItemIndex(); seating >= 0)
            plan.forAll ([seating] (RuimteplanProcessor& other)
            {
                if (other.getSection() != (int) somethingElse)
                    other.takeSeat (seating);
            });
    };
    hallMenu.onChange = [this] { plan.setForAll ("hall", (float) hallMenu.getSelectedItemIndex()); };

    linkButton.setTooltip ("Shows the other tracks with Ruimteplan on the stage and shares the hall and the seating with them.");
    addAndMakeVisible (linkButton);
    seatButton.setTooltip ("Tells the plug-in that the recording already sounds as if it comes from the place where the section is now.");
    seatButton.onClick = [this]
    {
        plan.set ("seatX", plan.value ("x"));
        plan.set ("seatDepth", plan.value ("depth"));
        plan.set ("seatWidth", plan.value ("width"));
    };
    addAndMakeVisible (seatButton);

    setSize (860, 520);
    timerCallback();
    startTimerHz (15);
}

RuimteplanEditor::~RuimteplanEditor()
{
    controls = {};
    setLookAndFeel (nullptr);
}

void RuimteplanEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    stageView.setBounds (area.removeFromLeft (452));
    area.removeFromLeft (20);
    for (auto* menu : { &sectionMenu, &sourceMenu, &seatingMenu, &hallMenu })
        menu->setBounds (area.removeFromTop (48).withTrimmedTop (17).withHeight (26));
    area.removeFromTop (8);
    for (size_t i = 0; i < controls.size(); i += 2)
    {
        auto row = area.removeFromTop (50).withTrimmedTop (18).withHeight (26);
        controls[i]->slider.setBounds (row.removeFromLeft ((row.getWidth() - 14) / 2));
        controls[i + 1]->slider.setBounds (row.withTrimmedLeft (14));
    }
    auto last = area.removeFromBottom (28);
    seatButton.setBounds (last.removeFromRight (120));
    linkButton.setBounds (last);
}

void RuimteplanEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("RUIMTEPLAN", content.withHeight (30), juce::Justification::centredLeft);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (11.0f, 0.12f));
    g.drawText ("THE ORCHESTRA ON THE STAGE", content.withHeight (30), juce::Justification::centredRight);

    for (const auto& [menu, text] : std::initializer_list<std::pair<const juce::ComboBox*, const char*>> {
             { &sectionMenu, "SECTION" }, { &sourceMenu, "SOUND" }, { &seatingMenu, "SEATING" }, { &hallMenu, "HALL" } })
        g.drawText (text, menu->getBounds().translated (0, -17).withHeight (16), juce::Justification::centredLeft);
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

void RuimteplanEditor::timerCallback()
{
    const auto show = [] (juce::ComboBox& menu, int index)
    {
        if (index != menu.getSelectedItemIndex() && ! menu.isPopupActive())
            menu.setSelectedItemIndex (index, juce::dontSendNotification);
    };
    const auto settings = plan.currentSettings();
    show (sectionMenu, plan.getSection());
    show (sourceMenu, settings.recorded ? 1 : 0);
    show (seatingMenu, plan.findSeating());
    show (hallMenu, settings.hall);

    seatButton.setVisible (settings.recorded);
    seatButton.setEnabled (! StageEngine::isOnSeat (settings));
    if (auto& players = controls[3]->slider; players.isEnabled() == settings.recorded)
    {
        players.setEnabled (! settings.recorded);
        repaint();
    }
    // A sound on its own seat has its own hall.
    const auto hallCounts = StageEngine::hallShare (settings) > 0.0;
    for (const auto i : { size_t (4), size_t (5) })
        if (controls[i]->slider.isEnabled() != hallCounts)
        {
            controls[i]->slider.setEnabled (hallCounts);
            repaint();
        }
    stageView.repaint();
}
