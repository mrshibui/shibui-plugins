// SPDX-License-Identifier: GPL-3.0-only
// Writes a score as MusicXML, the format that MuseScore, Dorico, Sibelius and Finale can open.
#pragma once

#include "Notation.h"
#include <locale>
#include <sstream>

namespace partituur
{

class MusicXmlWriter
{
public:
    static std::string write (const Score& score, const std::string& title)
    {
        MusicXmlWriter w;
        w.out.imbue (std::locale::classic());
        w.writeScore (score, title);
        return w.out.str();
    }

private:
    std::ostringstream out;

    static std::string escape (const std::string& text)
    {
        std::string result;
        for (const auto c : text)
            switch (c)
            {
                case '&': result += "&amp;"; break;
                case '<': result += "&lt;"; break;
                case '>': result += "&gt;"; break;
                case '"': result += "&quot;"; break;
                default:  if ((unsigned char) c >= 32) result += c;
            }
        return result;
    }

    void writeScore (const Score& score, const std::string& title)
    {
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
               "<score-partwise version=\"4.0\">\n";
        if (! title.empty())
            out << " <work><work-title>" << escape (title) << "</work-title></work>\n";
        out << " <identification><encoding><software>Shibui Partituur</software>"
               "<supports element=\"accidental\" type=\"no\"/><supports element=\"beam\" type=\"yes\"/></encoding></identification>\n"
               " <part-list>\n";

        for (size_t p = 0; p < score.parts.size(); ++p)
        {
            const auto family = [&] (size_t i) { return i < score.parts.size() ? std::string (instruments[(size_t) score.parts[i].instrument].family) : std::string(); };
            const auto before = p > 0 && family (p - 1) == family (p), after = family (p + 1) == family (p);
            if (! before && after)
                out << "  <part-group type=\"start\" number=\"1\"><group-symbol>bracket</group-symbol><group-barline>yes</group-barline></part-group>\n";
            const auto& i = instruments[(size_t) score.parts[p].instrument];
            const auto id = "P" + std::to_string (p + 1);
            const auto channel = p % 15 + 1;            // skips 10, the drums
            out << "  <score-part id=\"" << id << "\"><part-name>" << i.name << "</part-name><part-abbreviation>" << i.shortName << "</part-abbreviation>"
                << "<score-instrument id=\"" << id << "-I1\"><instrument-name>" << i.name << "</instrument-name><instrument-sound>" << i.sound << "</instrument-sound></score-instrument>"
                << "<midi-instrument id=\"" << id << "-I1\"><midi-channel>" << channel + (channel > 9) << "</midi-channel><midi-program>" << i.program << "</midi-program></midi-instrument></score-part>\n";
            if (before && ! after)
                out << "  <part-group type=\"stop\" number=\"1\"/>\n";
        }
        out << " </part-list>\n";
        for (size_t p = 0; p < score.parts.size(); ++p)
        {
            out << " <part id=\"P" << p + 1 << "\">\n";
            writePart (score, score.parts[p], p == 0);
            out << " </part>\n";
        }
        out << "</score-partwise>\n";
    }

    void writePart (const Score& score, const ScorePart& part, bool isFirst)
    {
        const auto& instrument = instruments[(size_t) part.instrument];
        const auto transposition = transpositionOf (instrument, score.fifths);
        auto tempo = 0.0, shownTempo = 0.0;
        for (size_t b = 0; b < score.bars.size(); ++b)
        {
            const auto& bar = score.bars[b];
            const auto& content = part.bars[b];
            out << "  <measure number=\"" << bar.number << "\"" << (bar.irregular ? " implicit=\"yes\"" : "") << ">\n";
            const auto newTime = b == 0 || bar.num != score.bars[b - 1].num || bar.den != score.bars[b - 1].den;
            if (newTime)
            {
                out << "   <attributes>";
                if (b == 0)
                    out << "<divisions>" << quarter << "</divisions><key><fifths>" << transposition.fifths << "</fifths></key>";
                out << "<time><beats>" << bar.num << "</beats><beat-type>" << bar.den << "</beat-type></time>";
                if (b == 0)
                {
                    if (instrument.staves == 2)
                        out << "<staves>2</staves><clef number=\"1\"><sign>G</sign><line>2</line></clef><clef number=\"2\"><sign>F</sign><line>4</line></clef>";
                    else
                        writeClef (instrument.clef);
                    if (transposition.chromatic != 0 || instrument.octaves != 0)
                    {
                        out << "<transpose><diatonic>" << transposition.diatonic << "</diatonic><chromatic>" << transposition.chromatic << "</chromatic>";
                        if (instrument.octaves != 0)
                            out << "<octave-change>" << instrument.octaves << "</octave-change>";
                        out << "</transpose>";
                    }
                }
                out << "</attributes>\n";
            }

            if (isFirst && std::abs (bar.bpm - tempo) >= 0.5)
            {
                tempo = std::round (bar.bpm * 10.0) / 10.0;
                const auto show = std::abs (tempo - shownTempo) > 0.08 * shownTempo;
                if (show)
                {
                    shownTempo = tempo;
                    const auto dotted = bar.den >= 8 && bar.num % 3 == 0;
                    out << "   <direction placement=\"above\"><direction-type><metronome><beat-unit>quarter</beat-unit>" << (dotted ? "<beat-unit-dot/>" : "")
                        << "<per-minute>" << std::lround (dotted ? tempo / 1.5 : tempo) << "</per-minute></metronome></direction-type><sound tempo=\"" << tempo << "\"/></direction>\n";
                }
                else
                    out << "   <sound tempo=\"" << tempo << "\"/>\n";
            }
            if (content.dynamic != nullptr)
                writeDynamic (content, instrument.staves);

            auto first = true;
            for (int staff = 0; staff < instrument.staves; ++staff)
                for (int voice = 0; voice < 2; ++voice)
                {
                    const auto& elements = content.voices[(size_t) staff][(size_t) voice];
                    if (elements.empty())
                        continue;
                    if (! first)
                        out << "   <backup><duration>" << bar.length << "</duration></backup>\n";
                    first = false;
                    for (const auto& e : elements)
                        writeElement (e, 4 * staff + voice + 1, instrument.staves == 2 ? staff + 1 : 0, voice, content.voices[(size_t) staff][1].empty(), transposition, instrument.octaves);
                }
            if (b + 1 == score.bars.size())
                out << "   <barline location=\"right\"><bar-style>light-heavy</bar-style></barline>\n";
            out << "  </measure>\n";
        }
    }

