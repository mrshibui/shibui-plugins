// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

using namespace stemming;
namespace ui = shibui::colours;

static constexpr int gap = 8;
static const juce::URL mtsDownload { "https://github.com/ODDSound/MTS-ESP/tree/main/libMTS/Mac/x86_64_ARM" };

static juce::String withSign (double cents)
{
    const auto text = juce::String (cents, 1);
    return text == "-0.0" ? juce::String ("0.0") : (cents >= 0.05 ? "+" + text : text);
}

//==============================================================================
NoteBars::NoteBars (StemmingProcessor& p, const shibui::LookAndFeel& l) : stemmingProcessor (p), look (l)
{
    setTitle ("The twelve notes");
    setTooltip ("How far each note is from equal temperament, in cents (hundredths of a semitone). "
                "Drag a bar to change it, with Shift for small steps. Double-click for 0.");
    refresh();
}

double NoteBars::scaleFor (const Cents& cents)
{
    auto highest = 0.0;
    for (const auto c : cents)
        highest = juce::jmax (highest, std::abs (c));
    return highest <= 25.0 ? 25.0 : (highest <= 50.0 ? 50.0 : 100.0);
}

void NoteBars::refresh()
{
    const auto cents = stemmingProcessor.getCents();
    const auto sounding = stemmingProcessor.getSoundingNotes();
    const auto key = stemmingProcessor.getTuning() < numPresets ? stemmingProcessor.getKey() : -1;
    if (cents == shown && sounding == shownSounding && key == shownKey)
        return;
    shown = cents;
    shownSounding = sounding;
    shownKey = key;
    repaint();
}

void NoteBars::paint (juce::Graphics& g)
{
    shibui::LookAndFeel::drawDisplay (g, getLocalBounds());
    const auto scale = isMouseButtonDown() ? dragScale : scaleFor (shown);
    const auto area = getLocalBounds().reduced (0, 10);
    const auto top = (float) area.getY() + 18.0f, bottom = (float) area.getBottom() - 20.0f;
    const auto middle = (top + bottom) * 0.5f, half = (bottom - top) * 0.5f;

    g.setColour (ui::lcdDim.withAlpha (0.5f));
    g.fillRect (12.0f, middle - 0.5f, (float) getWidth() - 24.0f, 1.0f);

    for (int note = 0; note < 12; ++note)
    {
        const auto left = note * getWidth() / 12, right = (note + 1) * getWidth() / 12;
        const auto column = juce::Rectangle<int> (left, area.getY(), right - left, area.getHeight());
        const auto sounds = (shownSounding >> note & 1) != 0;
        const auto cents = shown[(size_t) note];
        const auto y = middle - (float) juce::jlimit (-1.0, 1.0, cents / scale) * half;

        const auto colour = sounds ? ui::amber : ui::lcd;
        g.setColour (colour.withAlpha (sounds ? 0.55f : 0.25f));
        const auto bar = juce::Rectangle<float>::leftTopRightBottom ((float) column.getCentreX() - 12.0f, juce::jmin (y, middle),
                                                                      (float) column.getCentreX() + 12.0f, juce::jmax (y, middle));
        g.fillRect (bar);
        g.setColour (colour);
        g.fillRect (bar.getX(), y - 1.0f, bar.getWidth(), 2.0f);

        g.setFont (look.monoFont (11.0f));
        g.drawText (withSign (cents), column.withHeight (14), juce::Justification::centred, false);
        g.setFont (look.monoFont (13.0f));
        g.setColour (sounds ? ui::amber : (note == shownKey ? ui::orange : ui::lcdDim));
        g.drawText (noteNames[(size_t) note], column.withTop (column.getBottom() - 16), juce::Justification::centred, false);
    }
}

void NoteBars::mouseDown (const juce::MouseEvent& e)
{
    dragged = noteAt (e.x);
    startCents = shown[(size_t) dragged];
    dragScale = scaleFor (shown);
}

void NoteBars::mouseDrag (const juce::MouseEvent& e)
{
    const auto step = dragScale / (getHeight() * 0.35) * (e.mods.isShiftDown() ? 0.1 : 1.0);
    stemmingProcessor.setOwnNote (dragged, juce::jlimit (-100.0, 100.0, startCents - e.getDistanceFromDragStartY() * step));
    refresh();
}

