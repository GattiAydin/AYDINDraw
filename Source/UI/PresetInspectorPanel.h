#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "AydinTheme.h"
#include <array>

namespace aydin
{

class StutterGridComponent : public juce::Component
{
public:
    explicit StutterGridComponent(AydinDrawAudioProcessor& proc)
        : processor(proc)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    std::function<void(int)> onMaskEdited;

    void setDisplayMaskOverride(int maskOverride)
    {
        displayMaskOverride = maskOverride;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto mask = (displayMaskOverride >= 0)
            ? static_cast<uint16_t>(displayMaskOverride)
            : static_cast<uint16_t>(static_cast<int>(processor.getAPVTS().getRawParameterValue("stutter_mask")->load()));
        const auto accent = getEffectColour(EffectType::Stutter);

        const auto area = getLocalBounds().toFloat();
        const float gap = 5.0f;
        const float cellW = (area.getWidth() - gap * 3.0f) / 4.0f;
        const float cellH = (area.getHeight() - gap * 3.0f) / 4.0f;

        for (int i = 0; i < 16; ++i)
        {
            const int row = i / 4;
            const int col = i % 4;
            const auto cell = juce::Rectangle<float>(
                area.getX() + static_cast<float>(col) * (cellW + gap),
                area.getY() + static_cast<float>(row) * (cellH + gap),
                cellW, cellH);

            const bool on = (mask & (1u << i)) != 0;
            g.setColour(on ? accent.withAlpha(0.32f) : Theme::bgWell);
            g.fillRoundedRectangle(cell, 5.0f);
            g.setColour(on ? accent.withAlpha(0.90f) : Theme::borderSubtle);
            g.drawRoundedRectangle(cell, 5.0f, 1.2f);

            if (on)
            {
                g.setColour(accent);
                g.fillRoundedRectangle(cell.reduced(cellW * 0.25f, cellH * 0.28f), 2.5f);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int idx = hitCell(e.position);
        if (idx < 0)
            return;

        const auto mask = (displayMaskOverride >= 0)
            ? static_cast<uint16_t>(displayMaskOverride)
            : static_cast<uint16_t>(static_cast<int>(processor.getAPVTS().getRawParameterValue("stutter_mask")->load()));
        paintToggleTarget = ((mask & (1u << idx)) == 0);
        setStep(idx, paintToggleTarget);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int idx = hitCell(e.position);
        if (idx >= 0)
            setStep(idx, paintToggleTarget);
    }

private:
    int hitCell(juce::Point<float> p) const noexcept
    {
        const auto area = getLocalBounds().toFloat();
        const float gap = 5.0f;
        const float cellW = (area.getWidth() - gap * 3.0f) / 4.0f;
        const float cellH = (area.getHeight() - gap * 3.0f) / 4.0f;
        for (int i = 0; i < 16; ++i)
        {
            const int row = i / 4;
            const int col = i % 4;
            const auto cell = juce::Rectangle<float>(
                area.getX() + static_cast<float>(col) * (cellW + gap),
                area.getY() + static_cast<float>(row) * (cellH + gap),
                cellW, cellH);
            if (cell.contains(p))
                return i;
        }
        return -1;
    }

    void setStep(int idx, bool active)
    {
        auto* p = processor.getAPVTS().getParameter("stutter_mask");
        if (p == nullptr)
            return;
        uint16_t mask = (displayMaskOverride >= 0)
            ? static_cast<uint16_t>(displayMaskOverride)
            : static_cast<uint16_t>(static_cast<int>(processor.getAPVTS().getRawParameterValue("stutter_mask")->load()));
        if (active)
            mask |= static_cast<uint16_t>(1u << idx);
        else
            mask &= static_cast<uint16_t>(~(1u << idx));
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(mask)));
        if (displayMaskOverride >= 0)
            displayMaskOverride = static_cast<int>(mask);
        if (onMaskEdited)
            onMaskEdited(static_cast<int>(mask));
        repaint();
    }

