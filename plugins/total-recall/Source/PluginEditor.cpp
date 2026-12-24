// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;
using Level = RecallEngine::Level;
using recall::SynthType;

TotalRecallEditor::TotalRecallEditor (TotalRecallProcessor& p)
    : AudioProcessorEditor (p), recallProcessor (p)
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
    setLookAndFeel (&look);

    synth.addItem ("Roland JV-1080", 1);
    synth.addItem ("Behringer PRO-800", 2);
    for (int i = 17; i <= 32; ++i)
        unit.addItem (juce::String (i), i);

    synth.setTitle ("Synth");
    unit.setTitle ("Unit number");
    output.setTitle ("Port to the synth");
    input.setTitle ("Port from the synth");
    unit.setTooltip ("On the JV-1080: System, MIDI, Unit number. The factory setting is 17.");
    store.setTooltip ("Reads the sound from the synth and keeps it in this project.");
    send.setTooltip ("Sends the stored sound back to the synth.");

    synth.onChange  = [this] { recallProcessor.changeSettings ([this] (auto& s) { s.synth = synth.getSelectedId() == 2 ? SynthType::pro800 : SynthType::jv1080; }); refresh(); };
    unit.onChange   = [this] { recallProcessor.changeSettings ([this] (auto& s) { s.unit = unit.getSelectedId(); }); };
    const auto portChosen = [] (const juce::ComboBox& box, const std::vector<recall::Port>& ports, recall::Port& target)
    {
        const auto index = box.getSelectedId() - 2;   // 1 is "none", and the last one can be a port that is not connected
        if (index < 0)
            target = {};
        else if (index < (int) ports.size())
            target = ports[(std::size_t) index];
    };
    output.onChange = [this, portChosen] { recallProcessor.changeSettings ([&] (auto& s) { portChosen (output, outputs, s.output); }); };
    input.onChange  = [this, portChosen] { recallProcessor.changeSettings ([&] (auto& s) { portChosen (input, inputs, s.input); }); };
    sendOnOpen.onClick = [this] { recallProcessor.changeSettings ([this] (auto& s) { s.sendOnOpen = sendOnOpen.getToggleState(); }); };
    store.onClick = [this] { recallProcessor.engine.store(); refresh(); };
    send.onClick  = [this] { recallProcessor.engine.send(); refresh(); };

    for (auto* c : std::initializer_list<juce::Component*> { &synth, &unit, &output, &input, &store, &send, &sendOnOpen })
        addAndMakeVisible (c);

    setSize (560, 336);
    refreshPorts();
    refresh();
    startTimerHz (15);
}

TotalRecallEditor::~TotalRecallEditor() { setLookAndFeel (nullptr); }

void TotalRecallEditor::fill (juce::ComboBox& box, const std::vector<recall::Port>& ports, const recall::Port& chosen)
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

void TotalRecallEditor::refreshPorts()
{
    outputs = recall::ports::outputs();
    inputs = recall::ports::inputs();
    const auto settings = recallProcessor.engine.getView().settings;
    fill (output, outputs, settings.output);
    fill (input, inputs, settings.input);
}

void TotalRecallEditor::refresh()
{
    const auto now = recallProcessor.engine.getView();
    if (now == view && ticks > 0)
        return;

    if (now.settings.output != view.settings.output || now.settings.input != view.settings.input)
    {
        fill (output, outputs, now.settings.output);
        fill (input, inputs, now.settings.input);
    }
    view = now;
    synth.setSelectedId (view.settings.synth == SynthType::pro800 ? 2 : 1, juce::dontSendNotification);
    unit.setSelectedId (view.settings.unit, juce::dontSendNotification);
    unit.setVisible (view.settings.synth == SynthType::jv1080);
    sendOnOpen.setToggleState (view.settings.sendOnOpen, juce::dontSendNotification);
    store.setEnabled (! view.busy);
    send.setEnabled (! view.busy && view.hasSound);
    repaint();
}

void TotalRecallEditor::timerCallback()
{
    ++ticks;
    if (ticks % 15 == 0 && ! output.isPopupActive() && ! input.isPopupActive()
        && (recall::ports::outputs() != outputs || recall::ports::inputs() != inputs))
        refreshPorts();
    refresh();
}

void TotalRecallEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    display = area.removeFromTop (92);

    area.removeFromTop (28);
    auto row = area.removeFromTop (28);
    synth.setBounds (row.removeFromLeft (220));
    row.removeFromLeft (20);
    unit.setBounds (row.removeFromLeft (80));

    area.removeFromTop (28);
    row = area.removeFromTop (28);
    output.setBounds (row.removeFromLeft (220));
    row.removeFromLeft (20);
    input.setBounds (row.removeFromLeft (220));

    area.removeFromTop (18);
    row = area.removeFromTop (30);
    store.setBounds (row.removeFromLeft (100));
    row.removeFromLeft (10);
    send.setBounds (row.removeFromLeft (100));
    row.removeFromLeft (20);
    sendOnOpen.setBounds (row);
}

void TotalRecallEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("TOTAL RECALL", header, juce::Justification::centredLeft);

    const auto colour = view.level == Level::error ? juce::Colour (0xffff6b5e)
                      : view.level == Level::warning || view.level == Level::busy ? ui::amber : ui::teal;
    const auto led = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) led.getX() + 8.0f, (float) led.getCentreY() }, colour, view.level == Level::idle ? 0.0f : 1.0f);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("SYNTH", led.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 8);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    g.drawText (view.hasSound ? "STORED IN THIS PROJECT" : "NOTHING STORED YET", screen.removeFromTop (14), juce::Justification::centredLeft);
    auto nameRow = screen.removeFromTop (28);
    g.setColour (ui::lcd);
    g.setFont (look.monoFont (20.0f));
    g.drawText (view.hasSound ? view.name : juce::String ("---"), nameRow.removeFromLeft (190), juce::Justification::centredLeft);
    g.setFont (look.monoFont (11.0f));
    g.setColour (ui::lcdDim);
    g.drawText (view.details, nameRow, juce::Justification::centredRight);

    const auto* hint = view.settings.synth == SynthType::pro800
                         ? "Save your edits as a preset on the PRO-800 first. Then press Store."
                     : view.hasSound ? "Press Store to replace it with the sound the JV-1080 plays now."
                                     : "Choose the ports, then press Store to keep the sound the JV-1080 plays now.";
    g.setFont (look.monoFont (11.0f));
    g.setColour (view.level == Level::idle ? ui::lcdDim : colour);
    g.drawFittedText (view.status.isEmpty() ? juce::String (hint) : view.status, screen.withTrimmedTop (2), juce::Justification::topLeft, 2, 1.0f);
    if (view.busy)
    {
        const auto bar = display.reduced (4, 0).removeFromBottom (4).withHeight (2);
        g.setColour (ui::teal);
        g.fillRect (bar.withWidth (bar.getWidth() * view.percent / 100));
    }

    const auto caption = [&] (const juce::Component& c, const char* text)
    {
        if (! c.isVisible())
            return;
        g.setFont (look.monoFont (10.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (text, c.getBounds().translated (0, -18).withHeight (16), juce::Justification::centredLeft);
    };
    caption (synth, "SYNTH");
    caption (unit, "UNIT");
    caption (output, "TO SYNTH");
    caption (input, "FROM SYNTH");
}
