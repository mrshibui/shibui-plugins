// SPDX-License-Identifier: GPL-3.0-only
// Usage: jv1080_editor_window_test [folder for pictures]
//
// Uses the controls of the real window with a script, and checks the sound in the plug-in and in a simulated JV-1080.
#include <memory>
#include <objc/message.h>
#include "PluginEditor.h"
#include "SimulatedJv.h"

#import <WebKit/WebKit.h>

static const char* const portName = "JV-1080 Editor Window Test";

static bool waitFor (double seconds, const std::function<bool()>& done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.02, false);
        if (done())
            return true;
    }
    return false;
}
static void pause (double seconds) { waitFor (seconds, [] { return false; }); }

struct Listener final : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++values; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++begins; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { ++ends; }
    int values = 0, begins = 0, ends = 0;
};

struct Window
{
    explicit Window (Jv1080Processor& p) : editor (static_cast<Jv1080Editor*> (p.createEditor()))
    {
        editor->setTopLeftPosition (-6000, 100);
        editor->addToDesktop (0);
        editor->setVisible (true);
        view = find ((NSView*) editor->getPeer()->getNativeHandle());
        // WebKit does not draw a page that nobody can see, and this window is outside the screen. Private, so for tests only.
        const auto detection = NSSelectorFromString (@"_setWindowOcclusionDetectionEnabled:");
        if ([view respondsToSelector: detection])
            ((void (*) (id, SEL, BOOL)) objc_msgSend) (view, detection, NO);
    }

    static WKWebView* find (NSView* v)
    {
        if ([v isKindOfClass: [WKWebView class]])
            return (WKWebView*) v;
        for (NSView* child in v.subviews)
            if (auto* found = find (child))
                return found;
        return nil;
    }

    // The value of a JavaScript expression, as text
    juce::String js (const juce::String& script)
    {
        const auto done = std::make_shared<bool> (false);   // shared: the answer may come after the wait ended
        const auto result = std::make_shared<juce::String>();
        [view evaluateJavaScript: [NSString stringWithUTF8String: ("String(" + script + ")").toRawUTF8()]
               completionHandler: ^(id value, NSError* e)
        {
            *result = e != nil ? "error: " + juce::String::fromUTF8 ([[e.userInfo description] UTF8String]) : juce::String::fromUTF8 ([[value description] UTF8String]);
            *done = true;
        }];
        waitFor (5.0, [&] { return *done; });
        if (result->startsWith ("error"))
            std::cout << *result << std::endl;
        return *result;
    }

    bool isReady() { return waitFor (15.0, [&] { return js ("!!window.__jvEditorTest") == "true"; }); }

    void picture (const juce::File& file)
    {
        const juce::String path = file.getFullPathName();   // the block keeps its own copy, in case it runs after the wait
        const auto done = std::make_shared<bool> (false);   // shared: the answer may come after the wait ended
        [view takeSnapshotWithConfiguration: nil completionHandler: ^(NSImage* image, NSError*)
        {
            if (image != nil)
            {
                NSBitmapImageRep* bitmap = [NSBitmapImageRep imageRepWithData: image.TIFFRepresentation];
                [[bitmap representationUsingType: NSBitmapImageFileTypePNG properties: @{}] writeToFile: [NSString stringWithUTF8String: path.toRawUTF8()] atomically: NO];
            }
            *done = true;
        }];
        waitFor (20.0, [&] { return *done; });
    }

    std::unique_ptr<Jv1080Editor> editor;
    WKWebView* view = nil;
};

