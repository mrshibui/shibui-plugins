// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

LoopGuardEditor::LoopGuardEditor (LoopGuardProcessor& p)
    : AudioProcessorEditor (p), guardProcessor (p),
      windowAttachment (p.parameters, "window", window),
      noteOffAttachment (p.parameters, "noteOff", noteOff),
      ccAttachment (p.parameters, "cc", cc),
      blockedSeen (p.getBlockedCount()), midiSeen (p.getSeenCount())
{
    setLookAndFeel (&look);
    window.setTitle ("Window in milliseconds");
    window.setDoubleClickReturnValue (true, 10.0);
    window.onValueChange = [this] { repaint(); };
    noteOff.setTooltip ("Also block doubled Note Offs. A note that still sounds always gets its Note Off.");
    cc.setTooltip ("Also block a controller that repeats the same value.");
    reset.onClick = [this] { countOffset = guardProcessor.getBlockedCount(); repaint(); };

    for (auto* c : std::initializer_list<juce::Component*> { &window, &noteOff, &cc, &reset })
        addAndMakeVisible (c);

    setSize (520, 250);
    startTimerHz (30);
}

LoopGuardEditor::~LoopGuardEditor() { setLookAndFeel (nullptr); }

void LoopGuardEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);
    display = area.removeFromTop (66);
    reset.setBounds (display.withLeft (display.getRight() - 86).reduced (10, 18));
    area.removeFromTop (30);
    window.setBounds (area.removeFromTop (28));
    area.removeFromTop (12);
    noteOff.setBounds (area.removeFromLeft (150).withHeight (26));
    cc.setBounds (area.removeFromLeft (200).withHeight (26));
}

void LoopGuardEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("MIDI LOOP GUARD", header, juce::Justification::centredLeft);

    const auto light = [&] (const char* name, juce::Colour colour, float level)
    {
        auto cell = header.removeFromRight (72);
        shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, colour, level);
        g.setColour (ui::muted);
        g.setFont (look.monoFont (10.0f, 0.12f));
        g.drawText (name, cell.withTrimmedLeft (20), juce::Justification::centredLeft);
    };
    light ("BLOCK", ui::amber, blockedLight);
    light ("MIDI", ui::teal, midiLight);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 8).withTrimmedRight (82);
    auto count = screen.removeFromLeft (108);
    g.setFont (look.monoFont (10.0f, 0.14f));
    g.setColour (ui::lcdDim);
    g.drawText ("BLOCKED", count.removeFromTop (16), juce::Justification::centredLeft);
    g.drawText ("LAST", screen.removeFromTop (16), juce::Justification::centredLeft);
    g.setColour (ui::lcd);
    g.setFont (look.monoFont (26.0f));
    g.drawText (juce::String (guardProcessor.getBlockedCount() - countOffset), count, juce::Justification::centredLeft);
    g.setFont (look.monoFont (14.0f));
    g.drawText (describeLastBlocked(), screen, juce::Justification::centredLeft);

    const auto caption = window.getBounds().translated (0, -24).withHeight (20);
    g.setFont (look.monoFont (11.0f, 0.12f));
    g.setColour (ui::muted);
    g.drawText ("WINDOW", caption, juce::Justification::centredLeft);
    g.setFont (look.monoFont (14.0f));
    g.setColour (ui::orange);
    g.drawText (juce::String (window.getValue(), 1) + " ms", caption, juce::Justification::centredRight);
}

juce::String LoopGuardEditor::describeLastBlocked() const
{
    if (guardProcessor.getBlockedCount() == countOffset)
        return "nothing yet";

    const auto last = guardProcessor.getLastBlocked();
    const auto name = last.kind == LoopGuard::Kind::controller
                        ? "CC " + juce::String (last.number)
                        : juce::MidiMessage::getMidiNoteName (last.number, true, true, 3)
                              + (last.kind == LoopGuard::Kind::noteOff ? " off" : "");
    return name + "  ch " + juce::String (last.channel) + "  +" + juce::String (last.gapMs, 1) + " ms";
}

void LoopGuardEditor::timerCallback()
{
    const auto update = [] (juce::uint32 now, juce::uint32& seen, float& level)
    {
        const auto before = level;
        level = now != seen ? 1.0f : juce::jmax (0.0f, level - 0.12f);
        return std::exchange (seen, now) != now || ! juce::approximatelyEqual (before, level);
    };
    const auto midiChanged    = update (guardProcessor.getSeenCount(), midiSeen, midiLight);
    const auto blockedChanged = update (guardProcessor.getBlockedCount(), blockedSeen, blockedLight);
    if (midiChanged || blockedChanged)
        repaint();
}
