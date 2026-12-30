#include "WaveformCanvas.h"
#include <cmath>
#include <algorithm>
#include <numeric>

namespace aydin
{

WaveformCanvas::WaveformCanvas(AydinDrawAudioProcessor& proc)
    : processor(proc)
{
    setWantsKeyboardFocus(true);
    startTimerHz(30);
}

WaveformCanvas::~WaveformCanvas()
{
    stopTimer();
}

void WaveformCanvas::resized()
{
}

void WaveformCanvas::timerCallback()
{
    const auto ver = processor.getEngine().getTimeline().getVersion();
    if (ver != lastAudioVersion)
    {
        lastAudioVersion = ver;
        const double validBeats = processor.getEngine().getTimeline().getValidBeats();
        if (validBeats > viewStartBeat + viewLengthBeats && validBeats <= 64.0 && dragMode == DragMode::None)
        {
            const double targetBars = std::ceil(validBeats / 4.0) * 4.0;
            viewLengthBeats = juce::jlimit(8.0, 32.0, targetBars);
        }
    }
    repaint();
}

juce::Rectangle<float> WaveformCanvas::getWaveArea() const noexcept
{
    return getLocalBounds().toFloat().withTrimmedTop(static_cast<float>(kRulerHeight)).reduced(2.0f, 2.0f);
}

double WaveformCanvas::xToBeat(float x) const noexcept
{
    const auto area = getWaveArea();
    if (area.getWidth() <= 1.0f)
        return viewStartBeat;
    const double frac = (static_cast<double>(x) - area.getX()) / area.getWidth();
    return std::max(0.0, viewStartBeat + frac * viewLengthBeats);
}

float WaveformCanvas::beatToX(double beat) const noexcept
{
    const auto area = getWaveArea();
    return area.getX() + static_cast<float>(((beat - viewStartBeat) / std::max(0.25, viewLengthBeats)) * area.getWidth());
}

double WaveformCanvas::maybeSnapBeat(double rawBeat) const
{
    if (!processor.isSnapEnabled())
        return std::max(0.0, rawBeat);
    return processor.getEngine().getTimeline().snapBeat(rawBeat, 0.25);
}

void WaveformCanvas::zoomBy(double factor)
{
    const double centerBeat = viewStartBeat + viewLengthBeats * 0.5;
    viewLengthBeats = juce::jlimit(2.0, 64.0, viewLengthBeats * factor);
    viewStartBeat = std::max(0.0, centerBeat - viewLengthBeats * 0.5);
    repaint();
}

void WaveformCanvas::fitToContent()
{
    const double validBeats = processor.getEngine().getTimeline().getValidBeats();
    double maxEnd = validBeats;
    for (const auto& s : processor.getStrokes())
        maxEnd = std::max(maxEnd, s.endBeat + s.getTailBeats(processor.getCurrentBpm()));

    viewStartBeat = 0.0;
    viewLengthBeats = juce::jlimit(8.0, 64.0, std::max(16.0, std::ceil(maxEnd / 4.0) * 4.0));
    repaint();
}

void WaveformCanvas::clearSelection()
{
    selectedStrokeId = 0;
    if (onSelectedStrokeChanged)
        onSelectedStrokeChanged(nullptr);
    repaint();
}

const StrokeRegion* WaveformCanvas::findSelectedStroke() const noexcept
{
    if (selectedStrokeId == 0)
        return nullptr;
    for (const auto& s : processor.getStrokes())
    {
        if (s.id == selectedStrokeId)
            return &s;
    }
    return nullptr;
}

void WaveformCanvas::updateSelectedStrokeShape(const ShapeCurve& newShape, bool pushUndo)
{
    if (selectedStrokeId == 0)
        return;
    for (auto s : processor.getStrokes())
    {
        if (s.id == selectedStrokeId)
        {
            s.shape = newShape;
            processor.updateStroke(s, pushUndo);
            repaint();
            return;
        }
    }
}

void WaveformCanvas::updateSelectedStrokeOverride(int customMode, int customStutterMask)
{
    if (selectedStrokeId == 0)
        return;
    for (auto s : processor.getStrokes())
    {
        if (s.id == selectedStrokeId)
        {
            if (customMode >= 0)
                s.customModeOrRate = customMode;
            if (customStutterMask >= 0 && s.effect == EffectType::Stutter)
                s.customStutterMask = customStutterMask;
            processor.updateStroke(s, true);
            if (onSelectedStrokeChanged)
                onSelectedStrokeChanged(&s);
            repaint();
            return;
        }
    }
}

void WaveformCanvas::applyShapePresetToSelected(ShapePreset preset)
{
    if (selectedStrokeId == 0)
        return;

    for (auto s : processor.getStrokes())
    {
        if (s.id == selectedStrokeId)
        {
            s.shape = ShapeCurve::fromPreset(preset, s.shape.tailMs);
            processor.updateStroke(s, true);
            if (onSelectedStrokeChanged)
                onSelectedStrokeChanged(&s);
            repaint();
            return;
        }
    }
}

std::vector<WaveformCanvas::StrokeLaneInfo> WaveformCanvas::computeStrokeLanes() const
{
    const auto& list = processor.getStrokes();
    const size_t n = list.size();
    std::vector<StrokeLaneInfo> result(n);
    if (n == 0)
        return result;

    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b)
    {
        if (std::abs(list[a].startBeat - list[b].startBeat) > 1e-4)
            return list[a].startBeat < list[b].startBeat;
        return list[a].id < list[b].id;
    });

    // Greedy interval coloring + cluster lane-count computation
    std::vector<double> laneEndBeats;
    std::vector<size_t> clusterIndices;
    double clusterMaxEnd = -1.0;
    int clusterMaxLane = 0;

    auto flushCluster = [&]()
    {
        const int totalLanes = std::max(1, clusterMaxLane + 1);
        for (size_t idx : clusterIndices)
            result[idx].laneCount = totalLanes;
        clusterIndices.clear();
        laneEndBeats.clear();
        clusterMaxEnd = -1.0;
        clusterMaxLane = 0;
    };

    for (size_t idx : order)
    {
        const auto& s = list[idx];
        if (!clusterIndices.empty() && s.startBeat >= clusterMaxEnd - 0.005)
            flushCluster();

        int assigned = -1;
        for (size_t l = 0; l < laneEndBeats.size(); ++l)
        {
            if (laneEndBeats[l] <= s.startBeat + 0.005)
            {
                assigned = static_cast<int>(l);
                laneEndBeats[l] = s.endBeat;
                break;
            }
        }
        if (assigned < 0)
        {
            assigned = static_cast<int>(laneEndBeats.size());
            laneEndBeats.push_back(s.endBeat);
        }

        result[idx].strokeId = s.id;
        result[idx].lane = assigned;
        clusterMaxLane = std::max(clusterMaxLane, assigned);
        clusterMaxEnd = std::max(clusterMaxEnd, s.endBeat);
        clusterIndices.push_back(idx);
    }
    flushCluster();
    return result;
}