int main (int argc, char* argv[])
{
    const auto preferences = juce::File::createTempFile ("json");
    setenv ("JV1080_EDITOR_PREFS", preferences.getFullPathName().toRawUTF8(), 1);
    juce::ScopedJuceInitialiser_GUI gui;
    [NSApp setActivationPolicy: NSApplicationActivationPolicyAccessory];
    int failures = 0;

    SimulatedJv synth (portName);
    if (! synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return 0;
    }
    Jv1080Processor processor;
    Listener listener;
    processor.addListener (&listener);
    auto window = std::make_unique<Window> (processor);
    if (! window->isReady())
        return check (false, "the page loads");
    failures += check (window->editor->getWidth() == 1200 && window->editor->getHeight() == 800, "the window opens at its own size");
    const auto js = [&] (const juce::String& s) { return window->js (s); };
    const auto click = [&] (const juce::String& selector) { js ("document.querySelector('" + selector + "').click()"); };
    const auto pageImage = [&]
    {
        return js ("(() => { const t = window.__jvEditorTest, p = t.patch(), f = t.perf(); return JVCore.hex([].concat(p.common, ...p.tones, f.common, ...f.parts)).replace(/ /g, '').toLowerCase(); })()");
    };
    const auto hex = [] (const jv::Image& i) { return juce::String::toHexString (i.data(), (int) i.size(), 0); };
    const auto choose = [&] (const juce::String& id) { js ("(() => { const s = document.getElementById('" + id + "'); s.value = [...s.options].find(o => o.text === '" + portName + "').value; s.dispatchEvent(new Event('change')); return s.value; })()"); };

    // Ports
    failures += check (pageImage() == hex (processor.getImage()), "page shows the plug-in's sound");
    failures += check (synth.count() == 0, "opening the window sends nothing");
    choose ("midiOut");
    choose ("midiIn");
    failures += check (waitFor (2.0, [&] { return processor.engine.getSettings().input.name == portName; }) && js ("document.getElementById('midiText').textContent") == "Connected", "ports chosen");
    failures += check (synth.count() == 0, "choosing a port sends nothing");
    failures += check (js ("(() => { const s = document.getElementById('midiText'), o = document.getElementById('midiOut'), c = document.createElement('canvas').getContext('2d'), k = getComputedStyle(o); c.font = k.font; "
                           "return s.clientWidth >= s.scrollWidth && s.clientWidth > 40 && c.measureText('Express  128 Port 2').width <= o.clientWidth - parseFloat(k.paddingLeft) - parseFloat(k.paddingRight); })()") == "true",
                       "the status and a long port name can be read");

    // Get
    click ("#getBtn");
    failures += check (waitFor (5.0, [&] { return samePatch (processor.getImage(), synth.image()); }), "Get reads the patch");
    failures += check (synth.count() == 0, "Get sends nothing");
    failures += check (listener.values > 50 && listener.begins == 0, "the host hears the new values, without recording them");

    // Moving a control
    click ("#tab-filter");
    const auto slider = [&] (const juce::String& label, int value, bool release)
    {
        js ("(() => { const i = document.querySelector('input[aria-label=\"" + label + "\"]'); i.dispatchEvent(new Event('pointerdown')); i.value = " + juce::String (value)
            + "; i.dispatchEvent(new Event('input')); " + (release ? "i.dispatchEvent(new Event('change'));" : "") + " return i.value; })()");
    };
    constexpr int cutoff = jv::commonSize + 0x51;
    const auto before = synth.image()[cutoff];
    const auto messages = synth.count();
    slider ("Cutoff tone 1", 33, false);
    slider ("Cutoff tone 1", 44, false);
    failures += check (waitFor (1.0, [&] { return synth.image()[cutoff] == 44; }) && synth.count() <= messages + 2, "a slider reaches the synth");
    failures += check (listener.begins == 1 && listener.ends == 0, "the host knows that someone holds the control");
    slider ("Cutoff tone 1", 45, true);
    failures += check (waitFor (1.0, [&] { return listener.ends == 1; }) && listener.begins == 1, "and that it was let go");
    click ("#undoBtn");
    failures += check (waitFor (1.0, [&] { return synth.image()[cutoff] == before; }), "Undo reaches the synth");

    // Automation moves the control on screen
    for (auto* p : processor.getParameters())
        if (p->getName (64) == "T1 Cutoff")
            p->setValue (101.0f / 127.0f);
    failures += check (waitFor (2.0, [&] { return js ("document.querySelector('input[aria-label=\"Cutoff tone 1\"]').value") == "101"; }), "automation moves the slider");
    failures += check (waitFor (1.0, [&] { return synth.image()[cutoff] == 101; }) && pageImage() == hex (processor.getImage()), "page and plug-in agree");

    // Every EFX type gives the same bytes in the page, the plug-in and the synth
    click ("#tab-effects");
    bool allSame = true;
    for (int type = 0; type < 40; ++type)
    {
        js ("(() => { const s = document.querySelector('select[title=\"EFX type\"]'); s.value = '" + juce::String (type) + "'; s.dispatchEvent(new Event('change')); })()");
        allSame = waitFor (2.0, [&] { return processor.getImage()[jv::efxTypeInPatch] == type && samePatch (synth.image(), processor.getImage()); })
               && pageImage() == hex (processor.getImage()) && allSame;
    }
    failures += check (allSame, "all 40 EFX types");

    // Name, Live
    js ("(() => { const n = document.getElementById('nameInput'); n.value = 'Shibui Pad'; n.dispatchEvent(new Event('input')); n.dispatchEvent(new Event('change')); })()");
    failures += check (waitFor (1.0, [&] { const auto i = synth.image(); return std::string (i.begin(), i.begin() + 12) == "Shibui Pad  "; }), "name");

    // Send
    synth.put (-1, 0, jv::firstPerfBlock, jv::initialImage());
    click ("#sendBtn");
    failures += check (waitFor (4.0, [&] { return samePatch (synth.image(), processor.getImage()); }), "Send sends the whole patch");
    failures += check (waitFor (2.0, [&] { return js ("document.getElementById('toast').textContent") == "Sent and checked."; }), "and says so");

    const auto folder = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) : juce::File();
    const auto picture = [&] (const char* name) { if (folder != juce::File()) { js ("document.getElementById('toast').hidden = true"); pause (0.5); window->picture (folder.getChildFile (name)); } };
    click ("#tab-filter");
    picture ("filter.png");

    // Performance and the patch of a part
    click ("#modePerf");
    click ("#getBtn");
    failures += check (waitFor (5.0, [&] { return samePerformance (processor.getImage(), synth.image()); }), "Get reads the performance");
    std::cout << "        page " << js ("document.visibilityState") << ", status: " << processor.engine.getStatus().text << std::endl;
    picture ("parts.png");
    js ("[...document.querySelectorAll('table.parts button')][4].click()");
    failures += check (waitFor (5.0, [&] { return processor.engine.getSettings().part == 4 && samePatch (processor.getImage(), synth.image (4)); }), "Edit patch reads part 5");
    waitFor (1.0, [&] { return js ("document.getElementById('modePatch').getAttribute('aria-pressed')") == "true"; });
    click ("#tab-filter");
    const auto other = synth.image (-1)[cutoff];
    const auto wanted = synth.image (4)[cutoff] == 64 ? 65 : 64;
    slider ("Cutoff tone 1", wanted, true);
    failures += check (waitFor (1.0, [&] { return synth.image (4)[cutoff] == wanted; }) && synth.image (-1)[cutoff] == other, "changes go to part 5");

    // A bank in the file list, then the window closes and opens
    js ("(() => { const p = JVCore.initPatch(); JVCore.setName(p.common, 'From file'); const m = JVCore.encodePatch(p, JVCore.ADDR.userPatch(6), 16); const d = new DataTransfer(); "
        "d.items.add(new File([JVCore.concatMessages(m)], 'bank.syx')); const f = document.getElementById('fileInput'); f.files = d.files; f.dispatchEvent(new Event('change')); })()");
    failures += check (waitFor (2.0, [&] { const auto i = synth.image (4); return std::string (i.begin(), i.begin() + 9) == "From file"; }), "a file opens and is sent to part 5");
    pause (0.8);
    const auto shown = processor.getImage();
    window->editor->setSize (1300, 700);
    window.reset();
    pause (0.3);
    failures += check (listener.begins == listener.ends, "no control stays held");
    const auto count = synth.count();
    window = std::make_unique<Window> (processor);
    failures += check (window->editor->getWidth() == 1300 && window->editor->getHeight() == 700, "and the window has the size it had");
    failures += check (window->isReady() && js ("(window.__jvEditorTest.lib() || []).length") == "1", "the file list is still there");
    failures += check (js ("document.getElementById('lcdWhere').textContent") == "PART 5 PATCH", "and still part 5");
    failures += check (processor.getImage() == shown && pageImage() == hex (shown) && synth.count() == count, "and nothing changed or was sent");
    failures += check (js ("document.getElementById('midiOut').selectedOptions[0].text") == portName, "and the port");

    // Write user is the only thing that touches memory
    failures += check (synth.isClean(), "no damaged messages, USER memory untouched until now");
    click ("#writeBtn");
    js ("(() => { document.getElementById('slotSel').value = '127'; [...document.querySelectorAll('#dlg button')].find(b => b.textContent === 'Write').click(); })()");
    failures += check (waitFor (3.0, [&] { const std::scoped_lock lock (synth.mutex); return synth.memory[jv::address (0x11, 127, 0, 0)] == 'F' && synth.userWrites == 5; }), "Write user writes USER:128");

    window.reset();
    preferences.deleteFile();
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures;
}
