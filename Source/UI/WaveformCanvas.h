#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "AydinTheme.h"

namespace aydin
{

class WaveformCanvas : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer
{
public:
    explicit WaveformCanvas(AydinDrawAudioProcessor& proc);
    ~WaveformCanvas() override;

    std::function<void(EffectType)> onStrokeSelectedEffect;
    std::function<void(const StrokeRegion*)> onSelectedStrokeChanged;

    void zoomBy(double factor);
    void fitToContent();
    uint64_t getSelectedStrokeId() const noexcept { return selectedStrokeId; }
    const StrokeRegion* findSelectedStroke() const noexcept;
    void updateSelectedStrokeShape(const ShapeCurve& newShape, bool pushUndo);
    void updateSelectedStrokeOverride(int customMode, int customStutterMask);
    void applyShapePresetToSelected(ShapePreset preset);
    void clearSelection();

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { fileDragHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { fileDragHover = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    enum class DragMode
    {
        None = 0,
        PaintNew,
        MoveStroke,
        ResizeLeft,
        ResizeRight,
        EditFadeIn,
        EditFadeOut,
        EditIntensity,
        EditTail,
        PanView,
        ScrubRuler
    };

    void timerCallback() override;

    static constexpr int kRulerHeight = 26;
    juce::Rectangle<float> getWaveArea() const noexcept;
    double xToBeat(float x) const noexcept;
    float beatToX(double beat) const noexcept;
    double maybeSnapBeat(double rawBeat) const;

    struct StrokeLaneInfo
    {
        uint64_t strokeId = 0;
        int lane = 0;
        int laneCount = 1;
    };

    std::vector<StrokeLaneInfo> computeStrokeLanes() const;
    juce::Rectangle<float> getLaneRect(juce::Rectangle<float> waveRect, int lane, int laneCount) const noexcept;
    const StrokeRegion* findStrokeAt(juce::Point<float> pos, DragMode& outHitZone) const;
    void paintRuler(juce::Graphics& g, juce::Rectangle<float> ruler);
    void paintWaveformModern(juce::Graphics& g, juce::Rectangle<float> waveRect);
    void paintStrokes(juce::Graphics& g, juce::Rectangle<float> waveRect);
    void paintSingleStroke(juce::Graphics& g, const StrokeRegion& s, juce::Rectangle<float> laneRect,
                           bool isSelected, bool isGhost, bool isLiveFiring);
    void paintPlayhead(juce::Graphics& g, juce::Rectangle<float> ruler, juce::Rectangle<float> waveRect);

    AydinDrawAudioProcessor& processor;

    double viewStartBeat = 0.0;
    double viewLengthBeats = 16.0; // Default 4 bars (16 beats) visible

    DragMode dragMode = DragMode::None;
    uint64_t selectedStrokeId = 0;
    uint64_t hoveredStrokeId = 0;
    uint64_t lastAudioVersion = 0;

    // Ghost / Active drag state
    double dragStartBeat = 0.0;
    double dragCurrentBeat = 0.0;
    float dragStartX = 0.0f;
    double dragInitialViewStart = 0.0;
    StrokeRegion dragSnapshot;
    bool fileDragHover = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformCanvas)
};

} // namespace aydin