juce::Rectangle<float> WaveformCanvas::getLaneRect(juce::Rectangle<float> waveRect, int lane, int laneCount) const noexcept
{
    const float yTop = waveRect.getY() + 10.0f;
    const float yBot = waveRect.getBottom() - 8.0f;
    const float totalH = std::max(24.0f, yBot - yTop);
    if (laneCount <= 1)
        return { waveRect.getX(), yTop, waveRect.getWidth(), totalH };

    const float gap = 4.0f;
    const float laneH = std::max(22.0f, (totalH - gap * static_cast<float>(laneCount - 1)) / static_cast<float>(laneCount));
    const float ly = yTop + static_cast<float>(lane) * (laneH + gap);
    return { waveRect.getX(), ly, waveRect.getWidth(), laneH };
}

const StrokeRegion* WaveformCanvas::findStrokeAt(juce::Point<float> pos, DragMode& outHitZone) const
{
    const auto wave = getWaveArea();
    if (!wave.contains(pos))
    {
        outHitZone = DragMode::None;
        return nullptr;
    }

    const double bpm = processor.getCurrentBpm();
    const auto& list = processor.getStrokes();
    const auto lanes = computeStrokeLanes();

    for (size_t rev = list.size(); rev > 0; --rev)
    {
        const size_t i = rev - 1;
        const auto& s = list[i];
        const auto laneRect = getLaneRect(wave, lanes[i].lane, lanes[i].laneCount);

        if (pos.y < laneRect.getY() - 6.0f || pos.y > laneRect.getBottom() + 6.0f)
            continue;

        const float x0 = beatToX(s.startBeat);
        const float x1 = beatToX(s.endBeat);
        const float xTail = beatToX(s.endBeat + s.getTailBeats(bpm));

        const float yTop = laneRect.getY();
        const float yBot = laneRect.getBottom();
        const float boxH = yBot - yTop;
        const float yIntensity = yBot - boxH * s.shape.intensity;

        if (s.id == selectedStrokeId || processor.isShapeModeEnabled())
        {
            const float inX = x0 + (x1 - x0) * s.shape.fadeIn;
            const float outX = x1 - (x1 - x0) * s.shape.fadeOut;
            if (pos.getDistanceFrom({ inX, yIntensity }) <= 9.0f)
            {
                outHitZone = DragMode::EditFadeIn;
                return &s;
            }
            if (pos.getDistanceFrom({ outX, yIntensity }) <= 9.0f)
            {
                outHitZone = DragMode::EditFadeOut;
                return &s;
            }
            if (pos.getDistanceFrom({ xTail, yBot - 6.0f }) <= 9.5f && s.effect != EffectType::Throw)
            {
                outHitZone = DragMode::EditTail;
                return &s;
            }
            if (std::abs(pos.y - yIntensity) <= 7.0f && pos.x > inX + 6.0f && pos.x < outX - 6.0f)
            {
                outHitZone = DragMode::EditIntensity;
                return &s;
            }
        }

        if (pos.x < x0 - 6.0f || pos.x > x1 + 6.0f)
            continue;

        if (std::abs(pos.x - x0) <= 7.0f)
        {
            outHitZone = DragMode::ResizeLeft;
            return &s;
        }
        if (std::abs(pos.x - x1) <= 7.0f)
        {
            outHitZone = DragMode::ResizeRight;
            return &s;
        }
        if (pos.x >= x0 && pos.x <= x1)
        {
            outHitZone = DragMode::MoveStroke;
            return &s;
        }
    }

    outHitZone = DragMode::None;
    return nullptr;
}

