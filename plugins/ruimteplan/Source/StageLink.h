// SPDX-License-Identifier: GPL-3.0-only
// The copies of Ruimteplan in this program. Every copy keeps its own settings; this only lets a window show the
// others and move them. The audio never comes here.
#pragma once

#include <juce_core/juce_core.h>

class RuimteplanProcessor;

class StageLink
{
public:
    void add (RuimteplanProcessor* p)
    {
        const juce::ScopedLock sl (lock);
        copies.push_back (p);
    }
    void remove (RuimteplanProcessor* p)
    {
        const juce::ScopedLock sl (lock);
        std::erase (copies, p);
    }
    // The lock keeps every copy alive during the call.
    template <typename Function> void forEach (Function&& function)
    {
        const juce::ScopedLock sl (lock);
        for (std::size_t i = 0; i < copies.size(); ++i)
            function (*copies[i]);
    }

private:
    juce::CriticalSection lock;
    std::vector<RuimteplanProcessor*> copies;
};
