// SPDX-License-Identifier: GPL-3.0-only
// The settings of one plug-in, or of several that are linked. Linked copies must divide a chord in the same way,
// because each of them sends only its own section. The set-up follows Kringloop.
#pragma once

#include "Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace divisi
{

struct SharedSettings
{
    juce::SpinLock lock;                        // guards settings; only held for the time of a copy
    Settings settings = makeDefaults();
    std::atomic<std::uint64_t> revision { next() };  // new with every change, and never the same in two objects
    std::atomic<std::uint64_t> edits { 0 };     // saved with the project: the copy with the most edits is the newest

    juce::String linkId;                        // empty when not linked; fixed after creation
    int letter = 0;                             // 1 to 4 = A to D

    Settings read()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        return settings;
    }

    void write (const Settings& s)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            settings = s;
        }
        revision = next();
    }

private:
    static std::uint64_t next() { static std::atomic<std::uint64_t> last { 0 }; return ++last; }
};

using SharedSettingsPtr = std::shared_ptr<SharedSettings>;

// Finds the other copies with the same link in this process.
class LinkRegistry
{
public:
    SharedSettingsPtr findLetter (int letter)
    {
        const juce::ScopedLock sl (lock);
        for (auto i = links.rbegin(); i != links.rend(); ++i)
            if (auto link = i->lock(); link != nullptr && link->letter == letter)
                return link;
        return {};
    }

    // The live link with this id, or a new one. The flag says whether it is new.
    std::pair<SharedSettingsPtr, bool> findOrAdd (const juce::String& id, int letter)
    {
        const juce::ScopedLock sl (lock);
        std::erase_if (links, [] (const auto& link) { return link.expired(); });
        for (const auto& entry : links)
            if (auto link = entry.lock(); link != nullptr && link->linkId == id)
                return { link, false };

        auto link = std::make_shared<SharedSettings>();
        link->linkId = id;
        link->letter = letter;
        links.push_back (link);
        return { link, true };
    }

private:
    juce::CriticalSection lock;
    std::vector<std::weak_ptr<SharedSettings>> links;
};

} // namespace divisi
