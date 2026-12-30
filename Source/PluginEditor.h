#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/AydinTheme.h"
#include "UI/WaveformCanvas.h"
#include "UI/EffectCardComponent.h"
#include "UI/PresetInspectorPanel.h"
#include <array>

namespace aydin
{

class ToDawDragButton : public SoftPillButton
{
public:
    ToDawDragButton() : SoftPillButton("TO DAW", VectorIcon::ToDaw, true)
    {
        setAccentColour(Theme::ledRed);
        setHighlightedStyle(true);
    }

    std::function<juce::File()> onRenderWavForDrag;
    std::function<void()> onClickExportDialog;

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStarted = false;
        SoftPillButton::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragStarted && e.getDistanceFromDragStart() > 5)
        {
            dragStarted = true;
            if (onRenderWavForDrag)
            {
                const auto file = onRenderWavForDrag();
                if (file.existsAsFile())
                {
                    juce::DragAndDropContainer::performExternalDragDropOfFiles(
                        { file.getFullPathName() }, false, this);
                }
            }
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!dragStarted && contains(e.getPosition()))
        {
            if (onClickExportDialog)
                onClickExportDialog();
        }
        dragStarted = false;
        SoftPillButton::mouseUp(e);
    }

private:
    bool dragStarted = false;
};

class AydinDrawAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      public juce::DragAndDropContainer,
                                      private juce::Timer
{
public:
    explicit AydinDrawAudioProcessorEditor(AydinDrawAudioProcessor&);
    ~AydinDrawAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void advanceAnimationForPreview(double dtSeconds, float previewAudioLevel);

private:
    void timerCallback() override;
    void selectEffect(EffectType t);
    void updateTopButtons();
    void openLoadAudioChooser();
    void openSaveWavChooser();

    AydinDrawAudioProcessor& audioProcessor;
    AydinLookAndFeel lookAndFeel;

    // Top Toolbar
    SoftPillButton drawBtn   { "Draw",  VectorIcon::Brush,  true };
    SoftPillButton eraseBtn  { "Erase", VectorIcon::Eraser, true };
    SoftPillButton undoBtn   { "",      VectorIcon::Undo,   true };
    SoftPillButton redoBtn   { "",      VectorIcon::Redo,   true };
    SoftPillButton clearBtn  { "Clear", VectorIcon::Trash,  true };

    SoftPillButton playBtn    { "Play",  VectorIcon::Play,   true };
    SoftPillButton loopBtn    { "Loop",  VectorIcon::Loop,   true };
    SoftPillButton captureBtn { "Rec",   VectorIcon::Record, true };
    SoftPillButton loadBtn    { "Load",  VectorIcon::Folder, true };
    SoftPillButton snapBtn    { "Snap",  VectorIcon::Snap,   true };
    SoftPillButton shapeBtn   { "Shape", VectorIcon::Shape,  true };
    ToDawDragButton toDawBtn;

    // Footer studio bar controls
    SoftPillButton bypassBtn  { "Bypass", VectorIcon::Brush, false };
    SoftPillButton abSlotBtn  { "A",      VectorIcon::Brush, false };
    juce::Slider outputGainSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputGainAttachment;

    // Footer Zoom buttons
    SoftPillButton zoomOutBtn { "-",   VectorIcon::Brush, false };
    SoftPillButton zoomFitBtn { "Fit", VectorIcon::Brush, false };
    SoftPillButton zoomInBtn  { "+",   VectorIcon::Brush, false };

    // Main Views
    WaveformCanvas waveformCanvas;
    std::array<std::unique_ptr<EffectCardComponent>, kNumEffects> effectCards;
    PresetInspectorPanel inspectorPanel;

    std::unique_ptr<juce::FileChooser> activeChooser;
    juce::String transientStatusMessage;
    int statusClearTicks = 0;
    float ledPhase = 0.0f;
    float smoothedAudioGlow = 0.0f;
    float smoothedInMeter = 0.0f;
    float smoothedOutMeter = 0.0f;
    float peakHoldIn = 0.0f;
    float peakHoldOut = 0.0f;
    double smokeTime = 0.0;
    int uiTickCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AydinDrawAudioProcessorEditor)
};

} // namespace aydin
