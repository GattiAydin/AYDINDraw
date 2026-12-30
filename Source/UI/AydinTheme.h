#pragma once

#include "../Core/EffectTypes.h"
#include <JuceHeader.h>

namespace aydin
{

namespace Theme
{
    inline const juce::Colour bgMain       { 0xFF0B0D12 };
    inline const juce::Colour bgHeader     { 0xFF10131A };
    inline const juce::Colour bgTray       { 0xFF0A0C11 };
    inline const juce::Colour bgWell       { 0xFF07090D };
    inline const juce::Colour bgCard       { 0xFF13161F };
    inline const juce::Colour bgCardHover  { 0xFF191D29 };
    inline const juce::Colour bgPill       { 0xFF181C26 };
    inline const juce::Colour bgPillHover  { 0xFF222836 };
    inline const juce::Colour ledRed       { 0xFFFF2A3B };
    inline const juce::Colour ledRedSoft   { 0xFFFF4D5E };
    inline const juce::Colour borderSubtle { 0x12FFFFFF };
    inline const juce::Colour borderSoft   { 0x22FFFFFF };
    inline const juce::Colour textPrimary  { 0xFFF1F5F9 };
    inline const juce::Colour textSecond   { 0xFF94A3B8 };
    inline const juce::Colour textMuted    { 0xFF64748B };

    inline juce::Font font(float size, bool bold = false)
    {
        return juce::Font(juce::FontOptions(size).withStyle(bold ? "Bold" : "Regular"));
    }

