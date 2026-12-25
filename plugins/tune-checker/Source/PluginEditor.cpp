// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;
using Check = tune::Engine::Check;
static const juce::Colour red { 0xffff6b5e };

static juce::String nameOf (int note)     // middle C is C3, as in Logic and Live
{
    return note < 0 ? juce::String ("--") : juce::MidiMessage::getMidiNoteName (note, true, true, 3);
}

static juce::String signedCents (double cents)
{
    const auto text = juce::String (std::abs (cents), 1);
    return (text == "0.0" ? "" : cents < 0.0 ? "-" : "+") + text;
}

TuneCheckerEditor::TuneCheckerEditor (TuneCheckerProcessor& p)
    : AudioProcessorEditor (p), checker (p),
      limitAttachment (p.parameters, "limit", limit), referenceAttachment (p.parameters, "reference", reference)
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

    for (auto* slider : { &limit, &reference })
    {
        slider->setSliderStyle (juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 24);
        slider->setColour (juce::Slider::textBoxTextColourId, ui::lcd);
        slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
    limit.setTextValueSuffix (" ct");
    reference.setTextValueSuffix (" Hz");
    limit.setTitle ("Limit");
    reference.setTitle ("Pitch of the A");
    limit.setTooltip ("A note or voice that is further off than this turns red.");
    output.setTitle ("Port to the synth");
    channel.setTitle ("MIDI channel");
    check.setTooltip ("Plays notes on the synth for about six seconds and measures its eight voices.");
    clear.setTooltip ("Forgets the notes that were measured.");
    for (int i = 1; i <= 16; ++i)
        channel.addItem (juce::String (i), i);

    output.onChange = [this]
    {
        const auto index = output.getSelectedId() - 2;   // 1 is "none", and the last one can be a port that is not connected
        if (index < (int) outputs.size())
            checker.changeSettings ([&] (auto& s) { s.output = index < 0 ? recall::Port() : outputs[(std::size_t) index]; });
    };
    channel.onChange = [this] { checker.changeSettings ([this] (auto& s) { s.channel = channel.getSelectedId(); }); };
    check.onClick = [this] { view.check == Check::running ? checker.engine.stopCheck() : checker.engine.startCheck(); refresh(); };
    clear.onClick = [this] { checker.engine.clear(); refresh(); };

    for (auto* c : std::initializer_list<juce::Component*> { &limit, &reference, &output, &channel, &check, &clear })
        addAndMakeVisible (c);

    setSize (600, 476);
    refreshPorts();
    refresh();
    startTimerHz (20);
}

TuneCheckerEditor::~TuneCheckerEditor() { setLookAndFeel (nullptr); }

void TuneCheckerEditor::refreshPorts()
{
    outputs = recall::ports::outputs();
    const auto chosen = checker.engine.getView().settings.output;
    output.clear (juce::dontSendNotification);
    output.addItem ("none", 1);
    for (std::size_t i = 0; i < outputs.size(); ++i)
        output.addItem (juce::String::fromUTF8 (outputs[i].name.c_str()), (int) i + 2);
    auto id = 1;
    if (const auto* found = recall::ports::find (outputs, chosen))
        id = (int) (found - outputs.data()) + 2;
    else if (chosen.isSet())
    {
        id = (int) outputs.size() + 2;
        output.addItem (juce::String::fromUTF8 (chosen.name.c_str()) + " (not connected)", id);
    }
    output.setSelectedId (id, juce::dontSendNotification);
}

void TuneCheckerEditor::refresh()
{
    const auto now = checker.engine.getView();
    if (now == view && juce::exactlyEqual (checker.getLimit(), shownLimit) && ticks > 0)
        return;
    const auto portChanged = now.settings.output != view.settings.output;
    view = now;
    shownLimit = checker.getLimit();
    if (portChanged)
        refreshPorts();
    channel.setSelectedId (view.settings.channel, juce::dontSendNotification);
    check.setButtonText (view.check == Check::running ? "STOP" : "CHECK VOICES");
    repaint();
}

