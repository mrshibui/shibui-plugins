// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"
#include "PatternFile.h"

namespace ui = shibui::colours;
using namespace kringloop;

static juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

KringloopEditor::KringloopEditor (KringloopProcessor& p)
    : AudioProcessorEditor (p), kringloop (p), rings (p, look)
{
    look.setColour (juce::ComboBox::backgroundColourId, ui::display);
    look.setColour (juce::ComboBox::outlineColourId, juce::Colours::black);
    look.setColour (juce::ComboBox::textColourId, ui::lcd);
    look.setColour (juce::ComboBox::arrowColourId, ui::lcdDim);
    look.setColour (juce::PopupMenu::backgroundColourId, ui::faceBottom);
    look.setColour (juce::PopupMenu::textColourId, ui::textSoft);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff2b3038));
    look.setColour (juce::PopupMenu::highlightedTextColourId, ui::text);
    look.setColour (juce::TextEditor::backgroundColourId, ui::display);
    look.setColour (juce::TextEditor::outlineColourId, juce::Colours::black);
    look.setColour (juce::TextEditor::focusedOutlineColourId, ui::teal);
    look.setColour (juce::TextEditor::textColourId, ui::lcd);
    look.setColour (juce::CaretComponent::caretColourId, ui::lcd);
    look.setColour (juce::TextButton::textColourOnId, ui::lcd);
    setLookAndFeel (&look);

    presets.onClick = [this] { showPresets(); };
    open.onClick = [this] { openFile(); };
    save.onClick = [this] { saveFile(); };
    undo.onClick = [this] { kringloop.undo(); };
    redo.onClick = [this] { kringloop.redo(); };
    open.setTooltip ("Open a sequence file. Files of the web version work too.");
    save.setTooltip ("Save all scenes as a sequence file. The web version can open it.");
    midiDrag.setTooltip ("Drag this button to a track to place the scene there as MIDI, one part per ring.");
    for (auto* b : std::initializer_list<juce::Component*> { &rings, &presets, &open, &save, &undo, &redo, &midiDrag })
        addAndMakeVisible (b);
    rings.onSelect = [this] (int ring) { selectRing (ring); };

    const char* toolNames[] = { "ON/OFF", "VELOCITY", "CHANCE", "RATCHET", "TURNS", "PITCH" };
    for (size_t i = 0; i < tools.size(); ++i)
    {
        tools[i].setButtonText (toolNames[i]);
        tools[i].setClickingTogglesState (true);
        tools[i].setRadioGroupId (1);
        tools[i].onClick = [this, i] { if (tools[i].getToggleState()) rings.setTool ((Tool) i); };
        addAndMakeVisible (tools[i]);
    }
    tools[0].setToggleState (true, juce::dontSendNotification);

    for (int i = 0; i < numRings; ++i)
        addAndMakeVisible (*(strips[(size_t) i] = std::make_unique<Strip> (*this, i)));

    const char* rowNames[] = { "STEPS", "HITS", "ROTATE", "SWING", "TIMING" };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i].name = rowNames[i];
        rows[i].slider.setTitle (rowNames[i]);
        addAndMakeVisible (rows[i].slider);
    }
    rows[3].slider.setRange (50, 75, 1);
    rows[3].slider.setDoubleClickReturnValue (true, 50);
    rows[4].slider.setRange (-30, 30, 1);
    rows[4].slider.setDoubleClickReturnValue (true, 0);
    rows[4].slider.setTooltip ("Plays the whole ring a little earlier or later.");
    const auto value = [this] (size_t row) { return juce::roundToInt (rows[row].slider.getValue()); };
    rows[0].slider.onValueChange = [this, value] { editRing ("length", [&] (Ring& r) { if (r.length != value (0)) r.setLength (value (0)); }); };
    rows[1].slider.onValueChange = [this, value] { editRing ("pulses", [&] (Ring& r) { if (r.pulses != value (1)) { r.pulses = (std::uint8_t) juce::jlimit (0, (int) r.length, value (1)); r.regenerate(); } }); };
    rows[2].slider.onValueChange = [this, value] { editRing ("rotation", [&] (Ring& r) { if (r.rotation != value (2)) { r.rotation = (std::uint8_t) juce::jlimit (0, r.length - 1, value (2)); r.regenerate(); } }); };
    rows[3].slider.onValueChange = [this, value] { editRing ("swing", [&] (Ring& r) { r.swing = (std::uint8_t) value (3); }); };
    rows[4].slider.onValueChange = [this, value] { editRing ("nudge", [&] (Ring& r) { r.nudgeMs = (std::int8_t) value (4); }); };

    mode.addItemList ({ "Polymeter", "Polyrhythm" }, 1);
    mode.setTooltip ("Polymeter: every step is a sixteenth, so rings drift apart. Polyrhythm: one turn is one bar.");
    for (int i = 0; i < numSounds; ++i)
        sound.addItem (soundNames[i], i + 1);
    sound.setTooltip ("The name of the ring. The plug-in makes no sound of its own.");
    for (int i = 1; i <= 16; ++i)
        channel.addItem (juce::String (i), i);
    for (int i = 0; i < 128; ++i)
        note.addItem (noteName (i) + "  " + juce::String (i), i + 1);
    for (int i = 0; i < numScales; ++i)
        scale.addItem (scales[i].name, i + 1);
    mode.onChange = [this] { editRing ("mode", [this] (Ring& r) { r.polyrhythm = mode.getSelectedId() == 2; }); };
    sound.onChange = [this] { editRing ("sound", [this] (Ring& r) { r.sound = (std::uint8_t) (sound.getSelectedId() - 1); }); };
    channel.onChange = [this] { editRing ("channel", [this] (Ring& r) { r.channel = (std::uint8_t) channel.getSelectedId(); }); };
    note.onChange = [this] { editRing ("note", [this] (Ring& r) { r.note = (std::uint8_t) (note.getSelectedId() - 1); }); };
    scale.onChange = [this] { editRing ("scale", [this] (Ring& r) { r.scale = (std::uint8_t) (scale.getSelectedId() - 1); }); };

    for (int i = 0; i < numScenes; ++i)
    {
        auto& pad = pads[(size_t) i];
        pad.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + i)));
        pad.setTooltip ("Scene " + pad.getButtonText() + ". While the host plays, it starts on the next bar. Right-click to copy or clear.");
        pad.onPress = [this, i] (bool menu) { if (menu) showSceneMenu (i); else kringloop.selectScene (i); };
        addAndMakeVisible (pad);
    }

    song.setTooltip ("Play the scenes in a fixed order, from bar 1 of the project.");
    song.onClick = [this] { kringloop.edit ({}, [this] (Document& d) { d.songOn = song.getToggleState(); }); };
    songText.setTooltip ("A letter is a scene, a number is how many bars it lasts. A2 B8 C: two bars A, eight bars B, four bars C.");
    songText.setIndents (8, 5);
    songText.setFont (look.monoFont (13.0f));
    songText.setTextToShowWhenEmpty ("A4 B4", ui::lcdDim.withAlpha (0.5f));
    songText.onReturnKey = [this] { songEdited(); juce::Component::unfocusAllComponents(); };
    songText.onFocusLost = [this] { songEdited(); };

    output.addItemList ({ "All rings", "Ring 1", "Ring 2", "Ring 3", "Ring 4" }, 1);
    output.setTooltip ("Which rings this copy of the plug-in plays.");
    outputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.parameters, "output", output);
    link.addItemList ({ "Off", "A", "B", "C", "D" }, 1);
    link.setTooltip ("Copies with the same letter share one pattern. For Ableton Live: one copy per ring, each on its own track.");
    link.onChange = [this] { kringloop.setLinkLetter (link.getSelectedId() - 1); refresh(); };

    for (auto* c : std::initializer_list<juce::Component*> { &mode, &sound, &channel, &note, &scale, &song, &songText, &output, &link })
        addAndMakeVisible (c);

    setSize (1000, 646);
    display = p.getDisplay();
    refresh();
    startTimerHz (30);
}

