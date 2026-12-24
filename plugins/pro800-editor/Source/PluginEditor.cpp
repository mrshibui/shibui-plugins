// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;
using Level = p8::Engine::Level;

namespace
{
    constexpr int cellWidth = 49, sectionGap = 15, margin = 20;
    constexpr int panelWidth = 17 * cellWidth + 3 * sectionGap;

    constexpr const char* sectionNames[] { "OSC A", "OSC B", "MIXER", "FILTER", "FILTER ENVELOPE", "AMP ENVELOPE", "POLY-MOD", "LFO", "VIBRATO", "UNISON",
                                           "MOD WHEEL", "GLIDE", "VELOCITY", "AFTERTOUCH", "PITCH BEND" };
    constexpr int firstOfRow[] { p8::oscA, p8::filter, p8::polyMod, p8::wheel, p8::numGroups };

    juce::String utf8 (const std::string& s)      { return juce::String::fromUTF8 (s.c_str()); }
    juce::String label (int number)               { return utf8 (p8::pro800::presetLabel ((std::uint32_t) number)); }

    // "B43", or -1
    int presetNumber (const juce::String& text)
    {
        const auto t = text.trim().toUpperCase();
        if (t.length() != 3 || t[0] < 'A' || t[0] > 'D' || ! t.substring (1).containsOnly ("0123456789"))
            return -1;
        return ((int) t[0] - 'A') * 100 + t.substring (1).getIntValue();
    }
}

//==============================================================================
Pro800Editor::Look::Look()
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
}

void Pro800Editor::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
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

//==============================================================================
Pro800Editor::Cell::Cell (Pro800Processor& p, const Look& l, Pro800Parameter& param)
    : plugin (p), look (l), parameter (param), button (l)
{
    const auto& control = parameter.control;
    if (control.isKnob())
    {
        knob.control = &control;
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob.setRange (0.0, control.max(), 1.0);
        knob.setDoubleClickReturnValue (true, control.initial);
        knob.setTitle (control.name);
        knob.setTooltip (control.name);
        knob.onDragStart = [this] { plugin.rememberForUndo(); parameter.beginChangeGesture(); };
        knob.onDragEnd = [this] { parameter.endChangeGesture(); };
        knob.onValueChange = [this]
        {
            if (knob.isMouseButtonDown())
                parameter.setValueNotifyingHost (parameter.toNormal ((int) knob.getValue()));
            else
                choose ((int) knob.getValue());   // the wheel or the keyboard
        };
        addAndMakeVisible (knob);
        return;
    }
    button.setTitle (control.name);
    button.setTooltip (control.name);
    button.onClick = [this]
    {
        if (parameter.control.choices() == 2) choose (1 - value);
        else                                  showList();
    };
    addAndMakeVisible (button);
}

void Pro800Editor::Cell::choose (int v)
{
    plugin.rememberForUndo();
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost (parameter.toNormal (v));
    parameter.endChangeGesture();
    show (v);
}

void Pro800Editor::Cell::showList()
{
    juce::PopupMenu menu;
    for (int i = 0; i <= parameter.control.max(); ++i)
        menu.addItem (i + 1, parameter.control.texts[(std::size_t) i], true, i == value);
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withParentComponent (getTopLevelComponent()),
                        [safe = SafePointer (this)] (int result) { if (safe != nullptr && result > 0) safe->choose (result - 1); });
}

void Pro800Editor::Cell::show (int v)
{
    if (v == value)
        return;
    value = v;
    if (parameter.control.isKnob())
        knob.setValue (v, juce::dontSendNotification);
    else
    {
        const auto text = Pro800Parameter::textFor (parameter.control, v);
        if (parameter.control.isSwitch())
            button.setToggleState (v != 0, juce::dontSendNotification);
        else
            button.text = text;
        button.setDescription (text);
        button.repaint();
    }
    repaint();
}

