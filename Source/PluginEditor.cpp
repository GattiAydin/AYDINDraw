#include "PluginEditor.h"

namespace aydin
{

AydinDrawAudioProcessorEditor::AydinDrawAudioProcessorEditor(AydinDrawAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      waveformCanvas(p),
      inspectorPanel(p)
{
    setLookAndFeel(&lookAndFeel);

    // Top tool & action buttons
    drawBtn.onClick = [this]
    {
        audioProcessor.setToolMode(ToolMode::Draw);
        updateTopButtons();
    };
    eraseBtn.onClick = [this]
    {
        audioProcessor.setToolMode(ToolMode::Erase);
        updateTopButtons();
    };
    undoBtn.onClick = [this]
    {
        audioProcessor.undo();
        waveformCanvas.repaint();
        updateTopButtons();
    };
    redoBtn.onClick = [this]
    {
        audioProcessor.redo();
        waveformCanvas.repaint();
        updateTopButtons();
    };
    clearBtn.onClick = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isShiftDown() || audioProcessor.getStrokes().empty())
        {
            audioProcessor.getEngine().getTimeline().clear();
            audioProcessor.getEngine().setCaptureArmed(true);
            transientStatusMessage = "Cleared captured audio & strokes";
            statusClearTicks = 90;
        }
        else
        {
            audioProcessor.clearAllStrokes();
            transientStatusMessage = "Cleared strokes (click Clear again to clear audio)";
            statusClearTicks = 90;
        }
        inspectorPanel.setSelectedStroke(waveformCanvas.findSelectedStroke(), audioProcessor.isShapeModeEnabled());
        waveformCanvas.repaint();
        updateTopButtons();
    };

    playBtn.onClick = [this]
    {
        auto& eng = audioProcessor.getEngine();
        const bool next = !eng.isInternalPlaying();
        if (next && eng.getTimeline().getValidSamples() <= 0)
        {
            transientStatusMessage = "Play vocal in FL Studio or load a WAV file first";
            statusClearTicks = 90;
            return;
        }
        eng.setInternalPlay(next);
        updateTopButtons();
    };

    loopBtn.onClick = [this]
    {
        auto& eng = audioProcessor.getEngine();
        eng.setLoopEnabled(!eng.isLoopEnabled());
        updateTopButtons();
    };

    captureBtn.onClick = [this]
    {
        auto& eng = audioProcessor.getEngine();
        eng.setCaptureArmed(!eng.isCaptureArmed());
        updateTopButtons();
    };

    loadBtn.onClick = [this] { openLoadAudioChooser(); };

    snapBtn.onClick = [this]
    {
        audioProcessor.setSnapEnabled(!audioProcessor.isSnapEnabled());
        waveformCanvas.repaint();
        updateTopButtons();
    };

    shapeBtn.onClick = [this]
    {
        audioProcessor.setShapeModeEnabled(!audioProcessor.isShapeModeEnabled());
        inspectorPanel.setSelectedStroke(waveformCanvas.findSelectedStroke(),
                                         audioProcessor.isShapeModeEnabled());
        waveformCanvas.repaint();
        updateTopButtons();
    };

    toDawBtn.onRenderWavForDrag = [this]() -> juce::File
    {
        if (audioProcessor.getEngine().getTimeline().getValidSamples() <= 0)
        {
            transientStatusMessage = "Nothing captured yet to export";
            statusClearTicks = 90;
            return {};
        }
        transientStatusMessage = "Dragging rendered audio to DAW...";
        statusClearTicks = 90;
        return audioProcessor.exportToDawWav();
    };
    toDawBtn.onClickExportDialog = [this] { openSaveWavChooser(); };

    zoomOutBtn.onClick = [this] { waveformCanvas.zoomBy(1.30); };
    zoomFitBtn.onClick = [this] { waveformCanvas.fitToContent(); };
    zoomInBtn.onClick  = [this] { waveformCanvas.zoomBy(0.75); };

    // Footer Studio Controls: Bypass, A/B Compare, Output Trim
    bypassBtn.setAccentColour(Theme::ledRed);
    bypassBtn.onClick = [this]
    {
        if (auto* p = audioProcessor.getAPVTS().getParameter("global_bypass"))
        {
            const bool cur = audioProcessor.getAPVTS().getRawParameterValue("global_bypass")->load() > 0.5f;
            p->setValueNotifyingHost(cur ? 0.0f : 1.0f);
            updateTopButtons();
            transientStatusMessage = cur ? "FX Active" : "Global Bypass ON (dry passthrough)";
            statusClearTicks = 75;
        }
    };