    AydinDrawAudioProcessor& processor;
    int displayMaskOverride = -1;
    bool paintToggleTarget = true;
};

class PresetInspectorPanel : public juce::Component,
                             private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit PresetInspectorPanel(AydinDrawAudioProcessor& proc)
        : processor(proc), stutterGrid(proc)
    {
        for (size_t i = 0; i < 3; ++i)
        {
            sliders[i].setSliderStyle(juce::Slider::LinearHorizontal);
            sliders[i].setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            sliders[i].setMouseCursor(juce::MouseCursor::PointingHandCursor);
            sliders[i].onValueChange = [this] { repaint(); };
            addAndMakeVisible(sliders[i]);
        }

        // Stroke detail sliders (In, Out, Tail)
        strokeInSlider.setRange(0.01, 0.48, 0.01);
        strokeOutSlider.setRange(0.01, 0.48, 0.01);
        strokeTailSlider.setRange(0.0, 600.0, 5.0);

        for (auto* sl : { &strokeInSlider, &strokeOutSlider, &strokeTailSlider })
        {
            sl->setSliderStyle(juce::Slider::LinearHorizontal);
            sl->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            sl->setMouseCursor(juce::MouseCursor::PointingHandCursor);
            sl->onDragStart = [this]
            {
                if (onStrokeDetailChanged)
                    onStrokeDetailChanged(currentStrokeShape, true);
            };
            sl->onValueChange = [this]
            {
                if (updatingStrokeSliders)
                    return;
                currentStrokeShape.fadeIn = static_cast<float>(strokeInSlider.getValue());
                currentStrokeShape.fadeOut = static_cast<float>(strokeOutSlider.getValue());
                currentStrokeShape.tailMs = static_cast<float>(strokeTailSlider.getValue());
                if (onStrokeDetailChanged)
                    onStrokeDetailChanged(currentStrokeShape, false);
                repaint();
            };
            addChildComponent(*sl);
        }

        stutterGrid.onMaskEdited = [this](int newMask)
        {
            if (hasSelectedStroke && onStrokeOverrideChanged)
                onStrokeOverrideChanged(-1, newMask);
        };
        addChildComponent(stutterGrid);

        // Auto-Duck toggle pill for Throw / Reverse
        autoDuckBtn.setButtonText("Duck");
        autoDuckBtn.setClickingTogglesState(false);
        autoDuckBtn.onClick = [this]
        {
            if (auto* p = processor.getAPVTS().getParameter("auto_duck"))
            {
                const float cur = processor.getAPVTS().getRawParameterValue("auto_duck")->load();
                const float next = (cur > 0.1f) ? 0.0f : 0.65f;
                p->setValueNotifyingHost(p->convertTo0to1(next));
                updateDuckButtonState();
            }
        };
        addChildComponent(autoDuckBtn);

        savePresetBtn.setButtonText("+ Save Current");
        savePresetBtn.onClick = [this]
        {
            savingInline = !savingInline;
            presetNameInput.setVisible(savingInline);
            confirmSaveBtn.setVisible(savingInline);
            if (savingInline)
            {
                presetNameInput.setText("Custom " + juce::String(static_cast<int>(processor.getPresetLibrary().getPresetsFor(currentEffect).size()) + 1), false);
                presetNameInput.grabKeyboardFocus();
                presetNameInput.selectAll();
            }
            resized();
        };
        addAndMakeVisible(savePresetBtn);

        presetNameInput.setColour(juce::TextEditor::backgroundColourId, Theme::bgWell);
        presetNameInput.setColour(juce::TextEditor::outlineColourId, Theme::borderSoft);
        presetNameInput.setColour(juce::TextEditor::textColourId, Theme::textPrimary);
        presetNameInput.setFont(Theme::font(11.5f));
        presetNameInput.onReturnKey = [this] { commitSavePreset(); };
        addChildComponent(presetNameInput);

        confirmSaveBtn.setButtonText("Save");
        confirmSaveBtn.onClick = [this] { commitSavePreset(); };
        addChildComponent(confirmSaveBtn);

        const std::array<std::pair<const char*, ShapePreset>, 5> shapes {{
            { "Flat",  ShapePreset::Flat },
            { "Swell", ShapePreset::SwellIn },
            { "Fade",  ShapePreset::FadeOut },
            { "Bell",  ShapePreset::Bell },
            { "Punch", ShapePreset::Punch }
        }};
        for (size_t i = 0; i < shapes.size(); ++i)
        {
            auto btn = std::make_unique<SoftPillButton>(shapes[i].first, VectorIcon::Shape, false);
            const auto sp = shapes[i].second;
            btn->onClick = [this, sp]
            {
                if (onApplyShapePreset)
                    onApplyShapePreset(sp);
            };
            addChildComponent(*btn);
            shapeButtons.push_back(std::move(btn));
        }

        setEffect(EffectType::Throw);
    }

    ~PresetInspectorPanel() override
    {
        detachParamListeners();
    }