void Pro800Editor::Cell::resized()
{
    const auto top = getLocalBounds().withHeight (34);
    knob.setBounds (top.withSizeKeepingCentre (34, 34));
    button.setBounds (parameter.control.isSwitch() ? top.withSizeKeepingCentre (30, 30) : top.withSizeKeepingCentre (getWidth() - 3, 24));
}

void Pro800Editor::Cell::paint (juce::Graphics& g)
{
    auto text = getLocalBounds().withTrimmedTop (35);
    g.setFont (look.monoFont (10.0f));
    g.setColour (ui::muted);
    g.drawText (parameter.control.brief, text.removeFromTop (12), juce::Justification::centred, false);
    if (parameter.control.isKnob())
    {
        g.setColour (ui::lcd);
        g.drawText (Pro800Parameter::textFor (parameter.control, value), text.removeFromTop (12), juce::Justification::centred, false);
    }
}

void Pro800Editor::Cell::Button::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto isList = text.isNotEmpty();
    const auto area = getLocalBounds().toFloat().reduced (isList ? 0.5f : 3.0f);
    const auto lift = down ? -0.1f : highlighted ? 0.12f : 0.0f;
    if (isList)
        g.setColour (ui::display.brighter (lift));
    else
        g.setGradientFill ({ juce::Colour (0xff2e323a).brighter (lift), 0.0f, area.getY(), juce::Colour (0xff1b1e24).brighter (lift), 0.0f, area.getBottom(), false });
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (hasKeyboardFocus (false) ? ui::teal : juce::Colours::black);
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
    if (isList)
    {
        g.setColour (ui::lcd);
        g.setFont (look.monoFont (11.0f));
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
    }
    else
        shibui::LookAndFeel::drawLed (g, area.getCentre(), juce::Colour (0xffff5a4a), getToggleState() ? 1.0f : 0.0f);
}

//==============================================================================
Pro800Editor::Pro800Editor (Pro800Processor& p) : AudioProcessorEditor (p), plugin (p), engine (p.engine)
{
    setLookAndFeel (&look);
    for (auto* parameter : plugin.parameters)
        addAndMakeVisible (*cells.emplace_back (std::make_unique<Cell> (plugin, look, *parameter)));

    for (int i = 1; i <= 16; ++i)
        channel.addItem (juce::String (i), i);

    const auto portChosen = [] (const juce::ComboBox& box, const std::vector<recall::Port>& ports, recall::Port& target)
    {
        const auto index = box.getSelectedId() - 2;   // 1 is "none", and the last one can be a port that is not connected
        if (index < 0)
            target = {};
        else if (index < (int) ports.size())
            target = ports[(std::size_t) index];
    };
    output.onChange    = [this, portChosen] { set ([&] (auto& s) { portChosen (output, outputs, s.output); }); };
    input.onChange     = [this, portChosen] { set ([&] (auto& s) { portChosen (input, inputs, s.input); }); };
    channel.onChange   = [this] { set ([this] (auto& s) { s.channel = channel.getSelectedId(); }); };
    live.onClick       = [this] { set ([this] (auto& s) { s.live = live.getToggleState(); }); };
    follow.onClick     = [this] { set ([this] (auto& s) { s.follow = follow.getToggleState(); }); };
    sendOnOpen.onClick = [this] { set ([this] (auto& s) { s.sendOnOpen = sendOnOpen.getToggleState(); }); };

    previous.onClick = [this] { step (-1); };
    next.onClick     = [this] { step (1); };
    preset.onClick   = [this] { showPresets(); };
    get.onClick      = [this] { plugin.rememberForUndo(); engine.get(); };
    send.onClick     = [this] { engine.send(); };
    save.onClick     = [this] { askWhereToSave(); };
    fresh.onClick    = [this] { plugin.rememberForUndo(); engine.setSound ({}); };
    open.onClick     = [this] { openFile(); };
    saveAs.onClick   = [this] { saveFile(); };
    undo.onClick     = [this] { plugin.undo(); };
    redo.onClick     = [this] { plugin.redo(); };

    const std::initializer_list<std::tuple<juce::Component*, juce::SettableTooltipClient*, const char*, const char*>> parts {
        { &previous, &previous, "Previous preset", "Loads the preset before this one." },
        { &preset, &preset, "Choose a preset", "Loads a preset on the synth and shows it here." },
        { &next, &next, "Next preset", "Loads the preset after this one." },
        { &get, &get, "Get", "Reads the selected preset, as it is stored. The synth cannot report changes you did not save." },
        { &send, &send, "Send", "Makes the synth equal to this window. Replaces what you are editing on the synth." },
        { &save, &save, "Save to the synth", "Stores this sound as a preset in the synth." },
        { &fresh, &fresh, "New", "Starts with a plain sound." },
        { &open, &open, "Open a file", "Opens a preset from a .syx file." },
        { &saveAs, &saveAs, "Export to a file", "Writes this sound to a .syx file." },
        { &undo, &undo, "Undo", "Takes back the last change." },
        { &redo, &redo, "Redo", "Does it again." },
        { &output, &output, "Port to the synth", "The MIDI port of the PRO-800." },
        { &input, &input, "Port from the synth", "Needed to read, load and save presets." },
        { &channel, &channel, "MIDI channel", "The channel the PRO-800 listens to. Get finds it by itself." },
        { &live, &live, "Live", "Sends every change to the synth at once." },
        { &follow, &follow, "Follow knobs", "Shows what you turn on the synth. MIDI CC Mode on the synth has to be TX RX." },
        { &sendOnOpen, &sendOnOpen, "Send on open", "Sends the sound to the synth when the project opens." } };
    for (const auto& [component, client, title, tip] : parts)
    {
        component->setTitle (title);
        client->setTooltip (tip);
        addAndMakeVisible (component);
    }

    setSize (2 * shibui::LookAndFeel::earWidth + 2 * margin + panelWidth, 576);
    refreshPorts();
    refresh();
    startTimerHz (25);
}