    void writeClef (Clef clef)
    {
        const auto isC = clef == Clef::alto, isF = clef == Clef::bass;
        out << "<clef><sign>" << (isC ? "C" : isF ? "F" : "G") << "</sign><line>" << (isC ? 3 : isF ? 4 : 2) << "</line>"
            << (clef == Clef::treble8 ? "<clef-octave-change>-1</clef-octave-change>" : "") << "</clef>";
    }

    // At the first note of the bar.
    void writeDynamic (const PartBar& bar, int staves)
    {
        auto start = std::numeric_limits<int>::max(), staff = 1;
        for (int s = 0; s < staves; ++s)
            for (const auto& voice : bar.voices[(size_t) s])
                for (const auto& e : voice)
                    if (! e.heads.empty() && ! e.heads.front().tiedBack && e.start < start)
                    {
                        start = e.start;
                        staff = s + 1;
                    }
        if (start == std::numeric_limits<int>::max())
            return;
        out << "   <direction placement=\"below\"><direction-type><dynamics><" << bar.dynamic << "/></dynamics></direction-type>";
        if (start > 0)
            out << "<offset>" << start << "</offset>";
        if (staves == 2)
            out << "<staff>" << (staff == 2 ? 1 : staff) << "</staff>";
        out << "</direction>\n";
    }

    void writeElement (const Element& e, int voiceNumber, int staff, int voice, bool alone, const Transposition& transposition, int octaves)
    {
        static constexpr std::array types { "whole", "half", "quarter", "eighth", "16th", "32nd" };
        const auto count = std::max<size_t> (1, e.heads.size());
        for (size_t h = 0; h < count; ++h)
        {
            const auto isRest = e.heads.empty();
            const auto head = isRest ? Head{} : e.heads[h];
            out << "   <note>";
            if (h > 0)
                out << "<chord/>";
            if (isRest)
                out << (e.wholeBar ? "<rest measure=\"yes\"/>" : "<rest/>");
            else
            {
                const auto name = spell (head.pitch - transposition.chromatic - 12 * octaves, transposition.fifths);
                out << "<pitch><step>" << "CDEFGAB"[name.step] << "</step>";
                if (name.alter != 0)
                    out << "<alter>" << name.alter << "</alter>";
                out << "<octave>" << std::clamp (name.octave, 0, 9) << "</octave></pitch>";
            }
            out << "<duration>" << e.length << "</duration>";
            if (head.tiedBack) out << "<tie type=\"stop\"/>";
            if (head.tiedOn)   out << "<tie type=\"start\"/>";
            out << "<voice>" << voiceNumber << "</voice>";
            if (! e.wholeBar)
            {
                out << "<type>" << types[(size_t) e.type] << "</type>";
                if (e.dots > 0)
                    out << "<dot/>";
            }
            if (e.tuplet != 0)
                out << "<time-modification><actual-notes>3</actual-notes><normal-notes>2</normal-notes><normal-type>" << types[(size_t) e.tuplet] << "</normal-type></time-modification>";
            if (! isRest && ! alone && e.type > 0)
                out << "<stem>" << (voice == 0 ? "up" : "down") << "</stem>";
            if (staff != 0)
                out << "<staff>" << staff << "</staff>";
            if (h == 0)
                for (size_t level = 0; level < e.beams.size(); ++level)
                    if (e.beams[level] != ' ')
                    {
                        const auto c = e.beams[level];
                        out << "<beam number=\"" << level + 1 << "\">"
                            << (c == 'b' ? "begin" : c == 'c' ? "continue" : c == 'e' ? "end" : c == 'f' ? "forward hook" : "backward hook") << "</beam>";
                    }

            const auto tuplet = h == 0 && (e.tupletStart || e.tupletStop);
            if (head.tiedBack || head.tiedOn || tuplet || (h == 0 && e.staccato))
            {
                out << "<notations>";
                if (head.tiedBack) out << "<tied type=\"stop\"/>";
                if (head.tiedOn)   out << "<tied type=\"start\"/>";
                if (h == 0 && e.tupletStop)  out << "<tuplet type=\"stop\" number=\"1\"/>";
                if (h == 0 && e.tupletStart) out << "<tuplet type=\"start\" number=\"1\" bracket=\"" << (e.beams[0] == 'b' ? "no" : "yes") << "\"/>";
                if (h == 0 && e.staccato)    out << "<articulations><staccato/></articulations>";
                out << "</notations>";
            }
            out << "</note>\n";
        }
    }
};

} // namespace partituur
