// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;
using namespace randomizer;
using Action = RandomizerEngine::Action;
using Level = RandomizerEngine::Level;

namespace
{
    constexpr int panelWidth = 806, findsWidth = 230, gap = 24, margin = 20;
    constexpr int barChoices[] { 0, 1, 2, 4, 8, 16 };
    constexpr const char* groupNames[] { "OSCILLATORS", "FILTER", "AMPLIFIER", "MODULATION" };

    struct Section { const char* name; Group group; Key first, last; };
    constexpr Section sections[] {
        { "OSC A", oscillators, aFreq, oscSync }, { "OSC B", oscillators, bFreq, bPW }, { "MIXER", oscillators, aVol, noise },
        { "FILTER", filter, cutoff, vcfVel }, { "ENVELOPE", filter, fA, fSlow }, { "ENVELOPE", amplifier, vA, vcaVel },
        { "POLY-MOD", modulation, pmFilEnv, pmFilter }, { "LFO", modulation, lfoFreq, lfoFilter }, { "", modulation, glide, glide } };
}

//==============================================================================
RandomizerEditor::Look::Look()
{
    setColour (juce::ComboBox::backgroundColourId, ui::display);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::black);
    setColour (juce::ComboBox::focusedOutlineColourId, ui::teal);
    setColour (juce::ComboBox::textColourId, ui::lcd);
    setColour (juce::ComboBox::arrowColourId, ui::muted);
    setColour (juce::PopupMenu::backgroundColourId, ui::faceBottom);
    setColour (juce::PopupMenu::textColourId, ui::textSoft);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ui::teal.withAlpha (0.25f));
    setColour (juce::PopupMenu::highlightedTextColourId, ui::text);
    setColour (juce::ListBox::backgroundColourId, ui::display);
    setColour (juce::ListBox::outlineColourId, juce::Colours::black);
    setColour (juce::ScrollBar::thumbColourId, ui::muted);
}

void RandomizerEditor::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                               float start, float end, juce::Slider& slider)
{
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto size = std::min (area.getWidth(), area.getHeight()) - 2.0f;
    const auto centre = area.getCentre();
    const auto angle = start + position * (end - start);
    const auto alpha = slider.isEnabled() ? 1.0f : 0.35f;

    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, size / 2, size / 2, 0.0f, start, end, true);
    value.addCentredArc (centre.x, centre.y, size / 2, size / 2, 0.0f, start, angle, true);
    g.setColour (juce::Colours::black);
    g.strokePath (track, juce::PathStrokeType (2.5f));
    g.setColour (ui::teal.withAlpha (0.85f * alpha));
    g.strokePath (value, juce::PathStrokeType (2.5f));

    const auto cap = juce::Rectangle<float> (size - 7.0f, size - 7.0f).withCentre (centre);
    g.setGradientFill ({ juce::Colour (0xff3a3f49), 0.0f, cap.getY(), juce::Colour (0xff1f2228), 0.0f, cap.getBottom(), false });
    g.fillEllipse (cap);
    g.setColour (slider.hasKeyboardFocus (false) ? ui::teal : juce::Colours::black);
    g.drawEllipse (cap, 1.0f);
    g.setColour (ui::lcd.withAlpha (alpha));
    const auto edge = centre.getPointOnCircumference (cap.getWidth() / 2 - 1.5f, angle);
    g.drawLine ({ centre.getPointOnCircumference (cap.getWidth() / 2 - 8.0f, angle), edge }, 2.0f);
}

void RandomizerEditor::Look::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted, bool down)
{
    LookAndFeel::drawButtonBackground (g, button, colour, highlighted, down);
    if (button.getToggleState())
    {
        g.setColour (ui::amber.withAlpha (0.3f));
        g.fillRoundedRectangle (button.getLocalBounds().toFloat().reduced (1.0f), 3.0f);
    }
}

//==============================================================================
RandomizerEditor::Cell::Cell (RandomizerEngine& e, const Look& l, Key key) : look (l), parameter (parameters[key])
{
    if (parameter.isSwitch)
    {
        button.setClickingTogglesState (true);
        button.setTitle (parameter.name);
        button.setTooltip (parameter.name);
        button.onClick = [this, &e, key] { e.setValue (key, button.getToggleState() ? on : off); };
        addAndMakeVisible (button);
    }
    else
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob.setRange (0.0, 127.0, 1.0);
        knob.setTitle (parameter.name);
        knob.setTooltip (parameter.name);
        knob.onValueChange = [this, &e, key] { e.setValue (key, (int) knob.getValue()); repaint(); };
        addAndMakeVisible (knob);
    }
}