void TuneCheckerEditor::timerCallback()
{
    ++ticks;
    if (ticks % 20 == 0 && ! output.isPopupActive() && recall::ports::outputs() != outputs)
        refreshPorts();
    refresh();
}

void TuneCheckerEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    tuner = area.removeFromTop (132);
    area.removeFromTop (26);
    auto row = area.removeFromTop (28);
    limit.setBounds (row.removeFromLeft (200));
    row.removeFromLeft (20);
    reference.setBounds (row.removeFromLeft (200));
    clear.setBounds (row.removeFromRight (70));
    area.removeFromTop (18);
    voices = area.removeFromTop (134);
    area.removeFromTop (26);
    row = area.removeFromTop (28);
    output.setBounds (row.removeFromLeft (250));
    row.removeFromLeft (16);
    channel.setBounds (row.removeFromLeft (64));
    check.setBounds (row.removeFromRight (140));
}

juce::Colour TuneCheckerEditor::colourFor (double cents) const
{
    return std::abs (cents) > shownLimit ? red : ui::lcd;
}

void TuneCheckerEditor::paintTuner (juce::Graphics& g, juce::Rectangle<int> area)
{
    shibui::LookAndFeel::drawDisplay (g, area);
    auto screen = area.reduced (14, 10);
    const auto& now = view.now;
    const auto colour = now.note < 0 || ! now.steady ? ui::lcdDim : colourFor (now.cents);

    auto left = screen.removeFromLeft (112);
    g.setColour (colour);
    g.setFont (look.monoFont (38.0f));
    g.drawText (nameOf (now.note), left.removeFromTop (46), juce::Justification::centredLeft);
    g.setFont (look.monoFont (15.0f));
    g.drawText (now.note < 0 ? juce::String() : signedCents (now.cents) + " cents", left.removeFromTop (22), juce::Justification::centredLeft);
    g.setFont (look.monoFont (10.0f, 0.1f));
    g.setColour (ui::lcdDim);
    g.drawText (now.note < 0 ? "PLAY ONE NOTE" : now.steady ? "" : "MEASURING", left, juce::Justification::centredLeft);

    // The scale runs from 50 cents low to 50 cents high, with the part that is allowed in green.
    auto scale = screen.removeFromTop (60).reduced (10, 0).toFloat();
    const auto xFor = [&] (double cents) { return scale.getCentreX() + (float) (juce::jlimit (-50.0, 50.0, cents) / 50.0) * scale.getWidth() * 0.5f; };
    const auto bar = scale.withTrimmedTop (16.0f).withHeight (24.0f);
    g.setColour (ui::teal.withAlpha (0.18f));
    g.fillRect (bar.withLeft (xFor (-shownLimit)).withRight (xFor (shownLimit)));
    g.setFont (look.monoFont (10.0f));
    for (int c = -50; c <= 50; c += 10)
    {
        const auto x = xFor (c);
        const auto isLong = c == 0 || std::abs (c) == 50;
        g.setColour (ui::lcdDim.withAlpha (isLong ? 1.0f : 0.5f));
        g.fillRect (x - 0.5f, isLong ? bar.getY() : bar.getY() + 7.0f, 1.0f, isLong ? bar.getHeight() : 10.0f);
        if (isLong)
            g.drawText (c > 0 ? "+50" : juce::String (c), juce::Rectangle<float> (40.0f, 14.0f).withCentre ({ x, bar.getBottom() + 9.0f }), juce::Justification::centred);
    }
    if (now.note >= 0)
    {
        g.setColour (colour);
        g.fillRect (juce::Rectangle<float> (3.0f, bar.getHeight() + 6.0f).withCentre ({ xFor (now.cents), bar.getCentreY() }));
    }

    // The last notes, and the one that was furthest off.
    auto list = screen.reduced (10, 0);
    auto worst = list.removeFromBottom (18);
    g.setFont (look.monoFont (11.0f));
    g.setColour (view.worst.note < 0 ? ui::lcdDim : colourFor (view.worst.cents));
    g.drawText (view.worst.note < 0 ? juce::String ("No notes judged yet") : "Furthest off: " + nameOf (view.worst.note) + " " + signedCents (view.worst.cents),
                worst, juce::Justification::centredLeft);
    const auto cell = list.getWidth() / (int) tune::Engine::numRecent;
    for (const auto& note : view.recent)
    {
        auto box = list.removeFromLeft (cell);
        g.setColour (ui::lcdDim);
        g.setFont (look.monoFont (10.0f));
        g.drawText (nameOf (note.note), box.removeFromTop (box.getHeight() / 2), juce::Justification::centredLeft);
        g.setColour (colourFor (note.cents));
        g.drawText (signedCents (note.cents), box, juce::Justification::centredLeft);
    }
}

