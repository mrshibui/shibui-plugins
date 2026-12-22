// SPDX-License-Identifier: GPL-3.0-only
// Shared look of the Shibui plug-ins: the dark "Rack" theme of music-tools.shibui.nl.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace shibui
{

namespace colours
{
    const juce::Colour faceTop    { 0xff1c1f25 };
    const juce::Colour faceBottom { 0xff16181d };
    const juce::Colour ear        { 0xff121418 };
    const juce::Colour display    { 0xff050d0c };
    const juce::Colour text       { 0xffe9e9e6 };
    const juce::Colour textSoft   { 0xffb9bcc3 };
    const juce::Colour muted      { 0xff8a8f99 };
    const juce::Colour teal       { 0xff3fe0bd };
    const juce::Colour lcd        { 0xff62f0cf };
    const juce::Colour lcdDim     { 0xff5a9e8e };
    const juce::Colour orange     { 0xffe8953a };
    const juce::Colour amber      { 0xffffb547 };
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Font displayFont (float height, float tracking = 0.08f) const;
    juce::Font monoFont (float height, float tracking = 0.0f) const;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 9; }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return monoFont (11.0f, 0.14f); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;

    // Rack-unit background with ears and screws. Returns the area between the ears.
    static juce::Rectangle<int> drawRackUnit (juce::Graphics&, juce::Rectangle<int> bounds);
    static juce::Rectangle<int> rackContent (juce::Rectangle<int> bounds) { return bounds.reduced (earWidth, 0); }
    static void drawDisplay (juce::Graphics&, juce::Rectangle<int> bounds);
    static void drawLed (juce::Graphics&, juce::Point<float> centre, juce::Colour, float brightness);

    static constexpr int earWidth = 30;

private:
    juce::Typeface::Ptr michroma, jetBrainsMono;
};

} // namespace shibui