void RandomizerEditor::Cell::show (std::optional<int> value)
{
    setEnabled (value.has_value());
    if (parameter.isSwitch)
        button.setToggleState (value.value_or (0) != 0, juce::dontSendNotification);
    else if (! knob.isMouseButtonDown())
        knob.setValue (value.value_or (0), juce::dontSendNotification);
    repaint();
}

void RandomizerEditor::Cell::resized()
{
    const auto top = getLocalBounds().withHeight (34);
    knob.setBounds (top.withSizeKeepingCentre (34, 34));
    button.setBounds (top.withSizeKeepingCentre (30, 30));
}

void RandomizerEditor::Cell::paint (juce::Graphics& g)
{
    auto text = getLocalBounds().withTrimmedTop (35);
    g.setFont (look.monoFont (10.0f));
    g.setColour (ui::muted);
    g.drawText (parameter.brief, text.removeFromTop (12), juce::Justification::centred, false);
    if (! parameter.isSwitch)
    {
        g.setColour (isEnabled() ? ui::lcd : ui::lcdDim);
        g.drawText (isEnabled() ? juce::String ((int) knob.getValue()) : juce::String ("-"), text.removeFromTop (12), juce::Justification::centred, false);
    }
}

void RandomizerEditor::Cell::Switch::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto area = getLocalBounds().toFloat().reduced (3.0f);
    const auto lift = down ? -0.1f : highlighted ? 0.12f : 0.0f;
    g.setGradientFill ({ juce::Colour (0xff2e323a).brighter (lift), 0.0f, area.getY(), juce::Colour (0xff1b1e24).brighter (lift), 0.0f, area.getBottom(), false });
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (hasKeyboardFocus (false) ? ui::teal : juce::Colours::black);
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
    shibui::LookAndFeel::drawLed (g, area.getCentre(), juce::Colour (0xffff5a4a), getToggleState() ? 1.0f : 0.0f);
}

