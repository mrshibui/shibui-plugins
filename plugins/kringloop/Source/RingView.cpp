// SPDX-License-Identifier: GPL-3.0-only
#include "RingView.h"

namespace ui = shibui::colours;

namespace kringloop
{

// The sizes of the web version, on a square of 600.
static float outerRadius (int ring) { return 276.0f - 50.0f * (float) ring; }
constexpr float ringWidth = 38.0f, centreRadius = 80.0f;
constexpr auto turn = juce::MathConstants<float>::twoPi;

RingView::RingView (KringloopProcessor& p, const shibui::LookAndFeel& l) : processor (p), look (l)
{
    setTitle ("Rings");
    setTool (Tool::onOff);
}

void RingView::setTool (Tool t)
{
    tool = t;
    const char* tips[] = { "Click or drag across cells to switch steps on or off.",
                           "Drag up or down on a step to change how loud it is.",
                           "Drag up or down on a step to change the chance that it plays.",
                           "Click a step to repeat it 1 to 4 times. Right-click goes back.",
                           "Click a step to play it only on some turns: 1:4 is the first of every four. Right-click goes back.",
                           "Drag up or down on a step to change its pitch. The ring needs a scale for this." };
    setTooltip (tips[(int) t]);
    repaint();
}

void RingView::show (const Scene& s, int index, KringloopProcessor::Display d)
{
    scene = s;
    sceneIndex = index;
    display = d;
    repaint();
}

RingView::Cell RingView::findCell (juce::Point<float> position) const
{
    const auto offset = position - getLocalBounds().toFloat().getCentre();
    const auto radius = offset.getDistanceFromOrigin() / scaled (1.0f);
    for (int r = 0; r < numRings; ++r)
        if (radius <= outerRadius (r) + 6.0f && radius > outerRadius (r) - ringWidth - 6.0f)
        {
            const auto angle = std::atan2 (offset.x, -offset.y) / turn;      // 0 is at the top, clockwise
            const auto length = (int) scene.rings[(size_t) r].length;
            return { r, juce::jlimit (0, length - 1, (int) std::floor ((angle < 0 ? angle + 1.0f : angle) * (float) length)) };
        }
    return {};
}

juce::Path RingView::makeCell (int ring, int step, float fill) const
{
    const auto centre = getLocalBounds().toFloat().getCentre();
    const auto length = (float) scene.rings[(size_t) ring].length;
    const auto inner = scaled (outerRadius (ring) - ringWidth), outer = inner + scaled (ringWidth) * fill;
    const auto gap = scaled (1.5f);
    const auto start = (float) step / length * turn, end = (float) (step + 1) / length * turn;

    juce::Path path;
    path.addCentredArc (centre.x, centre.y, outer, outer, 0.0f, start + gap / outer, end - gap / outer, true);
    path.addCentredArc (centre.x, centre.y, inner, inner, 0.0f, end - gap / inner, start + gap / inner, false);
    path.closeSubPath();
    return path;
}

void RingView::paint (juce::Graphics& g)
{
    const auto centre = getLocalBounds().toFloat().getCentre();
    const auto playingHere = display.playing && display.scene == sceneIndex;

    for (int r = 0; r < numRings; ++r)
    {
        const auto& ring = scene.rings[(size_t) r];
        const auto colour = scene.isSilent (r) ? ringColours[r].withMultipliedSaturation (0.25f).withMultipliedAlpha (0.45f) : ringColours[r];
        const auto turns = juce::jmax (0.0, display.beat) / (ring.stepBeats() * ring.length);
        const auto phase = (float) (turns - std::floor (turns));
        const auto now = playingHere ? (int) (phase * (float) ring.length) : -1;

        for (int k = 0; k < ring.length; ++k)
        {
            const auto& step = ring.steps[(size_t) k];
            const auto cell = makeCell (r, k);
            g.setColour (k == now ? juce::Colour (0xff3a3f49) : juce::Colour (0xff22252b));
            g.fillPath (cell);
            if (! step.on)
                continue;

            const auto bright = k == now ? 0.35f : 0.0f;
            const auto valueTool = tool == Tool::velocity || tool == Tool::chance || tool == Tool::pitch;
            if (valueTool)
            {
                const auto value = tool == Tool::velocity ? step.velocity * 0.01f : tool == Tool::chance ? step.chance * 0.01f
                                                          : (float) (step.degree + 1) / (float) (maxDegree + 1);
                g.setColour (colour.withMultipliedAlpha (0.25f));
                g.fillPath (cell);
                g.setColour (colour.brighter (bright));
                g.fillPath (makeCell (r, k, juce::jmax (0.06f, value)));
            }
            else
            {
                g.setColour (colour.brighter (bright).withMultipliedAlpha ((0.4f + 0.6f * step.velocity * 0.01f) * (step.chance < 100 ? 0.6f : 1.0f)));
                g.fillPath (cell);
            }

            const auto middle = centre.getPointOnCircumference (scaled (outerRadius (r) - ringWidth * 0.5f),
                                                                ((float) k + 0.5f) / (float) ring.length * turn);
            const auto label = tool == Tool::velocity ? juce::String (step.velocity)
                             : tool == Tool::chance ? juce::String (step.chance)
                             : tool == Tool::pitch ? (ring.scale == 0 ? juce::String() : juce::MidiMessage::getMidiNoteName (ring.noteFor (step), true, true, 3))
                             : tool == Tool::condition ? juce::String (conditions[step.condition].name)
                             : tool == Tool::ratchet || step.ratchet > 1 ? (step.ratchet > 1 ? "x" + juce::String (step.ratchet) : juce::String())
                             : juce::String (conditions[step.condition].name);
            if (label.isNotEmpty())
            {
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRoundedRectangle (juce::Rectangle<float> (6.0f + 6.2f * (float) label.length(), 14.0f).withCentre (middle), 3.0f);
                g.setColour (juce::Colours::white);
                g.setFont (look.monoFont (10.0f));
                g.drawText (label, juce::Rectangle<float> (40.0f, 14.0f).withCentre (middle), juce::Justification::centred, false);
            }
        }

        // Each ring has its own hand: the rings turn at different speeds.
        const auto hand = (playingHere ? phase : 0.0f) * turn;
        g.setColour (playingHere ? juce::Colours::white : ui::muted.withAlpha (0.6f));
        g.drawLine ({ centre.getPointOnCircumference (scaled (outerRadius (r) - ringWidth - 4.0f), hand),
                      centre.getPointOnCircumference (scaled (outerRadius (r) + 4.0f), hand) }, playingHere ? 2.0f : 1.0f);
    }

    const auto screen = juce::Rectangle<float> (scaled (2.0f * centreRadius - 12.0f), scaled (2.0f * centreRadius - 12.0f)).withCentre (centre);
    g.setColour (ui::display);
    g.fillEllipse (screen);
    g.setColour (juce::Colours::black);
    g.drawEllipse (screen, 1.0f);

    const auto line = [&] (const juce::String& text, float dy, float size, juce::Colour colour)
    {
        g.setColour (colour);
        g.setFont (look.monoFont (size));
        g.drawText (text, juce::Rectangle<float> (screen.getWidth(), size + 4.0f).withCentre (centre.translated (0.0f, dy)), juce::Justification::centred, false);
    };
    if (pressed.ring >= 0)
    {
        line ("RING " + juce::String (pressed.ring + 1) + " / " + juce::String (pressed.step + 1), -20.0f, 9.0f, ui::lcdDim);
        line (describe (pressed), 2.0f, 17.0f, ui::lcd);
    }
    else
    {
        const auto cycle = scene.cycleInSixteenths();
        line ("FULL CYCLE", -24.0f, 8.0f, ui::lcdDim);
        line (cycle % 16 == 0 ? juce::String (cycle / 16) : juce::String (cycle), 0.0f, 24.0f, ui::lcd);
        line (cycle == 16 ? "bar" : cycle % 16 == 0 ? "bars" : "sixteenths", 23.0f, 9.0f, ui::lcdDim);
    }
}

juce::String RingView::describe (Cell cell) const
{
    const auto& ring = scene.rings[(size_t) cell.ring];
    const auto& step = ring.steps[(size_t) juce::jmin (cell.step, ring.length - 1)];
    switch (tool)
    {
        case Tool::onOff:     return step.on ? "on" : "off";
        case Tool::velocity:  return juce::String (step.velocity) + "%";
        case Tool::chance:    return juce::String (step.chance) + "%";
        case Tool::ratchet:   return "x" + juce::String (step.ratchet);
        case Tool::condition: return step.condition == 0 ? juce::String ("always") : juce::String (conditions[step.condition].name);
        case Tool::pitch:     return ring.scale == 0 ? juce::String ("no scale") : juce::MidiMessage::getMidiNoteName (ring.noteFor (step), true, true, 3);
    }
    return {};
}

void RingView::change (Cell cell, const std::function<void (Step&, Ring&)>& function)
{
    const auto index = sceneIndex;
    processor.edit ("cells" + juce::String (gesture), [&] (Document& doc)
    {
        auto& ring = doc.scenes[(size_t) index].rings[(size_t) cell.ring];
        if (cell.step < ring.length)
            function (ring.steps[(size_t) cell.step], ring);
    });
    scene = processor.getDocument().scenes[(size_t) index];
    repaint();
}

void RingView::mouseDown (const juce::MouseEvent& e)
{
    pressed = findCell (e.position);
    if (pressed.ring < 0)
        return;
    ++gesture;
    lastPainted = pressed;
    pressedStep = scene.rings[(size_t) pressed.ring].steps[(size_t) pressed.step];
    paintOn = ! pressedStep.on;
    if (onSelect)
        onSelect (pressed.ring);

    const auto direction = e.mods.isPopupMenu() ? -1 : 1;
    if (tool == Tool::onOff)
        change (pressed, [this] (Step& s, Ring& r) { s.on = paintOn; r.edited = true; });
    else if (tool == Tool::ratchet)
        change (pressed, [=] (Step& s, Ring& r) { r.edited = r.edited || ! s.on; s.on = 1; s.ratchet = (std::uint8_t) ((s.ratchet - 1 + direction + 4) % 4 + 1); });
    else if (tool == Tool::condition)
        change (pressed, [=] (Step& s, Ring& r) { r.edited = r.edited || ! s.on; s.on = 1; s.condition = (std::uint8_t) ((s.condition + direction + numConditions) % numConditions); });
    repaint();
}

void RingView::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed.ring < 0)
        return;

    if (tool == Tool::onOff)
    {
        const auto cell = findCell (e.position);
        if (cell.ring != pressed.ring || cell == lastPainted)
            return;
        lastPainted = pressed = cell;
        change (cell, [this] (Step& s, Ring& r) { s.on = paintOn; r.edited = true; });
        return;
    }

    const auto up = -e.getDistanceFromDragStartY();
    const auto moved = [up] (int start, int perPixels, int low, int high) { return (std::uint8_t) juce::jlimit (low, high, start + up / perPixels); };
    if (tool == Tool::velocity)
        change (pressed, [&] (Step& s, Ring&) { s.velocity = moved (pressedStep.velocity, 1, 2, 100); });
    else if (tool == Tool::chance)
        change (pressed, [&] (Step& s, Ring&) { s.chance = moved (pressedStep.chance, 1, 2, 100); });
    else if (tool == Tool::pitch)
        change (pressed, [&] (Step& s, Ring&) { s.degree = moved (pressedStep.degree, 8, 0, maxDegree); });
}

void RingView::mouseUp (const juce::MouseEvent&)
{
    pressed = {};
    repaint();
}

} // namespace kringloop