KringloopEditor::~KringloopEditor() { setLookAndFeel (nullptr); }

void KringloopEditor::resized()
{
    captions.clear();
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 14);

    auto header = area.removeFromTop (34);
    const auto place = [&header] (juce::Component& c, int width)
    {
        c.setBounds (header.removeFromRight (width).reduced (0, 3));
        header.removeFromRight (6);
    };
    place (redo, 56);  place (undo, 56);  place (midiDrag, 100);  place (save, 60);  place (open, 60);  place (presets, 90);

    area.removeFromTop (12);
    auto bottom = area.removeFromBottom (46);
    area.removeFromBottom (12);

    auto left = area.removeFromLeft (456);
    auto toolRow = left.removeFromTop (26);
    for (auto& t : tools)
        t.setBounds (toolRow.removeFromLeft (76).withTrimmedRight (4));
    left.removeFromTop (8);
    rings.setBounds (left.withSizeKeepingCentre (juce::jmin (left.getWidth(), left.getHeight()), juce::jmin (left.getWidth(), left.getHeight())));

    area.removeFromLeft (18);
    for (auto& strip : strips)
    {
        strip->setBounds (area.removeFromTop (50));
        area.removeFromTop (5);
    }
    area.removeFromTop (12);
    for (auto& row : rows)
    {
        row.area = area.removeFromTop (28);
        row.slider.setBounds (row.area.withTrimmedLeft (74).withTrimmedRight (62));
    }
    area.removeFromTop (10);

    const auto withCaption = [this] (juce::Rectangle<int> cell, const char* name, juce::Component& c)
    {
        captions.emplace_back (cell.removeFromTop (14), name);
        cell.removeFromTop (3);
        c.setBounds (cell.withHeight (26));
    };
    auto combos = area.removeFromTop (46);
    withCaption (combos.removeFromLeft (132).withTrimmedRight (6), "MODE", mode);
    withCaption (combos.removeFromLeft (104).withTrimmedRight (6), "NAME", sound);
    withCaption (combos.removeFromLeft (110).withTrimmedRight (6), "NOTE", note);
    withCaption (combos, "CHANNEL", channel);
    area.removeFromTop (8);
    withCaption (area.removeFromTop (46).withTrimmedRight (200), "SCALE", scale);

    auto padArea = bottom.removeFromLeft (8 * 42);
    captions.emplace_back (padArea.removeFromTop (14), "SCENE");
    padArea.removeFromTop (3);
    for (auto& pad : pads)
        pad.setBounds (padArea.removeFromLeft (42).withTrimmedRight (5).withHeight (28));
    bottom.removeFromLeft (14);
    withCaption (bottom.removeFromRight (70), "LINK", link);
    bottom.removeFromRight (10);
    withCaption (bottom.removeFromRight (110), "PLAYS", output);
    bottom.removeFromRight (14);
    song.setBounds (bottom.removeFromLeft (92).withTrimmedTop (17).withHeight (26));
    withCaption (bottom, "ORDER OF SCENES", songText);
}

void KringloopEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 14);
    auto header = content.withHeight (34);
    g.setColour (ui::text);
    g.setFont (look.displayFont (17.0f, 0.12f));
    g.drawText ("KRINGLOOP", header.removeFromLeft (190), juce::Justification::centredLeft);

    shibui::LookAndFeel::drawLed (g, { (float) header.getX() + 8.0f, (float) header.getCentreY() }, ui::teal, display.playing ? 1.0f : 0.0f);
    g.setFont (look.monoFont (12.0f));
    g.setColour (display.playing ? ui::lcd : ui::muted);
    header.removeFromLeft (22);
    using State = KringloopProcessor::HostState;
    const auto beat = juce::jmax (0.0, display.beat);
    if (display.state == State::notCalled)
    {
        g.drawText ("not called by the DAW", header.removeFromTop (19), juce::Justification::bottomLeft);
        g.setFont (look.monoFont (9.5f));
        g.drawText (JucePlugin_IsMidiEffect ? "playing? add instrument or reopen" : "playing? switch the plug-in on",
                    header, juce::Justification::centredLeft);
    }
    else
        g.drawText (display.state == State::playing  ? "bar " + juce::String ((int) (beat / beatsPerBar) + 1) + "." + juce::String ((int) std::fmod (beat, (double) beatsPerBar) + 1)
                  : display.state == State::bypassed ? juce::String ("switched off")
                                                     : juce::String ("DAW is stopped, press play"),
                    header, juce::Justification::centredLeft);

    g.setFont (look.monoFont (9.5f, 0.12f));
    g.setColour (ui::muted);
    for (const auto& [area, text] : captions)
        g.drawText (text, area, juce::Justification::centredLeft);

    const auto& ring = document.scenes[(size_t) scene].rings[(size_t) selected];
    const juce::String values[] = { juce::String (ring.length), juce::String (ring.pulses) + (ring.edited ? "*" : ""), juce::String (ring.rotation),
                                    juce::String (ring.swing) + "%", (ring.nudgeMs > 0 ? "+" : "") + juce::String (ring.nudgeMs) + " ms" };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        g.setFont (look.monoFont (10.5f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (rows[i].name, rows[i].area, juce::Justification::centredLeft);
        g.setFont (look.monoFont (13.0f));
        g.setColour (ui::orange);
        g.drawText (values[i], rows[i].area, juce::Justification::centredRight);
    }
}