void TuneCheckerEditor::paintVoices (juce::Graphics& g, juce::Rectangle<int> area)
{
    shibui::LookAndFeel::drawDisplay (g, area);
    auto screen = area.reduced (14, 10);
    const auto hint = juce::String ("Eight notes at once, one for each voice. Choose a plain sound that holds.");
    g.setFont (look.monoFont (11.0f));
    g.setColour (view.check == Check::failed ? red : ui::lcdDim);
    g.drawFittedText (view.message.isEmpty() ? hint : view.message, screen.removeFromTop (18), juce::Justification::centredLeft, 1, 0.8f);

    const auto cell = (float) screen.getWidth() / (float) tune::numVoices;
    for (int i = 0; i < tune::numVoices; ++i)
    {
        const auto& voice = view.voices[(std::size_t) i];
        auto box = screen.toFloat().withX ((float) screen.getX() + cell * (float) i).withWidth (cell);
        const auto value = box.removeFromBottom (16.0f);
        box = box.reduced (0.0f, 4.0f);
        const auto range = std::max (10.0, 2.0 * shownLimit);   // full height
        const auto yFor = [&] (double cents) { return box.getCentreY() - (float) (juce::jlimit (-range, range, cents) / range) * box.getHeight() * 0.5f; };
        const auto column = box.withSizeKeepingCentre (26.0f, box.getHeight());
        g.setColour (ui::teal.withAlpha (0.13f));
        g.fillRect (column.withTop (yFor (shownLimit)).withBottom (yFor (-shownLimit)));
        g.setColour (ui::lcdDim.withAlpha (0.6f));
        g.fillRect (column.withSizeKeepingCentre (26.0f, 1.0f));
        const auto wasMeasured = view.check == Check::done;
        g.setColour (voice.found ? colourFor (voice.cents) : wasMeasured ? red : ui::lcdDim);
        if (voice.found)
            g.fillRect (column.withSizeKeepingCentre (26.0f, 3.0f).withY (yFor (voice.cents) - 1.5f));
        g.setFont (look.monoFont (11.0f));
        g.drawText (voice.found ? signedCents (voice.cents) : wasMeasured ? "silent" : "-", value, juce::Justification::centred);
    }
}

void TuneCheckerEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("TUNE CHECKER", header, juce::Justification::centredLeft);

    const auto judged = view.now.steady;
    const auto led = header.removeFromRight (78);
    shibui::LookAndFeel::drawLed (g, { (float) led.getX() + 8.0f, (float) led.getCentreY() },
                                  judged && std::abs (view.now.cents) > shownLimit ? red : ui::teal, judged ? 1.0f : 0.0f);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("IN TUNE", led.withTrimmedLeft (20), juce::Justification::centredLeft);

    paintTuner (g, tuner);
    paintVoices (g, voices);

    const auto caption = [&] (const juce::Component& c, const char* text)
    {
        g.setFont (look.monoFont (10.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (text, c.getBounds().translated (0, -17).withHeight (15), juce::Justification::centredLeft);
    };
    caption (limit, "LIMIT");
    caption (reference, "PITCH OF THE A");
    caption (output, "MIDI TO SYNTH");
    caption (channel, "CHANNEL");
}
