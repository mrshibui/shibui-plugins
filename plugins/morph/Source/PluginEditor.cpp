// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;
using Level = MorphEngine::Level;
using recall::SynthType;

MorphEditor::MorphEditor (MorphProcessor& p)
    : AudioProcessorEditor (p), morphProcessor (p)
{
    look.setColour (juce::ComboBox::backgroundColourId, ui::display);
    look.setColour (juce::ComboBox::outlineColourId, juce::Colours::black);
    look.setColour (juce::ComboBox::focusedOutlineColourId, ui::teal);
    look.setColour (juce::ComboBox::textColourId, ui::lcd);
    look.setColour (juce::ComboBox::arrowColourId, ui::muted);
    look.setColour (juce::PopupMenu::backgroundColourId, ui::faceBottom);
    look.setColour (juce::PopupMenu::textColourId, ui::textSoft);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, ui::teal.withAlpha (0.25f));
    look.setColour (juce::PopupMenu::highlightedTextColourId, ui::text);
    look.setColour (juce::TooltipWindow::backgroundColourId, ui::faceBottom);
    look.setColour (juce::TooltipWindow::textColourId, ui::textSoft);
    setLookAndFeel (&look);

    auto& engine = morphProcessor.engine;
    const auto items = [] (juce::ComboBox& box, std::initializer_list<const char*> names)
    {
        for (auto* n : names)
            box.addItem (n, box.getNumItems() + 1);
    };
    items (moves, { "By hand", "With the song" });
    for (int n : { 1, 2, 4, 8, 16, 32, 64 })
        bars.addItem (juce::String (n) + (n == 1 ? " bar" : " bars"), n);
    items (curve, { "Smooth", "Straight" });
    items (pitch, { "Jumps", "Glides" });
    items (synth, { "Roland JV-1080", "Behringer PRO-800" });
    for (int i = 17; i <= 32; ++i)
        unit.addItem (juce::String (i), i);
    part.addItem ("Patch mode", 1);
    for (int i = 0; i < 16; ++i)
        if (i != 9)
            part.addItem ("Part " + juce::String (i + 1), i + 2);
    items (speed, { "Calm", "Normal", "Fast" });

    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (0.0, 100.0);
    slider.setTitle ("Morph from A to B");
    slider.onDragStart = [this] { morphProcessor.position->beginChangeGesture(); };
    slider.onDragEnd   = [this] { morphProcessor.position->endChangeGesture(); };
    slider.onValueChange = [this]
    {
        morphProcessor.engine.setPosition (slider.getValue() / 100.0);   // the parameter may already have this value
        *morphProcessor.position = (float) slider.getValue();
    };

    moves.setTitle ("How it moves");
    bars.setTitle ("Bars from A to B");
    curve.setTitle ("Curve");
    pitch.setTitle ("Pitch");
    synth.setTitle ("Synth");
    unit.setTitle ("Unit number");
    part.setTitle ("Patch mode or part");
    output.setTitle ("Port to the synth");
    input.setTitle ("Port from the synth");
    speed.setTitle ("MIDI speed");
    storeA.setTooltip ("Reads the sound that the synth plays now, and keeps it as A.");
    storeB.setTooltip ("Reads the sound that the synth plays now, and keeps it as B.");
    swap.setTooltip ("A becomes B and B becomes A.");
    go.setTooltip ("Morphs to the other side. While the song plays it starts at the next bar.");
    sendOnOpen.setTooltip ("Sends the sound to the synth when the project opens.");
    send.setTooltip ("Sends the whole sound again, for example after you chose another sound on the synth.");
    moves.setTooltip ("With the song: from A to B and back, always the same at the same bar.");
    pitch.setTooltip ("For tones or oscillators with another tuning in B: change at one moment, or bit by bit. On the JV-1080 a held note keeps its semitone.");
    speed.setTooltip ("Calm leaves more room for notes. Fast makes quick morphs smoother.");
    unit.setTooltip ("On the JV-1080: System, MIDI, Unit number. The factory setting is 17.");

    moves.onChange = [this] { morphProcessor.engine.clock.followsSong = moves.getSelectedId() == 2; morphProcessor.changed(); refresh(); };
    bars.onChange  = [this] { morphProcessor.engine.clock.bars = bars.getSelectedId(); morphProcessor.changed(); };
    curve.onChange = [this] { morphProcessor.engine.clock.setSmooth (curve.getSelectedId() == 1); morphProcessor.changed(); };
    pitch.onChange = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.pitchGlides = pitch.getSelectedId() == 2; }); };
    synth.onChange = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.synth = synth.getSelectedId() == 2 ? SynthType::pro800 : SynthType::jv1080; }); refresh(); };
    unit.onChange  = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.unit = unit.getSelectedId(); }); };
    part.onChange  = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.part = part.getSelectedId() - 2; }); };
    speed.onChange = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.speed = speed.getSelectedId() - 1; }); };
    const auto portChosen = [] (const juce::ComboBox& box, const std::vector<recall::Port>& ports, recall::Port& target)
    {
        const auto index = box.getSelectedId() - 2;   // 1 is "none", and the last one can be a port that is not connected
        if (index < 0)
            target = {};
        else if (index < (int) ports.size())
            target = ports[(std::size_t) index];
    };
    output.onChange = [&engine, this, portChosen] { engine.changeSettings ([&] (auto& s) { portChosen (output, outputs, s.output); }); };
    input.onChange  = [&engine, this, portChosen] { engine.changeSettings ([&] (auto& s) { portChosen (input, inputs, s.input); }); };
    sendOnOpen.onClick = [&engine, this] { engine.changeSettings ([this] (auto& s) { s.sendOnOpen = sendOnOpen.getToggleState(); }); };
    storeA.onClick = [&engine] { engine.store (0); };
    storeB.onClick = [&engine] { engine.store (1); };
    swap.onClick   = [&engine] { engine.swap(); };
    go.onClick     = [&engine] { engine.go(); };
    send.onClick   = [&engine] { engine.send(); };

    for (auto* c : std::initializer_list<juce::Component*> { &slider, &storeA, &swap, &go, &send, &storeB, &moves, &bars, &curve, &pitch,
                                                             &synth, &unit, &part, &output, &input, &speed, &sendOnOpen })
        addAndMakeVisible (c);

    setSize (680, 476);
    refreshPorts();
    refresh();
    startTimerHz (25);
}

