// Hardware-style controls for the PANEL view, drawn to match the design canvas.
#pragma once

#include "ui/Theme.h"
#include <functional>

namespace panel
{
    /** Round button with a lit state and its label printed below it, like the hardware. */
    class RoundButton final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        enum class Light { Off, On, Dim, Blink };

        RoundButton (juce::String labelText = {}, float diameterPx = 52.0f)
            : label (std::move (labelText)), diameter (diameterPx) {}

        juce::String label;
        juce::String altLabel;          // white SHIFT label under step buttons
        juce::String number;            // small mono number under step / bar buttons
        float diameter;
        juce::Colour litColour = theme::accent, litRing = theme::accentRing;
        juce::Colour labelColour = theme::label;
        juce::Colour offColour = theme::buttonOff, offRing = theme::ringOff;
        bool numberBeside = false;      // BAR buttons: number to the right
        bool whiteRing = false;         // playhead / selected step

        void setLight (Light l) { if (l != light) { light = l; repaint(); } }
        Light getLight() const { return light; }
        void setBlinkPhase (bool on) { if (light == Light::Blink && on != blinkOn) { blinkOn = on; repaint(); } else blinkOn = on; }

        std::function<void (const juce::ModifierKeys&)> onPress;
        std::function<void()> onRelease;

        juce::Rectangle<float> circleBounds() const
        {
            const float x = numberBeside ? 0.0f : (getWidth() - diameter) * 0.5f;
            return { x + 1.0f, 1.0f, diameter - 2.0f, diameter - 2.0f };
        }