Pro800Editor::~Pro800Editor() { setLookAndFeel (nullptr); }

void Pro800Editor::set (const std::function<void (p8::Settings&)>& change)
{
    engine.changeSettings (change);
    refresh();
}

void Pro800Editor::fill (juce::ComboBox& box, const std::vector<recall::Port>& ports, const recall::Port& chosen)
{
    box.clear (juce::dontSendNotification);
    box.addItem ("none", 1);
    for (std::size_t i = 0; i < ports.size(); ++i)
        box.addItem (utf8 (ports[i].name), (int) i + 2);

    auto id = 1;
    if (const auto* found = recall::ports::find (ports, chosen))
        id = (int) (found - ports.data()) + 2;
    else if (chosen.isSet())
    {
        id = (int) ports.size() + 2;
        box.addItem (utf8 (chosen.name) + " (not connected)", id);
    }
    box.setSelectedId (id, juce::dontSendNotification);
}

void Pro800Editor::refreshPorts()
{
    outputs = recall::ports::outputs();
    inputs = recall::ports::inputs();
    const auto s = engine.getSettings();
    fill (output, outputs, s.output);
    fill (input, inputs, s.input);
}

void Pro800Editor::refresh()
{
    const auto s = engine.getSettings();
    if (settingsShown != s)
    {
        if (! settingsShown || settingsShown->output != s.output || settingsShown->input != s.input)
        {
            fill (output, outputs, s.output);
            fill (input, inputs, s.input);
        }
        channel.setSelectedId (s.channel, juce::dontSendNotification);
        live.setToggleState (s.live, juce::dontSendNotification);
        follow.setToggleState (s.follow, juce::dontSendNotification);
        sendOnOpen.setToggleState (s.sendOnOpen, juce::dontSendNotification);
        settingsShown = s;
        repaint (display);
    }

    if (const auto now = engine.getSound(); now != sound || ticks == 0)
    {
        sound = now;
        isEdited = sound.values != (sound.base.empty() ? p8::initialValues() : p8::valuesOf (sound.base));
        for (std::size_t i = 0; i < cells.size(); ++i)
            cells[i]->show (sound.values[i]);
        preset.setButtonText (sound.number >= 0 ? label (sound.number) : juce::String ("PRESET"));
        repaint (display);
    }
    if (const auto now = engine.getStatus(); ! (now == status))
    {
        status = now;
        repaint (display);
    }
    undo.setEnabled (plugin.canUndo());
    redo.setEnabled (plugin.canRedo());
}