//==============================================================================
void KringloopEditor::timerCallback()
{
    const auto now = kringloop.getDisplay();
    const auto songPlays = document.songPlays() && now.playing;
    const auto wanted = songPlays ? now.scene : kringloop.getScene();
    const auto playingChanged = now.state != display.state || now.scene != display.scene;
    const auto moved = now.playing || playingChanged;
    display = now;

    if (kringloop.getRevision() != shownRevision || wanted != scene || playingChanged)
        refresh();
    else if (moved)
    {
        rings.show (document.scenes[(size_t) scene], scene, display);
        repaint (shibui::LookAndFeel::rackContent (getLocalBounds()).withHeight (50));
    }
    if (kringloop.getLinkLetter() != link.getSelectedId() - 1)
        link.setSelectedId (kringloop.getLinkLetter() + 1, juce::dontSendNotification);
}

void KringloopEditor::refresh()
{
    shownRevision = kringloop.getRevision();
    document = kringloop.getDocument();
    scene = document.songPlays() && display.playing ? display.scene : kringloop.getScene();

    const auto& current = document.scenes[(size_t) scene];
    const auto& ring = current.rings[(size_t) selected];
    constexpr auto quiet = juce::dontSendNotification;
    rows[0].slider.setRange (1, maxSteps, 1);
    rows[1].slider.setRange (0, ring.length, 1);
    rows[2].slider.setRange (0, juce::jmax (1, ring.length - 1), 1);
    rows[2].slider.setEnabled (ring.length > 1);
    const double values[] = { (double) ring.length, (double) ring.pulses, (double) ring.rotation, (double) ring.swing, (double) ring.nudgeMs };
    for (size_t i = 0; i < rows.size(); ++i)
        rows[i].slider.setValue (values[i], quiet);

    mode.setSelectedId (ring.polyrhythm ? 2 : 1, quiet);
    sound.setSelectedId (ring.sound + 1, quiet);
    channel.setSelectedId (ring.channel, quiet);
    note.setSelectedId (ring.note + 1, quiet);
    scale.setSelectedId (ring.scale + 1, quiet);
    link.setSelectedId (kringloop.getLinkLetter() + 1, quiet);
    song.setToggleState (document.songOn, quiet);
    if (! songText.hasKeyboardFocus (true))
        songText.setText (songToText (document), quiet);
    undo.setEnabled (kringloop.canUndo());
    redo.setEnabled (kringloop.canRedo());

    for (int i = 0; i < numScenes; ++i)
    {
        auto& pad = pads[(size_t) i];
        const auto chosen = i == kringloop.getScene(), plays = display.playing && i == display.scene;
        pad.setColour (juce::TextButton::textColourOffId, plays ? ui::lcd : chosen ? ui::orange
                           : document.scenes[(size_t) i].isEmpty() ? ui::muted.withAlpha (0.45f) : ui::textSoft);
        pad.setToggleState (false, quiet);
    }
    for (int i = 0; i < numRings; ++i)
    {
        auto& strip = *strips[(size_t) i];
        const auto& r = current.rings[(size_t) i];
        strip.mute.setColour (juce::TextButton::textColourOffId, r.mute ? ringColours[0] : ui::textSoft);
        strip.solo.setColour (juce::TextButton::textColourOffId, r.solo ? ui::amber : ui::textSoft);
    }
    rings.show (current, scene, display);
    repaint();
}

void KringloopEditor::selectRing (int ring)
{
    selected = ring;
    refresh();
}

void KringloopEditor::editRing (const juce::String& key, const std::function<void (Ring&)>& function)
{
    kringloop.edit (key + juce::String (selected), [&] (Document& doc) { function (ringIn (doc)); });
    refresh();
}