//==============================================================================
RandomizerEditor::RandomizerEditor (RandomizerProcessor& p) : AudioProcessorEditor (p), engine (p.engine)
{
    setLookAndFeel (&look);

    for (std::size_t i = 0; i < numKeys; ++i)
        addAndMakeVisible (*cells.emplace_back (std::make_unique<Cell> (engine, look, (Key) i)));

    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        auto& group = groups[i];
        const auto name = juce::String (groupNames[i]).toLowerCase();
        group.lock.setClickingTogglesState (true);
        group.lock.setTitle ("Lock " + name);
        group.lock.setTooltip ("Keeps the " + name + " when you press New sound or Vary.");
        group.lock.onClick = [this, i] { set ([&] (auto& s) { s.locks[i] = groups[i].lock.getToggleState(); }); };
        group.renew.setTitle ("New " + name);
        group.renew.setTooltip ("A new random " + name + " part. The rest stays.");
        group.renew.onClick = [this, i] { act (Action::newGroup, (int) i); };
        addAndMakeVisible (group.lock);
        addAndMakeVisible (group.renew);
    }

    for (int i = 0; i < numProfiles; ++i)
        profile.addItem (profiles()[(std::size_t) i].label, i + 1);
    amount.addItemList ({ "Subtle", "Medium", "Wild" }, 1);
    when.addItemList ({ "At once", "Next beat", "Next bar" }, 1);
    for (const auto bars : barChoices)
        autoBars.addItem (bars == 0 ? "Off" : bars == 1 ? "Every bar" : "Every " + juce::String (bars) + " bars", bars + 1);
    autoAction.addItemList ({ "New sound", "Variation" }, 1);
    for (int i = 1; i <= 16; ++i)
        channel.addItem (juce::String (i), i);

    profile.onChange    = [this] { set ([this] (auto& s) { s.profile = profile.getSelectedId() - 1; }); };
    amount.onChange     = [this] { set ([this] (auto& s) { s.amount = amount.getSelectedId() - 1; }); };
    when.onChange       = [this] { set ([this] (auto& s) { s.when = (Engine::When) (when.getSelectedId() - 1); }); };
    autoBars.onChange   = [this] { set ([this] (auto& s) { s.autoBars = autoBars.getSelectedId() - 1; }); };
    autoAction.onChange = [this] { set ([this] (auto& s) { s.autoVaries = autoAction.getSelectedId() == 2; }); };
    channel.onChange    = [this] { set ([this] (auto& s) { s.channel = channel.getSelectedId(); }); };
    sendOnOpen.onClick  = [this] { set ([this] (auto& s) { s.sendOnOpen = sendOnOpen.getToggleState(); }); };

    const auto portChosen = [] (const juce::ComboBox& box, const std::vector<recall::Port>& ports, recall::Port& target)
    {
        const auto index = box.getSelectedId() - 2;   // 1 is "none", and the last one can be a port that is not connected
        if (index < 0)
            target = {};
        else if (index < (int) ports.size())
            target = ports[(std::size_t) index];
    };
    output.onChange = [this, portChosen] { set ([&] (auto& s) { portChosen (output, outputs, s.output); }); };
    input.onChange  = [this, portChosen] { set ([&] (auto& s) { portChosen (input, inputs, s.input); }); };

    newSound.onClick = [this] { act (Action::newSound); };
    vary.onClick     = [this] { act (Action::vary); };
    back.onClick     = [this] { act (Action::back); };
    forward.onClick  = [this] { act (Action::forward); };
    breed.onClick    = [this] { act (Action::breed); };
    resend.onClick   = [this] { act (Action::resend); };
    keep.onClick     = [this] { notice.clear(); engine.keep(); refresh(); };
    rename.onClick   = [this] { askName(); };
    remove.onClick   = [this] { notice.clear(); if (view.canUndelete) engine.undelete(); else engine.remove (selectedFind()); refresh(); };
    load.onClick     = [this] { importFile(); };
    save.onClick     = [this] { exportFile(); };

    const std::initializer_list<std::tuple<juce::Component*, juce::SettableTooltipClient*, const char*, const char*>> controls {
        { &newSound, &newSound, "New sound", "A new random sound. Locked parts stay." },
        { &vary, &vary, "Vary", "Changes this sound a little, or a lot: see Vary amount." },
        { &back, &back, "Back", "The sound before this one. Turns Auto off." },
        { &forward, &forward, "Forward", "The sound after this one. Turns Auto off." },
        { &keep, &keep, "Keep", "Keeps this sound as a find in the project." },
        { &breed, &breed, "Breed", "A child of two of your finds, chosen at random." },
        { &resend, &resend, "Send", "Sends this sound to the synth again." },
        { &rename, &rename, "Rename find", "Gives the selected find another name." },
        { &remove, &remove, "Delete find", "Deletes the selected find. You can bring the last one back." },
        { &load, &load, "Import finds", "Adds the favorites file of pro800.shibui.nl." },
        { &save, &save, "Export finds", "Writes a favorites file, which pro800.shibui.nl can open too." },
        { &profile, &profile, "Kind of sound", "What kind of sound you are looking for." },
        { &amount, &amount, "Vary amount", "How much Vary changes." },
        { &when, &when, "Change at", "When a new sound starts while the project plays." },
        { &autoBars, &autoBars, "Auto", "Changes the sound by itself while the project plays." },
        { &autoAction, &autoAction, "Auto makes", "What Auto does: a new sound, or a variation of the last one." },
        { &output, &output, "Port to the synth", "The MIDI port of the PRO-800." },
        { &input, &input, "Port from the synth", "Optional. With it, the window follows the knobs you turn on the PRO-800." },
        { &channel, &channel, "MIDI channel", "The channel the PRO-800 listens to." },
        { &sendOnOpen, &sendOnOpen, "Send when the project opens", "Sends the current sound when you open the project." } };
    for (const auto& [component, client, title, tip] : controls)
    {
        component->setTitle (title);
        client->setTooltip (tip);
        addAndMakeVisible (component);
    }

    list.setModel (this);
    list.setRowHeight (24);
    list.setOutlineThickness (1);
    list.setTitle ("Finds");
    addAndMakeVisible (list);

    setSize (2 * shibui::LookAndFeel::earWidth + 2 * margin + panelWidth + gap + findsWidth, 594);
    refreshPorts();
    refresh();
    startTimerHz (15);
}

RandomizerEditor::~RandomizerEditor()
{
    list.setModel (nullptr);
    setLookAndFeel (nullptr);
}