void Pro800Editor::timerCallback()
{
    ++ticks;
    if (ticks % 25 == 0 && ! output.isPopupActive() && ! input.isPopupActive()
        && (recall::ports::outputs() != outputs || recall::ports::inputs() != inputs))
        refreshPorts();
    refresh();
}

//==============================================================================
void Pro800Editor::load (int number)
{
    plugin.rememberForUndo();
    engine.loadPreset (number);
}

void Pro800Editor::step (int direction)
{
    const auto count = (int) p8::pro800::presets;
    auto number = sound.number < 0 ? (direction > 0 ? 0 : count - 1) : (sound.number + direction + count) % count;
    const auto names = engine.getNames();
    for (int i = 0; i < count && names[(std::size_t) number] && names[(std::size_t) number]->empty(); ++i)   // known to be empty
        number = (number + direction + count) % count;
    load (number);
}

void Pro800Editor::showPresets()
{
    constexpr int readAll = 1000;
    const auto names = engine.getNames();
    juce::PopupMenu menu;
    for (int bank = 0; bank < 4; ++bank)
    {
        juce::PopupMenu part;
        for (int i = 0; i < 100; ++i)
        {
            const auto number = bank * 100 + i;
            const auto& name = names[(std::size_t) number];
            if (i > 0 && i % 25 == 0)
                part.addColumnBreak();
            part.addItem (number + 1, label (number) + (! name ? juce::String() : name->empty() ? juce::String ("  -") : "  " + utf8 (*name)),
                          ! name || ! name->empty(), number == sound.number);
        }
        menu.addSubMenu ("Bank " + juce::String::charToString ((juce::juce_wchar) ('A' + bank)), part, true, nullptr, sound.number / 100 == bank && sound.number >= 0);
    }
    menu.addSeparator();
    menu.addItem (readAll, engine.isReadingNames() ? "Stop reading names" : "Read all names (a few minutes)");
    menu.setLookAndFeel (&look);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (preset), [safe = SafePointer (this)] (int result)
    {
        if (safe == nullptr || result == 0)
            return;
        if (result != readAll)                  safe->load (result - 1);
        else if (safe->engine.isReadingNames()) safe->engine.stopReadingNames();
        else                                    safe->engine.readNames();
    });
}

void Pro800Editor::askWhereToSave()
{
    // A window of its own, because hosts often keep the keyboard for themselves.
    auto* window = new juce::AlertWindow ("Save to the synth", "Stores this sound in the memory of the PRO-800.", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("number", sound.number >= 0 ? label (sound.number) : juce::String(), "Preset, A00 to D99");
    window->addTextEditor ("name", utf8 (sound.name), "Name, up to 16 characters");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = SafePointer (this), window] (int result)
    {
        if (safe == nullptr || result != 1)
            return;
        const auto number = presetNumber (window->getTextEditorContents ("number"));
        if (number < 0)
            safe->engine.show (Level::error, "Nothing saved. A preset number looks like B07.");
        else
            safe->saveTo (number, window->getTextEditorContents ("name").trim());
    }), true);
}

