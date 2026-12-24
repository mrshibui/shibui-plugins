// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"
#include "WebFiles.h"

namespace
{
    // Settings for all copies of the plug-in, such as the panel colour and the expansion boards.
    juce::File preferencesFile()
    {
        if (const auto other = juce::SystemStats::getEnvironmentVariable ("JV1080_EDITOR_PREFS", {}); other.isNotEmpty())   // for the tests
            return juce::File (other);
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/Shibui/JV-1080 Editor.json");
    }

    juce::var preferences()
    {
        const auto v = juce::JSON::parse (preferencesFile());
        return v.isObject() ? v : juce::var (new juce::DynamicObject());
    }

    juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

    juce::var portsAsVar()
    {
        const auto list = [] (const std::vector<jv::Port>& ports)
        {
            juce::Array<juce::var> result;
            for (const auto& p : ports)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("id", p.id);
                o->setProperty ("name", utf8 (p.name));
                result.add (o);
            }
            return result;
        };
        auto* o = new juce::DynamicObject();
        o->setProperty ("outputs", list (jv::ports::outputs()));
        o->setProperty ("inputs", list (jv::ports::inputs()));
        return o;
    }

    juce::var settingsAsVar (const jv::Settings& s)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("unit", s.unit);
        o->setProperty ("outId", s.output.id);
        o->setProperty ("outName", utf8 (s.output.name));
        o->setProperty ("inId", s.input.id);
        o->setProperty ("inName", utf8 (s.input.name));
        o->setProperty ("live", s.live);
        o->setProperty ("sendOnOpen", s.sendOnOpen);
        o->setProperty ("chosen", s.chosen);
        o->setProperty ("performance", s.performance);
        o->setProperty ("part", s.part);
        return o;
    }

    jv::Bytes fromHex (const juce::var& text)
    {
        juce::MemoryBlock data;
        data.loadFromHexString (text.toString());
        const auto* bytes = static_cast<const std::uint8_t*> (data.getData());
        return { bytes, bytes + data.getSize() };
    }

    std::optional<juce::WebBrowserComponent::Resource> webFile (const juce::String& path)
    {
        const auto name = path == "/" ? juce::String ("index.html") : path.fromLastOccurrenceOf ("/", false, false);
        for (int i = 0; i < WebFiles::namedResourceListSize; ++i)
        {
            if (name != WebFiles::originalFilenames[i])
                continue;
            int size = 0;
            const auto* data = WebFiles::getNamedResource (WebFiles::namedResourceList[i], size);
            std::vector<std::byte> bytes (reinterpret_cast<const std::byte*> (data), reinterpret_cast<const std::byte*> (data) + size);
            if (name.endsWith (".html"))
            {
                const auto html = juce::String::fromUTF8 (data, size).replace ("@VERSION@", JucePlugin_VersionString);
                const auto* begin = reinterpret_cast<const std::byte*> (html.toRawUTF8());
                bytes.assign (begin, begin + html.getNumBytesAsUTF8());
            }
            const auto type = name.endsWith (".html") ? "text/html; charset=utf-8" : name.endsWith (".js") ? "text/javascript; charset=utf-8"
                            : name.endsWith (".css") ? "text/css; charset=utf-8" : "font/woff2";
            return juce::WebBrowserComponent::Resource { std::move (bytes), type };
        }
        return {};
    }
}

// Only shows the pages that are built in.
struct Jv1080Editor::Page final : juce::WebBrowserComponent
{
    using WebBrowserComponent::WebBrowserComponent;
    bool pageAboutToLoad (const juce::String& url) override { return url.startsWith (getResourceProviderRoot()) || url == "about:blank"; }
};

Jv1080Editor::Jv1080Editor (Jv1080Processor& p) : AudioProcessorEditor (p), plugin (p)
{
    setOpaque (true);
    page = std::make_unique<Page> (makeOptions());
    addAndMakeVisible (*page);
    const auto size = plugin.windowSize;   // first: setting the limits resizes the window, and resized() stores that
    setResizable (true, true);
    setResizeLimits (700, 420, 4000, 3000);
    setSize (size.x, size.y);
    page->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
    startTimerHz (30);
}

