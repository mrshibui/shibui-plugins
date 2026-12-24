// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

Pro800Parameter::Pro800Parameter (p8::Engine& e, int i)
    : AudioProcessorParameterWithID (juce::ParameterID { p8::controls[i].id, 1 }, p8::controls[i].name),
      index (i), control (p8::controls[i]), told (control.initial), engine (e)
{
}

juce::String Pro800Parameter::textFor (const p8::Control& c, int value)
{
    if (! c.isKnob())
        return c.texts[(std::size_t) juce::jlimit (0, c.max(), value)];
    if (c.kind == p8::Kind::centred)
        return (value > 64 ? "+" : "") + juce::String (value - 64);
    return juce::String (value);
}

juce::String Pro800Parameter::getText (float v, int maximumLength) const
{
    const auto text = textFor (control, fromNormal (v));
    return maximumLength > 0 ? text.substring (0, maximumLength) : text;
}

float Pro800Parameter::getValueForText (const juce::String& text) const
{
    const auto wanted = text.trim();
    for (int i = 0; i <= control.max(); ++i)
        if (textFor (control, i).equalsIgnoreCase (wanted))
            return toNormal (i);
    if (control.isKnob() && wanted.containsAnyOf ("0123456789"))
        return toNormal (juce::jlimit (0, control.max(), juce::roundToInt (wanted.getFloatValue()) + (control.kind == p8::Kind::centred ? 64 : 0)));
    return getValue();
}

//==============================================================================
juce::AudioProcessor::BusesProperties Pro800Processor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

// The names of the presets on the synth, for all copies of the plug-in.
std::string Pro800Processor::namesFile()
{
    if (const auto other = juce::SystemStats::getEnvironmentVariable ("PRO800_EDITOR_NAMES", {}); other.isNotEmpty())   // for the tests
        return other.toStdString();
    const auto file = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/Shibui/Pro-800 Editor names.txt");
    file.getParentDirectory().createDirectory();
    return file.getFullPathName().toStdString();
}

Pro800Processor::Pro800Processor (p8::Engine::Connect connect)
    : AudioProcessor (makeBuses()), engine ([this] { triggerAsyncUpdate(); }, namesFile(), std::move (connect))
{
    static constexpr const char* groupNames[] { "Osc A", "Osc B", "Mixer", "Filter", "Filter Envelope", "Amp Envelope", "Poly-Mod", "LFO", "Vibrato",
                                                "Unison", "Mod Wheel", "Glide", "Velocity", "Aftertouch", "Pitch Bend" };
    static_assert (std::size (groupNames) == p8::numGroups);
    for (int g = 0, i = 0; g < p8::numGroups; ++g)
    {
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("group" + juce::String (g), groupNames[g], " | ");
        for (; i < p8::numControls && p8::controls[i].group == g; ++i)
        {
            auto p = std::make_unique<Pro800Parameter> (engine, i);
            parameters.push_back (p.get());
            group->addChild (std::move (p));
        }
        addParameterGroup (std::move (group));
    }
    jassert ((int) parameters.size() == p8::numControls);

    if (juce::MessageManager::existsAndIsCurrentThread())
        recall::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { recall::ports::initialise(); });
}

Pro800Processor::~Pro800Processor()
{
    engine.shutdown();
    cancelPendingUpdate();
}

bool Pro800Processor::isBusesLayoutSupported (const BusesLayout& layout) const
{
   #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layout);
    return true;
   #else
    const auto out = layout.getMainOutputChannelSet();
    return out == layout.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
   #endif
}

