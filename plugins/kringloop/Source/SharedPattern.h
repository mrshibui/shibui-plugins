// SPDX-License-Identifier: GPL-3.0-only
// The pattern of one plug-in, or of several that are linked. Linked copies play the same pattern, each its own ring.
// That is how every ring gets its own instrument in Ableton Live, which merges the MIDI channels of a plug-in.
#pragma once

#include "Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace kringloop
{

struct SharedPattern
{
    juce::SpinLock lock;                      // guards document; only held for the time of a copy
    Document document = makeDefaultDocument();
    std::atomic<std::uint32_t> revision { 1 };  // goes up with every change, for the readers
    std::atomic<std::uint64_t> edits { 0 };     // saved with the project: the copy with the most edits is the newest
    std::atomic<int> scene { 0 };

    juce::String linkId;                      // empty when not linked; fixed after creation
    int letter = 0;                           // 1 to 4 = A to D

    Document read()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        return document;
    }

    void write (const Document& doc)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            document = doc;
        }
        ++revision;
    }

    // Undo steps, shared by linked copies. Only used on the message thread.
    std::vector<Document> past, future;
    juce::String lastKey;
    juce::uint32 lastEdit = 0;
};

using SharedPatternPtr = std::shared_ptr<SharedPattern>;

// Finds the other plug-ins with the same link in this process.
class LinkRegistry
{
public:
    // The newest live link with this letter, or nothing.
    SharedPatternPtr findLetter (int letter)
    {
        const juce::ScopedLock sl (lock);
        for (auto i = links.rbegin(); i != links.rend(); ++i)
            if (auto link = i->lock(); link != nullptr && link->letter == letter)
                return link;
        return {};
    }

    // The live link with this id, or a new one. The flag says whether it is new.
    std::pair<SharedPatternPtr, bool> findOrAdd (const juce::String& id, int letter)
    {
        const juce::ScopedLock sl (lock);
        std::erase_if (links, [] (const auto& link) { return link.expired(); });
        for (const auto& entry : links)
            if (auto link = entry.lock(); link != nullptr && link->linkId == id)
                return { link, false };

        auto link = std::make_shared<SharedPattern>();
        link->linkId = id;
        link->letter = letter;
        links.push_back (link);
        return { link, true };
    }

private:
    juce::CriticalSection lock;
    std::vector<std::weak_ptr<SharedPattern>> links;
};

} // namespace kringloop