Jv1080Editor::~Jv1080Editor()
{
    stopTimer();
    releaseKeys();
    plugin.endGestures();
}

void Jv1080Editor::resized()
{
    page->setBounds (getLocalBounds());
    plugin.windowSize = { getWidth(), getHeight() };
}

juce::var Jv1080Editor::makeStart()
{
    shown = plugin.getImage();
    loadsSeen = plugin.loads;
    const auto ports = portsAsVar();
    portsShown = juce::JSON::toString (ports);

    auto* o = new juce::DynamicObject();
    o->setProperty ("image", juce::String::toHexString (shown.data(), (int) shown.size(), 0));
    o->setProperty ("isNew", shown == jv::initialImage());
    o->setProperty ("settings", settingsAsVar (plugin.engine.getSettings()));
    o->setProperty ("ports", ports);
    o->setProperty ("prefs", preferences());
    o->setProperty ("session", plugin.session);
    return o;
}

juce::WebBrowserComponent::Options Jv1080Editor::makeOptions()
{
    return juce::WebBrowserComponent::Options()
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withInitialisationData ("start", makeStart())
        .withResourceProvider ([] (const auto& path) { return webFile (path); })
        .withEventListener ("page", [this] (const juce::var& message) { fromPage (message); });
}

void Jv1080Editor::toPage (const juce::String& type, juce::DynamicObject* object)
{
    const juce::var message (object);
    object->setProperty ("type", type);
    page->emitEventIfBrowserIsVisible ("plugin", message);
}

void Jv1080Editor::reply (const juce::var& id, const juce::var& result, const juce::String& error)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("result", result);
    if (error.isNotEmpty())
        o->setProperty ("error", error);
    toPage ("reply", o);
}

void Jv1080Editor::fromPage (const juce::var& m)
{
    const auto command = m["cmd"].toString();
    const auto id = m["id"];
    const auto done = [safe = SafePointer (this), id] (const juce::var& result, const std::string& error)
    {
        juce::MessageManager::callAsync ([safe, id, result, text = utf8 (error)]
        {
            if (safe != nullptr)
                safe->reply (id, result, text);
        });
    };

    if (command == "ready")
        pageReady = true;
    else if (command == "edit")
    {
        std::vector<Jv1080Processor::Change> changes;
        if (const auto* list = m["d"].getArray())
            for (int i = 0; i + 1 < list->size(); i += 2)
            {
                const auto offset = (int) list->getReference (i);
                const auto value = (std::uint8_t) ((int) list->getReference (i + 1) & 0x7f);
                if (! juce::isPositiveAndBelow (offset, jv::imageSize))
                    continue;
                changes.push_back ({ offset, value });
                shown[(std::size_t) offset] = value;
            }
        lastReport = m["report"];
        plugin.edit (changes, m["gesture"], ! (bool) m["send"]);
    }
    else if (command == "commit")
        plugin.endGestures();
    else if (command == "settings")
        plugin.changeSettings ([&m] (jv::Settings& s)
        {
            if (m.hasProperty ("unit"))        s.unit = m["unit"];
            if (m.hasProperty ("outName"))     s.output = { (int) m["outId"], m["outName"].toString().toStdString() };
            if (m.hasProperty ("inName"))      s.input = { (int) m["inId"], m["inName"].toString().toStdString() };
            if (m.hasProperty ("live"))        s.live = m["live"];
            if (m.hasProperty ("sendOnOpen"))  s.sendOnOpen = m["sendOnOpen"];
            if (m.hasProperty ("chosen"))      s.chosen = m["chosen"];
            if (m.hasProperty ("performance")) s.performance = m["performance"];
            if (m.hasProperty ("part"))        s.part = m["part"];
        });
    else if (command == "sendAll")
        plugin.engine.sendAll (m["performance"], m["switchMode"], [done] (std::string text, std::string error) { done (utf8 (text), error); });
    else if (command == "read")
    {
        std::vector<jv::SyncEngine::BlockRequest> blocks;
        if (const auto* list = m["blocks"].getArray())
            for (const auto& b : *list)
                blocks.push_back ({ (std::uint32_t) (int) b["address"], (std::uint32_t) juce::jlimit (1, 256, (int) b["size"]) });
        plugin.engine.read (std::move (blocks), [done] (std::vector<jv::Bytes> data, std::string error)
        {
            juce::Array<juce::var> result;
            for (const auto& d : data)
                result.add (juce::String::toHexString (d.data(), (int) d.size(), 0));
            done (result, error);
        });
    }
    else if (command == "write")
    {
        std::vector<jv::Bytes> messages;
        if (const auto* list = m["messages"].getArray())
            for (const auto& text : *list)
                messages.push_back (fromHex (text));
        plugin.engine.write (std::move (messages), [done] (std::string text, std::string error) { done (utf8 (text), error); });
    }
    else if (command == "play")
    {
        jv::Bytes bytes;
        if (const auto* list = m["bytes"].getArray())
            for (const auto& b : *list)
                bytes.push_back ((std::uint8_t) (int) b);
        if (bytes.size() != 3)
            return;
        if ((bytes[0] & 0xf0) == 0x90) keysDown.insert ({ bytes[0] & 15, bytes[1] });
        if ((bytes[0] & 0xf0) == 0x80) keysDown.erase ({ bytes[0] & 15, bytes[1] });
        plugin.engine.play (bytes);
    }
    else if (command == "prefs")
    {
        auto all = preferences();
        all.getDynamicObject()->setProperty (juce::Identifier (m["key"].toString()), m["value"]);
        const auto file = preferencesFile();
        file.getParentDirectory().createDirectory();
        file.replaceWithText (juce::JSON::toString (all));
    }
    else if (command == "session")
        plugin.session = m["session"].toString();
    else if (command == "save")
        save (m);
    else if (command == "url")
    {
        if (const juce::URL url (m["url"].toString()); url.getScheme() == "https" && url.getDomain().endsWith ("shibui.nl"))
            url.launchInDefaultBrowser();
    }
}

