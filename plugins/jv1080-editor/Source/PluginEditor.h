// SPDX-License-Identifier: GPL-3.0-only
// The window shows the web editor of jv1080edit.shibui.nl (folder web/), which is built into the plug-in.
#pragma once

#include "PluginProcessor.h"

class Jv1080Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Jv1080Editor (Jv1080Processor&);
    ~Jv1080Editor() override;

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0a0b0d)); }
    void resized() override;

    juce::WebBrowserComponent& getPage() { return *page; }   // for the tests

private:
    struct Page;

    juce::WebBrowserComponent::Options makeOptions();
    juce::var makeStart();
    void fromPage (const juce::var&);
    void toPage (const juce::String& type, juce::DynamicObject*);
    void reply (const juce::var& id, const juce::var& result, const juce::String& error);
    void timerCallback() override;
    void save (const juce::var&);
    void releaseKeys();

    Jv1080Processor& plugin;
    jv::Image shown;                 // what the page shows
    int lastReport = 0, loadsSeen = 0;
    juce::String portsShown;
    jv::SyncEngine::Status statusShown;
    int ticks = 0;
    bool pageReady = false;
    std::set<std::pair<int, int>> keysDown;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::WebBrowserComponent> page;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Jv1080Editor)
};