void WaveformCanvas::mouseMove(const juce::MouseEvent& e)
{
    const auto pos = e.position;
    if (pos.y < kRulerHeight)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        if (hoveredStrokeId != 0)
        {
            hoveredStrokeId = 0;
            repaint();
        }
        return;
    }

    DragMode hit = DragMode::None;
    const auto* s = findStrokeAt(pos, hit);
    const uint64_t newHover = s ? s->id : 0;
    if (newHover != hoveredStrokeId)
    {
        hoveredStrokeId = newHover;
        repaint();
    }

    if (processor.getToolMode() == ToolMode::Erase)
    {
        setMouseCursor(s ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    if (s != nullptr && e.mods.isAltDown())
    {
        setMouseCursor(juce::MouseCursor::CopyingCursor);
        return;
    }

    switch (hit)
    {
        case DragMode::ResizeLeft:
        case DragMode::ResizeRight:
        case DragMode::EditFadeIn:
        case DragMode::EditFadeOut:
        case DragMode::EditTail:
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            break;
        case DragMode::EditIntensity:
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            break;
        case DragMode::MoveStroke:
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            break;
        case DragMode::None:
        case DragMode::PaintNew:
        case DragMode::PanView:
        case DragMode::ScrubRuler:
        default:
            setMouseCursor(juce::MouseCursor::CrosshairCursor);
            break;
    }
}

void WaveformCanvas::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto pos = e.position;

    if (e.mods.isMiddleButtonDown())
    {
        dragMode = DragMode::PanView;
        dragStartX = pos.x;
        dragInitialViewStart = viewStartBeat;
        return;
    }

    if (pos.y < kRulerHeight)
    {
        dragMode = DragMode::ScrubRuler;
        processor.getEngine().setInternalPlayBeat(xToBeat(pos.x));
        repaint();
        return;
    }

    DragMode hit = DragMode::None;
    const auto* hitStroke = findStrokeAt(pos, hit);

    if (e.mods.isPopupMenu() || processor.getToolMode() == ToolMode::Erase)
    {
        if (hitStroke != nullptr)
        {
            const uint64_t idToRemove = hitStroke->id;
            if (selectedStrokeId == idToRemove)
            {
                selectedStrokeId = 0;
                if (onSelectedStrokeChanged) onSelectedStrokeChanged(nullptr);
            }
            processor.removeStroke(idToRemove);
            repaint();
        }
        return;
    }

    if (hitStroke != nullptr)
    {
        // Option (Alt) + Drag duplicates the stroke cleanly!
        if (e.mods.isAltDown() && hit == DragMode::MoveStroke)
        {
            StrokeRegion clone = *hitStroke;
            clone.id = processor.allocateStrokeId();
            processor.addStroke(clone);
            selectedStrokeId = clone.id;
            dragSnapshot = clone;
            dragMode = DragMode::MoveStroke;
            dragStartBeat = xToBeat(pos.x);
            processor.setSelectedEffect(clone.effect);
            if (onStrokeSelectedEffect) onStrokeSelectedEffect(clone.effect);
            if (onSelectedStrokeChanged) onSelectedStrokeChanged(&clone);
            repaint();
            return;
        }

        selectedStrokeId = hitStroke->id;
        dragSnapshot = *hitStroke;
        dragMode = hit;
        dragStartBeat = xToBeat(pos.x);
        processor.beginStrokeEditTransaction();
        processor.setSelectedEffect(hitStroke->effect);
        if (onStrokeSelectedEffect)
            onStrokeSelectedEffect(hitStroke->effect);
        if (onSelectedStrokeChanged)
            onSelectedStrokeChanged(hitStroke);
        repaint();
        return;
    }

    // Alt + Drag on empty space pans view
    if (e.mods.isAltDown())
    {
        dragMode = DragMode::PanView;
        dragStartX = pos.x;
        dragInitialViewStart = viewStartBeat;
        return;
    }

    selectedStrokeId = 0;
    if (onSelectedStrokeChanged)
        onSelectedStrokeChanged(nullptr);

    dragMode = DragMode::PaintNew;
    dragStartBeat = maybeSnapBeat(xToBeat(pos.x));
    dragCurrentBeat = dragStartBeat;
    repaint();
}