// The synth, a file or undo changed the sound.
void Pro800Processor::handleAsyncUpdate()
{
    std::vector<Pro800Parameter*> changed;
    for (auto* p : parameters)
        if (const auto v = engine.getValue (p->index); p->told.exchange (v) != v)
            changed.push_back (p);

    // Turning a knob on the synth looks like a hand on that control, so a host can record it. Another preset does not.
    const auto isHand = ! loaded.exchange (false) && changed.size() <= 2;
    for (auto* p : changed)
    {
        if (isHand) p->beginChangeGesture();
        p->sendValueChangedMessageToListeners (p->getValue());
        if (isHand) p->endChangeGesture();
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
void Pro800Processor::rememberForUndo()
{
    const auto now = engine.getSound();
    if (! undoSteps.empty() && undoSteps.back() == now)
        return;
    undoSteps.push_back (now);
    if (undoSteps.size() > 200)
        undoSteps.erase (undoSteps.begin());
    redoSteps.clear();
}

void Pro800Processor::step (std::vector<p8::Sound>& from, std::vector<p8::Sound>& to)
{
    const auto now = engine.getSound();
    while (! from.empty() && from.back() == now)   // a control was touched but not moved
        from.pop_back();
    if (from.empty())
        return;
    to.push_back (now);
    const auto sound = std::move (from.back());
    from.pop_back();
    engine.setSound (sound);
}

//==============================================================================
void Pro800Processor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto s = engine.getSettings();
    const auto sound = engine.getSound();
    const auto text = [] (const std::string& t) { return juce::String::fromUTF8 (t.c_str()); };
    juce::ValueTree state ("Pro800Editor", { { "version", 1 },
        { "outputId", s.output.id }, { "output", text (s.output.name) }, { "inputId", s.input.id }, { "input", text (s.input.name) },
        { "channel", s.channel }, { "live", s.live }, { "sendOnOpen", s.sendOnOpen }, { "follow", s.follow },
        { "name", text (sound.name) }, { "preset", sound.number },
        { "presetData", juce::String::toHexString (sound.base.data(), (int) sound.base.size(), 0) } });
    juce::ValueTree values ("Values");
    for (int i = 0; i < p8::numControls; ++i)
        values.setProperty (p8::controls[i].id, sound.values[(std::size_t) i], nullptr);
    state.appendChild (values, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void Pro800Processor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    const auto state = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
    if (! state.hasType ("Pro800Editor"))
        return;

    p8::Settings s;
    s.output = { (int) state["outputId"], state["output"].toString().toStdString() };
    s.input = { (int) state["inputId"], state["input"].toString().toStdString() };
    s.channel = juce::jlimit (1, 16, (int) state.getProperty ("channel", 1));
    s.live = state.getProperty ("live", true);
    s.sendOnOpen = state.getProperty ("sendOnOpen", true);
    s.follow = state.getProperty ("follow", true);

    p8::Sound sound;
    juce::MemoryBlock bytes;
    bytes.loadFromHexString (state["presetData"].toString());
    const auto* first = static_cast<const std::uint8_t*> (bytes.getData());
    sound.base.assign (first, first + bytes.getSize());
    sound.number = state.getProperty ("preset", -1);
    if (! p8::pro800::isPresetData (sound.base))
        sound.base.clear();
    if (sound.base.empty() || ! juce::isPositiveAndBelow (sound.number, (int) p8::pro800::presets))
        sound.number = -1;
    sound.name = state["name"].toString().toStdString();
    if (! sound.base.empty())
        sound.values = p8::valuesOf (sound.base);
    const auto values = state.getChildWithName ("Values");
    for (int i = 0; i < p8::numControls; ++i)
        if (const auto* v = values.getPropertyPointer (p8::controls[i].id))
            sound.values[(std::size_t) i] = *v;
    // A VST3 host reads the values itself after this. Telling it again looks like a hand on the controls, and Live then
    // switches the automation of the project off.
    if (wrapperType != wrapperType_AudioUnit)
        for (auto* p : parameters)
            p->told = sound.values[(std::size_t) p->index];
    loaded = true;
    engine.load (s, sound);
}

juce::AudioProcessorEditor* Pro800Processor::createEditor() { return new Pro800Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Pro800Processor(); }