void Jv1080Editor::save (const juce::var& m)
{
    const auto name = juce::File::createLegalFileName (m["name"].toString());
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Save", folder.getChildFile (name), "*" + name.fromLastOccurrenceOf (".", true, false));
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, id = m["id"], data = fromHex (m["data"])] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (file == juce::File())
            reply (id, juce::String(), {});
        else if (file.replaceWithData (data.data(), data.size()))
            reply (id, file.getFileName(), {});
        else
            reply (id, {}, "Could not write " + file.getFullPathName());
    });
}

void Jv1080Editor::releaseKeys()
{
    for (const auto& [channel, note] : std::exchange (keysDown, {}))
        plugin.engine.play ({ (std::uint8_t) (0x80 | channel), (std::uint8_t) note, 64 });
}

void Jv1080Editor::timerCallback()
{
    if (! pageReady)
        return;
    if (loadsSeen != plugin.loads)
    {
        loadsSeen = plugin.loads;
        auto* o = new juce::DynamicObject();
        o->setProperty ("settings", settingsAsVar (plugin.engine.getSettings()));
        toPage ("settings", o);
    }

    const auto image = plugin.getImage();
    juce::Array<juce::var> changes;
    for (int i = 0; i < jv::imageSize; ++i)
        if (const auto k = (std::size_t) i; image[k] != shown[k])
        {
            changes.add (i, (int) image[k]);
            shown[k] = image[k];
        }
    if (! changes.isEmpty())
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("d", changes);
        o->setProperty ("ack", lastReport);
        toPage ("image", o);
    }

    if (const auto status = plugin.engine.getStatus(); ! (status == statusShown))
    {
        static constexpr const char* levels[] { "idle", "busy", "good", "warning", "error" };
        statusShown = status;
        auto* o = new juce::DynamicObject();
        o->setProperty ("text", utf8 (status.text));
        o->setProperty ("level", levels[(int) status.level]);
        o->setProperty ("percent", status.percent);
        toPage ("status", o);
    }

    if (++ticks % 30 == 0)
    {
        const auto ports = portsAsVar();
        if (const auto text = juce::JSON::toString (ports); text != portsShown)
        {
            portsShown = text;
            toPage ("ports", ports.getDynamicObject());
        }
    }
}