void WaveformCanvas::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto pos = e.position;
    if (pos.y < kRulerHeight || processor.getToolMode() == ToolMode::Erase)
        return;

    DragMode hit = DragMode::None;
    if (findStrokeAt(pos, hit) != nullptr)
        return;

    // Auto-detect vocal word boundaries and paint a clean fitted stroke in 1 double-click!
    const double clickBeat = xToBeat(pos.x);
    const auto [wordStart, wordEnd] = processor.getEngine().getTimeline().detectWordBoundsAt(clickBeat);

    const auto eff = processor.getSelectedEffect();
    const auto settings = processor.readCurrentSettings()[static_cast<size_t>(eff)];

    StrokeRegion s;
    s.id = processor.allocateStrokeId();
    s.effect = eff;
    s.startBeat = wordStart;
    s.endBeat = wordEnd;
    s.shape = ShapeCurve::defaultFor(eff);
    s.customModeOrRate = settings.modeOrRate;
    if (eff == EffectType::Stutter)
        s.customStutterMask = static_cast<int>(settings.stutterMask);

    processor.addStroke(s);
    selectedStrokeId = s.id;
    dragMode = DragMode::None;
    if (onSelectedStrokeChanged)
        onSelectedStrokeChanged(&s);
    repaint();
}

void WaveformCanvas::mouseDrag(const juce::MouseEvent& e)
{
    const auto pos = e.position;
    if (dragMode == DragMode::None)
        return;

    if (dragMode == DragMode::PanView)
    {
        const auto area = getWaveArea();
        const double deltaBeats = ((dragStartX - pos.x) / std::max(1.0f, area.getWidth())) * viewLengthBeats;
        viewStartBeat = std::max(0.0, dragInitialViewStart + deltaBeats);
        repaint();
        return;
    }

    if (dragMode == DragMode::ScrubRuler)
    {
        processor.getEngine().setInternalPlayBeat(xToBeat(pos.x));
        repaint();
        return;
    }

    if (dragMode == DragMode::PaintNew)
    {
        dragCurrentBeat = maybeSnapBeat(xToBeat(pos.x));
        repaint();
        return;
    }

    StrokeRegion edited = dragSnapshot;
    const double curBeat = xToBeat(pos.x);
    const double delta = curBeat - dragStartBeat;
    const auto wave = getWaveArea();
    const double bpm = processor.getCurrentBpm();

    // Find current lane vertical bounds for accurate intensity drag
    float yTop = wave.getY() + 10.0f;
    float yBot = wave.getBottom() - 8.0f;
    const auto lanes = computeStrokeLanes();
    for (const auto& li : lanes)
    {
        if (li.strokeId == edited.id)
        {
            const auto lr = getLaneRect(wave, li.lane, li.laneCount);
            yTop = lr.getY();
            yBot = lr.getBottom();
            break;
        }
    }

    switch (dragMode)
    {
        case DragMode::MoveStroke:
        {
            const double len = dragSnapshot.durationBeats();
            const double newStart = maybeSnapBeat(std::max(0.0, dragSnapshot.startBeat + delta));
            edited.startBeat = newStart;
            edited.endBeat = newStart + len;
            break;
        }
        case DragMode::ResizeLeft:
        {
            const double newStart = maybeSnapBeat(std::min(dragSnapshot.endBeat - 0.125, dragSnapshot.startBeat + delta));
            edited.startBeat = std::max(0.0, newStart);
            break;
        }
        case DragMode::ResizeRight:
        {
            const double newEnd = maybeSnapBeat(std::max(dragSnapshot.startBeat + 0.125, dragSnapshot.endBeat + delta));
            edited.endBeat = newEnd;
            break;
        }
        case DragMode::EditFadeIn:
        {
            const double frac = (curBeat - edited.startBeat) / edited.durationBeats();
            edited.shape.fadeIn = juce::jlimit(0.01f, 0.48f, static_cast<float>(frac));
            break;
        }
        case DragMode::EditFadeOut:
        {
            const double frac = (edited.endBeat - curBeat) / edited.durationBeats();
            edited.shape.fadeOut = juce::jlimit(0.01f, 0.48f, static_cast<float>(frac));
            break;
        }
        case DragMode::EditIntensity:
        {
            const float normY = 1.0f - (pos.y - yTop) / std::max(10.0f, yBot - yTop);
            edited.shape.intensity = juce::jlimit(0.15f, 1.0f, normY);
            break;
        }
        case DragMode::EditTail:
        {
            const double tailBeats = std::max(0.0, curBeat - edited.endBeat);
            const double ms = tailBeats * (60000.0 / std::max(40.0, bpm));
            edited.shape.tailMs = juce::jlimit(0.0f, 600.0f, static_cast<float>(ms));
            break;
        }
        case DragMode::None:
        case DragMode::PaintNew:
        case DragMode::PanView:
        case DragMode::ScrubRuler:
        default:
            break;
    }

    processor.updateStroke(edited, false);
    if (onSelectedStrokeChanged)
        onSelectedStrokeChanged(&edited);
    repaint();
}

