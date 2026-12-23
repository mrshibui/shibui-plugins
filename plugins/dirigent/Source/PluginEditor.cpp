// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace ui = shibui::colours;

static bool isSame (const ArcPoints& a, const ArcPoints& b)
{
    return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (ArcPoint x, ArcPoint y)
    {
        return std::abs (x.place - y.place) < 1.0e-5f && std::abs (x.tension - y.tension) < 1.0e-5f;
    });
}

ArcView::ArcView (DirigentProcessor& p, const shibui::LookAndFeel& l) : processor (p), look (l)
{
    setTitle ("Arc");
    setTooltip ("The tension of the whole song. Click to add a point, drag to move it, double-click to remove it.");
}

juce::Rectangle<float> ArcView::field() const { return getLocalBounds().toFloat().reduced (16.0f, 12.0f).withTrimmedTop (18.0f).withTrimmedBottom (14.0f); }

juce::Point<float> ArcView::toScreen (ArcPoint p) const
{
    const auto f = field();
    return { f.getX() + p.place * f.getWidth(), f.getBottom() - p.tension * f.getHeight() };
}

ArcPoint ArcView::toArc (juce::Point<float> p) const
{
    const auto f = field();
    return { juce::jlimit (0.0f, 1.0f, (p.x - f.getX()) / f.getWidth()), juce::jlimit (0.0f, 1.0f, (f.getBottom() - p.y) / f.getHeight()) };
}

int ArcView::findPoint (juce::Point<float> position) const
{
    const auto points = processor.getPoints();
    auto best = -1;
    auto nearest = 11.0f;
    for (std::size_t i = 0; i < points.size(); ++i)
        if (const auto distance = toScreen (points[i]).getDistanceFrom (position); distance < nearest)
        {
            nearest = distance;
            best = (int) i;
        }
    return best;
}

void ArcView::remember (const ArcPoints& points)
{
    history.push_back (points);
    if (history.size() > 100)
        history.erase (history.begin());
}

void ArcView::tellHost()   // so that it asks to save the project
{
    processor.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
    repaint();
}

void ArcView::change (const ArcPoints& points)
{
    const auto old = processor.getPoints();
    if (isSame (old, points) || ! processor.setPoints (points))
        return;
    remember (old);
    tellHost();
}

void ArcView::undo()
{
    if (history.empty())
        return;
    processor.setPoints (history.back());
    history.pop_back();
    tellHost();
}

void ArcView::mouseMove (const juce::MouseEvent& e)
{
    if (const auto found = findPoint (e.position); std::exchange (hovered, found) != found)
        repaint();
}

void ArcView::mouseExit (const juce::MouseEvent&) { hovered = -1; repaint(); }

void ArcView::mouseDown (const juce::MouseEvent& e)
{
    before = processor.getPoints();
    dragged = findPoint (e.position);
    wasAdded = false;
    if (dragged >= 0 || e.getNumberOfClicks() > 1)
        return;

    auto points = before;
    const auto added = toArc (e.position);
    const auto next = std::find_if (points.begin(), points.end(), [added] (ArcPoint p) { return p.place > added.place; });
    const auto index = (int) (next - points.begin());
    points.insert (next, added);
    if (processor.setPoints (points))
    {
        dragged = hovered = index;
        wasAdded = true;
        repaint();
    }
}

void ArcView::mouseDrag (const juce::MouseEvent& e)
{
    auto points = processor.getPoints();
    if (dragged < 0 || dragged >= (int) points.size())
        return;
    const auto i = (std::size_t) dragged;
    auto moved = toArc (e.position);
    if (i == 0)
        moved.place = 0.0f;
    else if (i + 1 == points.size())
        moved.place = 1.0f;
    else   // a point stays between its neighbours
        moved.place = juce::jlimit (points[i - 1].place + 0.002f, juce::jmax (points[i - 1].place + 0.002f, points[i + 1].place - 0.002f), moved.place);
    points[i] = moved;
    processor.setPoints (points);
    repaint();
}

void ArcView::mouseUp (const juce::MouseEvent&)
{
    dragged = -1;
    if (! isSame (before, processor.getPoints()))
    {
        remember (before);
        tellHost();
    }
}

void ArcView::mouseDoubleClick (const juce::MouseEvent& e)
{
    // The first click of the two added this point, so it was meant to add one and not to remove it.
    if (wasAdded)
        return;
    auto points = processor.getPoints();
    const auto index = findPoint (e.position);
    if (index <= 0 || index + 1 >= (int) points.size())
        return;
    points.erase (points.begin() + index);
    change (points);
    before = processor.getPoints();
    dragged = hovered = -1;
}

