// SPDX-License-Identifier: GPL-3.0-only
// Notices when the song passes a beat or a bar line. Called once per audio block; the answer comes in the first block
// after the line. Jumping back in a cycle counts as passing a line, starting the song does not.
#pragma once

#include <cmath>
#include <optional>

namespace randomizer
{

class BarClock
{
public:
    struct Lines { bool beat = false, bar = false; };

    Lines advance (bool playing, double position, std::optional<double> hostBarStart, int numerator, int denominator)
    {
        const auto beatLength = 4.0 / (denominator > 0 ? denominator : 4);
        const auto barLength = beatLength * (numerator > 0 ? numerator : 4);
        constexpr auto tiny = 1.0e-4;
        const auto barStart = hostBarStart ? *hostBarStart : std::floor (position / barLength + tiny) * barLength;
        const auto beatNow = std::floor ((position - barStart) / beatLength + tiny);

        Lines lines;
        if (playing && wasPlaying)
        {
            lines.bar = std::abs (barStart - lastBarStart) > 0.01 || position < lastPosition - tiny;
            lines.beat = lines.bar || std::abs (beatNow - lastBeat) > 0.5;
        }
        wasPlaying = playing;
        lastBarStart = barStart;
        lastBeat = beatNow;
        lastPosition = position;
        return lines;
    }

private:
    bool wasPlaying = false;
    double lastBarStart = 0.0, lastBeat = 0.0, lastPosition = 0.0;
};

} // namespace randomizer
