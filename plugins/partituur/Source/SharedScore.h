// SPDX-License-Identifier: GPL-3.0-only
// The score of one plug-in, or of several that are linked and write one score together. The set-up follows Divisi.
#pragma once

#include "Take.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace partituur
{

struct SharedScore
{
    juce::CriticalSection lock;                 // guards settings and take; never used by the audio thread while it plays live
    Settings settings = makeDefaults();
    Take take;
    std::atomic<std::uint64_t> revision { 1 };  // goes up with every change
    std::atomic<std::uint64_t> edits { 0 };     // saved with the project: the copy with the most edits is the newest

    juce::String linkId;                        // empty when not linked; fixed after creation
    int letter = 0;                             // 1 to 4 = A to D

    void changed() { ++revision; ++edits; }
};

using SharedScorePtr = std::shared_ptr<SharedScore>;

// Finds the other copies with the same link in this process.
class LinkRegistry
{
public:
    SharedScorePtr findLetter (int letter)
    {
        const juce::ScopedLock sl (lock);
        for (auto i = links.rbegin(); i != links.rend(); ++i)
            if (auto link = i->lock(); link != nullptr && link->letter == letter)
                return link;
        return {};
    }

    // The live link with this id, or a new one. The flag says whether it is new.
    std::pair<SharedScorePtr, bool> findOrAdd (const juce::String& id, int letter)
    {
        const juce::ScopedLock sl (lock);
        std::erase_if (links, [] (const auto& link) { return link.expired(); });
        for (const auto& entry : links)
            if (auto link = entry.lock(); link != nullptr && link->linkId == id)
                return { link, false };

        auto link = std::make_shared<SharedScore>();
        link->linkId = id;
        link->letter = letter;
        links.push_back (link);
        return { link, true };
    }

private:
    juce::CriticalSection lock;
    std::vector<std::weak_ptr<SharedScore>> links;
};

} // namespace partituur