void RandomizerEditor::set (const std::function<void (Engine::Settings&)>& change)
{
    engine.changeSettings (change);
    refresh();
}

void RandomizerEditor::act (Action action, int argument)
{
    notice.clear();
    engine.request (action, argument);
}

//==============================================================================
void RandomizerEditor::fill (juce::ComboBox& box, const std::vector<recall::Port>& ports, const recall::Port& chosen)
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

void RandomizerEditor::refreshPorts()
{
    outputs = recall::ports::outputs();
    inputs = recall::ports::inputs();
    const auto settings = engine.getView().settings;
    fill (output, outputs, settings.output);
    fill (input, inputs, settings.input);
}

void RandomizerEditor::refresh()
{
    const auto now = engine.getView();
    if (now == view && ticks > 0)
        return;
    const auto before = std::exchange (view, now);
    const auto& s = view.settings;

    if (s.output != before.settings.output || s.input != before.settings.input)
    {
        fill (output, outputs, s.output);
        fill (input, inputs, s.input);
    }
    profile.setSelectedId (s.profile + 1, juce::dontSendNotification);
    amount.setSelectedId (s.amount + 1, juce::dontSendNotification);
    when.setSelectedId ((int) s.when + 1, juce::dontSendNotification);
    autoBars.setSelectedId (s.autoBars + 1, juce::dontSendNotification);
    autoAction.setSelectedId (s.autoVaries ? 2 : 1, juce::dontSendNotification);
    channel.setSelectedId (s.channel, juce::dontSendNotification);
    sendOnOpen.setToggleState (s.sendOnOpen, juce::dontSendNotification);

    for (std::size_t i = 0; i < cells.size(); ++i)
        cells[i]->show (view.sound ? std::optional<int> ((*view.sound)[i]) : std::nullopt);
    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        groups[i].lock.setToggleState (s.locks[i], juce::dontSendNotification);
        groups[i].renew.setEnabled (view.sound.has_value());
    }

    if (view.finds != before.finds || view.find != before.find || ticks == 0)
    {
        const auto selected = selectedFind();
        numbers.clear();
        for (const auto& f : view.finds)
            numbers.push_back (f.first);
        list.updateContent();
        const auto wanted = view.find != before.find && view.find != 0 ? view.find : selected;
        if (const auto row = std::find (numbers.begin(), numbers.end(), wanted); row != numbers.end())
            list.selectRow ((int) (row - numbers.begin()), false, true);
        else
            list.deselectAllRows();
        list.repaint();
    }
    vary.setEnabled (view.sound.has_value());
    resend.setEnabled (view.sound.has_value());
    keep.setEnabled (view.sound.has_value() && view.find == 0);
    back.setEnabled (view.canGoBack);
    forward.setEnabled (view.canGoForward);
    breed.setEnabled (view.finds.size() >= 2);
    save.setEnabled (! view.finds.empty());
    remove.setButtonText (view.canUndelete ? "UNDELETE" : "DELETE");
    repaint();
}

void RandomizerEditor::timerCallback()
{
    ++ticks;
    if (ticks % 15 == 0 && ! output.isPopupActive() && ! input.isPopupActive()
        && (recall::ports::outputs() != outputs || recall::ports::inputs() != inputs))
        refreshPorts();
    refresh();
    rename.setEnabled (selectedFind() != 0);
    remove.setEnabled (view.canUndelete || selectedFind() != 0);
}

//==============================================================================
int RandomizerEditor::selectedFind() const
{
    const auto row = list.getSelectedRow();
    return row >= 0 && row < (int) numbers.size() ? numbers[(std::size_t) row] : 0;
}

juce::String RandomizerEditor::getNameForRow (int row)
{
    if (row < 0 || row >= (int) numbers.size())
        return {};
    const auto number = numbers[(std::size_t) row];
    const auto found = view.finds.find (number);
    return found != view.finds.end() ? juce::String (number) + " " + found->second.name : juce::String();
}