void ArcView::paint (juce::Graphics& g)
{
    shibui::LookAndFeel::drawDisplay (g, getLocalBounds());
    const auto f = field();
    const auto isConducting = processor.parameters.getRawParameterValue ("conduct")->load() >= 0.5f;
    const auto beats = processor.getSongBeats(), perBar = processor.getBeatsPerBar();
    const auto bars = beats / perBar;

    // Bar lines, as many as there is room for.
    auto step = 1;
    for (const auto next : { 2, 4, 8, 16, 32, 64 })
        if ((double) f.getWidth() / bars * step < 44.0)
            step = next;
    g.setFont (look.monoFont (10.0f, 0.06f));
    for (int bar = 0; bar <= (int) bars; bar += step)
    {
        const auto x = f.getX() + (float) (bar / bars) * f.getWidth();
        g.setColour (ui::lcdDim.withAlpha (0.22f));
        g.fillRect (x, f.getY(), 1.0f, f.getHeight());
        g.setColour (ui::lcdDim);
        if (bar < (int) bars)
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x - 1.0f, f.getBottom() + 3.0f, 40.0f, 12.0f), juce::Justification::centredLeft);
    }
    g.setColour (ui::lcdDim.withAlpha (0.22f));
    g.fillRect (f.getX(), f.getBottom(), f.getWidth(), 1.0f);

    const auto arc = processor.getArc();
    juce::Path line;
    const auto steps = juce::roundToInt (f.getWidth());
    for (int i = 0; i <= steps; ++i)
    {
        const auto place = (float) i / (float) steps;
        const auto p = toScreen ({ place, (float) arc.at (place * beats) });
        if (i == 0) line.startNewSubPath (p); else line.lineTo (p);
    }
    auto area = line;
    area.lineTo (f.getBottomRight());
    area.lineTo (f.getBottomLeft());
    area.closeSubPath();
    const auto colour = ui::lcd.withAlpha (isConducting ? 1.0f : 0.3f);
    g.setGradientFill ({ colour.withMultipliedAlpha (0.22f), 0.0f, f.getY(), colour.withMultipliedAlpha (0.02f), 0.0f, f.getBottom(), false });
    g.fillPath (area);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

    const auto points = processor.getPoints();
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const auto isActive = (int) i == hovered || (int) i == dragged;
        const auto dot = juce::Rectangle<float> (isActive ? 13.0f : 9.0f, isActive ? 13.0f : 9.0f).withCentre (toScreen (points[i]));
        g.setColour (ui::display);
        g.fillEllipse (dot.expanded (2.0f));
        g.setColour (colour);
        g.fillEllipse (dot);
    }

    const auto beat = processor.songBeat.load();
    const auto now = toScreen ({ (float) juce::jlimit (0.0, 1.0, beat / beats), (float) arc.at (beat) });
    g.setColour (ui::amber.withAlpha (0.7f));
    g.fillRect (now.x, f.getY(), 1.0f, f.getHeight());
    g.setColour (ui::amber);
    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (now));

    auto top = getLocalBounds().reduced (16, 8).withHeight (16);
    g.setFont (look.monoFont (12.0f, 0.06f));
    g.setColour (isConducting ? ui::amber : ui::lcdDim);
    const auto bar = (int) std::floor (beat / perBar) + (beat < 0.0 ? 0 : 1);
    g.drawText ("BAR " + juce::String (bar) + "   TENSION " + (isConducting ? juce::String (juce::roundToInt (arc.at (beat) * 100.0)) + "%" : juce::String ("OFF")),
                top, juce::Justification::centredRight);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.setColour (ui::lcdDim);
    const auto song = processor.hostBeatsPerBar.load();
    if (song > 0.0 && std::abs (song - perBar) > 0.01)
    {
        g.setColour (ui::amber);
        g.drawText ("THE SONG HAS " + juce::String (song, juce::approximatelyEqual (song, std::round (song)) ? 0 : 1) + " BEATS PER BAR", top, juce::Justification::centredLeft);
    }
    else
        g.drawText ("CLICK: ADD   DRAG: MOVE   DOUBLE-CLICK: REMOVE", top, juce::Justification::centredLeft);
}

DirigentEditor::DirigentEditor (DirigentProcessor& p)
    : AudioProcessorEditor (p), dirigentProcessor (p), arc (p, look),
      controls {{
          { "length", "LENGTH",        " bars", "How long the song is, from bar 1. The arc stretches along.", {}, {} },
          { "beats",  "BEATS PER BAR", "",      "In quarter notes: 4 for 4/4, 3 for 3/4 and for 6/8.", {}, {} },
          { "group",  "GROUP",         "",      "Plug-ins that are set to this letter follow this arc.", {}, {} },
      }}
{
    setLookAndFeel (&look);
    addAndMakeVisible (arc);

    for (auto& control : controls)
    {
        control.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        control.slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        control.slider.setTitle (control.caption);
        control.slider.setTooltip (control.tooltip);
        control.slider.onValueChange = [this] { repaint(); };
        control.attachment = std::make_unique<State::SliderAttachment> (p.parameters, control.id, control.slider);
        const auto* parameter = p.parameters.getParameter (control.id);
        control.slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
        addAndMakeVisible (control.slider);
    }
    conduct.setButtonText ("CONDUCT");
    conduct.setTooltip ("Off: all plug-ins play as if there were no arc. Handy to compare.");
    conduct.onStateChange = [this] { repaint(); };
    conductAttachment = std::make_unique<State::ButtonAttachment> (p.parameters, "conduct", conduct);
    addAndMakeVisible (conduct);

    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        presets[i].setButtonText (getArcPresets()[i].name);
        presets[i].onClick = [this, i] { arc.change (getArcPresets()[i].points); };
        addAndMakeVisible (presets[i]);
    }
    undo.setButtonText ("UNDO");
    undo.setTooltip ("Takes back the last change of the arc.");
    undo.onClick = [this] { arc.undo(); };
    addAndMakeVisible (undo);

    setSize (720, 460);
    timerCallback();
    startTimerHz (30);
}