        void paint (juce::Graphics& g) override
        {
            const auto c = circleBounds();
            const bool lit = light == Light::On || (light == Light::Blink && blinkOn);
            const bool dim = light == Light::Dim;

            if (lit)
            {
                // glow
                for (int i = 3; i >= 1; --i)
                {
                    g.setColour (litColour.withAlpha (0.12f));
                    g.fillEllipse (c.expanded ((float) i * 2.5f));
                }
            }
            g.setColour (lit ? litColour : (dim ? litColour.withAlpha (0.28f).overlaidWith (offColour.withAlpha (0.55f)) : offColour));
            g.fillEllipse (c);
            g.setColour (whiteRing ? theme::text : (lit ? litRing : offRing));
            g.drawEllipse (c.reduced (1.0f), whiteRing ? 2.4f : 2.0f);

            if (isMouseButtonDown())
            {
                g.setColour (juce::Colours::black.withAlpha (0.18f));
                g.fillEllipse (c);
            }

            float y = c.getBottom() + 6.0f;
            if (numberBeside)
            {
                g.setColour (theme::muted);
                g.setFont (theme::mono (11.0f));
                g.drawText (number, juce::Rectangle<float> (c.getRight() + 4.0f, c.getY(), 20.0f, c.getHeight()),
                            juce::Justification::centredLeft);
                return;
            }
            if (number.isNotEmpty())
            {
                g.setColour (theme::muted);
                g.setFont (theme::mono (11.0f));
                g.drawText (number, juce::Rectangle<float> (0.0f, y, (float) getWidth(), 13.0f), juce::Justification::centred);
                y += 16.0f;
            }
            if (label.isNotEmpty())
            {
                g.setColour (labelColour);
                g.setFont (theme::ui (12.0f, true));
                auto lines = juce::StringArray::fromLines (label);
                for (auto& line : lines)
                {
                    g.drawText (line, juce::Rectangle<float> (-10.0f, y, getWidth() + 20.0f, 14.0f), juce::Justification::centred);
                    y += 14.0f;
                }
            }
            if (altLabel.isNotEmpty())
            {
                g.setFont (theme::ui (9.0f, true));
                const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), altLabel) + 7.0f;
                auto r = juce::Rectangle<float> ((getWidth() - w) * 0.5f, y + 1.0f, w, 12.0f);
                g.setColour (theme::text);
                g.fillRoundedRectangle (r, 2.0f);
                g.setColour (juce::Colour (0xff120a1f));
                g.drawText (altLabel, r, juce::Justification::centred);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            repaint();
            if (onPress) onPress (e.mods);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            repaint();
            if (onRelease) onRelease();
        }

        bool hitTest (int x, int y) override
        {
            return circleBounds().expanded (4.0f).contains ((float) x, (float) y)
                || (y > circleBounds().getBottom() && y < getHeight());
        }

    private:
        Light light = Light::Off;
        bool blinkOn = true;
    };

    /** A wide button for one of the step buttons' SHIFT functions (KIT, MORPH, ...): the same as
        SHIFT + that step, in one click. Lit while its page is shown. */
    class FnButton final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        juce::String label, number;
        bool lit = false;
        bool available = true;          // false: the function isn't in Elixir yet (drawn faded)
        std::function<void()> onPress;

        void setLit (bool l) { if (l != lit) { lit = l; repaint(); } }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            if (lit)
            {
                for (int i = 3; i >= 1; --i)
                {
                    g.setColour (theme::accent.withAlpha (0.10f));
                    g.fillRoundedRectangle (r.expanded ((float) i * 2.0f), 9.0f + (float) i * 2.0f);
                }
            }
            g.setColour (lit ? theme::accent : theme::buttonOff);
            g.fillRoundedRectangle (r, 9.0f);
            g.setColour (lit ? theme::accentRing : theme::ringOff);
            g.drawRoundedRectangle (r.reduced (1.0f), 9.0f, 2.0f);
            if (isMouseButtonDown())
            {
                g.setColour (juce::Colours::black.withAlpha (0.18f));
                g.fillRoundedRectangle (r, 9.0f);
            }

            const auto textColour = lit ? juce::Colour (0xff120a1f) : (available ? theme::text : theme::muted.withAlpha (0.6f));
            auto inner = r.reduced (10.0f, 0.0f);
            g.setColour (lit ? textColour.withAlpha (0.7f) : theme::muted);
            g.setFont (theme::mono (11.0f));
            g.drawText (number, inner.removeFromLeft (18.0f), juce::Justification::centredLeft);
            g.setColour (textColour);
            g.setFont (theme::ui (14.0f, true));
            g.drawFittedText (label, inner.toNearestInt(), juce::Justification::centred, 1, 0.8f);
        }

        void mouseDown (const juce::MouseEvent&) override { repaint(); if (onPress) onPress(); }
        void mouseUp (const juce::MouseEvent&) override { repaint(); }
    };

    /** One of the 4 knobs under the display. It has no value of its own: the PANEL tells it where to
        point and turns drags into steps for whatever parameter the display shows above it. */
    class Knob final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        float position = 0.0f;           // 0..1, for drawing
        bool enabled = true;
        juce::String ccTag;              // MIDI LEARN tag (Milestone 6 step 3)

        std::function<void()> onDragStart, onDragEnd, onReset;
        std::function<void (float pixels)> onDrag;      // + = up / clockwise

        void setPosition (float p) { p = juce::jlimit (0.0f, 1.0f, p); if (std::abs (p - position) > 1.0e-4f) { position = p; repaint(); } }

        void paint (juce::Graphics& g) override
        {
            const float size = (float) juce::jmin (getWidth(), getHeight());
            auto r = juce::Rectangle<float> (size, size).withCentre (getLocalBounds().toFloat().getCentre());
            const float s = size / 64.0f;
            g.setColour (theme::surface);
            g.fillEllipse (r.reduced (3.0f * s));
            g.setColour (juce::Colour (0xff433d50));
            g.drawEllipse (r.reduced (3.0f * s), 2.0f * s);
            g.setColour (juce::Colour (0xff332e3e));
            g.fillEllipse (r.reduced (11.0f * s));

            if (! enabled)
                return;
            const float angle = juce::degreesToRadians (-135.0f + 270.0f * position);
            const auto c = r.getCentre();
            const juce::Point<float> tip (c.x + std::sin (angle) * 18.0f * s, c.y - std::cos (angle) * 18.0f * s);
            g.setColour (theme::glow);
            g.drawLine ({ c, tip }, 4.0f * s);
            g.fillEllipse (juce::Rectangle<float> (4.0f * s, 4.0f * s).withCentre (c));
        }

        std::function<void()> onRightClick;

        void mouseDown (const juce::MouseEvent& e) override
        {
            popupClick = e.mods.isPopupMenu();
            if (popupClick)
            {
                if (onRightClick) onRightClick();
                return;
            }
            lastY = e.position.y;
            if (enabled && onDragStart) onDragStart();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! enabled || popupClick) return;
            const float dy = lastY - e.position.y;
            lastY = e.position.y;
            if (onDrag) onDrag (e.mods.isShiftDown() ? dy * 0.2f : dy);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (enabled && ! popupClick && onDragEnd) onDragEnd();
        }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            if (enabled && onReset) onReset();
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            if (! enabled || ! onDrag) return;
            if (onDragStart) onDragStart();
            onDrag ((w.deltaY > 0 ? 1.0f : -1.0f) * stepPixels);
            if (onDragEnd) onDragEnd();
        }

        float stepPixels = 6.0f;   // set by the PANEL so one wheel notch = one value step

    private:
        float lastY = 0.0f;
        bool popupClick = false;
    };

    /** The big ENCODER: turn (drag or wheel) to move the cursor or change the value; click to toggle edit. */
    class Encoder final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        std::function<void (int steps)> onTurn;
        std::function<void()> onClick;

        void paint (juce::Graphics& g) override
        {
            const float size = (float) juce::jmin (getWidth(), getHeight());
            auto r = juce::Rectangle<float> (size, size).withCentre (getLocalBounds().toFloat().getCentre());
            const float s = size / 128.0f;
            g.setColour (juce::Colour (0xff15121b));
            g.fillEllipse (r.reduced (2.0f * s));
            g.setColour (juce::Colour (0xff433d50));
            g.drawEllipse (r.reduced (2.0f * s), 2.0f * s);
            g.setColour (juce::Colour (0xff2a2633));
            g.fillEllipse (r.reduced (12.0f * s));
            g.setColour (juce::Colour (0xff363143));
            g.fillEllipse (r.reduced (20.0f * s));
            const auto c = r.getCentre();
            const float a = rotation;
            g.setColour (theme::glow);
            g.fillEllipse (juce::Rectangle<float> (10.0f * s, 10.0f * s)
                               .withCentre ({ c.x + std::sin (a) * 34.0f * s, c.y - std::cos (a) * 34.0f * s }));
        }

        void mouseDown (const juce::MouseEvent& e) override { lastY = e.position.y; accum = 0.0f; moved = false; }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            accum += lastY - e.position.y;
            lastY = e.position.y;
            while (std::abs (accum) >= 14.0f)
            {
                const int dir = accum > 0 ? 1 : -1;
                accum -= (float) dir * 14.0f;
                turn (dir);
                moved = true;
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! moved && e.mouseWasClicked() && onClick)
                onClick();
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            turn (w.deltaY > 0 ? 1 : -1);
        }

    private:
        void turn (int dir)
        {
            rotation += (float) dir * 0.26f;
            repaint();
            if (onTurn) onTurn (dir);
        }

        float rotation = 0.0f, lastY = 0.0f, accum = 0.0f;
        bool moved = false;
    };

    /** A fader that hands right-clicks (MIDI Learn menu) to the PANEL instead of moving. */
    class Fader final : public juce::Slider
    {
    public:
        std::function<void()> onRightClick;

        void mouseDown (const juce::MouseEvent& e) override
        {
            popupClick = e.mods.isPopupMenu();
            if (popupClick) { if (onRightClick) onRightClick(); return; }
            juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! popupClick) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (! popupClick) juce::Slider::mouseUp (e); }

    private:
        bool popupClick = false;
    };

    /** VOLUME fader drawing (a juce::Slider with this look, attached to the fader parameter). */
    class FaderLook final : public juce::LookAndFeel_V4
    {
    public:
        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float, float,
                               juce::Slider::SliderStyle, juce::Slider&) override
        {
            const float cx = x + w * 0.5f;
            const float capH = 28.0f;
            const float top = (float) y + capH * 0.5f, bottom = (float) (y + h) - capH * 0.5f;
            auto track = juce::Rectangle<float> (cx - 4.0f, (float) y, 8.0f, (float) h);
            g.setColour (juce::Colour (0xff0d0b11));
            g.fillRoundedRectangle (track, 4.0f);
            const float pos = juce::jlimit (top, bottom, sliderPos);
            g.setColour (juce::Colour (0xff6b3fb3));
            g.fillRoundedRectangle (track.withTop (pos), 4.0f);

            auto cap = juce::Rectangle<float> (cx - 24.0f, pos - capH * 0.5f, 48.0f, capH);
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 6.0f);
            g.setColour (juce::Colour (0xffd9d3e6));
            g.fillRoundedRectangle (cap, 6.0f);
            g.setColour (juce::Colour (0xff8a8399));
            g.drawRoundedRectangle (cap, 6.0f, 1.0f);
            g.setColour (juce::Colour (0xff3a2d52));
            g.fillRect (cap.reduced (7.0f, 13.0f));
        }

        int getSliderThumbRadius (juce::Slider&) override { return 14; }
    };

    /** What the display shows. */
    struct DisplayContent
    {
        juce::String titleLeft, titleRight;
        std::array<juce::String, 4> labels, values;
        int cursor = -1;            // highlighted column, -1 = none
        bool edit = false;          // edit mode: the cursor's value is boxed
        juce::String message;       // replaces the 4 columns when set (2 lines max, '\n')
        std::array<juce::String, 4> status;
        bool recording = false;
    };

    class Display final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        DisplayContent content;
        std::function<void()> onRightClick;
        void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onRightClick) onRightClick(); }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (theme::display);
            g.fillRoundedRectangle (r, 10.0f);
            // inner glow
            juce::ColourGradient glowGrad (theme::accent.withAlpha (0.16f), r.getCentreX(), r.getY(),
                                           theme::accent.withAlpha (0.0f), r.getCentreX(), r.getY() + 40.0f, false);
            g.setGradientFill (glowGrad);
            g.fillRoundedRectangle (r.reduced (3.0f), 8.0f);
            g.setColour (theme::displayEdge);
            g.drawRoundedRectangle (r.reduced (1.5f), 10.0f, 3.0f);

            auto in = r.reduced (20.0f, 14.0f);
            auto title = in.removeFromTop (28.0f);
            g.setFont (theme::mono (22.0f, true));
            g.setColour (theme::glow);
            g.drawText (content.titleLeft, title, juce::Justification::centredLeft);
            g.setFont (theme::mono (content.titleRight.length() > 14 ? 16.0f : 22.0f, true));
            g.drawText (content.titleRight, title, juce::Justification::centredRight);

            auto statusRow = in.removeFromBottom (24.0f);
            g.setColour (theme::displayEdge);
            g.fillRect (statusRow.getX(), statusRow.getY(), statusRow.getWidth(), 1.0f);
            g.setFont (theme::mono (13.0f));
            const float sw = statusRow.getWidth() / 4.0f;
            for (int i = 0; i < 4; ++i)
            {
                g.setColour (i == 0 && content.recording ? theme::rec : theme::glowDim);
                g.drawText (content.status[(size_t) i], statusRow.withX (statusRow.getX() + i * sw).withWidth (sw).withTrimmedTop (6.0f),
                            i == 0 ? juce::Justification::centredLeft
                                   : (i == 3 ? juce::Justification::centredRight : juce::Justification::centred));
            }

            in.removeFromBottom (6.0f);
            if (content.message.isNotEmpty())
            {
                g.setColour (theme::glow);
                g.setFont (theme::mono (19.0f, true));
                g.drawFittedText (content.message, in.toNearestInt(), juce::Justification::centredLeft, 3);
                return;
            }

            const float cw = in.getWidth() / 4.0f;
            for (int i = 0; i < 4; ++i)
            {
                auto col = in.withX (in.getX() + i * cw).withWidth (cw - 8.0f);
                const bool sel = content.cursor == i;
                if (sel)
                {
                    g.setColour (theme::accent.withAlpha (content.edit ? 0.35f : 0.18f));
                    g.fillRoundedRectangle (col.expanded (5.0f, 3.0f), 5.0f);
                    if (content.edit)
                    {
                        g.setColour (theme::glow);
                        g.drawRoundedRectangle (col.expanded (5.0f, 3.0f), 5.0f, 1.5f);
                    }
                }
                auto lab = col.removeFromTop (20.0f);
                g.setColour (sel ? theme::glow : theme::glowDim);
                g.setFont (theme::mono (15.0f));
                g.drawText (content.labels[(size_t) i], lab, juce::Justification::centredLeft);

                const auto& v = content.values[(size_t) i];
                g.setColour (theme::glow);
                const float fs = v.length() <= 4 ? 30.0f : (v.length() <= 6 ? 22.0f : 16.0f);
                g.setFont (theme::mono (fs, true));
                g.drawFittedText (v, col.toNearestInt(), juce::Justification::centredLeft, 2, 0.8f);
            }
        }
    };
}