void RandomizerEditor::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= (int) numbers.size())
        return;
    const auto number = numbers[(std::size_t) row];
    const auto found = view.finds.find (number);
    if (found == view.finds.end())
        return;

    if (selected)
    {
        g.setColour (ui::teal.withAlpha (0.16f));
        g.fillRect (0, 0, width, height);
    }
    const auto isCurrent = number == view.find;
    g.setFont (look.monoFont (12.0f));
    g.setColour (ui::lcdDim);
    g.drawText (juce::String (number), 6, 0, 22, height, juce::Justification::centredRight);
    g.setColour (isCurrent ? ui::lcd : ui::textSoft);
    g.drawText (found->second.name, 38, 0, width - 60, height, juce::Justification::centredLeft, true);
    if (isCurrent)
        shibui::LookAndFeel::drawLed (g, { (float) width - 13.0f, (float) height / 2 }, ui::teal, 1.0f);
}

void RandomizerEditor::listBoxItemClicked (int row, const juce::MouseEvent&) { returnKeyPressed (row); }

void RandomizerEditor::returnKeyPressed (int row)
{
    if (row >= 0 && row < (int) numbers.size())
        act (Action::showFind, numbers[(std::size_t) row]);
}

void RandomizerEditor::askName()
{
    const auto number = selectedFind();
    const auto found = view.finds.find (number);
    if (found == view.finds.end())
        return;

    // A window of its own, because hosts often keep the keyboard for themselves.
    auto* window = new juce::AlertWindow ("Rename", "A new name for find " + juce::String (number), juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", found->second.name);
    window->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer (this), window, number] (int result)
    {
        if (safe != nullptr && result == 1)
            safe->engine.rename (number, window->getTextEditorContents ("name"));
    }), true);
}

void RandomizerEditor::importFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Import finds", juce::File(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (file == juce::File())
            return;
        const auto added = engine.importFinds (file.loadFileAsString());
        notice = added < 0 ? juce::String ("This is not a favorites file of the Pro-800 Randomizer.")
                           : "Added " + juce::String (added) + (added == 1 ? " find." : " finds.");
        refresh();
        repaint();
    });
}

void RandomizerEditor::exportFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Export finds", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("pro800_favorites.json"), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (file == juce::File())
            return;
        notice = file.replaceWithText (engine.exportFinds()) ? "Written to " + file.getFileName() + "." : "Could not write " + file.getFileName() + ".";
        repaint();
    });
}

//==============================================================================
void RandomizerEditor::resized()
{
    headings.clear();
    captions.clear();
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (margin, 16);
    auto right = area.removeFromRight (findsWidth);
    area.removeFromRight (gap);

    area.removeFromTop (42);
    display = area.removeFromTop (62);
    area.removeFromTop (12);

    auto row = area.removeFromTop (32);
    const std::pair<juce::Component*, int> buttons[] { { &newSound, 160 }, { &vary, 110 }, { &back, 90 }, { &forward, 90 }, { &keep, 120 }, { &breed, 90 }, { &resend, 86 } };
    for (const auto& [button, width] : buttons)
    {
        button->setBounds (row.removeFromLeft (width));
        row.removeFromLeft (10);
    }

    area.removeFromTop (22);
    row = area.removeFromTop (26);
    const std::pair<juce::Component*, const char*> choices[] { { &profile, "KIND OF SOUND" }, { &amount, "VARY AMOUNT" }, { &when, "CHANGE AT" }, { &autoBars, "AUTO" }, { &autoAction, "AUTO MAKES" } };
    for (const auto& [box, caption] : choices)
    {
        box->setBounds (row.removeFromLeft (150));
        captions.emplace_back (box->getBounds().translated (0, -17).withHeight (16), caption);
        row.removeFromLeft (14);
    }
    area.removeFromTop (16);

    const auto placeGroup = [this] (juce::Rectangle<int> r, Group group, int cellWidth)
    {
        auto head = r.removeFromTop (20);
        auto& controls = groups[group];
        controls.renew.setBounds (head.removeFromRight (46));
        head.removeFromRight (6);
        controls.lock.setBounds (head.removeFromRight (52));
        controls.heading = head;
        auto names = r.removeFromTop (18);
        for (const auto& section : sections)
        {
            if (section.group != group)
                continue;
            const auto width = (section.last - section.first + 1) * cellWidth;
            headings.emplace_back (names.removeFromLeft (width), section.name);
            names.removeFromLeft (13);
            for (int k = section.first; k <= section.last; ++k)
                cells[(std::size_t) k]->setBounds (r.removeFromLeft (cellWidth).withHeight (60));
            r.removeFromLeft (13);
        }
    };
    placeGroup (area.removeFromTop (100), oscillators, 52);
    area.removeFromTop (12);
    row = area.removeFromTop (100);
    placeGroup (row.removeFromLeft (10 * 45 + 13), filter, 45);
    row.removeFromLeft (28);
    placeGroup (row, amplifier, 45);
    area.removeFromTop (12);
    row = area.removeFromTop (100);
    placeGroup (row.removeFromLeft (10 * 45 + 26), modulation, 45);
    row.removeFromLeft (28);

    row.removeFromTop (18);
    auto line = row.removeFromTop (26);
    output.setBounds (line.removeFromLeft (210));
    line.removeFromLeft (12);
    channel.setBounds (line);
    row.removeFromTop (19);
    line = row.removeFromTop (26);
    input.setBounds (line.removeFromLeft (210));
    const auto above = [] (const juce::Component& c) { return c.getBounds().translated (0, -17).withHeight (16); };
    captions.emplace_back (above (output), "TO SYNTH");
    captions.emplace_back (above (channel), "CHANNEL");
    captions.emplace_back (above (input), "FROM SYNTH (FOLLOWS ITS KNOBS)");

    findsHeading = right.removeFromTop (30);
    right.removeFromTop (12);
    sendOnOpen.setBounds (right.removeFromBottom (26));
    right.removeFromBottom (12);
    for (const auto& [a, b] : { std::pair (&load, &save), std::pair (&rename, &remove) })
    {
        auto bottom = right.removeFromBottom (28);
        a->setBounds (bottom.removeFromLeft ((findsWidth - 8) / 2));
        b->setBounds (bottom.withTrimmedLeft (8));
        right.removeFromBottom (8);
    }
    list.setBounds (right);
}

void RandomizerEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (margin, 16);

    auto header = content.withHeight (30).withWidth (panelWidth);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("PRO-800 RANDOMIZER", header, juce::Justification::centredLeft);

    const auto colour = view.level == Level::error ? juce::Colour (0xffff6b5e)
                      : view.level == Level::warning || view.level == Level::busy ? ui::amber : ui::teal;
    const auto led = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) led.getX() + 8.0f, (float) led.getCentreY() }, colour, view.level == Level::idle ? 0.0f : 1.0f);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("SYNTH", led.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 8);
    g.setColour (ui::lcd);
    g.setFont (look.monoFont (20.0f));
    g.drawText (view.sound ? view.label : juce::String ("---"), screen.removeFromTop (28), juce::Justification::centredLeft, true);

    const auto status = notice.isNotEmpty() ? notice
                      : view.isWaiting ? juce::String ("Waiting for the next ") + (view.settings.when == RandomizerEngine::When::bar ? "bar..." : "beat...")
                      : view.status.isNotEmpty() ? view.status
                      : ! view.settings.output.isSet() ? juce::String ("Choose the port to the synth, bottom right.")
                      : view.find != 0 ? juce::String ("Turn a knob or press Vary to make something new from it. The find stays as it is.")
                      : view.sound ? juce::String ("Turn a knob, press Vary, or keep it with Keep.")
                                   : juce::String ("Press New sound. It replaces the sound you are editing on the synth, not its presets.");
    g.setFont (look.monoFont (11.0f));
    g.setColour (notice.isNotEmpty() || view.level == Level::idle ? ui::lcdDim : colour);
    g.drawText (status, screen, juce::Justification::centredLeft, true);

    g.setFont (look.displayFont (10.0f, 0.12f));
    g.setColour (ui::textSoft);
    for (std::size_t i = 0; i < groups.size(); ++i)
        g.drawText (groupNames[i], groups[i].heading, juce::Justification::centredLeft);
    g.drawText ("FINDS", findsHeading, juce::Justification::centredLeft);
    g.setFont (look.monoFont (10.0f, 0.08f));
    g.setColour (ui::muted);
    g.drawText (juce::String (view.finds.size()) + "/" + juce::String (RandomizerEngine::maxFinds), findsHeading, juce::Justification::centredRight);
    for (const auto& [bounds, text] : captions)
        g.drawText (text, bounds, juce::Justification::centredLeft);

    for (const auto& [bounds, text] : headings)
    {
        g.setColour (ui::lcdDim);
        g.drawText (text, bounds.withTrimmedLeft (6), juce::Justification::centredLeft);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (bounds.withTrimmedLeft (6).removeFromBottom (1).translated (0, -1));
    }
}