void Pro800Editor::saveTo (int number, const juce::String& name)
{
    engine.lookAt (number, [safe = SafePointer (this), number, name] (std::string there)
    {
        juce::MessageManager::callAsync ([safe, number, name, there]
        {
            if (safe == nullptr)
                return;
            if (there.empty())
                return safe->engine.save (number, name.toStdString());
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Replace preset " + label (number) + "?")
                                              .withMessage ("The synth has \"" + utf8 (there) + "\" there. It will be gone.")
                                              .withButton ("Replace", 1).withButton ("Cancel", 0),
                                          [safe, number, name] (int result)
            {
                if (safe != nullptr && result == 1)
                    safe->engine.save (number, name.toStdString());
            });
        });
    });
}

//==============================================================================
void Pro800Editor::use (const p8::StoredPreset& stored, const juce::String& fileName)
{
    const auto name = p8::pro800::presetName (stored.data);
    plugin.rememberForUndo();
    engine.setSound ({ p8::valuesOf (stored.data), stored.data, -1, name.empty() ? fileName.toStdString() : name });
    engine.show (Level::good, "Opened " + fileName.toStdString() + ".");
}

void Pro800Editor::openFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a PRO-800 preset", juce::File(), "*.syx");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        juce::MemoryBlock bytes;
        if (file == juce::File() || file.getSize() > 4'000'000 || ! file.loadFileAsData (bytes))
            return;
        const auto found = p8::fromSysEx (static_cast<const std::uint8_t*> (bytes.getData()), bytes.getSize());
        if (found.empty())
            return engine.show (Level::error, "There is no PRO-800 preset in " + file.getFileName().toStdString() + ".");
        if (found.size() == 1)
            return use (found[0], file.getFileNameWithoutExtension());

        juce::PopupMenu menu;
        for (std::size_t i = 0; i < found.size(); ++i)
        {
            if (i > 0 && i % 25 == 0)
                menu.addColumnBreak();
            menu.addItem ((int) i + 1, label (found[i].number) + "  " + utf8 (p8::pro800::presetName (found[i].data)));
        }
        menu.setLookAndFeel (&look);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (open),
                            [safe = SafePointer (this), found, name = file.getFileNameWithoutExtension()] (int result)
        {
            if (safe != nullptr && result > 0)
                safe->use (found[(std::size_t) result - 1], name);
        });
    });
}

void Pro800Editor::saveFile()
{
    const auto now = engine.getSound();
    const auto name = juce::File::createLegalFileName (utf8 (now.name)) + ".syx";
    chooser = std::make_unique<juce::FileChooser> ("Export this sound", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name), "*.syx");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, now] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (file == juce::File())
            return;
        const auto bytes = p8::toSysEx (std::max (now.number, 0), p8::makePreset (now.base, now.values, now.name));
        if (file.replaceWithData (bytes.data(), bytes.size()))
            engine.show (Level::good, "Written to " + file.getFileName().toStdString() + ".");
        else
            engine.show (Level::error, "Could not write " + file.getFileName().toStdString() + ".");
    });
}

