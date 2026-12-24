// SPDX-License-Identifier: GPL-3.0-only
// The four rings as a circle. Click or drag on a cell to edit it with the chosen tool.
#pragma once

#include "PluginProcessor.h"
#include "ShibuiLookAndFeel.h"

namespace kringloop
{

const juce::Colour ringColours[numRings] { juce::Colour (0xffff5e57), juce::Colour (0xffffb547), juce::Colour (0xff2ee6b6), juce::Colour (0xff9b7bff) };

enum class Tool { onOff, velocity, chance, ratchet, condition, pitch };

class RingView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    RingView (KringloopProcessor&, const shibui::LookAndFeel&);

    void setTool (Tool);
    void show (const Scene&, int sceneIndex, KringloopProcessor::Display);

    std::function<void (int ring)> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Cell { int ring = -1, step = -1; bool operator== (const Cell&) const = default; };

    Cell findCell (juce::Point<float>) const;
    juce::Path makeCell (int ring, int step, float fill = 1.0f) const;
    void change (Cell, const std::function<void (Step&, Ring&)>&);
    juce::String describe (Cell) const;
    float scaled (float size) const { return size * (float) getWidth() / 600.0f; }

    KringloopProcessor& processor;
    const shibui::LookAndFeel& look;
    Scene scene;
    int sceneIndex = 0;
    KringloopProcessor::Display display {};
    Tool tool = Tool::onOff;

    Cell pressed, lastPainted;
    Step pressedStep;
    bool paintOn = false;
    int gesture = 0;
};

} // namespace kringloop