void WaveformCanvas::mouseUp(const juce::MouseEvent&)
{
    if (dragMode == DragMode::PaintNew)
    {
        double a = std::min(dragStartBeat, dragCurrentBeat);
        double b = std::max(dragStartBeat, dragCurrentBeat);
        if (b - a < 0.10)
        {
            // Ignore tiny accidental click so double-click auto-word-paint stays clean!
            dragMode = DragMode::None;
            repaint();
            return;
        }

        const auto eff = processor.getSelectedEffect();
        const auto settings = processor.readCurrentSettings()[static_cast<size_t>(eff)];

        StrokeRegion s;
        s.id = processor.allocateStrokeId();
        s.effect = eff;
        s.startBeat = a;
        s.endBeat = b;
        s.shape = ShapeCurve::defaultFor(eff);
        s.customModeOrRate = settings.modeOrRate;
        if (eff == EffectType::Stutter)
            s.customStutterMask = static_cast<int>(settings.stutterMask);

        processor.addStroke(s);
        selectedStrokeId = s.id;
        if (onSelectedStrokeChanged)
            onSelectedStrokeChanged(&s);
    }

    dragMode = DragMode::None;
    repaint();
}

void WaveformCanvas::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown() || std::abs(wheel.deltaY) > std::abs(wheel.deltaX))
    {
        const double anchorBeat = xToBeat(e.position.x);
        const double anchorFrac = (e.position.x - getWaveArea().getX()) / std::max(1.0f, getWaveArea().getWidth());
        const double factor = (wheel.deltaY > 0.0f) ? 0.86 : 1.16;
        viewLengthBeats = juce::jlimit(2.0, 64.0, viewLengthBeats * factor);
        viewStartBeat = std::max(0.0, anchorBeat - anchorFrac * viewLengthBeats);
    }
    else
    {
        viewStartBeat = std::max(0.0, viewStartBeat - static_cast<double>(wheel.deltaX) * viewLengthBeats * 0.25);
    }
    repaint();
}

bool WaveformCanvas::keyPressed(const juce::KeyPress& key)
{
    if ((key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey) && selectedStrokeId != 0)
    {
        processor.removeStroke(selectedStrokeId);
        selectedStrokeId = 0;
        if (onSelectedStrokeChanged)
            onSelectedStrokeChanged(nullptr);
        repaint();
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
    {
        processor.undo();
        repaint();
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
    {
        processor.redo();
        repaint();
        return true;
    }
    return false;
}

bool WaveformCanvas::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        if (f.endsWithIgnoreCase(".wav") || f.endsWithIgnoreCase(".aiff") || f.endsWithIgnoreCase(".aif")
            || f.endsWithIgnoreCase(".mp3") || f.endsWithIgnoreCase(".flac"))
            return true;
    }
    return false;
}

void WaveformCanvas::filesDropped(const juce::StringArray& files, int, int)
{
    fileDragHover = false;
    if (files.size() > 0 && processor.loadAudioFile(juce::File(files[0])))
        fitToContent();
    repaint();
}

void WaveformCanvas::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto ruler = bounds.withHeight(static_cast<float>(kRulerHeight));
    const auto wave = getWaveArea();

    g.setColour(Theme::bgWell);
    g.fillRoundedRectangle(bounds, 14.0f);

    g.setColour(Theme::bgHeader);
    g.fillRoundedRectangle(ruler.withBottom(ruler.getBottom() + 4.0f), 14.0f);
    g.fillRect(ruler.withTop(ruler.getY() + 10.0f));

    g.saveState();
    g.reduceClipRegion(bounds.toNearestInt());

    paintRuler(g, ruler);
    paintWaveformModern(g, wave);
    paintStrokes(g, wave);
    paintPlayhead(g, ruler, wave);

    // Selected stroke crisp detail pill at top-right of waveform
    if (const auto* sel = findSelectedStroke())
    {
        const auto modeLabels = getModeLabelsFor(sel->effect);
        const int effMode = (sel->customModeOrRate >= 0) ? sel->customModeOrRate : 0;
        const juce::String modeStr = (!modeLabels.isEmpty())
            ? modeLabels[juce::jlimit(0, modeLabels.size() - 1, effMode)]
            : juce::String();

        const auto info = (modeStr.isNotEmpty() ? (modeStr + juce::String::fromUTF8("  \xe2\x80\xa2  ")) : juce::String())
                        + "In " + juce::String(static_cast<int>(std::round(sel->shape.fadeIn * 100.0f))) + "%"
                        + juce::String::fromUTF8("  \xe2\x80\xa2  Out ") + juce::String(static_cast<int>(std::round(sel->shape.fadeOut * 100.0f))) + "%"
                        + juce::String::fromUTF8("  \xe2\x80\xa2  Tail ") + juce::String(static_cast<int>(std::round(sel->shape.tailMs))) + "ms";

        const float pillW = 264.0f;
        const auto pill = juce::Rectangle<float>(wave.getRight() - pillW - 8.0f, wave.getY() + 6.0f, pillW, 21.0f);
        g.setColour(juce::Colour(0xD80D1017));
        g.fillRoundedRectangle(pill, 6.5f);
        g.setColour(getEffectColour(sel->effect).withAlpha(0.45f));
        g.drawRoundedRectangle(pill, 6.5f, 1.0f);
        g.setColour(Theme::textPrimary.withAlpha(0.90f));
        g.setFont(Theme::fontMedium(10.0f));
        g.drawText(info, pill, juce::Justification::centred, true);
    }

    g.restoreState();

    g.setColour(fileDragHover ? Theme::ledRedSoft : Theme::borderSubtle);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 14.0f, fileDragHover ? 2.0f : 1.0f);
}