MorphEditor::~MorphEditor() { setLookAndFeel (nullptr); }

void MorphEditor::fill (juce::ComboBox& box, const std::vector<recall::Port>& ports, const recall::Port& chosen)
{
    box.clear (juce::dontSendNotification);
    box.addItem ("none", 1);
    for (std::size_t i = 0; i < ports.size(); ++i)
        box.addItem (juce::String::fromUTF8 (ports[i].name.c_str()), (int) i + 2);

    auto id = 1;
    if (const auto* found = recall::ports::find (ports, chosen))
        id = (int) (found - ports.data()) + 2;
    else if (chosen.isSet())
    {
        id = (int) ports.size() + 2;
        box.addItem (juce::String::fromUTF8 (chosen.name.c_str()) + " (not connected)", id);
    }
    box.setSelectedId (id, juce::dontSendNotification);
}

void MorphEditor::refreshPorts()
{
    outputs = recall::ports::outputs();
    inputs = recall::ports::inputs();
    const auto settings = morphProcessor.engine.getView().settings;
    fill (output, outputs, settings.output);
    fill (input, inputs, settings.input);
}

void MorphEditor::showPosition()
{
    const auto position = morphProcessor.engine.clock.position();
    if (std::abs (position - shownPosition) < 1.0e-4)
        return;
    shownPosition = position;
    if (! slider.isMouseButtonDown())
        slider.setValue (position * 100.0, juce::dontSendNotification);
    repaint (display);
}

