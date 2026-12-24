// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

static const std::array<juce::Colour, Breather::numControllers> lineColours { ui::lcd, ui::amber };

AdemEditor::AdemEditor (AdemProcessor& p)
    : AudioProcessorEditor (p), ademProcessor (p),
      controls {{
          { "length",      "LENGTH",            " beats", "How long one swell takes, from soft to loud and back.", {}, {} },
          { "peak",        "PEAK",              " %",     "Where the top is. 0: starts loud and dies away. 100: only grows.", {}, {} },
          { "velocity",    "VELOCITY",          " %",     "How much lower the top is for a softly played note.", {}, {} },
          { "fade",        "FADE",              " beats", "How long it takes to fall back after the last note.", {}, {} },
          { "cc1Low",      "CC 1 LOW",          "",       "Dynamics at the start and end of a swell.", {}, {} },
          { "cc1High",     "CC 1 HIGH",         "",       "Dynamics at the top of a swell.", {}, {} },
          { "cc11Low",     "CC 11 LOW",         "",       "Expression at the start and end of a swell.", {}, {} },
          { "cc11High",    "CC 11 HIGH",        "",       "Expression at the top of a swell.", {}, {} },
          { "conductor",   "DIRIGENT",          "",       "Follows the arc of the Dirigent plug-in with this letter.", {}, {} },
          { "arc",         "ARC",               " %",     "How much the arc of Dirigent does here.", {}, {} },
          { "keyswitches", "KEYSWITCHES BELOW", "",       "Notes under this key never start a swell.", {}, {} },
      }},
      switches {{
          { "everyNote", "EVERY NOTE", "On: each note starts a new swell. Off: short notes share one swell.", {}, {} },
          { "repeat",    "REPEAT",     "On: a long note keeps swelling. Off: it stays soft after one swell.", {}, {} },
          { "cc1",       "CC 1",       "Send dynamics.", {}, {} },
          { "cc11",      "CC 11",      "Send expression.", {}, {} },
      }},
      noteLight (p.shown.sounding.load() ? 1.0f : 0.0f)
{
    setLookAndFeel (&look);

    for (auto& control : controls)
    {
        control.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        control.slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        control.slider.setTitle (control.caption);
        control.slider.setTooltip (control.tooltip);
        control.slider.onValueChange = [this] { repaint(); };
        control.attachment = std::make_unique<State::SliderAttachment> (p.parameters, control.id, control.slider);
        const auto* parameter = p.parameters.getParameter (control.id);
        control.slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
        addAndMakeVisible (control.slider);
    }
    for (auto& item : switches)
    {
        item.button.setButtonText (item.caption);
        item.button.setTooltip (item.tooltip);
        item.button.onStateChange = [this] { repaint(); };
        item.attachment = std::make_unique<State::ButtonAttachment> (p.parameters, item.id, item.button);
        addAndMakeVisible (item.button);
    }
    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        presets[i].setButtonText (shapePresets[i].name);
        presets[i].onClick = [this, i] { ademProcessor.applyPreset (shapePresets[i]); };
        addAndMakeVisible (presets[i]);
    }

    setSize (640, 574);
    startTimerHz (30);
}

AdemEditor::~AdemEditor() { setLookAndFeel (nullptr); }

void AdemEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    auto row = area.removeFromTop (30);
    const auto width = (row.getWidth() - 3 * 8) / 4;
    for (auto& button : presets)
    {
        button.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (8);
    }
    area.removeFromTop (12);
    display = area.removeFromTop (118);
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    for (std::size_t i = 0; i < controls.size(); i += 2)
    {
        auto line = area.removeFromTop (54);
        if (i + 1 == controls.size())      // the last slider shares its row with the switches
        {
            auto grid = line.withTrimmedLeft (line.getWidth() - column).withTrimmedTop (4);
            for (std::size_t n = 0; n < switches.size(); n += 2)
            {
                auto pair = grid.removeFromTop (25);
                switches[n].button.setBounds (pair.removeFromLeft (column / 2 + 10));
                switches[n + 1].button.setBounds (pair);
            }
        }
        line.removeFromTop (24);
        controls[i].slider.setBounds (line.removeFromLeft (column).withHeight (26));
        if (i + 1 < controls.size())
            controls[i + 1].slider.setBounds (line.removeFromRight (column).withHeight (26));
    }
}

void AdemEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("ADEM", header, juce::Justification::centredLeft);
    const auto cell = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, ui::teal, noteLight);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("NOTE", cell.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    drawSwell (g, display.reduced (14, 10));

    for (auto& control : controls)
    {
        const auto caption = control.slider.getBounds().translated (0, -22).withHeight (20);
        const auto* parameter = ademProcessor.parameters.getParameter (control.id);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control.caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (14.0f));
        g.setColour (ui::orange);
        const auto isConductor = juce::StringRef (control.id) == juce::StringRef ("conductor");
        g.drawText (isConductor ? ademProcessor.follower.getStatusText() : parameter->getCurrentValueAsText() + control.unit, caption, juce::Justification::centredRight);
    }
}

// One swell of a note at full velocity in this place of the song, with the values that go out now.
void AdemEditor::drawSwell (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto settings = ademProcessor.readSettings();
    auto readout = area.removeFromRight (104);
    area.removeFromRight (14);
    const auto field = area.toFloat().reduced (3.0f);
    const auto yOf = [field] (double value) { return field.getBottom() - (float) (value / 127.0) * field.getHeight(); };

    g.setColour (ui::lcdDim.withAlpha (0.25f));
    const auto beats = (int) std::ceil (settings.length);
    for (int beat = 0; beat <= beats; ++beat)
        if (beat <= settings.length)
            g.fillRect (field.getX() + (float) (beat / settings.length) * field.getWidth(), field.getY(), 1.0f, field.getHeight());

    const auto sounding = ademProcessor.shown.sounding.load();
    const auto now = field.getX() + ademProcessor.shown.position.load() * field.getWidth();
    if (sounding)
    {
        g.setColour (ui::lcdDim.withAlpha (0.8f));
        g.fillRect (now, field.getY(), 1.0f, field.getHeight());
    }

    const auto tension = (double) ademProcessor.follower.getTension(), amount = (double) ademProcessor.follower.getAmount();
    static constexpr const char* names[] { "CC 1", "CC 11" };
    for (std::size_t i = 0; i < lineColours.size(); ++i)
    {
        const auto& range = settings.ranges[i];
        const auto colour = lineColours[i].withAlpha (range.on ? 1.0f : 0.2f);
        const auto value = ademProcessor.shown.values[i].load();

        juce::Path path;
        const auto steps = juce::roundToInt (field.getWidth() / 2.0f);
        for (int step = 0; step <= steps; ++step)
        {
            // Just before the end, because a swell that repeats begins again there.
            const auto place = juce::jmin (0.9999, (double) step / steps);
            const auto swell = Breather::shape (place * settings.length, settings);
            const auto y = yOf (range.low + (range.high - range.low) * (tension < 0.0 ? swell : Breather::conduct (swell, tension, amount)));
            const auto x = field.getX() + (float) step / (float) steps * field.getWidth();
            if (step == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
        }
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
        if (sounding && range.on && value >= 0)
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ now, yOf (value) }));

        auto cell = readout.removeFromTop (i == 0 ? readout.getHeight() / 2 : readout.getHeight());
        g.setFont (look.monoFont (10.0f, 0.12f));
        g.setColour (ui::lcdDim);
        const auto taken = range.on && ademProcessor.shown.taken[i].load();
        g.drawText (juce::String (names[i]) + (taken ? " BY TRACK" : ""), cell.removeFromTop (14), juce::Justification::centredRight);
        g.setFont (look.monoFont (26.0f));
        g.setColour (colour);
        g.drawText (value < 0 || ! range.on ? juce::String ("--") : juce::String (value), cell.removeFromTop (32), juce::Justification::centredRight);
    }
}

void AdemEditor::paintOverChildren (juce::Graphics& g)
{
    for (std::size_t i = 0; i < presets.size(); ++i)
        if (ademProcessor.matchesPreset (shapePresets[i]))
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (presets[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
}

void AdemEditor::timerCallback()
{
    const auto before = noteLight;
    noteLight = ademProcessor.shown.sounding.load() ? 1.0f : juce::jmax (0.0f, noteLight - 0.12f);
    const auto arcBefore = std::exchange (arcShown, std::pair (ademProcessor.follower.getStatus(), ademProcessor.follower.getTension()));
    if (noteLight > 0.0f || before > 0.0f || arcBefore != arcShown)
        repaint();
}