void WaveformCanvas::paintRuler(juce::Graphics& g, juce::Rectangle<float> ruler)
{
    const auto wave = getWaveArea();
    const int beatsPerBar = std::max(1, processor.getTimeSigNumerator());
    const int firstBeat = std::max(0, static_cast<int>(std::floor(viewStartBeat)));
    const int lastBeat = static_cast<int>(std::ceil(viewStartBeat + viewLengthBeats)) + 1;
    const double originBeat = processor.getEngine().getTimeline().hasValidOrigin()
                                  ? processor.getEngine().getTimeline().getOriginBeat()
                                  : 0.0;

    g.setColour(Theme::borderSubtle);
    g.drawHorizontalLine(static_cast<int>(ruler.getBottom()), ruler.getX(), ruler.getRight());

    for (int b = firstBeat; b <= lastBeat; ++b)
    {
        const float x = beatToX(static_cast<double>(b));
        if (x < wave.getX() - 4.0f || x > wave.getRight() + 4.0f)
            continue;

        const bool isBar = (b % beatsPerBar) == 0;
        if (isBar)
        {
            g.setColour(juce::Colour(0x14FFFFFF));
            g.drawVerticalLine(static_cast<int>(std::round(x)), ruler.getBottom(), wave.getBottom());

            const int barNum = static_cast<int>(std::round((originBeat + b) / beatsPerBar)) + 1;
            g.setColour(Theme::textSecond);
            g.setFont(Theme::fontMedium(10.5f));
            g.drawText(juce::String(barNum),
                       static_cast<int>(x) + 5, static_cast<int>(ruler.getY()) + 4,
                       28, static_cast<int>(ruler.getHeight()) - 6,
                       juce::Justification::centredLeft, false);
        }
        else if (viewLengthBeats <= 24.0)
        {
            g.setColour(juce::Colour(0x08FFFFFF));
            g.drawVerticalLine(static_cast<int>(std::round(x)), ruler.getBottom(), wave.getBottom());

            g.setColour(Theme::textMuted.withAlpha(0.55f));
            g.fillRect(x, ruler.getBottom() - 4.0f, 1.0f, 4.0f);
        }
    }
}

void WaveformCanvas::paintWaveformModern(juce::Graphics& g, juce::Rectangle<float> waveRect)
{
    auto& tl = processor.getEngine().getTimeline();
    const int validSamples = tl.getValidSamples();
    const float centerY = waveRect.getCentreY();
    const float maxHalfH = waveRect.getHeight() * 0.43f;

    // Minimal hairline center baseline (zero bloom, zero visual clutter)
    g.setColour(juce::Colour(0x12FFFFFF));
    g.drawHorizontalLine(static_cast<int>(std::round(centerY)), waveRect.getX() + 4.0f, waveRect.getRight() - 4.0f);

    if (validSamples <= 64)
    {
        g.setColour(Theme::textMuted.withAlpha(0.75f));
        g.setFont(Theme::fontMedium(13.0f));
        g.drawText("Play your vocal in FL Studio to capture waveform  -  or drop an audio file here",
                   waveRect.reduced(20.0f), juce::Justification::centred, true);
        return;
    }

    // Concept 2: Minimal Studio Micro-Bars (crisp 2.2px rounded matte bars, zero bloom/glow)
    const float xStart = waveRect.getX() + 5.0f;
    const float xEnd = waveRect.getRight() - 5.0f;
    const float barW = 2.1f;
    const float stepPx = 3.9f;
    const int numBars = std::max(1, static_cast<int>((xEnd - xStart) / stepPx));

    const juce::Colour barCol(0xC694A3B8);   // Calm matte studio slate (zero bloom)
    const juce::Colour quietCol(0x2864748B); // Subtle center tick on silent gaps

    for (int i = 0; i < numBars; ++i)
    {
        const float px = xStart + static_cast<float>(i) * stepPx;
        const double b0 = xToBeat(px);
        const double b1 = xToBeat(px + stepPx);
        const int s0 = static_cast<int>(std::floor(tl.beatToSample(b0)));
        const int s1 = std::max(s0 + 1, static_cast<int>(std::ceil(tl.beatToSample(b1))));
        if (s0 >= validSamples)
            break;

        const float rawPeak = tl.getPeakInRange(s0, s1);
        if (rawPeak > 0.004f)
        {
            const float curved = std::pow(juce::jlimit(0.0f, 1.0f, rawPeak), 0.72f);
            const float halfH = std::max(1.5f, curved * maxHalfH);
            g.setColour(barCol);
            g.fillRoundedRectangle(px, centerY - halfH, barW, halfH * 2.0f, 1.05f);
        }
        else
        {
            g.setColour(quietCol);
            g.fillRoundedRectangle(px, centerY - 0.8f, barW, 1.6f, 0.8f);
        }
    }

    // Subtle word-onset snap ticks along bottom when SNAP is active
    if (processor.isSnapEnabled())
    {
        const auto& transients = tl.getTransientBeats();
        g.setColour(Theme::ledRedSoft.withAlpha(0.30f));
        for (double tb : transients)
        {
            if (tb < viewStartBeat || tb > viewStartBeat + viewLengthBeats)
                continue;
            const float tx = beatToX(tb);
            g.fillRoundedRectangle(tx - 0.75f, waveRect.getBottom() - 5.0f, 1.5f, 4.0f, 0.75f);
        }
    }
}

