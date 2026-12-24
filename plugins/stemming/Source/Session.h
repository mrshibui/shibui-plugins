// SPDX-License-Identifier: GPL-3.0-only
// Tells the instruments in the session the tuning, with MTS-ESP. Only for the message thread.
#pragma once

#include <array>
#include <libMTSMaster.h>

namespace stemming
{

class Session
{
public:
    enum class State { off, notInstalled, taken, on };

    ~Session() { stop(); }

    // Call this regularly while MTS-ESP is chosen. Only one plug-in in a session can set the tuning.
    void run (const std::array<double, 128>& frequencies, const char* name)
    {
        if (state != State::on)
        {
            if (! MTS_CanRegisterMaster())
            {
                state = State::taken;
                return;
            }
            MTS_RegisterMaster();
            // Without the MTS-ESP library nothing happens, and then there is still no master.
            state = MTS_CanRegisterMaster() ? State::notInstalled : State::on;
            if (state != State::on)
                return;
            MTS_ClearNoteFilter();
            sent = {};
        }
        if (sent != frequencies)
        {
            MTS_SetNoteTunings (frequencies.data());
            MTS_SetScaleName (name);
            MTS_SetPeriodRatio (2.0);
            sent = frequencies;
        }
    }

    void stop()
    {
        if (state == State::on)
            MTS_DeregisterMaster();
        state = State::off;
    }

    // When a host crashes, the library can keep thinking that there is a master. This clears that.
    bool canTakeOver() const { return state == State::taken && MTS_HasIPC(); }
    void takeOver()
    {
        if (canTakeOver())
            MTS_Reinitialize();
    }

    State getState() const { return state; }
    int getNumInstruments() const { return state == State::on ? MTS_GetNumClients() : 0; }

private:
    State state = State::off;
    std::array<double, 128> sent {};
};

} // namespace stemming
