// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"
#include "Names.h"

using namespace harmonie;
namespace ui = shibui::colours;

static constexpr int gap = 8;

HarmonieEditor::HarmonieEditor (HarmonieProcessor& p)
    : AudioProcessorEditor (p), harmonieProcessor (p),
      choices {{
          { "key",     "KEY",       "The key of your song. Automate it when the song changes key.", {} },
          { "scale",   "SCALE",     "Minor has a major chord on five. Natural minor does not.", {} },
          { "change",  "NEW CHORD", "When a new chord may come. In between, the melody moves over the same chord.", {} },
          { "colour",  "CHORDS",    "How many notes a chord has, from bare fifths to ninths.", {} },
          { "spacing", "SPACING",   "How far the notes are apart.", {} },
      }},
      controls {{
          { "voices",      "VOICES",            "",    "How many notes sound together, the melody included.", {}, {} },
          { "motion",      "MOTION",            " %",  "Low: keeps the chord as long as it fits. High: another chord on every note.", {}, {} },
          { "velocity",    "CHORD VELOCITY",    " %",  "How loud the chord is, compared with the melody.", {}, {} },
          { "lowest",      "LOWEST NOTE",       "",    "The chord never goes below this note.", {}, {} },
          { "overlap",     "OVERLAP",           " ms", "When you play legato, the old notes sound this long into the new chord.", {}, {} },
          { "keyswitches", "KEYSWITCHES BELOW", "",    "Notes under this key pass without a chord.", {}, {} },
      }},
      switches {{
          { "hold",       "HOLD",     "On: a note that is also in the next chord goes on. Off: every note is struck again.", {}, {} },
          { "singleLine", "ONE LINE", "On: a new melody note ends the one before. Off: your notes keep their length.", {}, {} },
          { "borrow",     "BORROW",   "On: a melody note from outside the key gets a chord from outside the key. Off: the chord waits.", {}, {} },
          { "melody",     "MELODY",   "Off: sends only the chord, without your own notes.", {}, {} },
      }}
{
    setLookAndFeel (&look);

    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        presets[i].setButtonText (stylePresets[i].name);
        presets[i].onClick = [this, i] { harmonieProcessor.applyPreset (stylePresets[i]); refresh(); };
        addAndMakeVisible (presets[i]);
    }
    for (auto& choice : choices)
    {
        choice.button.setTooltip (choice.tooltip);
        choice.button.setTitle (choice.caption);
        choice.button.onClick = [this, &choice]
        {
            const auto* parameter = dynamic_cast<juce::AudioParameterChoice*> (harmonieProcessor.parameters.getParameter (choice.id));
            juce::PopupMenu menu;
            for (int i = 0; i < parameter->choices.size(); ++i)
                menu.addItem (i + 1, parameter->choices[i], true, i == parameter->getIndex());
            showMenu (choice.button, menu, choice.id);
        };
        addAndMakeVisible (choice.button);
    }
    for (int d = 0; d < numDegrees; ++d)
    {
        auto& button = chords[(std::size_t) d];
        button.setTooltip ("The chord under this note. AUTO chooses by what came before.");
        button.onClick = [this, d] { chooseChord (d); };
        addAndMakeVisible (button);
    }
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

    shown = p.getShown();
    noteLight = shown.sounding ? 1.0f : 0.0f;
    refresh();
    setSize (700, 584);
    startTimerHz (30);
}

HarmonieEditor::~HarmonieEditor() { setLookAndFeel (nullptr); }

void HarmonieEditor::showMenu (juce::Component& target, juce::PopupMenu& menu, const juce::String& id)
{
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [safe = juce::Component::SafePointer<HarmonieEditor> (this), id] (int chosen)
    {
        if (safe == nullptr || chosen <= 0)
            return;
        auto* parameter = safe->harmonieProcessor.parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) (chosen - 1)));
        parameter->endChangeGesture();
        safe->refresh();
    });
}