void NoteBars::mouseDoubleClick (const juce::MouseEvent& e)
{
    stemmingProcessor.setOwnNote (noteAt (e.x), 0.0);
    refresh();
}

//==============================================================================
StemmingEditor::StemmingEditor (StemmingProcessor& p)
    : AudioProcessorEditor (p), stemmingProcessor (p), bars (p, look), inLive (juce::PluginHostType().isAbletonLive())
{
    setLookAndFeel (&look);

    for (size_t i = 0; i < tunings.size(); ++i)
    {
        auto& button = tunings[i];
        button.setButtonText (i < numPresets ? presets()[i].name : "OWN");
        button.setTooltip (i < numPresets ? juce::String (presets()[i].description)
                                          : juce::String ("Your own tuning. Drag the bars, or load a Scala file."));
        button.onClick = [this, i] { set ("tuning", (float) i); };
        addAndMakeVisible (button);
    }
    static constexpr const char* names[] { "ONE LINE", "CHORDS (MPE)", "MTS-ESP" };
    static constexpr const char* tips[] {
        "Pitch bend on the channel of the note. For melodies, on any instrument that has pitch bend.",
        "Every note gets a MIDI channel of its own. For instruments that have MPE.",
        "Instruments with MTS-ESP look up the tuning themselves, on every track. The MIDI goes through unchanged." };
    for (size_t i = 0; i < methods.size(); ++i)
    {
        methods[i].setButtonText (names[i]);
        methods[i].setTooltip (tips[i]);
        methods[i].onClick = [this, i] { set ("method", (float) i); };
        addAndMakeVisible (methods[i]);
    }
    file.setTooltip ("Load a Scala file, or save this tuning for Ableton Live 12 or another program.");
    file.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (file);
    help.onClick = [this]
    {
        if (stemmingProcessor.getSession().getState() == Session::State::notInstalled)
            mtsDownload.launchInDefaultBrowser();
        else
            stemmingProcessor.getSession().takeOver();
    };
    addChildComponent (help);
    addAndMakeVisible (bars);

    const auto setUp = [this] (juce::Slider& slider, const char* id, const char* title, const char* tooltip)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setTitle (title);
        slider.setTooltip (tooltip);
        addAndMakeVisible (slider);
        attachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*stemmingProcessor.parameters.getParameter (id), slider));
        slider.onValueChange = [this] { refresh(); };
    };
    setUp (key, "key", "Home note", "The note that the tuning is built on. Choose the key of your piece.");
    setUp (pitch, "pitch", "Pitch of the A", "440 Hz is modern pitch, 415 Hz is what most baroque ensembles use.");
    setUp (lineRange, "lineRange", "Bend range", "Must be the same as the pitch bend range of the instrument, in semitones.");
    setUp (chordRange, "chordRange", "Bend range", "Must be the same as the bend range per note of the instrument. With MPE that is nearly always 48.");
    pitch.setDoubleClickReturnValue (true, 440.0);

    refresh();
    setSize (760, 520);
    startTimerHz (30);
}

StemmingEditor::~StemmingEditor() { setLookAndFeel (nullptr); }

void StemmingEditor::set (const juce::String& id, float value)
{
    auto* parameter = stemmingProcessor.parameters.getParameter (id);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    parameter->endChangeGesture();
    refresh();
}

void StemmingEditor::refresh()
{
    shownTuning = stemmingProcessor.getTuning();
    shownKey = stemmingProcessor.getKey();
    shownMethod = stemmingProcessor.getSettings().method;
    shownName = stemmingProcessor.getTuningName();
    shownStatus = describeStatus();
    lineRange.setVisible (shownMethod == Method::oneLine);
    chordRange.setVisible (shownMethod == Method::chords);
    key.setEnabled (shownTuning < numPresets);
    key.setAlpha (key.isEnabled() ? 1.0f : 0.4f);

    const auto state = stemmingProcessor.getSession().getState();
    const auto missing = shownMethod == Method::session && state == Session::State::notInstalled;
    help.setVisible (missing || (shownMethod == Method::session && stemmingProcessor.getSession().canTakeOver()));
    help.setButtonText (missing ? "DOWNLOAD" : "TAKE OVER");
    help.setTooltip (missing ? "Opens the page of ODDSound with the free installer, libMTSMac."
                             : "Only if there is no other tuning plug-in, for example after a crash.");
    bars.refresh();
    repaint();
}