DirigentEditor::~DirigentEditor() { setLookAndFeel (nullptr); }

void DirigentEditor::resized()
{
    auto area = shibui::LookAndFeel::rackContent (getLocalBounds()).reduced (20, 16);
    area.removeFromTop (42);

    auto row = area.removeFromTop (30);
    undo.setBounds (row.removeFromRight (80));
    const auto width = (row.getWidth() - 4 * 8) / 4;
    for (auto& button : presets)
    {
        button.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (8);
    }
    area.removeFromTop (12);
    arc.setBounds (area.removeFromTop (220));
    area.removeFromTop (8);

    const auto column = (area.getWidth() - 28) / 2;
    for (std::size_t i = 0; i < 4; i += 2)
    {
        auto line = area.removeFromTop (54);
        line.removeFromTop (24);
        controls[i].slider.setBounds (line.removeFromLeft (column).withHeight (26));
        auto right = line.removeFromRight (column).withHeight (26);
        if (i + 1 < controls.size())
            controls[i + 1].slider.setBounds (right);
        else
            conduct.setBounds (right.translated (0, -6));
    }
}

void DirigentEditor::paint (juce::Graphics& g)
{
    const auto content = shibui::LookAndFeel::drawRackUnit (g, getLocalBounds()).reduced (20, 16);

    auto header = content.withHeight (30);
    g.setColour (ui::text);
    g.setFont (look.displayFont (16.0f, 0.12f));
    g.drawText ("DIRIGENT", header, juce::Justification::centredLeft);

    const auto status = dirigentProcessor.status.load();
    const auto followers = dirigentProcessor.followers.load();
    const auto letter = dirigentProcessor.parameters.getParameter ("group")->getCurrentValueAsText();
    const auto text = status == DirigentProcessor::Status::taken        ? "ANOTHER DIRIGENT HAS GROUP " + letter
                    : status == DirigentProcessor::Status::noConnection ? juce::String ("NO CONNECTION")
                    : followers == 1                                    ? juce::String ("1 PLUG-IN FOLLOWS")
                                                                        : juce::String (followers) + " PLUG-INS FOLLOW";
    const auto isGood = status == DirigentProcessor::Status::live;
    auto cell = header.removeFromRight (260);
    g.setColour (isGood ? ui::muted : ui::amber);
    g.setFont (look.monoFont (10.0f, 0.12f));
    g.drawText (text, cell.removeFromRight (240), juce::Justification::centredRight);
    const auto textWidth = juce::GlyphArrangement::getStringWidth (look.monoFont (10.0f, 0.12f), text);
    shibui::LookAndFeel::drawLed (g, { (float) header.getRight() + 260.0f - textWidth - 14.0f, (float) header.getCentreY() },
                                  isGood ? ui::teal : ui::amber, isGood && followers == 0 ? 0.3f : 1.0f);

    for (auto& control : controls)
    {
        const auto caption = control.slider.getBounds().translated (0, -22).withHeight (20);
        const auto* parameter = dirigentProcessor.parameters.getParameter (control.id);
        g.setFont (look.monoFont (11.0f, 0.12f));
        g.setColour (ui::muted);
        g.drawText (control.caption, caption, juce::Justification::centredLeft);
        g.setFont (look.monoFont (14.0f));
        g.setColour (ui::orange);
        g.drawText (parameter->getCurrentValueAsText() + control.unit, caption, juce::Justification::centredRight);
    }
}

void DirigentEditor::paintOverChildren (juce::Graphics& g)
{
    const auto points = dirigentProcessor.getPoints();
    for (std::size_t i = 0; i < presets.size(); ++i)
        if (isSame (points, getArcPresets()[i].points))
        {
            g.setColour (ui::teal);
            g.drawRoundedRectangle (presets[i].getBounds().toFloat().reduced (0.5f), 3.0f, 1.5f);
        }
}

void DirigentEditor::timerCallback()
{
    undo.setEnabled (arc.canUndo());
    repaint();
}