// Offers the chords that contain the note.
void HarmonieEditor::chooseChord (int degree)
{
    const Key key (settings.key, settings.scale);
    const auto note = key.note (degree);
    const auto current = settings.chordFor[(std::size_t) degree];
    juce::PopupMenu menu;
    menu.addItem (1, "Auto", true, current == 0);
    for (int d = 0; d < numDegrees; ++d)
        if (const auto chord = makeChord (key, d, settings.colour, note); chord.contains (note) || current == d + 1)
            menu.addItem (d + 2, chordName (key, chord) + "   " + degreeName (chord), true, current == d + 1);
    showMenu (chords[(std::size_t) degree], menu, "chord" + juce::String (degree + 1));
}

void HarmonieEditor::refresh()
{
    settings = harmonieProcessor.readSettings();
    const Key key (settings.key, settings.scale);
    for (auto& choice : choices)
        choice.button.setButtonText (harmonieProcessor.parameters.getParameter (choice.id)->getCurrentValueAsText().toUpperCase());
    choices[0].button.setButtonText (noteName (key, key.tonic));
    for (int d = 0; d < numDegrees; ++d)
    {
        const auto chosen = settings.chordFor[(std::size_t) d];
        auto& button = chords[(std::size_t) d];
        button.setButtonText (chosen == 0 ? juce::String ("AUTO") : chordName (key, makeChord (key, chosen - 1, settings.colour, key.note (d))));
        button.setTitle ("Chord for " + noteName (key, key.note (d)));
        button.setColour (juce::TextButton::textColourOffId, chosen == 0 ? ui::muted : ui::orange);
    }
}

//==============================================================================
void HarmonieEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    const auto divide = [] (juce::Rectangle<int> row, auto& items, auto&& getButton)
    {
        const auto count = (int) items.size();
        for (int i = 0; i < count; ++i)
        {
            getButton (items[(std::size_t) i]).setBounds (row.removeFromLeft ((row.getWidth() - (count - 1 - i) * gap) / (count - i)));
            row.removeFromLeft (gap);
        }
    };
    const auto itself = [] (auto& button) -> juce::Component& { return button; };
    const auto itsButton = [] (auto& item) -> juce::Component& { return item.button; };

    divide (area.removeFromTop (30), presets, itself);
    area.removeFromTop (12);
    display = area.removeFromTop (134);
    area.removeFromTop (30);
    divide (area.removeFromTop (28), choices, itsButton);
    area.removeFromTop (30);
    divide (area.removeFromTop (28), chords, itself);
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    for (std::size_t i = 0; i < controls.size(); i += 2)
    {
        auto line = area.removeFromTop (54);
        line.removeFromTop (24);
        controls[i].slider.setBounds (line.removeFromLeft (column).withHeight (26));
        controls[i + 1].slider.setBounds (line.removeFromRight (column).withHeight (26));
    }
    area.removeFromTop (8);
    divide (area.removeFromTop (26), switches, itsButton);
}

void HarmonieEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("HARMONIE", header, juce::Justification::centredLeft);
    const auto cell = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) cell.getX() + 8.0f, (float) cell.getCentreY() }, ui::teal, noteLight);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("CHORD", cell.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 10);
    drawKeyboard (g, screen.removeFromBottom (34));
    screen.removeFromBottom (8);
    drawChords (g, screen);

    const auto caption = [&] (const juce::Component& control, const juce::String& text, const juce::String& value = {})
    {
        const auto area = control.getBounds().translated (0, -22).withHeight (20);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (text, area, juce::Justification::centredLeft);
        g.setFont (look.monoFont (14.0f));
        g.setColour (ui::orange);
        g.drawText (value, area, juce::Justification::centredRight);
    };
    for (const auto& choice : choices)
        caption (choice.button, choice.caption);
    for (const auto& control : controls)
        caption (control.slider, control.caption, harmonieProcessor.parameters.getParameter (control.id)->getCurrentValueAsText() + control.unit);

    const Key key (settings.key, settings.scale);
    for (int d = 0; d < numDegrees; ++d)
        caption (chords[(std::size_t) d], (d == 0 ? "UNDER " : "") + noteName (key, key.note (d)));
}

