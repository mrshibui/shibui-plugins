// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

HumanizerEditor::HumanizerEditor (HumanizerProcessor& p)
    : AudioProcessorEditor (p), humanizerProcessor (p),
      controls {{
          { "timing",      "TIMING",            " ms",    "How far each note may be early or late.", {}, {} },
          { "velocity",    "VELOCITY",          "",       "How much louder or softer each note may be.", {}, {} },
          { "drift",       "DRIFT",             " ms",    "How far the whole section slowly pulls ahead and falls back.", {}, {} },
          { "swell",       "SWELL",             "",       "How far velocity slowly rises and falls.", {}, {} },
          { "breath",      "BREATH",            " beats", "Length of one breath, for drift, swell and CC 1.", {}, {} },
          { "dynamics",    "CC 1 SWELL",        "",       "The same swell for long notes. Only works on a track that sends CC 1 itself.", {}, {} },
          { "keyswitches", "KEYSWITCHES BELOW", "",       "Notes under this key are not humanized, so articulations switch in time.", {}, {} },
          { "take",        "TAKE",              "",       "Another take is another performance. Free is different every time.", {}, {} },
          { "conductor",   "DIRIGENT",          "",       "Follows the arc of the Dirigent plug-in with this letter.", {}, {} },
          { "arc",         "ARC",               " %",     "How much softer and stiller it gets where the arc of Dirigent is low.", {}, {} },
          { "together",    "TOGETHER",          " %",     "How much of Timing and Velocity all copies with the same take share. Higher keeps a full orchestra tighter.", {}, {} },
      }},
      notesSeen (p.getNoteCount())
{
    setLookAndFeel (&look);

    for (auto& control : controls)
    {
        control.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        control.slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        control.slider.setTitle (control.caption);
        control.slider.setTooltip (control.tooltip);
        control.slider.onValueChange = [this] { repaint(); };
        control.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.parameters, control.id, control.slider);
        const auto* parameter = p.parameters.getParameter (control.id);
        control.slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
        addAndMakeVisible (control.slider);
    }
    for (std::size_t i = 0; i < sections.size(); ++i)
    {
        sections[i].setButtonText (sectionPresets[i].name);
        sections[i].onClick = [this, i] { humanizerProcessor.applyPreset (sectionPresets[i]); };
        addAndMakeVisible (sections[i]);
    }

    setSize (640, 548);
    startTimerHz (30);
}

HumanizerEditor::~HumanizerEditor() { setLookAndFeel (nullptr); }

void HumanizerEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    auto row = area.removeFromTop (30);
    const auto width = (row.getWidth() - 3 * 8) / 4;
    for (auto& button : sections)
    {
        button.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (8);
    }
    area.removeFromTop (12);
    display = area.removeFromTop (92);
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    for (std::size_t i = 0; i < controls.size(); i += 2)
    {
        auto line = area.removeFromTop (54);
        line.removeFromTop (24);
        if (i + 1 == controls.size())      // the last one is for the whole orchestra, and gets the full width
        {
            controls[i].slider.setBounds (line.withHeight (26));
            break;
        }
        controls[i].slider.setBounds (line.removeFromLeft (column).withHeight (26));
        controls[i + 1].slider.setBounds (line.removeFromRight (column).withHeight (26));
    }
}

void HumanizerEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("ORCHESTRAL HUMANIZER", header, juce::Justification::centredLeft);
    const auto cell = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, ui::teal, noteLight);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("NOTE", cell.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 8);
    auto advice = screen.removeFromRight (142);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::lcdDim);
    g.drawText ("SET TRACK DELAY TO", advice.removeFromTop (16), juce::Justification::centredRight);
    g.setColour (ui::lcd);
    g.setFont (look.monoFont (26.0f));
    g.drawText (juce::String (-juce::roundToInt (Humanizer::meanDelayMs)) + " ms", advice.removeFromTop (40), juce::Justification::centredRight);
    drawNotes (g, screen.withTrimmedRight (16));

    for (auto& control : controls)
    {
        const auto caption = control.slider.getBounds().translated (0, -22).withHeight (20);
        const auto* parameter = humanizerProcessor.parameters.getParameter (control.id);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control.caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (14.0f));
        g.setColour (ui::orange);
        const auto isConductor = juce::StringRef (control.id) == juce::StringRef ("conductor");
        g.drawText (isConductor ? humanizerProcessor.follower.getStatusText() : parameter->getCurrentValueAsText() + control.unit, caption, juce::Justification::centredRight);
    }
}

// The newest notes: left is early, right is late, up is louder.
void HumanizerEditor::drawNotes (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto legend = area.removeFromBottom (14);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::lcdDim);
    g.drawText ("EARLY", legend, juce::Justification::centredLeft);
    g.drawText ("LATE", legend, juce::Justification::centredRight);

    const auto field = area.toFloat().reduced (4.0f, 4.0f);
    g.setColour (ui::lcdDim.withAlpha (0.35f));
    g.fillRect (field.withSizeKeepingCentre (1.0f, field.getHeight()));
    g.fillRect (field.withSizeKeepingCentre (field.getWidth(), 1.0f));

    const auto count = humanizerProcessor.getNoteCount();
    for (juce::uint32 i = 0; i < juce::jmin (count, HumanizerProcessor::numDots); ++i)
    {
        const auto level = glow[(count - 1 - i) % HumanizerProcessor::numDots];
        if (level <= 0.0f)
            continue;
        const auto dot = humanizerProcessor.getDot (count - 1 - i);
        const auto x = juce::jlimit (-1.0f, 1.0f, dot.offsetMs / (float) Humanizer::meanDelayMs);
        const auto y = juce::jlimit (-1.0f, 1.0f, (float) dot.velocityChange / 60.0f);
        g.setColour (ui::lcd.withAlpha (level));
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (
            { field.getCentreX() + x * field.getWidth() * 0.5f, field.getCentreY() - y * field.getHeight() * 0.5f }));
    }
}

void HumanizerEditor::paintOverChildren (juce::Graphics& g)
{
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (humanizerProcessor.matchesPreset (sectionPresets[i]))
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (sections[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
}

void HumanizerEditor::timerCallback()
{
    const auto count = humanizerProcessor.getNoteCount();
    auto changed = false;
    for (auto& level : glow)
        if (level > 0.0f)
        {
            level = level > 0.03f ? level * 0.97f : 0.0f;
            changed = true;
        }
    for (auto i = juce::jmax (notesSeen, count - juce::jmin (count, HumanizerProcessor::numDots)); i != count; ++i)
        glow[i % HumanizerProcessor::numDots] = 1.0f;

    const auto before = noteLight;
    noteLight = count != notesSeen ? 1.0f : juce::jmax (0.0f, noteLight - 0.12f);
    const auto status = humanizerProcessor.follower.getStatus();
    if (std::exchange (arcStatus, status) != status || changed || count != notesSeen || ! juce::approximatelyEqual (before, noteLight))
        repaint();
    notesSeen = count;
}