    std::function<void(ShapePreset)> onApplyShapePreset;
    std::function<void(const ShapeCurve&, bool)> onStrokeDetailChanged;
    std::function<void(int, int)> onStrokeOverrideChanged; // (customMode, customStutterMask)
    std::function<void()> onModeChanged;

    void setSelectedStroke(const StrokeRegion* stroke, bool shapeMode)
    {
        hasSelectedStroke = (stroke != nullptr);
        selectedStrokeModeOverride = (stroke != nullptr) ? stroke->customModeOrRate : -1;
        stutterGrid.setDisplayMaskOverride((stroke != nullptr && stroke->effect == EffectType::Stutter) ? stroke->customStutterMask : -1);
        showShapeStrip = hasSelectedStroke || shapeMode;

        const auto defShape = (stroke != nullptr) ? stroke->shape : ShapeCurve::defaultFor(currentEffect);
        currentStrokeShape = defShape;
        updatingStrokeSliders = true;
        strokeInSlider.setValue(defShape.fadeIn, juce::dontSendNotification);
        strokeOutSlider.setValue(defShape.fadeOut, juce::dontSendNotification);
        strokeTailSlider.setValue(defShape.tailMs, juce::dontSendNotification);
        updatingStrokeSliders = false;

        for (auto& b : shapeButtons)
        {
            b->setVisible(showShapeStrip);
            b->setEnabled(hasSelectedStroke);
        }
        for (auto* sl : { &strokeInSlider, &strokeOutSlider, &strokeTailSlider })
        {
            sl->setVisible(showShapeStrip);
            sl->setEnabled(hasSelectedStroke);
        }

        updateModeButtonStates();
        resized();
        repaint();
    }

    void setEffect(EffectType type)
    {
        detachParamListeners();
        currentEffect = type;
        const auto accent = getEffectColour(type);

        for (size_t i = 0; i < 3; ++i)
        {
            sliderAttachments[i].reset();
            sliders[i].setColour(juce::Slider::thumbColourId, accent);
            const juce::String pid = AydinDrawAudioProcessor::paramId(type, "p" + juce::String(static_cast<int>(i) + 1));
            sliderAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                processor.getAPVTS(), pid, sliders[i]);
        }
        for (auto* sl : { &strokeInSlider, &strokeOutSlider, &strokeTailSlider })
            sl->setColour(juce::Slider::thumbColourId, accent);

        if (!hasSelectedStroke)
        {
            const auto defShape = ShapeCurve::defaultFor(type);
            updatingStrokeSliders = true;
            strokeInSlider.setValue(defShape.fadeIn, juce::dontSendNotification);
            strokeOutSlider.setValue(defShape.fadeOut, juce::dontSendNotification);
            strokeTailSlider.setValue(defShape.tailMs, juce::dontSendNotification);
            updatingStrokeSliders = false;
        }

        attachParamListeners();
        stutterGrid.setVisible(type == EffectType::Stutter);
        autoDuckBtn.setVisible(type == EffectType::Throw || type == EffectType::Reverse);
        autoDuckBtn.setAccentColour(accent);
        updateDuckButtonState();

        rebuildModePills();
        rebuildPresetPills();
        savePresetBtn.setAccentColour(accent);
        confirmSaveBtn.setAccentColour(accent);
        for (auto& sb : shapeButtons)
            sb->setAccentColour(accent);

        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const auto accent = getEffectColour(currentEffect);
        const auto& desc = getDescriptor(currentEffect);

        {
            juce::ColourGradient cardGrad(Theme::bgCard.brighter(0.03f), bounds.getCentreX(), bounds.getY(),
                                          Theme::bgCard.darker(0.06f), bounds.getCentreX(), bounds.getBottom(), false);
            g.setGradientFill(cardGrad);
            g.fillRoundedRectangle(bounds, 14.0f);
        }
        g.setColour(Theme::borderSubtle);
        g.drawRoundedRectangle(bounds, 14.0f, 1.0f);

        const auto header = bounds.reduced(14.0f, 11.0f).withHeight(26.0f);
        const auto iconRect = juce::Rectangle<float>(header.getX(), header.getCentreY() - 8.0f, 16.0f, 16.0f);
        drawEffectGlyph(g, currentEffect, iconRect, accent);

        g.setColour(Theme::textPrimary);
        g.setFont(Theme::font(13.0f, true));
        g.drawText(desc.displayName,
                   juce::Rectangle<float>(iconRect.getRight() + 7.0f, header.getY(), 100.0f, header.getHeight()),
                   juce::Justification::centredLeft, false);

