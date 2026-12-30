#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "AydinTheme.h"

namespace aydin
{

class EffectCardComponent : public juce::Component,
                            private juce::AudioProcessorValueTreeState::Listener
{
public:
    EffectCardComponent(AydinDrawAudioProcessor& proc, EffectType typeIn)
        : processor(proc), type(typeIn), accent(getEffectColour(typeIn))
    {
        const auto& desc = getDescriptor(type);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);

        powerBtn.setClickingTogglesState(true);
        powerBtn.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        powerBtn.onClick = [this] { repaint(); };
        addAndMakeVisible(powerBtn);

        mixSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        mixSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        mixSlider.setDoubleClickReturnValue(true, 1.0);
        mixSlider.setColour(juce::Slider::rotarySliderFillColourId, accent);
        mixSlider.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        addAndMakeVisible(mixSlider);

        auto& apvts = processor.getAPVTS();
        enabledAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, AydinDrawAudioProcessor::paramId(type, "enabled"), powerBtn);
        mixAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, AydinDrawAudioProcessor::paramId(type, "mix"), mixSlider);

        apvts.addParameterListener(AydinDrawAudioProcessor::paramId(type, "mode"), this);
        apvts.addParameterListener(AydinDrawAudioProcessor::paramId(type, "enabled"), this);

        // Allow clicking card background directly to select effect
        mixSlider.addMouseListener(this, false);
        juce::ignoreUnused(desc);
    }

    ~EffectCardComponent() override
    {
        processor.getAPVTS().removeParameterListener(AydinDrawAudioProcessor::paramId(type, "mode"), this);
        processor.getAPVTS().removeParameterListener(AydinDrawAudioProcessor::paramId(type, "enabled"), this);
    }

    std::function<void(EffectType)> onSelected;

    void setSelected(bool shouldBeSelected)
    {
        if (selected != shouldBeSelected)
        {
            selected = shouldBeSelected;
            repaint();
        }
    }

    void setLiveActivity(float activity)
    {
        const float clamped = juce::jlimit(0.0f, 1.0f, activity);
        const float next = smoothedActivity + (clamped > smoothedActivity ? 0.35f : 0.14f) * (clamped - smoothedActivity);
        if (std::abs(next - smoothedActivity) > 0.006f)
        {
            smoothedActivity = next;
            repaint();
        }
    }

    void refreshTag() { repaint(); }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override  { hovered = false; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.eventComponent != &powerBtn)
        {
            if (onSelected)
                onSelected(type);
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const bool isEnabled = powerBtn.getToggleState();

        // Card background with soft glass top gradient + live firing glow!
        if (selected || smoothedActivity > 0.02f)
        {
            const float topAlpha = (selected ? 0.18f : 0.04f) + smoothedActivity * 0.22f;
            juce::ColourGradient grad(accent.withAlpha(topAlpha), bounds.getCentreX(), bounds.getY(),
                                      Theme::bgCard, bounds.getCentreX(), bounds.getBottom(), false);
            g.setGradientFill(grad);
        }
        else
        {
            juce::ColourGradient grad((hovered ? Theme::bgCardHover : Theme::bgCard).brighter(0.03f), bounds.getCentreX(), bounds.getY(),
                                      Theme::bgCard.darker(0.08f), bounds.getCentreX(), bounds.getBottom(), false);
            g.setGradientFill(grad);
        }
        g.fillRoundedRectangle(bounds, 14.0f);

        // Top subtle colored indicator line (pulses brightly when actively triggered by playhead!)
        const float barAlpha = juce::jlimit(0.14f, 1.0f, (selected ? 0.90f : (isEnabled ? 0.42f : 0.14f)) + smoothedActivity * 0.55f);
        if (smoothedActivity > 0.05f)
        {
            g.setColour(accent.withAlpha(smoothedActivity * 0.38f));
            g.fillRoundedRectangle(bounds.getX() + 12.0f, bounds.getY() + 0.5f,
                                   bounds.getWidth() - 24.0f, 5.5f, 2.5f);
        }
        g.setColour(accent.withAlpha(barAlpha));
        g.fillRoundedRectangle(bounds.getX() + 16.0f, bounds.getY() + 1.5f,
                               bounds.getWidth() - 32.0f, 2.5f, 1.25f);

        // Card border
        const juce::Colour borderCol = (smoothedActivity > 0.08f)
            ? accent.withAlpha(std::max(selected ? 0.80f : 0.35f, smoothedActivity * 0.95f))
            : (selected ? accent.withAlpha(0.75f) : (hovered ? Theme::borderSoft : Theme::borderSubtle));
        g.setColour(borderCol);
        g.drawRoundedRectangle(bounds, 14.0f, (selected || smoothedActivity > 0.15f) ? 1.6f : 1.0f);

        const auto& desc = getDescriptor(type);
        const float dimAlpha = isEnabled ? 1.0f : 0.42f;

        // Icon + Effect Title
        const auto iconRect = juce::Rectangle<float>(bounds.getX() + 9.0f, bounds.getY() + 11.0f, 14.0f, 14.0f);
        drawEffectGlyph(g, type, iconRect, accent.withAlpha(dimAlpha));

        g.setColour(Theme::textPrimary.withAlpha(dimAlpha));
        g.setFont(Theme::font(11.0f, true));
        g.drawText(desc.displayName,
                   juce::Rectangle<float>(iconRect.getRight() + 4.0f, bounds.getY() + 9.0f,
                                          bounds.getWidth() - 48.0f, 18.0f),
                   juce::Justification::centredLeft, true);

        // Power button icon
        const auto pb = powerBtn.getBounds().toFloat();
        g.setColour(isEnabled ? accent.withAlpha(0.22f) : juce::Colour(0x14FFFFFF));
        g.fillEllipse(pb);
        g.setColour(isEnabled ? accent : Theme::textMuted);
        g.strokePath(createIconPath(VectorIcon::Power, pb.reduced(2.0f)),
                     juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Sub-mode pill
        const auto labels = getModeLabelsFor(type);
        const int modeIdx = static_cast<int>(std::round(
            processor.getAPVTS().getRawParameterValue(AydinDrawAudioProcessor::paramId(type, "mode"))->load()));
        const juce::String modeTag = labels.isEmpty() ? juce::String(desc.shortTag)
                                                      : labels[juce::jlimit(0, labels.size() - 1, modeIdx)];

        const auto tagRect = juce::Rectangle<float>(bounds.getCentreX() - 34.0f, bounds.getY() + 33.0f, 68.0f, 17.0f);
        g.setColour(Theme::bgWell.withAlpha(0.85f));
        g.fillRoundedRectangle(tagRect, 5.0f);
        g.setColour((selected ? accent.brighter(0.2f) : Theme::textSecond).withAlpha(dimAlpha));
        g.setFont(Theme::fontMedium(9.5f));
        g.drawText(modeTag.toUpperCase(), tagRect, juce::Justification::centred, true);

        // MIX footer label
        g.setColour(Theme::textMuted.withAlpha(dimAlpha));
        g.setFont(Theme::fontMedium(9.5f));
        g.drawText("MIX", juce::Rectangle<float>(bounds.getX(), bounds.getBottom() - 18.0f, bounds.getWidth(), 14.0f),
                   juce::Justification::centred, false);
    }

    void resized() override
    {
        const auto b = getLocalBounds();
        powerBtn.setBounds(b.getRight() - 25, b.getY() + 9, 17, 17);

        const int knobSize = std::min(b.getWidth() - 14, b.getHeight() - 68);
        mixSlider.setBounds((b.getWidth() - knobSize) / 2, b.getY() + 52, knobSize, knobSize);
    }

private:
    void parameterChanged(const juce::String&, float) override
    {
        juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<EffectCardComponent>(this)]
        {
            if (safeThis != nullptr)
                safeThis->repaint();
        });
    }

    struct InvisiblePowerButton : public juce::Button
    {
        InvisiblePowerButton() : juce::Button("Power") {}
        void paintButton(juce::Graphics&, bool, bool) override {}
    };

    AydinDrawAudioProcessor& processor;
    EffectType type;
    juce::Colour accent;
    bool selected = false;
    bool hovered = false;
    float smoothedActivity = 0.0f;

    InvisiblePowerButton powerBtn;
    juce::Slider mixSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> enabledAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttach;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectCardComponent)
};

} // namespace aydin