void KringloopEditor::dice (int index)
{
    selected = index;
    auto& random = juce::Random::getSystemRandom();
    kringloop.edit ({}, [&] (Document& doc)
    {
        auto& r = ringIn (doc);
        r.pulses = (std::uint8_t) juce::jlimit (1, (int) r.length, juce::roundToInt (r.length * (0.2 + random.nextDouble() * 0.45)));
        r.rotation = (std::uint8_t) random.nextInt (r.length);
        r.regenerate();
        constexpr int degrees[] = { 0, 0, 1, 2, 2, 3, 4, 4, 5, 7 };
        for (int k = 0; k < r.length; ++k)
        {
            auto& s = r.steps[(size_t) k];
            s.velocity = (std::uint8_t) (k == 0 ? 100 : 45 + random.nextInt (56));
            s.chance = (std::uint8_t) (random.nextFloat() < 0.15f ? 50 + random.nextInt (31) : 100);
            s.ratchet = random.nextFloat() < 0.08f ? 2 : 1;
            s.condition = 0;
            if (r.scale != 0)
                s.degree = (std::uint8_t) degrees[random.nextInt (10)];
        }
    });
    refresh();
}

void KringloopEditor::mutate (int index)
{
    selected = index;
    auto& random = juce::Random::getSystemRandom();
    kringloop.edit ({}, [&] (Document& doc)
    {
        auto& r = ringIn (doc);
        std::vector<int> on;
        for (int k = 0; k < r.length; ++k)
            if (r.steps[(size_t) k].on)
                on.push_back (k);
        const auto pick = [&] () -> Step& { return r.steps[(size_t) on[(size_t) random.nextInt ((int) on.size())]]; };

        if (! on.empty() && r.length > 1)
        {
            auto& place = on[(size_t) random.nextInt ((int) on.size())];
            const auto target = (place + (random.nextBool() ? 1 : r.length - 1)) % r.length;
            if (! r.steps[(size_t) target].on)
            {
                r.steps[(size_t) target] = r.steps[(size_t) place];
                r.steps[(size_t) place].on = 0;
                r.edited = true;
                place = target;
            }
        }
        for (int k = 0; k < r.length; ++k)
            if (random.nextFloat() < 0.35f)
                r.steps[(size_t) k].velocity = (std::uint8_t) juce::jlimit (20, 100, r.steps[(size_t) k].velocity + random.nextInt (36) - 17);
        if (! on.empty() && random.nextFloat() < 0.4f)
        {
            auto& s = pick();
            s.chance = s.chance < 100 ? 100 : 60;
        }
        if (! on.empty() && r.scale != 0)
        {
            constexpr int moves[] = { -2, -1, 1, 2 };
            auto& s = pick();
            s.degree = (std::uint8_t) juce::jlimit (0, maxDegree, s.degree + moves[random.nextInt (4)]);
        }
    });
    refresh();
}

//==============================================================================
void KringloopEditor::showPresets()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Patterns, for the chosen scene");
    for (size_t i = 0; i < patternPresets().size(); ++i)
        menu.addItem ((int) i + 1, juce::String::fromUTF8 (patternPresets()[i].name) + "  (" + juce::String (patternPresets()[i].bpm) + " BPM)");
    menu.addSectionHeader ("Ratios, keep sounds and notes");
    for (size_t i = 0; i < ratioPresets().size(); ++i)
        menu.addItem ((int) i + 101, ratioPresets()[i].name);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presets), [safe = juce::Component::SafePointer (this)] (int id)
    {
        if (safe == nullptr || id == 0)
            return;
        safe->kringloop.edit ({}, [&] (Document& doc)
        {
            auto& target = doc.scenes[(size_t) safe->scene];
            if (id > 100)
                applyRatio (target, ratioPresets()[(size_t) id - 101]);
            else
                target = makeScene (patternPresets()[(size_t) id - 1]);
        });
        safe->refresh();
    });
}

void KringloopEditor::showSceneMenu (int pad)
{
    juce::PopupMenu menu, copy;
    for (int i = 0; i < numScenes; ++i)
        copy.addItem (i + 1, "Scene " + pads[(size_t) i].getButtonText(), i != pad);
    menu.addSubMenu ("Copy scene " + pads[(size_t) pad].getButtonText() + " to", copy);
    menu.addItem (100, "Clear scene " + pads[(size_t) pad].getButtonText());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pads[(size_t) pad]), [safe = juce::Component::SafePointer (this), pad] (int id)
    {
        if (safe == nullptr || id == 0)
            return;
        safe->kringloop.edit ({}, [&] (Document& doc)
        {
            if (id == 100)
                doc.scenes[(size_t) pad] = makeDefaultDocument().scenes[1];
            else
                doc.scenes[(size_t) id - 1] = doc.scenes[(size_t) pad];
        });
        safe->refresh();
    });
}