        const auto presetName = processor.getActivePresetName(currentEffect);
        if (presetName.isNotEmpty())
        {
            const auto tagArea = header.withTrimmedLeft(114.0f);
            g.setColour(accent.withAlpha(0.16f));
            g.fillRoundedRectangle(tagArea.reduced(0.0f, 2.0f), 6.0f);
            g.setColour(accent.brighter(0.25f));
            g.setFont(Theme::fontMedium(10.0f));
            g.drawText(presetName, tagArea.reduced(6.0f, 0.0f), juce::Justification::centred, true);
        }

        const std::array<const char*, 3> pNames { desc.param1Name, desc.param2Name, desc.param3Name };
        for (size_t i = 0; i < 3; ++i)
        {
            const auto sb = sliders[i].getBounds().toFloat();
            const float labelY = sb.getY() - 14.0f;
            g.setColour(Theme::textSecond);
            g.setFont(Theme::fontMedium(11.0f));
            g.drawText(pNames[i],
                       juce::Rectangle<float>(sb.getX() + 4.0f, labelY, 120.0f, 15.0f),
                       juce::Justification::centredLeft, false);

            const float raw = static_cast<float>(sliders[i].getValue());
            juce::String valText = juce::String(static_cast<int>(std::round(raw * 100.0f))) + "%";
            if (currentEffect == EffectType::Demon && i == 0)
            {
                const int st = -static_cast<int>(std::round(raw * 12.0f));
                valText = juce::String(st) + " st";
            }

            g.setColour(Theme::textPrimary);
            g.setFont(Theme::fontMedium(11.0f));
            g.drawText(valText,
                       juce::Rectangle<float>(sb.getRight() - 60.0f, labelY, 56.0f, 15.0f),
                       juce::Justification::centredRight, false);
        }

        if (currentEffect == EffectType::Stutter && stutterGrid.isVisible())
        {
            const auto gb = stutterGrid.getBounds().toFloat();
            g.setColour(Theme::textSecond);
            g.setFont(Theme::fontMedium(10.0f));
            g.drawText("PATTERN GRID (16 STEPS)",
                       juce::Rectangle<float>(gb.getX(), gb.getY() - 16.0f, gb.getWidth(), 14.0f),
                       juce::Justification::centredLeft, false);
        }

        if (showShapeStrip && !shapeButtons.empty())
        {
            const auto fb = shapeButtons.front()->getBounds().toFloat();
            g.setColour(Theme::textSecond);
            g.setFont(Theme::fontMedium(10.0f));
            g.drawText(hasSelectedStroke ? "STROKE DETAIL (FADE & TAIL)" : "SELECT A STROKE TO EDIT TAIL",
                       juce::Rectangle<float>(fb.getX(), fb.getY() - 16.0f, 240.0f, 14.0f),
                       juce::Justification::centredLeft, false);

            auto drawInlineLabel = [&](const juce::Slider& sl, const juce::String& name, const juce::String& val)
            {
                const auto sb = sl.getBounds().toFloat();
                const float alpha = hasSelectedStroke ? 1.0f : 0.4f;
                g.setColour(Theme::textSecond.withAlpha(alpha));
                g.setFont(Theme::fontMedium(10.5f));
                g.drawText(name, juce::Rectangle<float>(sb.getX() - 34.0f, sb.getY(), 32.0f, sb.getHeight()),
                           juce::Justification::centredLeft, false);

                g.setColour(Theme::textPrimary.withAlpha(alpha));
                g.setFont(Theme::fontMedium(10.5f));
                g.drawText(val, juce::Rectangle<float>(sb.getRight() + 2.0f, sb.getY(), 46.0f, sb.getHeight()),
                           juce::Justification::centredRight, false);
            };

            drawInlineLabel(strokeInSlider, "In", juce::String(static_cast<int>(std::round(strokeInSlider.getValue() * 100.0))) + "%");
            drawInlineLabel(strokeOutSlider, "Out", juce::String(static_cast<int>(std::round(strokeOutSlider.getValue() * 100.0))) + "%");
            drawInlineLabel(strokeTailSlider, "Tail", juce::String(static_cast<int>(std::round(strokeTailSlider.getValue()))) + "ms");
        }