void WaveformCanvas::paintStrokes(juce::Graphics& g, juce::Rectangle<float> waveRect)
{
    const double bpm = processor.getCurrentBpm();
    const double playhead = processor.getEngine().getDisplayPlayheadBeat();
    const bool playing = processor.isHostSynced() || processor.getEngine().isInternalPlaying();
    const auto& list = processor.getStrokes();
    const auto lanes = computeStrokeLanes();

    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& s = list[i];
        const double endWithTail = s.endBeat + s.getTailBeats(bpm);
        if (endWithTail < viewStartBeat || s.startBeat > viewStartBeat + viewLengthBeats)
            continue;

        const auto lr = getLaneRect(waveRect, lanes[i].lane, lanes[i].laneCount);
        const bool isLive = playing && s.containsBeatWithTail(playhead, bpm);
        paintSingleStroke(g, s, lr, s.id == selectedStrokeId, false, isLive);
    }

    if (dragMode == DragMode::PaintNew)
    {
        StrokeRegion ghost;
        ghost.effect = processor.getSelectedEffect();
        ghost.startBeat = std::min(dragStartBeat, dragCurrentBeat);
        ghost.endBeat = std::max(ghost.startBeat + 0.08, std::max(dragStartBeat, dragCurrentBeat));
        ghost.shape = ShapeCurve::defaultFor(ghost.effect);
        paintSingleStroke(g, ghost, getLaneRect(waveRect, 0, 1), true, true, false);
    }
}