StemmingEditor::Status StemmingEditor::describeStatus() const
{
    const auto settings = stemmingProcessor.getSettings();
    if (settings.method == Method::session)
    {
        auto& session = stemmingProcessor.getSession();
        switch (session.getState())
        {
            case Session::State::notInstalled: return { "MTS-ESP IS NOT INSTALLED ON THIS COMPUTER", true };
            case Session::State::taken:        return { "ANOTHER PLUG-IN ALREADY SETS THE TUNING", true };
            case Session::State::off:          return { "NOT ACTIVE", true };
            case Session::State::on:           break;
        }
        const auto count = session.getNumInstruments();
        return count == 0 ? Status { "NO INSTRUMENT WITH MTS-ESP IN THIS PROJECT YET", true }
                          : Status { juce::String (count) + (count == 1 ? " INSTRUMENT FOLLOWS" : " INSTRUMENTS FOLLOW") + " THIS TUNING", false };
    }

    auto highest = 0.0;
    for (const auto cents : settings.cents)
        highest = juce::jmax (highest, std::abs (cents));
    if (highest > settings.range * 100.0)
        return { "BEND RANGE TOO SMALL: SET " + juce::String ((int) std::ceil (highest / 100.0)) + " HERE AND IN THE INSTRUMENT", true };
    if (settings.method == Method::chords)
        return inLive ? Status { "LIVE MERGES THE CHANNELS: USE MTS-ESP, OR FILE > SAVE FOR LIVE", true }
                      : Status { "TURN ON MPE IN THE INSTRUMENT, BEND RANGE " + juce::String (settings.range), false };
    if (stemmingProcessor.isChordInOneLine())
        return { "CHORD: ONLY THE LAST NOTE IS IN TUNE", true };
    return { "SET THE BEND RANGE OF THE INSTRUMENT TO " + juce::String (settings.range), false };
}

//==============================================================================
void StemmingEditor::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("Load a Scala file (.scl, .ascl)...", [this] { loadFile(); });
    menu.addSeparator();
    menu.addItem ("Save for Ableton Live 12 (.ascl)...", [this] { saveFile (true); });
    menu.addItem ("Save as a Scala file (.scl)...", [this] { saveFile (false); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (file).withDeletionCheck (*this));
}

static void showProblem (juce::Component* parent, const juce::String& text)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Stemming", text, "OK", parent);
}

void StemmingEditor::loadFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a tuning", juce::File(), "*.scl;*.ascl");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        const auto chosen = c.getResult();
        if (chosen == juce::File())
            return;
        std::string error;
        const auto scale = chosen.getSize() > 1000000 ? std::nullopt : readScala (chosen.loadFileAsString().toStdString(), error);
        if (! scale)
            return showProblem (this, error.empty() ? juce::String ("This is not a Scala file.") : juce::String (error));
        stemmingProcessor.setOwnTuning (chosen.getFileNameWithoutExtension(),
                                        onKey (scale->cents, scale->key.value_or (stemmingProcessor.getKey())));
        refresh();
    });
}

void StemmingEditor::saveFile (bool forLive)
{
    auto name = stemmingProcessor.getTuningName();
    if (shownTuning > 0 && shownTuning < numPresets)
        name << " in " << noteNames[(size_t) shownKey];
    const auto* extension = forLive ? ".ascl" : ".scl";
    chooser = std::make_unique<juce::FileChooser> ("Save this tuning",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile (juce::File::createLegalFileName (name.replace ("/", "-")) + extension),
        juce::String ("*") + extension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, name, forLive, extension] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return;
        const auto text = writeScala (name.toStdString(), stemmingProcessor.getCents(),
                                      forLive ? std::optional<double> (stemmingProcessor.getPitch()) : std::nullopt);
        if (! c.getResult().withFileExtension (extension).replaceWithText (juce::String::fromUTF8 (text.c_str()), false, false, "\n"))
            showProblem (this, "The file could not be saved there.");
    });
}