        if (!presetButtons.empty())
        {
            const auto pb = presetButtons.front()->getBounds().toFloat();
            g.setColour(Theme::textSecond);
            g.setFont(Theme::fontMedium(10.0f));
            g.drawText("PRESETS",
                       juce::Rectangle<float>(pb.getX(), pb.getY() - 17.0f, 160.0f, 14.0f),
                       juce::Justification::centredLeft, false);
        }
    }

    void resized() override
    {
        const auto area = getLocalBounds().reduced(14, 11);
        int y = area.getY() + 34;

        if (!modeButtons.empty())
        {
            const bool showDuck = autoDuckBtn.isVisible();
            const int duckW = showDuck ? 46 : 0;
            const int duckGap = showDuck ? 5 : 0;
            const int rowW = area.getWidth() - duckW - duckGap;
            const int n = static_cast<int>(modeButtons.size());
            const int gap = (n >= 5) ? 3 : 5;
            const int pillW = (rowW - gap * (n - 1)) / n;
            for (int i = 0; i < n; ++i)
                modeButtons[static_cast<size_t>(i)]->setBounds(area.getX() + i * (pillW + gap), y, pillW, 24);
            if (showDuck)
                autoDuckBtn.setBounds(area.getRight() - duckW, y, duckW, 24);
            y += 32;
        }

        for (size_t i = 0; i < 3; ++i)
        {
            y += 13;
            sliders[i].setBounds(area.getX(), y, area.getWidth(), 18);
            y += 23;
        }

        if (currentEffect == EffectType::Stutter)
        {
            y += 16;
            const int gridH = 66;
            stutterGrid.setBounds(area.getX(), y, area.getWidth(), gridH);
            y += gridH + 8;
        }

        if (showShapeStrip)
        {
            y += 17;
            const int n = static_cast<int>(shapeButtons.size());
            const int gap = 4;
            const int w = (area.getWidth() - gap * (n - 1)) / n;
            for (int i = 0; i < n; ++i)
                shapeButtons[static_cast<size_t>(i)]->setBounds(area.getX() + i * (w + gap), y, w, 22);
            y += 27;

            const int slX = area.getX() + 34;
            const int slW = area.getWidth() - 34 - 48;
            strokeInSlider.setBounds(slX, y, slW, 18);   y += 20;
            strokeOutSlider.setBounds(slX, y, slW, 18);  y += 20;
            strokeTailSlider.setBounds(slX, y, slW, 18); y += 22;
        }

        const int saveBarH = savingInline ? 58 : 27;
        const int bottomY = area.getBottom() - saveBarH;
        if (savingInline)
        {
            presetNameInput.setBounds(area.getX(), bottomY, area.getWidth() - 62, 25);
            confirmSaveBtn.setBounds(area.getRight() - 56, bottomY, 56, 25);
            savePresetBtn.setBounds(area.getX(), bottomY + 31, area.getWidth(), 26);
        }
        else
        {
            savePresetBtn.setBounds(area.getX(), bottomY, area.getWidth(), 27);
        }

        y += 20;
        const int availH = std::max(36, bottomY - 6 - y);
        const int cols = 2;
        const int gap = 5;
        const int colW = (area.getWidth() - gap) / cols;
        const int numRows = std::max(1, (static_cast<int>(presetButtons.size()) + 1) / 2);
        const int rowH = juce::jlimit(22, 28, (availH - gap * (numRows - 1)) / numRows);

        for (size_t i = 0; i < presetButtons.size(); ++i)
        {
            const int row = static_cast<int>(i / cols);
            const int col = static_cast<int>(i % cols);
            const int py = y + row * (rowH + gap);
            if (py + rowH <= bottomY - 4)
            {
                presetButtons[i]->setVisible(true);
                presetButtons[i]->setBounds(area.getX() + col * (colW + gap), py, colW, rowH);
            }
            else
            {
                presetButtons[i]->setVisible(false);
            }
        }
    }

