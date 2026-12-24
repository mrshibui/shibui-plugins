// SPDX-License-Identifier: GPL-3.0-only
// A simulated PRO-800 in memory, without MIDI ports, so that nothing else on this machine can hear it.
#pragma once

#include "Engine.h"
#include "SimulatedSynths.h"

#include <condition_variable>

// Total Recall's PRO-800, with a preset memory that can be written.
struct EditableSynth
{
    std::mutex mutex;
    SimulatedPro pro;
    int writes = 0, controllersReceived = 0;
    bool isOn = true, storesWrongly = false;

    std::vector<recall::Bytes> receive (const recall::Bytes& m)
    {
        using namespace recall::pro800;
        if (! isOn)
            return {};
        if ((m[0] & 0xf0) == 0xb0)
            ++controllersReceived;
        const auto address = m.size() > 11 ? (std::uint32_t) (m[9] | (m[10] << 7)) : 0u;
        if (m.size() > 11 && m[8] == 0x78 && address < presets)
        {
            if (std::exchange (pro.requestsToLose, 0) > 0)
                return {};
            ++writes;
            pro.presets[address] = { m.begin() + 11, m.end() - 1 };
            if (storesWrongly)
                pro.presets[address][20] ^= 1;
            return { message ({ 0x01, 0x00, 0x00 }) };
        }
        return pro.receive (m);
    }
};

struct FakeConnection final : p8::Connection
{
    FakeConnection (EditableSynth& s, Knob k) : synth (s), knob (std::move (k)) {}

    struct FakeLink final : recall::Link
    {
        FakeLink (EditableSynth& s, const Knob* t, const std::atomic<bool>& st) : synth (s), thru (t), stop (st) {}
        void send (const recall::Bytes& m) override
        {
            if (stop) throw recall::Stopped();
            {
                const std::scoped_lock lock (synth.mutex);
                for (auto& r : synth.receive (m)) replies.push_back (std::move (r));
            }
            if ((m[0] & 0xf0) == 0xb0 && thru != nullptr)       // MIDI Thru: one controller late, as over a cable
                if (const auto late = std::exchange (waiting, m); ! late.empty())
                    (*thru) (late[0] & 15, late[1], late[2]);
        }
        ~FakeLink() override { if (! waiting.empty()) (*thru) (waiting[0] & 15, waiting[1], waiting[2]); }
        bool receiveSysEx (recall::Bytes& m, int) override
        {
            if (replies.empty()) return false;
            m = std::move (replies.front());
            replies.pop_front();
            return true;
        }
        void clearInput() override { replies.clear(); }
        void wait (int ms) override
        {
            if (stop) throw recall::Stopped();
            std::this_thread::sleep_for (std::chrono::microseconds (ms * 50));   // twenty times as fast
        }
        void progress (int, int) override {}

        EditableSynth& synth;
        const Knob* thru;
        const std::atomic<bool>& stop;
        std::deque<recall::Bytes> replies;
        recall::Bytes waiting;
    };

    std::unique_ptr<recall::Link> open (const p8::Port&, const p8::Port&, const std::atomic<bool>& stop, std::function<void (int, int)>) override
    {
        return std::make_unique<FakeLink> (synth, listening ? &knob : nullptr, stop);
    }
    bool listen (const p8::Port&) override { listening = true; return true; }
    void stopListening() override          { listening = false; }

    EditableSynth& synth;
    const Knob knob;
    std::atomic<bool> listening { false };
};