void MorphEditor::refresh()
{
    showPosition();
    auto& clock = morphProcessor.engine.clock;
    const auto song = clock.followsSong.load();
    moves.setSelectedId (song ? 2 : 1, juce::dontSendNotification);
    bars.setSelectedId (clock.bars, juce::dontSendNotification);
    curve.setSelectedId (clock.isSmooth() ? 1 : 2, juce::dontSendNotification);
    go.setButtonText (clock.isWaiting() ? "WAITING" : clock.isMoving() ? (clock.goesToB() ? "TO B" : "TO A") : "GO");

    const auto now = morphProcessor.engine.getView();
    slider.setEnabled (now.hasPlan && ! song);
    go.setEnabled (now.hasPlan && ! song);
    if (now == view && ticks > 0)
        return;

    if (now.settings.output != view.settings.output || now.settings.input != view.settings.input)
    {
        fill (output, outputs, now.settings.output);
        fill (input, inputs, now.settings.input);
    }
    view = now;
    const auto isJv = view.settings.synth == SynthType::jv1080;
    synth.setSelectedId (isJv ? 1 : 2, juce::dontSendNotification);
    unit.setSelectedId (view.settings.unit, juce::dontSendNotification);
    part.setSelectedId (view.settings.part + 2, juce::dontSendNotification);
    unit.setVisible (isJv);
    part.setVisible (isJv);
    pitch.setSelectedId (view.settings.pitchGlides ? 2 : 1, juce::dontSendNotification);
    speed.setSelectedId (view.settings.speed + 1, juce::dontSendNotification);
    sendOnOpen.setToggleState (view.settings.sendOnOpen, juce::dontSendNotification);
    storeA.setEnabled (! view.busy);
    storeB.setEnabled (! view.busy);
    swap.setEnabled (! view.busy && view.hasPlan);
    send.setEnabled (! view.busy && view.hasPlan);
    repaint();
}

void MorphEditor::timerCallback()
{
    ++ticks;
    if (ticks % 25 == 0 && ! output.isPopupActive() && ! input.isPopupActive()
        && (recall::ports::outputs() != outputs || recall::ports::inputs() != inputs))
        refreshPorts();
    refresh();
}

void MorphEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    display = area.removeFromTop (124);
    area.removeFromTop (8);
    slider.setBounds (area.removeFromTop (30));
    area.removeFromTop (8);

    auto row = area.removeFromTop (30);
    storeA.setBounds (row.removeFromLeft (100));
    storeB.setBounds (row.removeFromRight (100));
    auto middle = row.withSizeKeepingCentre (290, 30);
    swap.setBounds (middle.removeFromLeft (80));
    middle.removeFromLeft (10);
    go.setBounds (middle.removeFromLeft (110));
    middle.removeFromLeft (10);
    send.setBounds (middle.removeFromLeft (80));

    const auto place = [&area] (std::initializer_list<std::pair<juce::Component*, int>> boxes)
    {
        area.removeFromTop (30);
        auto r = area.removeFromTop (26);
        for (const auto& [box, width] : boxes)
        {
            box->setBounds (r.removeFromLeft (width));
            r.removeFromLeft (12);
        }
    };
    place ({ { &moves, 180 }, { &bars, 116 }, { &curve, 126 }, { &pitch, 122 } });
    place ({ { &synth, 180 }, { &part, 116 }, { &unit, 126 }, { &speed, 122 } });
    place ({ { &output, 180 }, { &input, 180 } });
    sendOnOpen.setBounds (input.getRight() + 16, input.getY(), getWidth() - 50 - input.getRight() - 16, 26);
}

void MorphEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("MORPH", header, juce::Justification::centredLeft);

    const auto colour = view.level == Level::error ? juce::Colour (0xffff6b5e)
                      : view.level == Level::warning || view.level == Level::busy ? ui::amber : ui::teal;
    const auto led = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) led.getX() + 8.0f, (float) led.getCentreY() }, colour, view.level == Level::idle ? 0.0f : 1.0f);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("SYNTH", led.withTrimmedLeft (20), juce::Justification::centredLeft);

    //==============================================================================
    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 8);
    const auto position = (float) std::max (0.0, shownPosition);
    auto captions = screen.removeFromTop (14);
    auto nameRow = screen.removeFromTop (26);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    g.drawText (view.hasSound[0] ? "A  " + view.details[0].toUpperCase() : juce::String ("A"), captions, juce::Justification::centredLeft);
    g.drawText (view.hasSound[1] ? view.details[1].toUpperCase() + "  B" : juce::String ("B"), captions, juce::Justification::centredRight);
    if (view.hasPlan)
    {
        g.setColour (ui::lcd);
        g.drawText (juce::String (juce::roundToInt (position * 100.0f)) + " %", captions, juce::Justification::centred);
    }

    g.setFont (look.monoFont (19.0f));
    for (int side : { 0, 1 })
    {
        const auto share = ! view.hasPlan ? 1.0f : side == 0 ? 1.0f - position : position;
        g.setColour (ui::lcd.withAlpha (view.hasSound[(std::size_t) side] ? 0.35f + 0.65f * share : 0.35f));
        g.drawText (view.hasSound[(std::size_t) side] ? view.names[(std::size_t) side] : juce::String ("---"),
                    side == 0 ? nameRow.withWidth (nameRow.getWidth() / 2 - 8) : nameRow.withTrimmedLeft (nameRow.getWidth() / 2 + 8),
                    side == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight);
    }

    const auto path = screen.removeFromTop (24).toFloat().withSizeKeepingCentre ((float) screen.getWidth() - 12.0f, 24.0f);
    const auto xFor = [&path] (double p) { return path.getX() + path.getWidth() * (float) p; };
    g.setColour (ui::lcdDim.withAlpha (0.5f));
    g.fillRect (path.withSizeKeepingCentre (path.getWidth(), 1.0f));
    if (view.hasPlan)
    {
        for (const auto mark : view.marks)
        {
            g.setColour (ui::amber.withAlpha (0.85f));
            g.fillRect (juce::Rectangle<float> (2.0f, 12.0f).withCentre ({ xFor (mark), path.getCentreY() }));
        }
        g.setColour (ui::lcd);
        g.fillRect (path.withSizeKeepingCentre (path.getWidth(), 3.0f).withRight (xFor (position)));
        shibui::LookAndFeel::drawLed (g, { xFor (position), path.getCentreY() }, ui::lcd, 1.0f);
    }

    const auto isJv = view.settings.synth == SynthType::jv1080;
    const juce::String hint = view.hasPlan ? juce::String()
                            : isJv ? "Choose the ports. Play a patch on the JV-1080 and press Store A, then another one for Store B."
                                   : "Choose the ports. Choose a preset on the PRO-800 and press Store A, then another one for Store B.";
    g.setFont (look.monoFont (11.0f));
    g.setColour (view.level == Level::idle ? ui::lcdDim : colour);
    g.drawFittedText (view.status.isEmpty() ? hint : view.status, view.hasPlan ? screen.removeFromTop (18) : screen, juce::Justification::topLeft, 2, 1.0f);
    if (view.hasPlan)
    {
        g.setColour (ui::lcdDim);
        g.drawFittedText (view.note, screen, juce::Justification::topLeft, 1, 0.8f);
    }

    const auto caption = [&] (const juce::Component& c, const char* text)
    {
        if (! c.isVisible())
            return;
        g.setFont (look.monoFont (10.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (text, c.getBounds().translated (0, -18).withHeight (16), juce::Justification::centredLeft);
    };
    caption (moves, "MOVES");
    caption (bars, "A TO B IN");
    caption (curve, "CURVE");
    caption (pitch, "PITCH");
    caption (synth, "SYNTH");
    caption (part, "PLACE");
    caption (unit, "UNIT");
    caption (speed, "MIDI SPEED");
    caption (output, "TO SYNTH");
    caption (input, "FROM SYNTH");
}
