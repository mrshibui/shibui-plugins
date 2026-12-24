// SPDX-License-Identifier: GPL-3.0-only
// The part of a plug-in that follows Dirigent. It has a parameter for the group and one for the amount.
//
// The arc is also saved with the plug-in. A project then sounds the same while Dirigent is not loaded, for example
// because Logic only loads the plug-ins that it needs.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Stand.h"

namespace conductor
{

class Follower final : private juce::Timer
{
public:
    enum class Status { off, live, saved, missing };

    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
    {
        layout.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { "conductor", 1 }, "Dirigent", 0, numGroups, 0,
            juce::AudioParameterIntAttributes().withStringFromValueFunction (
                [] (int v, int) { return v == 0 ? juce::String ("off") : juce::String::charToString ((juce::juce_wchar) ('A' + v - 1)); })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "arc", 1 }, "Arc", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 60.0f,
            juce::AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (
                [] (float v, int) { return juce::String (juce::roundToInt (v)); })));
    }

    explicit Follower (const juce::AudioProcessorValueTreeState& parameters)
        : group (parameters.getRawParameterValue ("conductor")),
          amount (parameters.getRawParameterValue ("arc"))
    {
        startTimer (100);
    }

    ~Follower() override
    {
        stopTimer();
        stand.follow (-1, id, 0);
    }

    // Looks at the music stand. Runs by itself; call it to be up to date at once. Not for the audio thread.
    void update()
    {
        const juce::ScopedLock lock (updating);
        const auto wanted = juce::roundToInt (group->load()) - 1;
        if (wanted < 0)
        {
            if (status.exchange (Status::off) != Status::off)
                stand.follow (-1, id, 0);
            handOver ({ false, {} });
            return;
        }

        const auto now = Stand::currentTime();
        stand.open();
        stand.follow (wanted, id, now);
        if (Score found; stand.read (wanted, now, found))
        {
            copy = found;
            copyGroup = wanted;
            status = Status::live;
        }
        else
            status = copyGroup == wanted ? Status::saved : Status::missing;
        handOver (copyGroup == wanted ? copy : Score { false, {} });
    }

    // For the audio thread, once per block. The result is valid during the block.
    Following getFollowing (const juce::Optional<juce::AudioPlayHead::PositionInfo>& position, double beatsPerSample, std::int64_t blockTime) noexcept
    {
        if (const juce::SpinLock::ScopedTryLockType lock (handing); lock.isLocked() && std::exchange (isNew, false))
            playing = next;

        Following following;
        following.arc = playing.conducting ? &playing.arc : nullptr;
        following.amount = juce::jlimit (0.0, 1.0, amount->load() * 0.01);
        following.beat = position.hasValue() ? position->getPpqPosition().orFallback (0.0) : 0.0;
        following.blockTime = blockTime;
        following.beatsPerSample = position.hasValue() && position->getIsPlaying() ? beatsPerSample : 0.0;
        shownTension = following.isActive() ? (float) following.tensionAt (blockTime) : -1.0f;
        return following;
    }

    Status getStatus() const noexcept { return status; }
    float getTension() const noexcept { return shownTension; }        // -1 when there is no arc
    float getAmount() const noexcept { return amount->load() * 0.01f; }

    juce::String getStatusText() const
    {
        const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + juce::roundToInt (group->load()) - 1));
        switch (getStatus())
        {
            case Status::live:    return letter + " live";
            case Status::saved:   return letter + " saved";
            case Status::missing: return letter + " not found";
            case Status::off:     break;
        }
        return "off";
    }

    void save (juce::ValueTree state) const
    {
        const juce::ScopedLock lock (updating);
        juce::StringArray numbers;
        if (copyGroup >= 0)
        {
            numbers.add (juce::String (copyGroup));
            numbers.add (copy.conducting ? "1" : "0");
            for (int i = 0; i < copy.arc.getNumPoints(); ++i)
            {
                numbers.add (juce::String (copy.arc[i].beat));
                numbers.add (juce::String (copy.arc[i].tension));
            }
        }
        if (numbers.isEmpty())
            state.removeProperty (property(), nullptr);
        else
            state.setProperty (property(), numbers.joinIntoString (" "), nullptr);
    }

    // Call it after the parameters have been restored.
    void load (const juce::ValueTree& state)
    {
        {
            const juce::ScopedLock lock (updating);
            const auto numbers = juce::StringArray::fromTokens (state.getProperty (property()).toString(), " ", {});
            std::vector<Point> points;
            for (int i = 2; i + 1 < numbers.size(); i += 2)
                points.push_back ({ numbers[i].getFloatValue(), numbers[i + 1].getFloatValue() });
            Score found { numbers[1] == "1", {} };
            const auto isValid = found.arc.set (points.data(), (int) points.size());
            const auto savedGroup = numbers[0].getIntValue();
            copyGroup = isValid && savedGroup >= 0 && savedGroup < numGroups ? savedGroup : -1;
            copy = isValid ? found : Score { false, {} };
        }
        update();
    }

private:
    static juce::Identifier property() { return "savedArc"; }
    void timerCallback() override { update(); }

    void handOver (const Score& score)
    {
        if (score == given)
            return;
        given = score;
        const juce::SpinLock::ScopedLockType lock (handing);
        next = score;
        isNew = true;
    }

    std::atomic<float>*group, *amount;
    const std::uint64_t id = (std::uint64_t) juce::Random::getSystemRandom().nextInt64() | 1u;

    juce::CriticalSection updating;
    Stand stand;
    Score copy { false, {} }, given { false, {} };
    int copyGroup = -1;
    std::atomic<Status> status { Status::off };

    juce::SpinLock handing;
    Score next { false, {} };
    bool isNew = false;

    Score playing { false, {} };              // audio thread only
    std::atomic<float> shownTension { -1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Follower)
};

} // namespace conductor