void WaveformCanvas::paintSingleStroke(juce::Graphics& g, const StrokeRegion& s,
                                       juce::Rectangle<float> laneRect,
                                       bool isSelected, bool isGhost, bool isLiveFiring)
{
    const double bpm = processor.getCurrentBpm();
    const float x0 = beatToX(s.startBeat);
    const float x1 = beatToX(s.endBeat);
    const float w = std::max(6.0f, x1 - x0);
    const float xTail = beatToX(s.endBeat + s.getTailBeats(bpm));
    const float yTop = laneRect.getY();
    const float yBot = laneRect.getBottom();
    const float boxH = std::max(14.0f, yBot - yTop);

    const auto box = juce::Rectangle<float>(x0, yTop, w, boxH);
    const auto accent = getEffectColour(s.effect);
    const bool isHovered = (!isGhost && s.id == hoveredStrokeId);

    const float liveBoost = isLiveFiring ? 0.06f : 0.0f;

    // Calm matte fill (no gamery bloom halo)
    g.setColour(accent.withAlpha(isGhost ? 0.14f : (isSelected ? 0.18f : (isHovered ? 0.15f : 0.11f)) + liveBoost));
    g.fillRoundedRectangle(box, 7.0f);

    // Build smooth Shape Curve across body
    juce::Path curvePath;
    juce::Path curveFill;
    constexpr int numSteps = 42;
    curveFill.startNewSubPath(x0, yBot);
    for (int i = 0; i <= numSteps; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(numSteps);
        const float env = s.shape.evaluate(norm);
        const float px = x0 + norm * w;
        const float py = yBot - env * boxH;
        if (i == 0)
            curvePath.startNewSubPath(px, py);
        else
            curvePath.lineTo(px, py);
        curveFill.lineTo(px, py);
    }
    curveFill.lineTo(x0 + w, yBot);
    curveFill.closeSubPath();

    // Subtle matte top-to-bottom tint (only strongly visible when selected or in Shape mode)
    const float fillAlpha = (isSelected || processor.isShapeModeEnabled()) ? 0.16f : 0.07f;
    juce::ColourGradient grad(accent.withAlpha(fillAlpha + liveBoost), x0, yTop,
                              accent.withAlpha(0.01f), x0, yBot, false);
    g.setGradientFill(grad);
    g.fillPath(curveFill);

    // Visual Release Tail Wing extending softly past x1
    if (xTail > x1 + 3.0f && s.effect != EffectType::Throw)
    {
        juce::Path tailFill;
        juce::Path tailCurve;
        const float startEnv = s.shape.evaluate(0.992f);
        const float startY = yBot - startEnv * boxH;
        tailFill.startNewSubPath(x1, yBot);
        tailFill.lineTo(x1, startY);
        tailCurve.startNewSubPath(x1, startY);

        constexpr int tailSteps = 18;
        for (int i = 1; i <= tailSteps; ++i)
        {
            const float u = static_cast<float>(i) / static_cast<float>(tailSteps);
            const float decay = std::pow(ShapeCurve::smoothStep(1.0f - u), 1.35f);
            const float px = x1 + u * (xTail - x1);
            const float py = yBot - (startEnv * decay) * boxH;
            tailFill.lineTo(px, py);
            tailCurve.lineTo(px, py);
        }
        tailFill.closeSubPath();

        juce::ColourGradient tailGrad(accent.withAlpha(0.11f + liveBoost * 0.5f), x1, startY,
                                      accent.withAlpha(0.0f), xTail, yBot, false);
        g.setGradientFill(tailGrad);
        g.fillPath(tailFill);

        g.setColour(accent.withAlpha(isSelected || isLiveFiring ? 0.55f : 0.30f));
        g.strokePath(tailCurve, juce::PathStrokeType(1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour(accent.withAlpha(isLiveFiring ? 0.88f : (isSelected ? 0.78f : (isHovered ? 0.58f : 0.42f))));
    g.drawRoundedRectangle(box, 7.0f, (isSelected || isLiveFiring) ? 1.4f : 1.0f);

    // Show clean envelope curve cleanly (prominent when selected / Shape mode, very subtle otherwise so bars breathe)
    const float curveAlpha = (isSelected || processor.isShapeModeEnabled()) ? 0.80f : 0.32f;
    g.setColour(juce::Colours::white.withAlpha(curveAlpha));
    g.strokePath(curvePath, juce::PathStrokeType((isSelected || processor.isShapeModeEnabled()) ? 1.4f : 1.0f,
                                                 juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Top-left effect + per-stroke mode badge
    if (w >= 48.0f && boxH >= 28.0f)
    {
        juce::String label = getDescriptor(s.effect).displayName;
        if (s.customModeOrRate >= 0 && w >= 94.0f)
        {
            const auto modes = getModeLabelsFor(s.effect);
            if (s.customModeOrRate < modes.size())
                label += " " + modes[s.customModeOrRate].toUpperCase();
        }
        const float badgeW = std::min(w - 10.0f, std::max(54.0f, static_cast<float>(label.length()) * 6.8f + 12.0f));
        const auto badge = juce::Rectangle<float>(x0 + 5.0f, yTop + 5.0f, badgeW, 16.5f);
        g.setColour(juce::Colour(0xD20A0D13));
        g.fillRoundedRectangle(badge, 4.5f);
        g.setColour(accent.brighter(0.18f));
        g.setFont(Theme::fontMedium(9.0f));
        g.drawText(label, badge.reduced(4.0f, 0.0f), juce::Justification::centred, true);
    }

    if (!isGhost && (isSelected || processor.isShapeModeEnabled()))
    {
        const float yInt = yBot - boxH * s.shape.intensity;
        const float inX = x0 + w * s.shape.fadeIn;
        const float outX = x0 + w * (1.0f - s.shape.fadeOut);

        auto drawHandle = [&](float hx, float hy, juce::Colour fill)
        {
            g.setColour(Theme::bgMain);
            g.fillEllipse(hx - 5.2f, hy - 5.2f, 10.4f, 10.4f);
            g.setColour(fill);
            g.fillEllipse(hx - 3.6f, hy - 3.6f, 7.2f, 7.2f);
        };

        drawHandle(inX, yInt, juce::Colours::white);
        drawHandle(outX, yInt, juce::Colours::white);
        if (s.effect != EffectType::Throw)
            drawHandle(xTail, yBot - 6.0f, accent.brighter(0.35f));
    }
}

void WaveformCanvas::paintPlayhead(juce::Graphics& g, juce::Rectangle<float> ruler, juce::Rectangle<float> waveRect)
{
    const double beat = processor.getEngine().getDisplayPlayheadBeat();
    if (beat < viewStartBeat || beat > viewStartBeat + viewLengthBeats)
        return;

    const float px = beatToX(beat);

    // Clean crisp playhead (no heavy bloom bar)
    g.setColour(Theme::ledRed.withAlpha(0.92f));
    g.fillRect(px - 0.75f, ruler.getY() + 4.0f, 1.5f, waveRect.getBottom() - ruler.getY() - 4.0f);

    juce::Path cap;
    cap.addTriangle(px - 4.5f, ruler.getY() + 2.5f,
                    px + 4.5f, ruler.getY() + 2.5f,
                    px, ruler.getY() + 9.0f);
    g.setColour(Theme::ledRed);
    g.fillPath(cap);
}

} // namespace aydin
