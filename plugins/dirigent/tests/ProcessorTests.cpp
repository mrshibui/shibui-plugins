// SPDX-License-Identifier: GPL-3.0-only
// Usage: dirigent_processor_tests [output.png]
#include "PluginEditor.h"
#include "Follower.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
    failures += ! ok;
}

static void set (juce::AudioProcessorValueTreeState& parameters, const char* id, float value)
{
    auto* parameter = parameters.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

struct Song final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setPpqPosition (beat);
        info.setIsPlaying (true);
        info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return info;
    }
    double beat = 0.0;
};

// The smallest plug-in that can follow.
struct Player final : juce::AudioProcessor
{
    Player() : parameters (*this, nullptr, "Player", layout()), follower (parameters) {}
    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        conductor::Follower::addParameters (l);
        return l;
    }
    double tensionAt (double beat)
    {
        juce::AudioPlayHead::PositionInfo info;
        info.setPpqPosition (beat);
        const auto following = follower.getFollowing (info, 0.0, 0);
        return following.isActive() ? following.tensionAt (0) : -1.0;
    }
    juce::ValueTree save() { auto state = parameters.copyState(); follower.save (state); return state; }
    void load (const juce::ValueTree& state) { parameters.replaceState (state.createCopy()); follower.load (state); }

    const juce::String getName() const override { return "Player"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    juce::AudioProcessorValueTreeState parameters;
    conductor::Follower follower;
};

static bool isNear (double a, double b) { return std::abs (a - b) < 0.001; }
using Status = conductor::Follower::Status;

static void testSharing()
{
    auto dirigent = std::make_unique<DirigentProcessor>();
    auto* length = dirigent->parameters.getParameter ("length");
    length->setValueNotifyingHost (length->convertTo0to1 (10.0f));   // 40 beats
    dirigent->setPoints ({ { 0.0f, 0.2f }, { 0.5f, 0.8f }, { 1.0f, 0.4f } });
    dirigent->publish();
    check (dirigent->status == DirigentProcessor::Status::live, "Dirigent conducts");

    Player player;
    player.follower.update();
    check (player.follower.getStatus() == Status::off && player.tensionAt (20) < 0.0, "A plug-in follows only when you ask it to");
    set (player.parameters, "conductor", 1);
    player.follower.update();
    check (player.follower.getStatus() == Status::live && isNear (player.tensionAt (0), 0.2) && isNear (player.tensionAt (20), 0.8)
               && isNear (player.tensionAt (40), 0.4), "and then gets the whole arc at once");
    dirigent->publish();
    check (dirigent->followers == 1, "Dirigent counts it");

    set (dirigent->parameters, "beats", 3.0f);
    dirigent->publish();
    player.follower.update();
    check (isNear (player.tensionAt (15), 0.8), "Another number of beats per bar moves the arc");
    set (dirigent->parameters, "conduct", 0.0f);
    dirigent->publish();
    player.follower.update();
    check (player.tensionAt (15) < 0.0, "Conduct off: everyone plays as without an arc");
    set (dirigent->parameters, "conduct", 1.0f);
    dirigent->publish();

    DirigentProcessor second;
    second.publish();
    check (second.status == DirigentProcessor::Status::taken, "A second Dirigent can't take the same group");
    set (second.parameters, "group", 2);
    second.publish();
    check (second.status == DirigentProcessor::Status::live, "but another one is free");
    player.follower.update();
    check (isNear (player.tensionAt (15), 0.8), "and the player keeps its own conductor");

    dirigent.reset();
    player.follower.update();
    check (player.follower.getStatus() == Status::saved && isNear (player.tensionAt (15), 0.8), "Without Dirigent the plug-in keeps the arc");
    const auto state = player.save();
    Player reopened;
    reopened.load (juce::ValueTree::fromXml (state.toXmlString()));
    check (reopened.follower.getStatus() == Status::saved && isNear (reopened.tensionAt (15), 0.8) && isNear (reopened.tensionAt (0), 0.2),
           "and saves it with the project");
    set (reopened.parameters, "conductor", 3);
    reopened.follower.update();
    check (reopened.follower.getStatus() == Status::missing && reopened.tensionAt (15) < 0.0, "An empty group changes nothing");
    Player old;
    old.load (juce::ValueTree ("Player"));
    check (old.follower.getStatus() == Status::off && old.tensionAt (15) < 0.0, "A project from before Dirigent opens as it was");
}

