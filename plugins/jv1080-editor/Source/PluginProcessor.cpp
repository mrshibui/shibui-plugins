// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using jv::schema::Spec;

JvParameter::JvParameter (const Spec& s, int start, int tone, int initialValue, std::function<void()> moved)
    : AudioProcessorParameterWithID (juce::ParameterID { (tone > 0 ? "t" + juce::String (tone) + "_" : juce::String ("c_")) + s.id, 1 },
                                     (tone > 0 ? "T" + juce::String (tone) + " " : juce::String()) + s.name),
      spec (s), blockStart (start), initial (initialValue), value (initialValue), onMoved (std::move (moved))
{
}

void JvParameter::setValue (float newValue)
{
    const auto v = fromNormal (newValue);
    if (value.exchange (v) != v)
        onMoved();
}

juce::String JvParameter::getText (float normal, int maximumLength) const
{
    const auto v = fromNormal (normal);
    juce::String text;
    if (efxType != nullptr)
    {
        const auto& p = jv::schema::efxParams[efxType->load()][spec.efxIndex];
        text = p.text != nullptr ? juce::String::fromUTF8 (p.text[std::min (v, p.max)]) : juce::String ("-");
    }
    else
        text = juce::String::fromUTF8 (spec.text[v - spec.min]);
    return maximumLength > 0 ? text.substring (0, maximumLength) : text;
}

float JvParameter::getValueForText (const juce::String& text) const
{
    const auto wanted = text.trim();
    const auto* list = spec.text;
    auto count = getNumSteps();
    if (efxType != nullptr)
    {
        const auto& p = jv::schema::efxParams[efxType->load()][spec.efxIndex];
        if (p.text != nullptr)
        {
            list = p.text;
            count = p.max + 1;
        }
    }
    for (int i = 0; i < count; ++i)
        if (juce::String::fromUTF8 (list[i]).equalsIgnoreCase (wanted))
            return toNormal (spec.min + i);
    for (int i = 0; i < count; ++i)   // "12" for "+12 dB"
        if (const auto t = juce::String::fromUTF8 (list[i]); t.containsAnyOf ("0123456789") && juce::approximatelyEqual (t.getFloatValue(), wanted.getFloatValue())
                                                             && wanted.containsAnyOf ("0123456789"))
            return toNormal (spec.min + i);
    return getValue();
}

//==============================================================================
juce::AudioProcessor::BusesProperties Jv1080Processor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

Jv1080Processor::Jv1080Processor()
    : AudioProcessor (makeBuses()), engine ([this] { return getImage(); })
{
    addParameters();
    if (juce::MessageManager::existsAndIsCurrentThread())
        jv::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { jv::ports::initialise(); });
}

Jv1080Processor::~Jv1080Processor()
{
    engine.shutdown();
    cancelPendingUpdate();
}

bool Jv1080Processor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void Jv1080Processor::addParameters()
{
    const std::scoped_lock lock (bytesMutex);   // the engine's thread is already there
    const auto newPatch = jv::initialImage();
    const std::atomic<int>* efxType = nullptr;
    for (int b = 0; b < jv::firstPerfBlock; ++b)
    {
        const auto block = jv::blockAt (b);
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> (b == 0 ? juce::String ("common") : "tone" + juce::String (b),
                                                                           b == 0 ? juce::String ("Common") : "Tone " + juce::String (b), " | ");
        for (const auto& spec : block.specs)
        {
            auto p = std::make_unique<JvParameter> (spec, block.start, b, jv::get (newPatch.data() + block.start, spec), [this] { engine.wake(); });
            if (b == 0 && spec.offset == jv::efxTypeInPatch)
                efxType = &p->value;
            if (spec.efxIndex >= 0)
                p->efxType = efxType;
            for (int i = 0; i < spec.size; ++i)
                parameterAt[(std::size_t) (block.start + spec.offset + i)] = p.get();
            parameters.push_back (p.get());
            group->addChild (std::move (p));
        }
        addParameterGroup (std::move (group));
    }
}

jv::Image Jv1080Processor::getImage() const
{
    const std::scoped_lock lock (bytesMutex);
    auto image = otherBytes;
    for (const auto* p : parameters)
        jv::set (image.data() + p->blockStart, p->spec, p->getInt());
    jv::makeValid (image);
    return image;
}