// The chord of this moment, and the ones before it.
void HarmonieEditor::drawChords (juce::Graphics& g, juce::Rectangle<int> area)
{
    const Key key (settings.key, settings.scale);
    const auto nameOf = [&] (const harmonie::Choice& choice)
    {
        return chordName (key, choice.chord, choice.voicing.count > 1 ? choice.voicing.pitches[(std::size_t) choice.voicing.count - 1] : -1);
    };

    auto now = area.removeFromRight (190);
    g.setColour (ui::lcdDim);
    g.setFont (look.monoFont (10.0f, 0.12f));
    if (shown.numChords == 0)
    {
        g.drawText ("PLAY A MELODY", area.removeFromTop (14), juce::Justification::centredLeft);
        return;
    }
    g.drawText ("BEFORE", area.removeFromTop (14), juce::Justification::centredLeft);
    const auto& newest = shown.history[0];
    const auto degree = degreeName (newest.chord);
    g.drawText (shown.melody < 0 ? juce::String() : "UNDER " + noteName (key, shown.melody) + (degree.isEmpty() ? " BORROWED" : "  " + degree),
                now.removeFromTop (14), juce::Justification::centredRight);

    g.setFont (look.monoFont (32.0f));
    g.setColour (shown.sounding ? ui::lcd : ui::lcdDim);
    g.drawFittedText (nameOf (newest), now, juce::Justification::centredRight, 1, 0.6f);

    g.setFont (look.monoFont (15.0f));
    const auto width = area.getWidth() / (HarmonieProcessor::historyLength - 1);
    for (int i = HarmonieProcessor::historyLength - 1; i > 0; --i)
    {
        const auto slot = area.removeFromLeft (width);
        if (i >= shown.numChords)
            continue;
        g.setColour (ui::lcdDim.withAlpha (1.0f - 0.13f * (float) (i - 1)));
        g.drawFittedText (nameOf (shown.history[(std::size_t) i]), slot.withTrimmedRight (6), juce::Justification::centredLeft, 1, 0.6f);
    }
}

void HarmonieEditor::drawKeyboard (juce::Graphics& g, juce::Rectangle<int> area)
{
    constexpr int lowest = 24, highest = 96;                 // C to C, 43 white keys
    constexpr std::array<int, 12> whiteBefore { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
    const auto white = (float) area.getWidth() / 43.0f;
    const auto top = (float) area.getY(), height = (float) area.getHeight();

    std::array<bool, 128> lit {};
    if (shown.sounding)
        for (int i = 0; i < shown.history[0].voicing.count; ++i)
            lit[(std::size_t) shown.history[0].voicing.pitches[(std::size_t) i]] = true;

    for (const auto black : { false, true })
        for (int note = lowest; note <= highest; ++note)
        {
            if (juce::MidiMessage::isMidiNoteBlack (note) != black)
                continue;
            const auto x = (float) area.getX() + white * (float) ((note - lowest) / 12 * 7 + whiteBefore[(std::size_t) (note % 12)]);
            const auto key = black ? juce::Rectangle<float> (x - white * 0.32f, top, white * 0.64f, height * 0.6f)
                                   : juce::Rectangle<float> (x + 0.5f, top, white - 1.0f, height);
            const auto isMelody = shown.sounding && note == shown.melody;
            g.setColour (isMelody ? ui::amber : lit[(std::size_t) note] ? ui::lcd : black ? ui::display : ui::lcdDim.withAlpha (0.32f));
            g.fillRoundedRectangle (key, 1.0f);
        }
}

void HarmonieEditor::paintOverChildren (juce::Graphics& g)
{
    for (std::size_t i = 0; i < presets.size(); ++i)
        if (harmonieProcessor.matchesPreset (stylePresets[i]))
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (presets[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
}

void HarmonieEditor::timerCallback()
{
    const auto next = harmonieProcessor.getShown();
    const auto light = next.sounding ? 1.0f : juce::jmax (0.0f, noteLight - 0.12f);
    const auto changed = harmonieProcessor.readSettings() != settings;      // also by automation
    if (changed)
        refresh();
    if (changed || light > 0.0f || noteLight > 0.0f || next.sounding != shown.sounding)
        repaint();
    shown = next;
    noteLight = light;
}
