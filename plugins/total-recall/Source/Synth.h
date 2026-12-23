// SPDX-License-Identifier: GPL-3.0-only
// What both synths share: a stored sound, the connection to a synth, and the errors to show.
// Plain C++ without JUCE, so that it can be tested against simulated synths.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace recall
{

using Bytes = std::vector<std::uint8_t>;

enum class SynthType { jv1080, pro800 };

struct Block
{
    std::uint32_t address = 0;   // JV-1080: SysEx address as one number. PRO-800: preset number, 0 to 399.
    Bytes data;
    bool operator== (const Block&) const = default;
};

struct Sound
{
    SynthType synth = SynthType::jv1080;
    std::string name, kind;      // "Warm Pad", "Patch"
    std::vector<Block> blocks;
};

// What a recall came down to.
struct Outcome
{
    bool exact = true;
    std::string message;
};

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct NoReply : Error { using Error::Error; };   // the synth is off or not connected: worth trying again later
struct Stopped : Error { Stopped() : Error ("Stopped.") {} };

class Link
{
public:
    virtual ~Link() = default;
    virtual void send (const Bytes&) = 0;
    virtual bool receiveSysEx (Bytes&, int timeoutMs) = 0;   // false when nothing came in
    virtual void clearInput() = 0;
    virtual void wait (int ms) = 0;                          // throws Stopped when the plug-in closes
    virtual void progress (int done, int total) = 0;
};

inline std::string trimmed (std::string text)
{
    while (! text.empty() && text.back() == ' ') text.pop_back();
    while (! text.empty() && text.front() == ' ') text.erase (text.begin());
    return text;
}

} // namespace recall