//==============================================================================
void Pro800Editor::resized()
{
    headings.clear();
    captions.clear();
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (margin, 14);
    area.removeFromTop (36);
    display = area.removeFromTop (58);
    area.removeFromTop (10);

    auto row = area.removeFromTop (30);
    const std::tuple<juce::Component*, int, int> buttons[] {   // width, and the space after it
        { &previous, 34, 4 }, { &preset, 84, 4 }, { &next, 34, 14 }, { &get, 74, 6 }, { &send, 74, 6 }, { &save, 74, 32 },
        { &fresh, 70, 6 }, { &open, 70, 6 }, { &saveAs, 82, 32 }, { &undo, 70, 6 }, { &redo, 70, 0 } };
    for (const auto& [button, width, space] : buttons)
    {
        button->setBounds (row.removeFromLeft (width));
        row.removeFromLeft (space);
    }
    area.removeFromTop (12);

    std::size_t cell = 0;
    juce::Rectangle<int> rest;
    for (std::size_t r = 0; r + 1 < std::size (firstOfRow); ++r)
    {
        auto line = area.removeFromTop (80);
        auto names = line.removeFromTop (19);
        for (int g = firstOfRow[r]; g < firstOfRow[r + 1]; ++g)
        {
            const auto start = line.getX();
            for (; cell < cells.size() && p8::controls[cell].group == g; ++cell)
                cells[cell]->setBounds (line.removeFromLeft (cellWidth).withHeight (60));
            headings.emplace_back (names.withX (start).withWidth (line.getX() - start), sectionNames[g]);
            line.removeFromLeft (sectionGap);
        }
        rest = line;
        area.removeFromTop (6);
    }

    // Next to the last row: what the plug-in does by itself.
    rest = rest.withTrimmedLeft (4).withY (rest.getY() - 17).withHeight (76);
    for (auto* toggle : { &live, &follow, &sendOnOpen })
    {
        toggle->setBounds (rest.removeFromTop (22));
        rest.removeFromTop (3);
    }

    area.removeFromTop (18);
    row = area.removeFromTop (26);
    const std::tuple<juce::Component*, int, const char*> ports[] { { &output, 340, "TO SYNTH" }, { &input, 340, "FROM SYNTH" }, { &channel, 90, "CHANNEL" } };
    for (const auto& [box, width, caption] : ports)
    {
        box->setBounds (row.removeFromLeft (width));
        captions.emplace_back (box->getBounds().translated (0, -17).withHeight (16), caption);
        row.removeFromLeft (14);
    }
}

void Pro800Editor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (margin, 14);
    auto header = content.withHeight (26);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("PRO-800 EDITOR", header, juce::Justification::centredLeft);

    const auto colour = status.level == Level::error ? juce::Colour (0xffff6b5e)
                      : status.level == Level::warning || status.level == Level::busy ? ui::amber : ui::teal;
    const auto led = header.removeFromRight (72);
    shibui::LookAndFeel::drawLed (g, { (float) led.getX() + 8.0f, (float) led.getCentreY() }, colour, status.level == Level::idle ? 0.0f : 1.0f);
    g.setColour (ui::muted);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText ("SYNTH", led.withTrimmedLeft (20), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawDisplay (g, display);
    auto screen = display.reduced (14, 7);
    auto top = screen.removeFromTop (26);
    g.setFont (look.monoFont (12.0f));
    g.setColour (isEdited ? ui::amber : ui::lcdDim);
    g.drawText (isEdited ? "edited" : sound.number >= 0 ? "as stored" : "", top.removeFromRight (90), juce::Justification::centredRight);
    g.setColour (ui::lcd);
    g.setFont (look.monoFont (20.0f));
    g.drawText ((sound.number >= 0 ? label (sound.number) + "  " : juce::String()) + (sound.name.empty() ? juce::String ("(no name)") : utf8 (sound.name)),
                top, juce::Justification::centredLeft, true);

    const auto text = ! status.text.empty() ? utf8 (status.text) + (status.percent > 0 && status.level == Level::busy ? " " + juce::String (status.percent) + "%" : juce::String())
                    : settingsShown && ! settingsShown->output.isSet() ? juce::String ("Choose the ports to and from the synth, at the bottom.")
                    : settingsShown && ! settingsShown->live ? juce::String ("Live is off: press Send to hear your changes.")
                    : juce::String ("Press Get to read the selected preset, or turn a control.");
    g.setFont (look.monoFont (11.0f));
    g.setColour (status.level == Level::idle ? ui::lcdDim : colour);
    g.drawText (text, screen, juce::Justification::centredLeft, true);

    g.setFont (look.monoFont (10.0f, 0.08f));
    g.setColour (ui::muted);
    for (const auto& [bounds, caption] : captions)
        g.drawText (caption, bounds, juce::Justification::centredLeft);
    for (const auto& [bounds, name] : headings)
    {
        g.setColour (ui::lcdDim);
        g.drawText (name, bounds.withTrimmedLeft (4), juce::Justification::centredLeft, false);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (bounds.withTrimmedLeft (4).removeFromBottom (1).translated (0, -1));
    }
}