private:
    void attachParamListeners()
    {
        processor.getAPVTS().addParameterListener(AydinDrawAudioProcessor::paramId(currentEffect, "mode"), this);
        processor.getAPVTS().addParameterListener("stutter_mask", this);
        processor.getAPVTS().addParameterListener("auto_duck", this);
    }

    void detachParamListeners()
    {
        processor.getAPVTS().removeParameterListener(AydinDrawAudioProcessor::paramId(currentEffect, "mode"), this);
        processor.getAPVTS().removeParameterListener("stutter_mask", this);
        processor.getAPVTS().removeParameterListener("auto_duck", this);
    }

    void parameterChanged(const juce::String&, float) override
    {
        juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<PresetInspectorPanel>(this)]
        {
            if (safeThis != nullptr)
            {
                safeThis->updateModeButtonStates();
                safeThis->updateDuckButtonState();
                safeThis->stutterGrid.repaint();
                safeThis->repaint();
            }
        });
    }

    void updateDuckButtonState()
    {
        const bool on = processor.getAPVTS().getRawParameterValue("auto_duck")->load() > 0.1f;
        autoDuckBtn.setToggleState(on, juce::dontSendNotification);
    }

    void updateModeButtonStates()
    {
        const int globalIdx = static_cast<int>(std::round(
            processor.getAPVTS().getRawParameterValue(AydinDrawAudioProcessor::paramId(currentEffect, "mode"))->load()));
        const int modeIdx = (hasSelectedStroke && selectedStrokeModeOverride >= 0) ? selectedStrokeModeOverride : globalIdx;
        for (size_t i = 0; i < modeButtons.size(); ++i)
            modeButtons[i]->setToggleState(static_cast<int>(i) == modeIdx, juce::dontSendNotification);
    }

    void rebuildModePills()
    {
        modeButtons.clear();
        const auto labels = getModeLabelsFor(currentEffect);
        const auto accent = getEffectColour(currentEffect);
        for (int i = 0; i < labels.size(); ++i)
        {
            auto btn = std::make_unique<SoftPillButton>(labels[i], VectorIcon::Brush, false);
            btn->setAccentColour(accent);
            btn->setClickingTogglesState(false);
            btn->onClick = [this, i]
            {
                if (auto* p = processor.getAPVTS().getParameter(AydinDrawAudioProcessor::paramId(currentEffect, "mode")))
                    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(i)));
                if (hasSelectedStroke)
                {
                    selectedStrokeModeOverride = i;
                    if (onStrokeOverrideChanged)
                        onStrokeOverrideChanged(i, -1);
                }
                if (currentEffect == EffectType::Reverse)
                    processor.getEngine().markReverseDirty();
                updateModeButtonStates();
                if (onModeChanged)
                    onModeChanged();
            };
            addAndMakeVisible(*btn);
            modeButtons.push_back(std::move(btn));
        }
        updateModeButtonStates();
    }

    void rebuildPresetPills()
    {
        presetButtons.clear();
        const auto& list = processor.getPresetLibrary().getPresetsFor(currentEffect);
        const auto accent = getEffectColour(currentEffect);
        const auto activeName = processor.getActivePresetName(currentEffect);

        for (const auto& preset : list)
        {
            auto btn = std::make_unique<SoftPillButton>(preset.name, VectorIcon::Brush, false);
            btn->setAccentColour(accent);
            btn->setToggleState(preset.name == activeName, juce::dontSendNotification);
            btn->onClick = [this, preset]
            {
                processor.applyPreset(preset);
                rebuildPresetPills();
                resized();
                repaint();
            };
            addAndMakeVisible(*btn);
            presetButtons.push_back(std::move(btn));
        }
    }

    void commitSavePreset()
    {
        const auto name = presetNameInput.getText().trim();
        if (name.isNotEmpty())
        {
            const auto p = processor.captureCurrentAsPreset(currentEffect, name);
            processor.getPresetLibrary().addUserPreset(p);
            processor.applyPreset(p);
        }
        savingInline = false;
        presetNameInput.setVisible(false);
        confirmSaveBtn.setVisible(false);
        rebuildPresetPills();
        resized();
        repaint();
    }

    AydinDrawAudioProcessor& processor;
    EffectType currentEffect = EffectType::Throw;

    std::array<juce::Slider, 3> sliders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 3> sliderAttachments;

    juce::Slider strokeInSlider, strokeOutSlider, strokeTailSlider;
    ShapeCurve currentStrokeShape;
    bool updatingStrokeSliders = false;
    bool hasSelectedStroke = false;
    int selectedStrokeModeOverride = -1;

    SoftPillButton autoDuckBtn { "Duck", VectorIcon::Brush, false };

    std::vector<std::unique_ptr<SoftPillButton>> modeButtons;
    std::vector<std::unique_ptr<SoftPillButton>> presetButtons;
    std::vector<std::unique_ptr<SoftPillButton>> shapeButtons;

    StutterGridComponent stutterGrid;
    SoftPillButton savePresetBtn { "+ Save Current", VectorIcon::Brush, false };
    SoftPillButton confirmSaveBtn { "Save", VectorIcon::Brush, false };
    juce::TextEditor presetNameInput;

    bool savingInline = false;
    bool showShapeStrip = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetInspectorPanel)
};

} // namespace aydin