void Jv1080Processor::setImage (const jv::Image& image)
{
    const std::scoped_lock lock (bytesMutex);
    otherBytes = image;
    for (auto* p : parameters)
        p->setSilently (jv::get (image.data() + p->blockStart, p->spec));
}

void Jv1080Processor::edit (const std::vector<Change>& changes, bool gesture, bool onSynth)
{
    std::set<JvParameter*> moved;
    bool patch = false, performance = false, others = false;
    for (const auto& c : changes)
    {
        jassert (juce::isPositiveAndBelow (c.offset, jv::imageSize));
        auto* p = c.offset < jv::patchSize ? parameterAt[(std::size_t) c.offset] : nullptr;
        if (p != nullptr) moved.insert (p);
        else              others = true;
        (c.offset < jv::patchSize ? patch : performance) = true;
    }
    if (gesture)
        for (auto* p : moved)
            if (gestures.insert (p).second)
                p->beginChangeGesture();

    engine.change ([&]
    {
        auto image = getImage();
        for (const auto& c : changes)
            image[(std::size_t) c.offset] = c.value;
        jv::makeValid (image);
        setImage (image);
    }, onSynth && patch, onSynth && performance);

    for (auto* p : moved)
        p->tellHost();
    if (others || ! gesture)
        triggerAsyncUpdate();
}

void Jv1080Processor::endGestures()
{
    for (auto* p : std::exchange (gestures, {}))
        p->endChangeGesture();
}

void Jv1080Processor::changeSettings (const std::function<void (jv::Settings&)>& change)
{
    engine.changeSettings (change);
    triggerAsyncUpdate();
}

void Jv1080Processor::handleAsyncUpdate()   // something that is not a parameter: the project has to be saved again
{
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
void Jv1080Processor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto s = engine.getSettings();
    const auto image = getImage();
    const auto text = [] (const std::string& t) { return juce::String::fromUTF8 (t.c_str()); };
    juce::ValueTree state ("Jv1080Editor", { { "version", 1 }, { "unit", s.unit },
        { "outputId", s.output.id }, { "output", text (s.output.name) }, { "inputId", s.input.id }, { "input", text (s.input.name) },
        { "live", s.live }, { "sendOnOpen", s.sendOnOpen }, { "chosen", s.chosen }, { "performance", s.performance }, { "part", s.part },
        { "width", windowSize.x }, { "height", windowSize.y },
        { "patchData", juce::String::toHexString (image.data(), jv::patchSize, 0) },
        { "performanceData", juce::String::toHexString (image.data() + jv::patchSize, jv::perfSize, 0) } });
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void Jv1080Processor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    const auto state = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
    if (! state.hasType ("Jv1080Editor"))
        return;

    jv::Settings s;
    s.unit = juce::jlimit (17, 32, (int) state.getProperty ("unit", 17));
    s.output = { (int) state["outputId"], state["output"].toString().toStdString() };
    s.input = { (int) state["inputId"], state["input"].toString().toStdString() };
    s.live = state.getProperty ("live", true);
    s.sendOnOpen = state.getProperty ("sendOnOpen", true);
    s.chosen = state["chosen"];
    s.performance = state["performance"];
    s.part = state.getProperty ("part", -1);
    if (s.part < -1 || s.part > 15 || s.part == 9)
        s.part = -1;
    windowSize = { juce::jlimit (700, 4000, (int) state.getProperty ("width", 1200)), juce::jlimit (420, 3000, (int) state.getProperty ("height", 800)) };

    auto image = jv::initialImage();
    const auto load = [&] (const char* name, int start, int expected)
    {
        juce::MemoryBlock bytes;
        bytes.loadFromHexString (state[name].toString());
        if ((int) bytes.getSize() == expected)
            std::copy (bytes.begin(), bytes.end(), reinterpret_cast<char*> (image.data()) + start);
    };
    load ("patchData", 0, jv::patchSize);
    load ("performanceData", jv::patchSize, jv::perfSize);
    jv::makeValid (image);
    engine.load (s, [&] { setImage (image); });
    ++loads;
}

juce::AudioProcessorEditor* Jv1080Processor::createEditor() { return new Jv1080Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Jv1080Processor(); }