    inline juce::Font fontMedium(float size)
    {
        return juce::Font(juce::FontOptions(size).withStyle("Semibold"));
    }
}

enum class VectorIcon
{
    Brush = 0,
    Eraser,
    Undo,
    Redo,
    Play,
    Stop,
    Loop,
    Snap,
    Shape,
    ToDaw,
    Record,
    Lock,
    Trash,
    Power,
    Folder
};

inline juce::Path createIconPath(VectorIcon icon, juce::Rectangle<float> bounds)
{
    juce::Path p;
    const auto b = bounds.reduced(bounds.getWidth() * 0.12f, bounds.getHeight() * 0.12f);
    const float x = b.getX(), y = b.getY(), w = b.getWidth(), h = b.getHeight();
    const float cx = b.getCentreX(), cy = b.getCentreY();

    switch (icon)
    {
        case VectorIcon::Brush:
        {
            p.startNewSubPath(x + w * 0.78f, y + h * 0.10f);
            p.lineTo(x + w * 0.90f, y + h * 0.22f);
            p.lineTo(x + w * 0.36f, y + h * 0.76f);
            p.lineTo(x + w * 0.14f, y + h * 0.86f);
            p.lineTo(x + w * 0.24f, y + h * 0.64f);
            p.closeSubPath();
            break;
        }
        case VectorIcon::Eraser:
        {
            p.addRoundedRectangle(x + w * 0.15f, y + h * 0.26f, w * 0.70f, h * 0.48f, 2.0f);
            p.startNewSubPath(x + w * 0.45f, y + h * 0.26f);
            p.lineTo(x + w * 0.45f, y + h * 0.74f);
            break;
        }
        case VectorIcon::Undo:
        {
            p.startNewSubPath(x + w * 0.28f, y + h * 0.24f);
            p.lineTo(x + w * 0.10f, y + h * 0.42f);
            p.lineTo(x + w * 0.28f, y + h * 0.60f);
            p.startNewSubPath(x + w * 0.14f, y + h * 0.42f);
            p.lineTo(x + w * 0.68f, y + h * 0.42f);
            p.quadraticTo(x + w * 0.90f, y + h * 0.42f, x + w * 0.90f, y + h * 0.64f);
            p.quadraticTo(x + w * 0.90f, y + h * 0.82f, x + w * 0.62f, y + h * 0.82f);
            break;
        }
        case VectorIcon::Redo:
        {
            p.startNewSubPath(x + w * 0.72f, y + h * 0.24f);
            p.lineTo(x + w * 0.90f, y + h * 0.42f);
            p.lineTo(x + w * 0.72f, y + h * 0.60f);
            p.startNewSubPath(x + w * 0.86f, y + h * 0.42f);
            p.lineTo(x + w * 0.32f, y + h * 0.42f);
            p.quadraticTo(x + w * 0.10f, y + h * 0.42f, x + w * 0.10f, y + h * 0.64f);
            p.quadraticTo(x + w * 0.10f, y + h * 0.82f, x + w * 0.38f, y + h * 0.82f);
            break;
        }
        case VectorIcon::Play:
        {
            p.addTriangle(x + w * 0.22f, y + h * 0.12f,
                          x + w * 0.86f, cy,
                          x + w * 0.22f, y + h * 0.88f);
            break;
        }
        case VectorIcon::Stop:
        {
            p.addRoundedRectangle(x + w * 0.20f, y + h * 0.20f, w * 0.60f, h * 0.60f, 2.0f);
            break;
        }
        case VectorIcon::Loop:
        {
            p.addArc(x + w * 0.10f, y + h * 0.16f, w * 0.80f, h * 0.68f, 0.4f, 2.75f, true);
            p.addArc(x + w * 0.10f, y + h * 0.16f, w * 0.80f, h * 0.68f, 3.55f, 5.90f, true);
            break;
        }
        case VectorIcon::Snap:
        {
            // Horseshoe magnet
            p.startNewSubPath(x + w * 0.24f, y + h * 0.22f);
            p.lineTo(x + w * 0.24f, y + h * 0.54f);
            p.quadraticTo(x + w * 0.24f, y + h * 0.86f, cx, y + h * 0.86f);
            p.quadraticTo(x + w * 0.76f, y + h * 0.86f, x + w * 0.76f, y + h * 0.54f);
            p.lineTo(x + w * 0.76f, y + h * 0.22f);
            break;
        }
        case VectorIcon::Shape:
        {
            p.startNewSubPath(x + w * 0.08f, y + h * 0.80f);
            p.cubicTo(x + w * 0.35f, y + h * 0.80f,
                      x + w * 0.45f, y + h * 0.18f,
                      x + w * 0.92f, y + h * 0.22f);
            break;
        }
        case VectorIcon::ToDaw:
        {
            p.startNewSubPath(cx, y + h * 0.12f);
            p.lineTo(cx, y + h * 0.68f);
            p.startNewSubPath(x + w * 0.26f, y + h * 0.46f);
            p.lineTo(cx, y + h * 0.70f);
            p.lineTo(x + w * 0.74f, y + h * 0.46f);
            p.startNewSubPath(x + w * 0.16f, y + h * 0.84f);
            p.lineTo(x + w * 0.84f, y + h * 0.84f);
            break;
        }
        case VectorIcon::Record:
        {
            p.addEllipse(cx - w * 0.28f, cy - h * 0.28f, w * 0.56f, h * 0.56f);
            break;
        }
        case VectorIcon::Lock:
        {
            p.addRoundedRectangle(x + w * 0.20f, y + h * 0.46f, w * 0.60f, h * 0.42f, 2.0f);
            p.addArc(x + w * 0.30f, y + h * 0.16f, w * 0.40f, h * 0.50f, -1.57f, 1.57f, true);
            break;
        }
        case VectorIcon::Trash:
        {
            p.startNewSubPath(x + w * 0.18f, y + h * 0.26f);
            p.lineTo(x + w * 0.82f, y + h * 0.26f);
            p.addRoundedRectangle(x + w * 0.26f, y + h * 0.34f, w * 0.48f, h * 0.52f, 1.5f);
            break;
        }
        case VectorIcon::Power:
        {
            p.addArc(x + w * 0.16f, y + h * 0.16f, w * 0.68f, h * 0.68f, 0.55f, 5.73f, true);
            p.startNewSubPath(cx, y + h * 0.12f);
            p.lineTo(cx, cy);
            break;
        }
        case VectorIcon::Folder:
        {
            p.addRoundedRectangle(x + w * 0.12f, y + h * 0.28f, w * 0.76f, h * 0.54f, 2.0f);
            break;
        }
    }
    return p;
}

inline void drawEffectGlyph(juce::Graphics& g, EffectType type, juce::Rectangle<float> bounds, juce::Colour col)
{
    const auto b = bounds.reduced(bounds.getWidth() * 0.10f);
    const float x = b.getX(), y = b.getY(), w = b.getWidth(), h = b.getHeight();
    const float cx = b.getCentreX(), cy = b.getCentreY();
    g.setColour(col);

    juce::Path p;
    switch (type)
    {
        case EffectType::Throw: // Echo arcs
            p.addArc(x + w * 0.10f, y + h * 0.22f, w * 0.45f, h * 0.56f, -0.9f, 0.9f, true);
            p.addArc(x + w * 0.28f, y + h * 0.12f, w * 0.56f, h * 0.76f, -0.9f, 0.9f, true);
            g.fillEllipse(x + w * 0.10f, cy - 2.0f, 4.0f, 4.0f);
            g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;

        case EffectType::Reverse: // Rewind double arrow
            p.addTriangle(x + w * 0.52f, y + h * 0.20f, x + w * 0.12f, cy, x + w * 0.52f, y + h * 0.80f);
            p.addTriangle(x + w * 0.88f, y + h * 0.20f, x + w * 0.48f, cy, x + w * 0.88f, y + h * 0.80f);
            g.fillPath(p);
            return;

        case EffectType::Stutter: // Chopped bars
        {
            const float bw = w * 0.17f;
            for (int i = 0; i < 4; ++i)
            {
                const float barH = (i % 2 == 0) ? h * 0.70f : h * 0.42f;
                g.fillRoundedRectangle(x + w * (0.06f + static_cast<float>(i) * 0.24f), cy - barH * 0.5f, bw, barH, 1.5f);
            }
            return;
        }

        case EffectType::Tape: // Cassette reels
            p.addEllipse(x + w * 0.08f, y + h * 0.26f, w * 0.34f, h * 0.48f);
            p.addEllipse(x + w * 0.58f, y + h * 0.26f, w * 0.34f, h * 0.48f);
            p.startNewSubPath(x + w * 0.25f, y + h * 0.74f);
            p.lineTo(x + w * 0.75f, y + h * 0.74f);
            g.strokePath(p, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;

        case EffectType::Demon: // Horns / fierce waveform wave
            p.startNewSubPath(x + w * 0.14f, y + h * 0.22f);
            p.quadraticTo(x + w * 0.24f, y + h * 0.78f, cx, y + h * 0.76f);
            p.quadraticTo(x + w * 0.76f, y + h * 0.78f, x + w * 0.86f, y + h * 0.22f);
            p.startNewSubPath(x + w * 0.34f, y + h * 0.46f);
            p.lineTo(x + w * 0.44f, y + h * 0.54f);
            p.startNewSubPath(x + w * 0.66f, y + h * 0.46f);
            p.lineTo(x + w * 0.56f, y + h * 0.54f);
            g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;

        case EffectType::Doubler: // Overlapping dual rings
            p.addEllipse(x + w * 0.10f, y + h * 0.20f, w * 0.52f, h * 0.60f);
            p.addEllipse(x + w * 0.38f, y + h * 0.20f, w * 0.52f, h * 0.60f);
            g.strokePath(p, juce::PathStrokeType(1.7f));
            return;

        case EffectType::Phone: // Handset curve
            p.startNewSubPath(x + w * 0.22f, y + h * 0.24f);
            p.cubicTo(x + w * 0.14f, y + h * 0.58f, x + w * 0.42f, y + h * 0.86f, x + w * 0.76f, y + h * 0.78f);
            p.lineTo(x + w * 0.84f, y + h * 0.66f);
            p.lineTo(x + w * 0.66f, y + h * 0.56f);
            p.startNewSubPath(x + w * 0.22f, y + h * 0.24f);
            p.lineTo(x + w * 0.34f, y + h * 0.16f);
            p.lineTo(x + w * 0.44f, y + h * 0.34f);
            g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;

        case EffectType::Count:
        default:
            return;
    }
}

class AydinLookAndFeel : public juce::LookAndFeel_V4
{
public:
    AydinLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, Theme::bgMain);
        setColour(juce::Label::textColourId, Theme::textPrimary);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(4.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY();
        const float arcRadius = radius - 3.0f;
        const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        // Soft recessed inner dial body with subtle top-to-bottom sheen
        const float innerR = std::max(8.0f, arcRadius - 5.5f);
        {
            juce::ColourGradient dialGrad(juce::Colour(0xFF151923), cx, cy - innerR,
                                          juce::Colour(0xFF0B0D13), cx, cy + innerR, false);
            g.setGradientFill(dialGrad);
            g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
        }
        g.setColour(Theme::borderSubtle);
        g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

        // Background track arc
        juce::Path track;
        track.addCentredArc(cx, cy, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xFF1F2432));
        g.strokePath(track, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active value arc with soft luminous bloom & tip dot
        if (sliderPosProportional > 0.002f)
        {
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(accent.withAlpha(0.24f));
            g.strokePath(valArc, juce::PathStrokeType(6.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(accent);
            g.strokePath(valArc, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float tipX = cx + arcRadius * std::sin(angle);
            const float tipY = cy - arcRadius * std::cos(angle);
            g.setColour(accent.interpolatedWith(juce::Colours::white, 0.55f));
            g.fillEllipse(tipX - 2.0f, tipY - 2.0f, 4.0f, 4.0f);
        }

        // Percentage readout inside dial
        const int pct = static_cast<int>(std::round(sliderPosProportional * 100.0f));
        g.setColour(Theme::textPrimary);
        g.setFont(Theme::fontMedium(11.0f));
        g.drawText(juce::String(pct) + "%",
                   juce::Rectangle<float>(cx - innerR, cy - 8.0f, innerR * 2.0f, 16.0f),
                   juce::Justification::centred, false);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                          juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const float trackH = 6.0f;
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float left = static_cast<float>(x) + 6.0f;
        const float right = static_cast<float>(x + width) - 6.0f;
        const float trackW = std::max(10.0f, right - left);
        const auto accent = slider.findColour(juce::Slider::thumbColourId);

        // Track
        g.setColour(juce::Colour(0xFF0B0D12));
        g.fillRoundedRectangle(left, cy - trackH * 0.5f, trackW, trackH, trackH * 0.5f);

        // Fill
        const float fillW = juce::jlimit(0.0f, trackW, sliderPos - left);
        if (fillW > 1.0f)
        {
            g.setColour(accent.withAlpha(0.85f));
            g.fillRoundedRectangle(left, cy - trackH * 0.5f, fillW, trackH, trackH * 0.5f);
        }

        // Soft glowing thumb
        const float thumbX = juce::jlimit(left, right, sliderPos);
        g.setColour(accent.withAlpha(0.24f));
        g.fillEllipse(thumbX - 8.0f, cy - 8.0f, 16.0f, 16.0f);
        g.setColour(Theme::textPrimary);
        g.fillEllipse(thumbX - 5.5f, cy - 5.5f, 11.0f, 11.0f);
        g.setColour(accent);
        g.drawEllipse(thumbX - 5.5f, cy - 5.5f, 11.0f, 11.0f, 1.5f);
    }
};

class SoftPillButton : public juce::Button
{
public:
    SoftPillButton(const juce::String& labelText, VectorIcon iconIn = VectorIcon::Brush, bool showIcon = true)
        : juce::Button(labelText), icon(iconIn), hasIcon(showIcon)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setAccentColour(juce::Colour c) { accent = c; repaint(); }
    void setIcon(VectorIcon i) { icon = i; repaint(); }
    void setHighlightedStyle(bool highlight) { alwaysHighlight = highlight; repaint(); }

protected:
    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const bool active = getToggleState() || alwaysHighlight;

        juce::Colour bg = Theme::bgPill;
        juce::Colour border = Theme::borderSubtle;
        juce::Colour fg = Theme::textSecond;

        if (active)
        {
            bg = accent.withAlpha(shouldDrawButtonAsDown ? 0.34f : (shouldDrawButtonAsHighlighted ? 0.28f : 0.20f));
            border = accent.withAlpha(0.65f);
            fg = Theme::textPrimary;
        }
        else if (shouldDrawButtonAsDown)
        {
            bg = Theme::bgPillHover.brighter(0.1f);
            fg = Theme::textPrimary;
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            bg = Theme::bgPillHover;
            border = Theme::borderSoft;
            fg = Theme::textPrimary;
        }

        if (!isEnabled())
            fg = Theme::textMuted.withAlpha(0.55f);

        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 8.5f);
        g.setColour(border);
        g.drawRoundedRectangle(bounds, 8.5f, 1.0f);
        // Subtle top glass rim sheen
        g.setColour(juce::Colour(active ? 0x20FFFFFF : 0x0BFFFFFF));
        g.fillRoundedRectangle(bounds.getX() + 6.0f, bounds.getY() + 0.8f,
                               std::max(0.0f, bounds.getWidth() - 12.0f), 1.0f, 0.5f);

        const auto text = getButtonText();
        if (hasIcon && text.isNotEmpty())
        {
            const float iconSize = std::min(13.0f, bounds.getHeight() * 0.46f);
            const auto iconRect = juce::Rectangle<float>(bounds.getX() + 7.5f,
                                                         bounds.getCentreY() - iconSize * 0.5f,
                                                         iconSize, iconSize);
            drawVectorIcon(g, iconRect, active ? accent.brighter(0.2f) : fg);

            auto textRect = bounds.withTrimmedLeft(iconRect.getRight() - bounds.getX() + 4.5f).withTrimmedRight(5.0f);
            g.setColour(fg);
            g.setFont(Theme::fontMedium(11.0f));
            g.drawText(text, textRect, juce::Justification::centredLeft, true);
        }
        else if (hasIcon)
        {
            const float iconSize = std::min(15.0f, bounds.getHeight() * 0.54f);
            const auto iconRect = bounds.withSizeKeepingCentre(iconSize, iconSize);
            drawVectorIcon(g, iconRect, active ? accent.brighter(0.2f) : fg);
        }
        else
        {
            g.setColour(fg);
            g.setFont(Theme::fontMedium(text.length() <= 6 ? 10.5f : 11.0f));
            g.drawText(text, bounds.reduced(2.0f, 0.0f), juce::Justification::centred, true);
        }
    }

private:
    void drawVectorIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        g.setColour(col);
        auto p = createIconPath(icon, r);
        if (icon == VectorIcon::Play || icon == VectorIcon::Stop || icon == VectorIcon::Record)
            g.fillPath(p);
        else
            g.strokePath(p, juce::PathStrokeType(1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    VectorIcon icon;
    bool hasIcon = true;
    bool alwaysHighlight = false;
    juce::Colour accent { 0xFF38BDF8 };
};

} // namespace aydin