void KringloopEditor::openFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a Kringloop sequence", juce::File(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        auto active = 0;
        auto read = false;
        safe->kringloop.edit ({}, [&] (Document& doc) { read = fromJson (file.loadFileAsString(), doc, active); });
        if (read)
            safe->kringloop.selectScene (active);
        else
            juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Kringloop",
                                                         file.getFileName() + " is not a Kringloop sequence.", safe.getComponent());
        safe->refresh();
    });
}

void KringloopEditor::saveFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Save this Kringloop sequence",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("kringloop.json"), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        if (! file.replaceWithText (toJson (safe->kringloop.getDocument(), safe->scene, safe->display.bpm)))
            juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Kringloop",
                                                         "Could not write " + file.getFullPathName() + ".", safe.getComponent());
    });
}

void KringloopEditor::songEdited()
{
    auto valid = true;
    kringloop.edit ({}, [&] (Document& doc) { valid = songFromText (songText.getText(), doc); });
    if (! valid)
        songText.setText (songToText (document), juce::dontSendNotification);
}

void KringloopEditor::MidiDrag::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6)
        return;
    dragging = true;
    const auto& doc = editor.document;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("Kringloop scene " + juce::String::charToString ((juce::juce_wchar) ('A' + editor.scene)) + ".mid");
    file.deleteFile();
    if (juce::FileOutputStream stream (file); stream.openedOk())
        toMidiFile (doc.scenes[(size_t) editor.scene], editor.display.bpm, doc.seed).writeTo (stream, 1);
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

//==============================================================================
KringloopEditor::Strip::Strip (KringloopEditor& e, int i) : editor (e), index (i)
{
    const auto toggle = [this] (bool Ring::* member)
    {
        editor.kringloop.edit ({}, [this, member] (Document& doc)
        {
            auto& value = doc.scenes[(size_t) editor.scene].rings[(size_t) index].*member;
            value = ! value;
        });
        editor.refresh();
    };
    mute.onClick = [toggle] { toggle (&Ring::mute); };
    solo.onClick = [toggle] { toggle (&Ring::solo); };
    dice.onClick = [this] { editor.dice (index); };
    mutate.onClick = [this] { editor.mutate (index); };
    mute.setTooltip ("Mute this ring");
    solo.setTooltip ("Play only this ring and other soloed rings");
    dice.setTooltip ("Make a new random pattern for this ring");
    mutate.setTooltip ("Change the pattern of this ring a little");
    for (auto* b : { &mute, &solo, &dice, &mutate })
        addAndMakeVisible (b);
}

void KringloopEditor::Strip::resized()
{
    auto area = getLocalBounds().reduced (8, 12);
    mutate.setBounds (area.removeFromRight (64));
    area.removeFromRight (4);
    dice.setBounds (area.removeFromRight (48));
    area.removeFromRight (4);
    solo.setBounds (area.removeFromRight (28));
    area.removeFromRight (4);
    mute.setBounds (area.removeFromRight (28));
}

void KringloopEditor::Strip::paint (juce::Graphics& g)
{
    const auto& ring = editor.document.scenes[(size_t) editor.scene].rings[(size_t) index];
    const auto chosen = editor.selected == index;
    const auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (chosen ? ringColours[index].withAlpha (0.12f) : juce::Colours::black.withAlpha (0.2f));
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
    g.setColour (ringColours[index].withAlpha (chosen ? 1.0f : 0.5f));
    g.fillRect (area.withWidth (3.0f));

    auto text = getLocalBounds().withTrimmedLeft (14).withTrimmedRight (200).reduced (0, 8);
    g.setColour (ui::text);
    g.setFont (editor.look.displayFont (11.0f, 0.06f));
    g.drawText (juce::String (index + 1) + "  " + juce::String (soundNames[ring.sound]).toUpperCase(), text.removeFromTop (17), juce::Justification::centredLeft);
    g.setColour (ui::orange);
    g.setFont (editor.look.monoFont (10.5f));
    g.drawText ((ring.polyrhythm ? "polyrhythm " : "polymeter ") + juce::String (ring.length) + "  ch " + juce::String (ring.channel) + "  " + noteName (ring.note),
                text, juce::Justification::centredLeft);
}