    abSlotBtn.setAccentColour(juce::Colour(0xFF38BDF8));
    abSlotBtn.setTooltip("Toggle A/B comparison (Shift+Click to copy active slot to alternate)");
    abSlotBtn.onClick = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isShiftDown())
        {
            audioProcessor.copyActiveSlotToAlternate();
            transientStatusMessage = audioProcessor.isUsingSlotB()
                ? "Copied B -> A snapshot" : "Copied A -> B snapshot";
            statusClearTicks = 90;
        }
        else
        {
            audioProcessor.toggleABSlot();
            waveformCanvas.clearSelection();
            inspectorPanel.setEffect(audioProcessor.getSelectedEffect());
            inspectorPanel.setSelectedStroke(nullptr, audioProcessor.isShapeModeEnabled());
            for (auto& c : effectCards)
                if (c != nullptr)
                    c->refreshTag();
            waveformCanvas.repaint();
            transientStatusMessage = audioProcessor.isUsingSlotB()
                ? "Switched to Slot B (Shift+Click A/B to copy)"
                : "Switched to Slot A (Shift+Click A/B to copy)";
            statusClearTicks = 90;
        }
        updateTopButtons();
    };

    outputGainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    outputGainSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    outputGainSlider.setDoubleClickReturnValue(true, 0.0);
    outputGainSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xFFE2E8F0));
    outputGainSlider.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    outputGainSlider.onValueChange = [this] { repaint(0, getHeight() - 30, getWidth(), 30); };
    outputGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), "output_gain", outputGainSlider);
    addAndMakeVisible(outputGainSlider);

    for (auto* b : { &drawBtn, &eraseBtn, &undoBtn, &redoBtn, &clearBtn,
                     &playBtn, &loopBtn, &captureBtn, &loadBtn, &snapBtn, &shapeBtn,
                     &bypassBtn, &abSlotBtn,
                     &zoomOutBtn, &zoomFitBtn, &zoomInBtn })
        addAndMakeVisible(*b);
    addAndMakeVisible(toDawBtn);

    drawBtn.setAccentColour(Theme::ledRedSoft);
    eraseBtn.setAccentColour(juce::Colour(0xFFF87171));
    playBtn.setAccentColour(juce::Colour(0xFF34D399));
    loopBtn.setAccentColour(Theme::ledRedSoft);
    captureBtn.setAccentColour(Theme::ledRed);
    snapBtn.setAccentColour(Theme::ledRedSoft);
    shapeBtn.setAccentColour(juce::Colour(0xFFE2E8F0));

    addAndMakeVisible(waveformCanvas);
    addAndMakeVisible(inspectorPanel);

    waveformCanvas.onStrokeSelectedEffect = [this](EffectType t) { selectEffect(t); };
    waveformCanvas.onSelectedStrokeChanged = [this](const StrokeRegion* s)
    {
        inspectorPanel.setSelectedStroke(s, audioProcessor.isShapeModeEnabled());
    };

    inspectorPanel.onApplyShapePreset = [this](ShapePreset sp)
    {
        waveformCanvas.applyShapePresetToSelected(sp);
    };
    inspectorPanel.onStrokeDetailChanged = [this](const ShapeCurve& curve, bool pushUndo)
    {
        waveformCanvas.updateSelectedStrokeShape(curve, pushUndo);
    };
    inspectorPanel.onStrokeOverrideChanged = [this](int customMode, int customStutterMask)
    {
        waveformCanvas.updateSelectedStrokeOverride(customMode, customStutterMask);
        for (auto& c : effectCards)
            if (c != nullptr)
                c->refreshTag();
    };
    inspectorPanel.onModeChanged = [this]
    {
        for (auto& c : effectCards)
            c->refreshTag();
    };

    for (int i = 0; i < kNumEffects; ++i)
    {
        const auto t = static_cast<EffectType>(i);
        effectCards[static_cast<size_t>(i)] = std::make_unique<EffectCardComponent>(audioProcessor, t);
        effectCards[static_cast<size_t>(i)]->onSelected = [this](EffectType chosen) { selectEffect(chosen); };
        addAndMakeVisible(*effectCards[static_cast<size_t>(i)]);
    }

    selectEffect(audioProcessor.getSelectedEffect());
    inspectorPanel.setSelectedStroke(waveformCanvas.findSelectedStroke(), audioProcessor.isShapeModeEnabled());
    updateTopButtons();
    setResizable(true, true);
    setResizeLimits(1060, 640, 1680, 1040);
    setSize(1140, 710);
    startTimerHz(45);
}

