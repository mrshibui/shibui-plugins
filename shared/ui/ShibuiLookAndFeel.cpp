// SPDX-License-Identifier: GPL-3.0-only
#include "ShibuiLookAndFeel.h"
#include <ShibuiFonts.h>

namespace shibui
{

LookAndFeel::LookAndFeel()
    : michroma (juce::Typeface::createSystemTypefaceFor (ShibuiFonts::MichromaRegular_ttf, ShibuiFonts::MichromaRegular_ttfSize)),
      jetBrainsMono (juce::Typeface::createSystemTypefaceFor (ShibuiFonts::JetBrainsMonoMedium_ttf, ShibuiFonts::JetBrainsMonoMedium_ttfSize))
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::faceBottom);
    setColour (juce::Label::textColourId, colours::textSoft);
    setColour (juce::ToggleButton::textColourId, colours::textSoft);
    setColour (juce::TextButton::textColourOffId, colours::textSoft);
    setColour (juce::TextButton::textColourOnId, colours::text);
}

juce::Font LookAndFeel::displayFont (float height, float tracking) const
{
    return juce::Font (juce::FontOptions (michroma).withHeight (height)).withExtraKerningFactor (tracking);
}

juce::Font LookAndFeel::monoFont (float height, float tracking) const
{
    return juce::Font (juce::FontOptions (jetBrainsMono).withHeight (height)).withExtraKerningFactor (tracking);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                    float pos, float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto centreY = (float) y + (float) height * 0.5f;
    const auto track = juce::Rectangle<float> ((float) x, centreY - 3.0f, (float) width, 6.0f);

    g.setColour (colours::display);
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (track, 2.0f, 1.0f);
    g.setColour (colours::teal.withAlpha (slider.isEnabled() ? 0.85f : 0.3f));
    g.fillRoundedRectangle (track.withRight (pos).reduced (0.0f, 1.5f), 1.0f);

    const auto cap = juce::Rectangle<float> (14.0f, 24.0f).withCentre ({ pos, centreY });
    g.setGradientFill ({ juce::Colour (0xff3a3f49), 0.0f, cap.getY(), juce::Colour (0xff1f2228), 0.0f, cap.getBottom(), false });
    g.fillRoundedRectangle (cap, 2.5f);
    g.setColour (slider.hasKeyboardFocus (false) ? colours::teal : juce::Colours::black);
    g.drawRoundedRectangle (cap, 2.5f, 1.0f);
    g.setColour (colours::lcd);
    g.fillRect (cap.withSizeKeepingCentre (2.0f, 14.0f));
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    const auto on = button.getToggleState();
    auto area = button.getLocalBounds();
    const auto box = area.removeFromLeft (36).withSizeKeepingCentre (34, 18).toFloat();

    g.setColour (on ? colours::teal.withAlpha (0.28f) : colours::display);
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (button.hasKeyboardFocus (false) ? colours::teal : juce::Colours::black);
    g.drawRoundedRectangle (box, 3.0f, 1.0f);
    const auto knob = juce::Rectangle<float> (13.0f, 12.0f).withCentre ({ on ? box.getRight() - 9.5f : box.getX() + 9.5f, box.getCentreY() });
    g.setColour (on ? colours::lcd : colours::muted);
    g.fillRoundedRectangle (knob, 2.0f);

    g.setColour (highlighted || on ? colours::text : colours::textSoft);
    g.setFont (monoFont (13.0f));
    g.drawText (button.getButtonText(), area.withTrimmedLeft (10), juce::Justification::centredLeft, true);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
{
    const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto lift = down ? -0.1f : (highlighted ? 0.12f : 0.0f);
    g.setGradientFill ({ juce::Colour (0xff262a31).brighter (lift), 0.0f, area.getY(),
                         juce::Colour (0xff1b1e24).brighter (lift), 0.0f, area.getBottom(), false });
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (button.hasKeyboardFocus (false) ? colours::teal : juce::Colours::black);
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
}

juce::Rectangle<int> LookAndFeel::drawRackUnit (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    g.setGradientFill ({ colours::faceTop, 0.0f, (float) bounds.getY(), colours::faceBottom, 0.0f, (float) bounds.getBottom(), false });
    g.fillRect (bounds);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (bounds.withHeight (1));

    const auto drawEar = [&g] (juce::Rectangle<int> ear, bool left)
    {
        g.setColour (colours::ear);
        g.fillRect (ear);
        g.setColour (juce::Colours::black);
        g.fillRect (left ? ear.withLeft (ear.getRight() - 1) : ear.withWidth (1));

        for (const auto cy : { ear.getY() + 17, ear.getBottom() - 17 })
        {
            const auto screw = juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ (float) ear.getCentreX(), (float) cy });
            g.setGradientFill ({ juce::Colour (0xffd6d9de), screw.getX() + 4.0f, screw.getY() + 3.0f,
                                 juce::Colour (0xff43474f), screw.getRight(), screw.getBottom(), true });
            g.fillEllipse (screw);
            g.setColour (juce::Colour (0xff25282e));
            g.fillRect (screw.withSizeKeepingCentre (7.0f, 1.6f));
            g.fillRect (screw.withSizeKeepingCentre (1.6f, 7.0f));
        }
    };
    drawEar (bounds.withWidth (earWidth), true);
    drawEar (bounds.withLeft (bounds.getRight() - earWidth), false);
    return rackContent (bounds);
}

void LookAndFeel::drawDisplay (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto area = bounds.toFloat().reduced (0.5f);
    g.setGradientFill ({ juce::Colour (0xff030807), 0.0f, area.getY(), colours::display, 0.0f, area.getBottom(), false });
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
}

void LookAndFeel::drawLed (juce::Graphics& g, juce::Point<float> centre, juce::Colour colour, float brightness)
{
    g.setColour (colour.withAlpha (0.25f * brightness));
    g.fillEllipse (juce::Rectangle<float> (15.0f, 15.0f).withCentre (centre));
    g.setColour (juce::Colour (0xff23262b).interpolatedWith (colour, brightness));
    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (centre));
}

} // namespace shibui