static void testState()
{
    DirigentProcessor a, b;
    const ArcPoints points { { 0.0f, 0.1f }, { 0.333f, 0.9f }, { 1.0f, 0.5f } };
    check (a.setPoints (points) && ! a.setPoints ({ { 0.0f, 0.5f } }) && ! a.setPoints ({ { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.6f }, { 1.0f, 0.5f } })
               && ! a.setPoints ({ { 0.0f, 2.0f }, { 1.0f, 0.5f } }), "Bad arcs are refused");
    set (a.parameters, "length", 123.0f);
    set (a.parameters, "group", 4);
    juce::MemoryBlock state;
    a.getStateInformation (state);
    b.setStateInformation (state.getData(), (int) state.getSize());
    check (b.getArc() == a.getArc() && b.getPoints().size() == 3 && isNear (b.getSongBeats(), 492.0), "Saving and opening keeps the arc");
    b.setStateInformation ("nonsense", 8);
    check (b.getArc() == a.getArc(), "Nonsense changes nothing");
}

static void testMouse()
{
    DirigentProcessor p;
    set (p.parameters, "group", 3);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
    ArcView* view = nullptr;
    for (auto* child : editor->getChildren())
        if (auto* found = dynamic_cast<ArcView*> (child)) view = found;
    if (view == nullptr) { check (false, "The arc is in the window"); return; }

    const auto event = [view] (float x, float y, int clicks)
    {
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> at { x, y };
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, at, now, clicks, false);
    };
    const auto start = p.getPoints();
    const auto w = (float) view->getWidth(), h = (float) view->getHeight();
    view->mouseDown (event (w * 0.12f, h * 0.3f, 1));
    view->mouseDrag (event (w * 0.13f, h * 0.35f, 1));
    view->mouseUp (event (w * 0.13f, h * 0.35f, 1));
    const auto added = p.getPoints();
    check (added.size() == start.size() + 1 && added[1].place > 0.1f && added[1].place < 0.13f, "A click adds a point, and a drag moves it");
    view->mouseDown (event (w * 0.13f, h * 0.35f, 1));
    view->mouseDrag (event (w * 2.0f, h * -1.0f, 1));
    view->mouseUp (event (w * 2.0f, h * -1.0f, 1));
    const auto far = p.getPoints();
    check (far.size() == added.size() && far[1].place < far[2].place && isNear (far[1].tension, 1.0), "A point stays between its neighbours");
    view->undo();
    check (std::abs (p.getPoints()[1].place - added[1].place) < 1.0e-6f, "Undo takes back one drag");
    view->mouseDown (event (w * 0.13f, h * 0.35f, 1));
    view->mouseUp (event (w * 0.13f, h * 0.35f, 1));
    view->mouseDown (event (w * 0.13f, h * 0.35f, 2));
    view->mouseDoubleClick (event (w * 0.13f, h * 0.35f, 2));
    view->mouseUp (event (w * 0.13f, h * 0.35f, 2));
    check (p.getPoints().size() == start.size(), "A double-click removes a point");
    view->undo();
    view->undo();
    check (p.getPoints().size() == start.size() && ! view->canUndo(), "and undo goes back to the start");
    for (int i = 0; i < 60; ++i)
    {
        view->mouseDown (event (20.0f + (float) i * 10.0f, 40.0f, 1));
        view->mouseUp (event (20.0f + (float) i * 10.0f, 40.0f, 1));
    }
    check (p.getPoints().size() == (std::size_t) conductor::Arc::maxPoints, "There is room for 32 points, and then it stops");
}

static int savePicture (const juce::String& path)
{
    DirigentProcessor processor;
    Song song;
    song.beat = 131.0;
    processor.setPlayHead (&song);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    processor.processBlock (audio, midi);
    std::vector<std::unique_ptr<Player>> players;
    for (int i = 0; i < 12; ++i)
    {
        players.push_back (std::make_unique<Player>());
        set (players.back()->parameters, "conductor", 1);
        players.back()->follower.update();
    }
    processor.publish();
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return savePicture (juce::String::fromUTF8 (argv[1]));
    testSharing();
    testState();
    testMouse();
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