AydinDrawAudioProcessorEditor::~AydinDrawAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void AydinDrawAudioProcessorEditor::selectEffect(EffectType t)
{
    audioProcessor.setSelectedEffect(t);
    for (int i = 0; i < kNumEffects; ++i)
        effectCards[static_cast<size_t>(i)]->setSelected(static_cast<EffectType>(i) == t);
    inspectorPanel.setEffect(t);
}

void AydinDrawAudioProcessorEditor::updateTopButtons()
{
    const auto& eng = audioProcessor.getEngine();
    drawBtn.setToggleState(audioProcessor.getToolMode() == ToolMode::Draw, juce::dontSendNotification);
    eraseBtn.setToggleState(audioProcessor.getToolMode() == ToolMode::Erase, juce::dontSendNotification);
    undoBtn.setEnabled(audioProcessor.canUndo());
    redoBtn.setEnabled(audioProcessor.canRedo());

    const bool playing = eng.isInternalPlaying();
    playBtn.setToggleState(playing, juce::dontSendNotification);
    playBtn.setButtonText(playing ? "Stop" : "Play");
    playBtn.setIcon(playing ? VectorIcon::Stop : VectorIcon::Play);

    loopBtn.setToggleState(eng.isLoopEnabled(), juce::dontSendNotification);

    const bool recArmed = eng.isCaptureArmed();
    captureBtn.setToggleState(recArmed, juce::dontSendNotification);
    captureBtn.setButtonText(recArmed ? "Rec" : "Lock");
    captureBtn.setIcon(recArmed ? VectorIcon::Record : VectorIcon::Lock);
    captureBtn.setAccentColour(recArmed ? juce::Colour(0xFFF87171) : juce::Colour(0xFF94A3B8));

    snapBtn.setToggleState(audioProcessor.isSnapEnabled(), juce::dontSendNotification);
    shapeBtn.setToggleState(audioProcessor.isShapeModeEnabled(), juce::dontSendNotification);

    const bool bypassed = audioProcessor.getAPVTS().getRawParameterValue("global_bypass")->load() > 0.5f;
    bypassBtn.setToggleState(bypassed, juce::dontSendNotification);
    bypassBtn.setButtonText(bypassed ? "Bypassed" : "Bypass");

    const bool slotB = audioProcessor.isUsingSlotB();
    abSlotBtn.setToggleState(slotB, juce::dontSendNotification);
    abSlotBtn.setButtonText(slotB ? "B" : "A");
    abSlotBtn.setAccentColour(slotB ? juce::Colour(0xFFFBBF24) : juce::Colour(0xFF38BDF8));
}

void AydinDrawAudioProcessorEditor::advanceAnimationForPreview(double dtSeconds, float previewAudioLevel)
{
    ledPhase += static_cast<float>(dtSeconds * 1.9);
    if (ledPhase > juce::MathConstants<float>::twoPi)
        ledPhase -= juce::MathConstants<float>::twoPi;
    smokeTime += dtSeconds;
    const float targetLevel = juce::jlimit(0.0f, 1.0f, previewAudioLevel * 1.55f);
    smoothedAudioGlow += (targetLevel > smoothedAudioGlow ? 0.30f : 0.10f) * (targetLevel - smoothedAudioGlow);
    smoothedInMeter = juce::jlimit(0.0f, 1.0f, previewAudioLevel * 0.85f);
    smoothedOutMeter = juce::jlimit(0.0f, 1.0f, previewAudioLevel * 0.96f);
    peakHoldIn = std::max(peakHoldIn * 0.985f, smoothedInMeter);
    peakHoldOut = std::max(peakHoldOut * 0.985f, smoothedOutMeter);

    for (int i = 0; i < kNumEffects; ++i)
    {
        if (effectCards[static_cast<size_t>(i)] != nullptr)
        {
            const float act = audioProcessor.getEngine().getEffectActivity(static_cast<EffectType>(i));
            effectCards[static_cast<size_t>(i)]->setLiveActivity(act);
        }
    }
}