//==============================================================================
void StemmingEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    file.setBounds (area.withHeight (28).removeFromRight (80));
    area.removeFromTop (42);

    for (size_t row = 0; row < 3; ++row)
    {
        auto line = area.removeFromTop (30);
        const auto width = (line.getWidth() - 3 * gap) / 4;
        for (size_t i = 0; i < 4; ++i)
        {
            tunings[row * 4 + i].setBounds (line.removeFromLeft (width));
            line.removeFromLeft (gap);
        }
        area.removeFromTop (6);
    }
    description = area.removeFromTop (24);
    area.removeFromTop (2);
    bars.setBounds (area.removeFromTop (138));
    area.removeFromTop (10);

    const auto column = (area.getWidth() - 28) / 2;
    auto line = area.removeFromTop (50).withTrimmedTop (22);
    key.setBounds (line.removeFromLeft (column));
    pitch.setBounds (line.removeFromRight (column));
    area.removeFromTop (8);

    line = area.removeFromTop (50);
    auto buttons = line.removeFromLeft (column).withTrimmedTop (22);
    const auto width = (buttons.getWidth() - 2 * gap) / 3;
    for (auto& button : methods)
    {
        button.setBounds (buttons.removeFromLeft (width));
        buttons.removeFromLeft (gap);
    }
    lineRange.setBounds (line.removeFromRight (column).withTrimmedTop (22));
    chordRange.setBounds (lineRange.getBounds());
    area.removeFromTop (10);
    status = area.removeFromTop (32);
    help.setBounds (status.withLeft (status.getRight() - 110).reduced (4));
}

void StemmingEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("STEMMING", content.withHeight (30), juce::Justification::centredLeft);

    g.setFont (look.monoFont (12.0f));
    g.setColour (ui::textSoft);
    g.drawText (shownTuning < numPresets ? juce::String (presets()[(size_t) shownTuning].description)
                                         : (shownName == "OWN" ? juce::String ("Your own tuning: drag the bars") : shownName),
                description, juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, status);
    g.setFont (look.monoFont (12.0f, 0.06f));
    g.setColour (shownStatus.warning ? ui::amber : ui::lcd);
    g.drawText (shownStatus.text, status.reduced (12, 0), juce::Justification::centredLeft);

    const auto caption = [&] (juce::Rectangle<int> bounds, const char* text, const juce::String& value)
    {
        const auto area = bounds.translated (0, -20).withHeight (18);
        g.setFont (look.monoFont (11.0f, 0.08f));
        g.setColour (ui::muted);
        g.drawText (text, area, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (ui::orange);
        g.drawText (value, area, juce::Justification::centredRight);
    };
    caption (key.getBounds(), "HOME NOTE", shownTuning < numPresets ? juce::String (noteNames[(size_t) shownKey]) : juce::String ("-"));
    caption (pitch.getBounds(), "PITCH OF THE A", juce::String (stemmingProcessor.getPitch(), 1) + " Hz");
    caption (methods[0].getBounds(), "METHOD", {});
    if (shownMethod != Method::session)
        caption (lineRange.getBounds(), "BEND RANGE", juce::String (stemmingProcessor.getSettings().range) + " semitones");
}

void StemmingEditor::paintOverChildren (juce::Graphics& g)
{
    g.setColour (ui::teal);
    for (const auto* button : { &tunings[(size_t) shownTuning], &methods[(size_t) shownMethod] })
        g.drawRoundedRectangle (button->getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
}

void StemmingEditor::timerCallback()
{
    bars.refresh();
    if (stemmingProcessor.getTuning() != shownTuning || stemmingProcessor.getKey() != shownKey
        || stemmingProcessor.getSettings().method != shownMethod || stemmingProcessor.getTuningName() != shownName
        || ! (describeStatus() == shownStatus))
        refresh();      // the host can change things too
}