void AydinDrawAudioProcessorEditor::timerCallback()
{
    // Smooth 45fps LED breathing + horizontal smoke drift + live meters & card glow
    ledPhase += 0.042f;
    if (ledPhase > juce::MathConstants<float>::twoPi)
        ledPhase -= juce::MathConstants<float>::twoPi;

    smokeTime += 1.0 / 45.0;

    const auto& eng = audioProcessor.getEngine();
    const float outLvl = eng.getUiAudioLevel();
    const float inLvl  = eng.getUiInputLevel();

    const float targetLevel = juce::jlimit(0.0f, 1.0f, outLvl * 1.55f);
    smoothedAudioGlow += (targetLevel > smoothedAudioGlow ? 0.22f : 0.06f) * (targetLevel - smoothedAudioGlow);

    const float normIn  = juce::jlimit(0.0f, 1.0f, std::pow(juce::jlimit(0.0f, 1.2f, inLvl), 0.55f));
    const float normOut = juce::jlimit(0.0f, 1.0f, std::pow(juce::jlimit(0.0f, 1.2f, outLvl), 0.55f));
    smoothedInMeter  += (normIn  > smoothedInMeter  ? 0.42f : 0.12f) * (normIn  - smoothedInMeter);
    smoothedOutMeter += (normOut > smoothedOutMeter ? 0.42f : 0.12f) * (normOut - smoothedOutMeter);
    peakHoldIn  = std::max(peakHoldIn  * 0.988f, smoothedInMeter);
    peakHoldOut = std::max(peakHoldOut * 0.988f, smoothedOutMeter);

    for (int i = 0; i < kNumEffects; ++i)
    {
        if (effectCards[static_cast<size_t>(i)] != nullptr)
            effectCards[static_cast<size_t>(i)]->setLiveActivity(eng.getEffectActivity(static_cast<EffectType>(i)));
    }

    repaint(0, 0, 420, 58);
    repaint(0, getHeight() - 30, getWidth(), 30);

    if ((++uiTickCounter & 1) == 0)
    {
        updateTopButtons();
        if (statusClearTicks > 0)
        {
            --statusClearTicks;
            if (statusClearTicks == 0)
                transientStatusMessage.clear();
        }
    }
}

void AydinDrawAudioProcessorEditor::openLoadAudioChooser()
{
    activeChooser = std::make_unique<juce::FileChooser>(
        "Select Vocal Audio File",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory),
        "*.wav;*.aiff;*.aif;*.mp3;*.flac");

    activeChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file.existsAsFile() && audioProcessor.loadAudioFile(file))
            {
                waveformCanvas.fitToContent();
                transientStatusMessage = "Loaded: " + file.getFileName();
                statusClearTicks = 90;
                updateTopButtons();
            }
        });
}

void AydinDrawAudioProcessorEditor::openSaveWavChooser()
{
    if (audioProcessor.getEngine().getTimeline().getValidSamples() <= 0)
    {
        transientStatusMessage = "Play audio in FL Studio or load a file first before exporting";
        statusClearTicks = 90;
        return;
    }

    activeChooser = std::make_unique<juce::FileChooser>(
        "Export Processed Vocal WAV (or drag TO DAW directly onto Playlist)",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("AYDIN_Draw_Vocal.wav"),
        "*.wav");

    activeChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            auto file = chooser.getResult();
            if (file != juce::File{})
            {
                if (!file.hasFileExtension(".wav"))
                    file = file.withFileExtension(".wav");
                auto out = audioProcessor.getEngine().renderProcessedWavToFile(
                    audioProcessor.readCurrentSettings(), audioProcessor.readGlobalSettings(), file);
                if (out.existsAsFile())
                {
                    transientStatusMessage = "Exported: " + out.getFileName();
                    statusClearTicks = 90;
                }
            }
        });
}

void AydinDrawAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(Theme::bgMain);

    // Top Header Bar (Concept 1: Crimson Neon Frame + Smooth Animated Red LED)
    const auto header = bounds.withHeight(56.0f);
    g.setColour(Theme::bgHeader);
    g.fillRect(header);

    const float breath = 0.5f + 0.5f * std::sin(ledPhase);
    const float ledPower = juce::jlimit(0.0f, 1.25f, 0.58f + breath * 0.36f + smoothedAudioGlow * 0.32f);
    const juce::Colour ledRed(0xFFFF2A3B);

    // Subtle breathing crimson ambient wash in top-left corner
    {
        juce::ColourGradient topGlow(ledRed.withAlpha(0.11f + 0.08f * ledPower), 56.0f, 18.0f,
                                     juce::Colours::transparentBlack, 410.0f, 56.0f, false);
        g.setGradientFill(topGlow);
        g.fillRect(0.0f, 0.0f, 410.0f, 55.0f);
    }

    // Smooth horizontal smoke flowing left-to-right and dissolving underneath the Draw button
    {
        const float smokeEndX = static_cast<float>(drawBtn.getRight()) + 6.0f;
        g.saveState();
        g.reduceClipRegion(0, 0, static_cast<int>(std::ceil(smokeEndX)), 55);

        const float st = static_cast<float>(smokeTime);

        // 1. Drifting elongated radial smoke wisps (dissolve smoothly underneath Draw button)
        for (int i = 0; i < 8; ++i)
        {
            const float speed = 0.16f + static_cast<float>(i % 3) * 0.035f;
            const float phase = std::fmod(st * speed + static_cast<float>(i) / 8.0f, 1.0f);
            const float cx = -24.0f + phase * (smokeEndX + 16.0f);
            const float cy = 26.0f + std::sin(phase * 6.28f + static_cast<float>(i) * 1.35f) * 10.5f;

            float env = 1.0f;
            if (phase < 0.14f)
                env = ShapeCurve::smoothStep(phase / 0.14f);
            else if (phase > 0.50f)
                env = ShapeCurve::smoothStep(1.0f - (phase - 0.50f) / 0.50f);

            const float rw = 38.0f + phase * 22.0f;
            const float rh = 14.0f + static_cast<float>(i % 2) * 4.5f;
            const juce::Colour mistCol = (phase < 0.42f)
                ? ledRed.interpolatedWith(juce::Colour(0xFFE2E8F0), (phase / 0.42f) * 0.72f + 0.18f)
                : juce::Colour(0xFFD8E0EC);
            const float alpha = env * (0.115f + 0.055f * ledPower);

            juce::ColourGradient puff(mistCol.withAlpha(alpha), 0.0f, 0.0f,
                                      mistCol.withAlpha(0.0f), rh, 0.0f, true);
            g.saveState();
            g.addTransform(juce::AffineTransform::scale(rw / rh, 1.0f).translated(cx, cy));
            g.setGradientFill(puff);
            g.fillEllipse(-rh, -rh, rh * 2.0f, rh * 2.0f);
            g.restoreState();
        }

        // 2. Three silky curled horizontal smoke ribbons dissolving under Draw
        for (int wisp = 0; wisp < 3; ++wisp)
        {
            const float baseY = 20.0f + static_cast<float>(wisp) * 8.0f;
            const float spd = 1.45f + static_cast<float>(wisp) * 0.35f;
            constexpr int steps = 40;

            std::array<float, steps + 1> topY {};
            std::array<float, steps + 1> botY {};
            std::array<float, steps + 1> xs {};

            for (int s = 0; s <= steps; ++s)
            {
                const float u = static_cast<float>(s) / static_cast<float>(steps);
                const float x = -8.0f + u * (smokeEndX + 8.0f);
                xs[static_cast<size_t>(s)] = x;

                const float wave = std::sin(x * 0.034f - st * spd + static_cast<float>(wisp) * 2.1f) * 5.2f
                                 + std::cos(x * 0.060f - st * (spd * 1.45f) + static_cast<float>(wisp)) * 2.4f;
                const float halfThick = 6.2f + 4.2f * (0.5f + 0.5f * std::sin(x * 0.044f - st * 1.2f + static_cast<float>(wisp)));
                topY[static_cast<size_t>(s)] = baseY + wave - halfThick;
                botY[static_cast<size_t>(s)] = baseY + wave + halfThick;
            }

            juce::Path ribbon;
            ribbon.startNewSubPath(xs[0], topY[0]);
            for (int s = 1; s <= steps; ++s)
                ribbon.lineTo(xs[static_cast<size_t>(s)], topY[static_cast<size_t>(s)]);
            for (int s = steps; s >= 0; --s)
                ribbon.lineTo(xs[static_cast<size_t>(s)], botY[static_cast<size_t>(s)]);
            ribbon.closeSubPath();

            const juce::Colour startCol = ledRed.interpolatedWith(juce::Colour(0xFFE2E8F0), 0.42f)
                                                .withAlpha(0.13f + 0.075f * ledPower);
            juce::ColourGradient grad(startCol, 8.0f, baseY,
                                      juce::Colour(0x0094A3B8), smokeEndX - 8.0f, baseY, false);
            grad.addColour(0.45, juce::Colour(0xFFE2E8F0).withAlpha(0.095f + 0.03f * ledPower));
            grad.addColour(0.76, juce::Colour(0xFF94A3B8).withAlpha(0.03f));
            g.setGradientFill(grad);
            g.fillPath(ribbon);
        }

        g.restoreState();
    }

    // Glowing crimson header underline (brighter near LED, fading softly rightward)
    {
        juce::ColourGradient lineGrad(ledRed.withAlpha(0.55f + 0.20f * ledPower), 40.0f, 55.0f,
                                      ledRed.withAlpha(0.16f), bounds.getWidth(), 55.0f, false);
        g.setGradientFill(lineGrad);
        g.fillRect(0.0f, 55.0f, bounds.getWidth(), 1.5f);
    }

    // Recessed soft glass trays behind top button clusters
    auto drawTray = [&](juce::Component& firstBtn, juce::Component& lastBtn)
    {
        const auto tray = juce::Rectangle<float>(
            static_cast<float>(firstBtn.getX() - 4), 9.0f,
            static_cast<float>(lastBtn.getRight() - firstBtn.getX() + 8), 38.0f);
        g.setColour(Theme::bgTray.withAlpha(0.72f));
        g.fillRoundedRectangle(tray, 10.5f);
        g.setColour(Theme::borderSubtle);
        g.drawRoundedRectangle(tray, 10.5f, 1.0f);
    };
    drawTray(drawBtn, clearBtn);
    drawTray(captureBtn, loopBtn);
    drawTray(snapBtn, shapeBtn);

    // Brand Logo: Rounded dark-crimson glass square with smooth animated Red LED "A"
    const auto badge = juce::Rectangle<float>(16.0f, 14.0f, 28.0f, 28.0f);
    g.setColour(juce::Colour(0xFF1A0B0E));
    g.fillRoundedRectangle(badge, 7.2f);
    {
        juce::ColourGradient innerGlow(ledRed.withAlpha(0.18f + 0.18f * ledPower), badge.getCentreX(), badge.getCentreY(),
                                       juce::Colours::transparentBlack, badge.getX(), badge.getY(), true);
        g.setGradientFill(innerGlow);
        g.fillRoundedRectangle(badge, 7.2f);
    }
    g.setColour(ledRed.withAlpha(0.40f + 0.25f * ledPower));
    g.drawRoundedRectangle(badge.reduced(0.5f), 7.2f, 1.1f);

    const auto ab = badge.reduced(6.5f);
    juce::Path aPath;
    aPath.startNewSubPath(ab.getX() + ab.getWidth() * 0.10f, ab.getBottom());
    aPath.lineTo(ab.getCentreX(), ab.getY());
    aPath.lineTo(ab.getRight() - ab.getWidth() * 0.10f, ab.getBottom());
    aPath.startNewSubPath(ab.getX() + ab.getWidth() * 0.24f, ab.getY() + ab.getHeight() * 0.65f);
    aPath.lineTo(ab.getRight() - ab.getWidth() * 0.24f, ab.getY() + ab.getHeight() * 0.65f);

    // Multi-layer smooth LED bloom
    g.setColour(ledRed.withAlpha(0.08f + 0.08f * ledPower));
    g.strokePath(aPath, juce::PathStrokeType(9.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(ledRed.withAlpha(0.18f + 0.14f * ledPower));
    g.strokePath(aPath, juce::PathStrokeType(5.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(ledRed.withAlpha(0.45f + 0.25f * ledPower));
    g.strokePath(aPath, juce::PathStrokeType(3.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(ledRed.interpolatedWith(juce::Colours::white, 0.25f + 0.20f * ledPower));
    g.strokePath(aPath, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(0xFFFFD8DC).withAlpha(0.65f + 0.30f * ledPower));
    g.strokePath(aPath, juce::PathStrokeType(0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Wordmark: AYDIN (crisp white) + Draw (smooth glowing red LED)
    g.setColour(Theme::textPrimary);
    g.setFont(Theme::font(16.0f, true));
    g.drawText("AYDIN", 52, 14, 56, 28, juce::Justification::centredLeft, false);

    g.setFont(Theme::fontMedium(16.0f));
    g.setColour(ledRed.withAlpha(0.22f + 0.18f * ledPower));
    g.drawText("Draw", 108, 15, 48, 28, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(0xFFFF3B4E).interpolatedWith(juce::Colour(0xFFFF7A85), 0.12f * ledPower));
    g.drawText("Draw", 107, 14, 48, 28, juce::Justification::centredLeft, false);

    // Subtle divider removed (replaced by clean glass trays)

    // Bottom Studio Status Footer (30px)
    const auto footer = bounds.withTop(bounds.getBottom() - 30.0f);
    g.setColour(Theme::bgHeader);
    g.fillRect(footer);
    g.setColour(Theme::borderSubtle);
    g.drawHorizontalLine(static_cast<int>(footer.getY()), 0.0f, bounds.getRight());

    const bool synced = audioProcessor.isHostSynced();
    const bool bypassed = audioProcessor.getAPVTS().getRawParameterValue("global_bypass")->load() > 0.5f;
    g.setColour(bypassed ? Theme::ledRed : (synced ? juce::Colour(0xFF34D399) : Theme::textMuted));
    g.fillEllipse(14.0f, footer.getCentreY() - 3.5f, 7.0f, 7.0f);

    const double bpm = audioProcessor.getCurrentBpm();
    const juce::String statusLeft = (synced ? "Synced " : "Ready ") + juce::String(bpm, 1) + " BPM";
    g.setColour(Theme::textSecond);
    g.setFont(Theme::fontMedium(10.5f));
    g.drawText(statusLeft, 26, static_cast<int>(footer.getY()), 114, 30, juce::Justification::centredLeft, false);

    // Output Trim label + live dB readout
    const float outDb = static_cast<float>(outputGainSlider.getValue());
    g.setColour(Theme::textMuted);
    g.setFont(Theme::fontMedium(10.0f));
    g.drawText("Out", outputGainSlider.getX() - 24, static_cast<int>(footer.getY()), 22, 30, juce::Justification::centredRight, false);

    const juce::String dbText = (outDb >= 0.05f ? "+" : "") + juce::String(outDb, 1) + "dB";
    g.setColour(std::abs(outDb) > 0.1f ? Theme::textPrimary : Theme::textSecond);
    g.setFont(Theme::fontMedium(10.0f));
    g.drawText(dbText, outputGainSlider.getRight() + 3, static_cast<int>(footer.getY()), 44, 30, juce::Justification::centredLeft, false);

    // Center hint / transient status message
    const int hintLeft = outputGainSlider.getRight() + 50;
    const int meterBlockLeft = zoomOutBtn.getX() - 126;
    const int hintW = std::max(0, meterBlockLeft - hintLeft - 8);
    if (hintW > 60)
    {
        const juce::String hint = transientStatusMessage.isNotEmpty()
            ? transientStatusMessage
            : juce::String::fromUTF8("Double-click word to auto-paint  \xe2\x80\xa2  Option+Drag to clone  \xe2\x80\xa2  Right-click erase");
        g.setColour(transientStatusMessage.isNotEmpty() ? juce::Colour(0xFF38BDF8) : Theme::textMuted);
        g.setFont(Theme::font(10.2f));
        g.drawText(hint, hintLeft, static_cast<int>(footer.getY()), hintW, 30, juce::Justification::centred, true);
    }

    // Live Dual IN / OUT LED Level Meter
    {
        const float mx = static_cast<float>(meterBlockLeft);
        const float my = footer.getCentreY() - 7.5f;
        const float barX = mx + 22.0f;
        const float barW = 94.0f;

        auto drawMeterRow = [&](float yPos, const char* lbl, float level, float peak)
        {
            g.setColour(Theme::textMuted);
            g.setFont(Theme::fontMedium(8.5f));
            g.drawText(lbl, juce::Rectangle<float>(mx, yPos - 1.5f, 20.0f, 8.0f), juce::Justification::centredRight, false);

            const auto track = juce::Rectangle<float>(barX, yPos, barW, 5.0f);
            g.setColour(Theme::bgWell);
            g.fillRoundedRectangle(track, 2.5f);

            const float fillW = barW * juce::jlimit(0.0f, 1.0f, level);
            if (fillW > 1.0f)
            {
                juce::ColourGradient meterGrad(juce::Colour(0xFF34D399), barX, yPos,
                                               Theme::ledRed, barX + barW, yPos, false);
                meterGrad.addColour(0.65, juce::Colour(0xFFFBBF24));
                g.setGradientFill(meterGrad);
                g.fillRoundedRectangle(track.withWidth(fillW), 2.5f);
            }

            if (peak > 0.04f)
            {
                const float px = barX + barW * juce::jlimit(0.0f, 0.99f, peak);
                g.setColour(peak > 0.88f ? Theme::ledRed : juce::Colours::white.withAlpha(0.75f));
                g.fillRect(px - 1.0f, yPos, 2.0f, 5.0f);
            }

            g.setColour(Theme::borderSubtle);
            g.drawRoundedRectangle(track, 2.5f, 0.7f);
        };

        drawMeterRow(my,        "IN",  smoothedInMeter,  peakHoldIn);
        drawMeterRow(my + 8.5f, "OUT", smoothedOutMeter, peakHoldOut);
    }
}

void AydinDrawAudioProcessorEditor::resized()
{
    const int w = getWidth();
    const int h = getHeight();

    // Header layout
    const int hy = 13;
    const int bh = 30;
    int x = 162;

    drawBtn.setBounds(x, hy, 68, bh);  x += 73;
    eraseBtn.setBounds(x, hy, 72, bh); x += 77;
    undoBtn.setBounds(x, hy, 32, bh);  x += 36;
    redoBtn.setBounds(x, hy, 32, bh);  x += 36;
    clearBtn.setBounds(x, hy, 68, bh);

    // Right side transport + workflow cluster (spaced for glass trays)
    int rx = w - 16;
    toDawBtn.setBounds(rx - 94, hy, 94, bh);  rx -= 106;
    shapeBtn.setBounds(rx - 74, hy, 74, bh);  rx -= 79;
    snapBtn.setBounds(rx - 68, hy, 68, bh);   rx -= 84;
    loopBtn.setBounds(rx - 68, hy, 68, bh);   rx -= 73;
    playBtn.setBounds(rx - 68, hy, 68, bh);   rx -= 73;
    loadBtn.setBounds(rx - 68, hy, 68, bh);   rx -= 73;
    captureBtn.setBounds(rx - 62, hy, 62, bh);

    // Footer studio bar controls
    const int fy = h - 25;
    bypassBtn.setBounds(142, fy, 64, 20);
    abSlotBtn.setBounds(211, fy, 32, 20);
    outputGainSlider.setBounds(274, fy + 1, 68, 18);

    zoomInBtn.setBounds(w - 38, fy, 24, 20);
    zoomFitBtn.setBounds(w - 70, fy, 28, 20);
    zoomOutBtn.setBounds(w - 98, fy, 24, 20);

    // Main content grid
    const int pad = 12;
    const int contentTop = 56 + pad;
    const int contentBottom = h - 30 - pad;
    const int contentH = contentBottom - contentTop;

    const int inspectorW = juce::jlimit(288, 316, static_cast<int>(static_cast<float>(w) * 0.265f));
    const int leftW = w - pad * 3 - inspectorW;

    inspectorPanel.setBounds(w - pad - inspectorW, contentTop, inspectorW, contentH);

    const int cardsH = 148;
    const int waveH = std::max(180, contentH - cardsH - 10);
    waveformCanvas.setBounds(pad, contentTop, leftW, waveH);

    // 7 Effect cards across bottom-left
    const int cardGap = 7;
    const int cardW = (leftW - cardGap * (kNumEffects - 1)) / kNumEffects;
    const int cardY = contentTop + waveH + 10;
    for (int i = 0; i < kNumEffects; ++i)
    {
        if (effectCards[static_cast<size_t>(i)] == nullptr)
            continue;
        const int extra = (i == kNumEffects - 1) ? (leftW - (cardW * kNumEffects + cardGap * (kNumEffects - 1))) : 0;
        effectCards[static_cast<size_t>(i)]->setBounds(pad + i * (cardW + cardGap), cardY, cardW + extra, cardsH);
    }
}

} // namespace aydin
