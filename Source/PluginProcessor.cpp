#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace aydin
{

AydinDrawAudioProcessor::AydinDrawAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    formatManager.registerBasicFormats();

    for (int i = 0; i < kNumEffects; ++i)
    {
        const auto eff = static_cast<EffectType>(i);
        const auto& presets = presetLibrary.getPresetsFor(eff);
        if (!presets.empty())
        {
            applyPreset(presets.front());
        }
    }

    startTimerHz(15);
}

AydinDrawAudioProcessor::~AydinDrawAudioProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout AydinDrawAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    for (int i = 0; i < kNumEffects; ++i)
    {
        const auto t = static_cast<EffectType>(i);
        const auto& d = getDescriptor(t);

        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(paramId(t, "enabled"), 1),
            juce::String(d.displayName) + " Enabled", true));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(paramId(t, "mix"), 1),
            juce::String(d.displayName) + " Mix",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(paramId(t, "p1"), 1),
            juce::String(d.displayName) + " " + d.param1Name,
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(paramId(t, "p2"), 1),
            juce::String(d.displayName) + " " + d.param2Name,
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(paramId(t, "p3"), 1),
            juce::String(d.displayName) + " " + d.param3Name,
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f));

        const int maxMode = std::max(1, getModeLabelsFor(t).size() - 1);
        params.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID(paramId(t, "mode"), 1),
            juce::String(d.displayName) + " Mode",
            0, maxMode, 0));
    }

    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID("stutter_mask", 1),
        "Stutter Pattern Mask", 0, 65535, 65535));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("global_bypass", 1),
        "Global Bypass", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("output_gain", 1),
        "Output Gain",
        juce::NormalisableRange<float>(-12.0f, 6.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("auto_duck", 1),
        "Auto Ducking",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.65f));

    return { params.begin(), params.end() };
}

void AydinDrawAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = sampleRate;
    engine.prepare(sampleRate);
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::releaseResources()
{
    engine.reset();
}

bool AydinDrawAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
}

std::array<EffectSettingsSnapshot, kNumEffects> AydinDrawAudioProcessor::readCurrentSettings() const noexcept
{
    std::array<EffectSettingsSnapshot, kNumEffects> out {};
    const uint16_t mask = static_cast<uint16_t>(
        static_cast<int>(apvts.getRawParameterValue("stutter_mask")->load()));

    for (int i = 0; i < kNumEffects; ++i)
    {
        const auto t = static_cast<EffectType>(i);
        auto& s = out[static_cast<size_t>(i)];
        s.enabled = apvts.getRawParameterValue(paramId(t, "enabled"))->load() >= 0.5f;
        s.mix     = apvts.getRawParameterValue(paramId(t, "mix"))->load();
        s.param1  = apvts.getRawParameterValue(paramId(t, "p1"))->load();
        s.param2  = apvts.getRawParameterValue(paramId(t, "p2"))->load();
        s.param3  = apvts.getRawParameterValue(paramId(t, "p3"))->load();
        s.modeOrRate = static_cast<int>(std::round(apvts.getRawParameterValue(paramId(t, "mode"))->load()));
        s.stutterMask = mask;
    }
    return out;
}

GlobalAudioSettings AydinDrawAudioProcessor::readGlobalSettings() const noexcept
{
    GlobalAudioSettings g;
    g.bypassed      = apvts.getRawParameterValue("global_bypass")->load() >= 0.5f;
    g.outputGainDb  = apvts.getRawParameterValue("output_gain")->load();
    g.autoDuckDepth = apvts.getRawParameterValue("auto_duck")->load();
    return g;
}

void AydinDrawAudioProcessor::toggleABSlot()
{
    ABSnapshot current;
    current.initialized = true;
    current.paramTree = apvts.copyState();
    current.strokes = uiStrokes;
    current.presetNames = activePresetNames;

    if (!alternateSlot.initialized)
    {
        // First time switching A -> B copies A into B so user can tweak from current baseline
        alternateSlot = current;
        usingSlotB = !usingSlotB;
        return;
    }

    auto incoming = std::move(alternateSlot);
    alternateSlot = std::move(current);
    usingSlotB = !usingSlotB;

    if (incoming.paramTree.isValid())
        apvts.replaceState(incoming.paramTree);
    uiStrokes = std::move(incoming.strokes);
    activePresetNames = incoming.presetNames;
    undoStack.clear();
    redoStack.clear();
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::copyActiveSlotToAlternate()
{
    alternateSlot.initialized = true;
    alternateSlot.paramTree = apvts.copyState();
    alternateSlot.strokes = uiStrokes;
    alternateSlot.presetNames = activePresetNames;
}

void AydinDrawAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int totalIn = getTotalNumInputChannels();
    const int totalOut = getTotalNumOutputChannels();
    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());

    if (totalIn == 1 && totalOut == 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());

    bool hostPlaying = false;
    double hostPpq = 0.0;
    double hostBpm = 120.0;
    double hostBarStart = -1.0;

    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm())
                hostBpm = *b;
            if (auto ppq = pos->getPpqPosition())
                hostPpq = *ppq;
            if (auto barPpq = pos->getPpqPositionOfLastBarStart())
                hostBarStart = *barPpq;
            if (auto sig = pos->getTimeSignature())
                hostTimeSigNum.store(std::max(1, sig->numerator), std::memory_order_release);
        }
    }

    hostPlayingAtomic.store(hostPlaying, std::memory_order_release);
    hostBpmAtomic.store(hostBpm, std::memory_order_release);

    const auto settings = readCurrentSettings();
    const auto globalCfg = readGlobalSettings();
    engine.process(buffer, settings, globalCfg, hostPlaying, hostPpq, hostBpm, hostBarStart);
}

void AydinDrawAudioProcessor::timerCallback()
{
    const auto settings = readCurrentSettings();
    engine.updateBackgroundCachesIfNeeded(settings[static_cast<int>(EffectType::Reverse)]);
}

void AydinDrawAudioProcessor::applyPreset(const EffectPreset& preset)
{
    const auto t = preset.effect;
    auto setParam = [this](const juce::String& id, float plainVal)
    {
        if (auto* p = apvts.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(plainVal));
    };

    setParam(paramId(t, "mix"), preset.mix);
    setParam(paramId(t, "p1"), preset.param1);
    setParam(paramId(t, "p2"), preset.param2);
    setParam(paramId(t, "p3"), preset.param3);
    setParam(paramId(t, "mode"), static_cast<float>(preset.modeOrRate));
    if (t == EffectType::Stutter)
        setParam("stutter_mask", static_cast<float>(preset.stutterMask));

    activePresetNames[static_cast<size_t>(t)] = preset.name;
    if (t == EffectType::Reverse)
        engine.markReverseDirty();
}

EffectPreset AydinDrawAudioProcessor::captureCurrentAsPreset(EffectType t, const juce::String& name) const
{
    const auto settings = readCurrentSettings();
    const auto& s = settings[static_cast<size_t>(t)];
    EffectPreset p;
    p.name = name;
    p.effect = t;
    p.mix = s.mix;
    p.param1 = s.param1;
    p.param2 = s.param2;
    p.param3 = s.param3;
    p.modeOrRate = s.modeOrRate;
    p.stutterMask = s.stutterMask;
    p.isUserPreset = true;
    return p;
}

void AydinDrawAudioProcessor::pushUndoSnapshot()
{
    undoStack.push_back(uiStrokes);
    if (undoStack.size() > 64)
        undoStack.erase(undoStack.begin());
    redoStack.clear();
}

void AydinDrawAudioProcessor::syncStrokesToEngine()
{
    engine.setStrokes(uiStrokes);
    strokeVersion.fetch_add(1, std::memory_order_release);
}

void AydinDrawAudioProcessor::addStroke(const StrokeRegion& s)
{
    pushUndoSnapshot();
    auto copy = s;
    if (copy.id == 0)
        copy.id = allocateStrokeId();
    uiStrokes.push_back(copy);
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::beginStrokeEditTransaction()
{
    pushUndoSnapshot();
}

void AydinDrawAudioProcessor::updateStroke(const StrokeRegion& s, bool pushUndoSnapshotFlag)
{
    if (pushUndoSnapshotFlag)
        pushUndoSnapshot();

    for (auto& item : uiStrokes)
    {
        if (item.id == s.id)
        {
            item = s;
            syncStrokesToEngine();
            return;
        }
    }
}

void AydinDrawAudioProcessor::removeStroke(uint64_t id)
{
    pushUndoSnapshot();
    uiStrokes.erase(std::remove_if(uiStrokes.begin(), uiStrokes.end(),
        [id](const StrokeRegion& r) { return r.id == id; }), uiStrokes.end());
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::clearAllStrokes()
{
    if (uiStrokes.empty())
        return;
    pushUndoSnapshot();
    uiStrokes.clear();
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::undo()
{
    if (undoStack.empty())
        return;
    redoStack.push_back(uiStrokes);
    uiStrokes = std::move(undoStack.back());
    undoStack.pop_back();
    syncStrokesToEngine();
}

void AydinDrawAudioProcessor::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back(uiStrokes);
    uiStrokes = std::move(redoStack.back());
    redoStack.pop_back();
    syncStrokesToEngine();
}

bool AydinDrawAudioProcessor::loadAudioFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const int maxSamples = static_cast<int>(std::min<int64_t>(
        reader->lengthInSamples,
        static_cast<int64_t>(std::ceil(reader->sampleRate * TimelineBuffer::kMaxDurationSeconds))));
    const int chans = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));

    juce::AudioBuffer<float> buf(chans, maxSamples);
    reader->read(&buf, 0, maxSamples, 0, true, chans > 1);

    engine.getTimeline().loadFromAudioBuffer(buf, reader->sampleRate, hostBpmAtomic.load(std::memory_order_acquire));
    engine.setCaptureArmed(false); // Protect loaded audio from accidental overwrite
    engine.markReverseDirty();
    return true;
}

juce::File AydinDrawAudioProcessor::exportToDawWav()
{
    auto exportDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("AYDINDraw_Exports");
    exportDir.createDirectory();
    const auto stamp = juce::Time::getCurrentTime().formatted("%H%M%S");
    const auto outFile = exportDir.getChildFile("AYDIN_Draw_" + stamp + ".wav");
    return engine.renderProcessedWavToFile(readCurrentSettings(), readGlobalSettings(), outFile);
}

void AydinDrawAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto strokesTree = juce::ValueTree("STROKES");
    for (const auto& s : uiStrokes)
    {
        juce::ValueTree child("S");
        child.setProperty("id", static_cast<juce::int64>(s.id), nullptr);
        child.setProperty("eff", static_cast<int>(s.effect), nullptr);
        child.setProperty("sb", s.startBeat, nullptr);
        child.setProperty("eb", s.endBeat, nullptr);
        child.setProperty("fi", s.shape.fadeIn, nullptr);
        child.setProperty("fo", s.shape.fadeOut, nullptr);
        child.setProperty("in", s.shape.intensity, nullptr);
        child.setProperty("cv", s.shape.curve, nullptr);
        child.setProperty("tl", s.shape.tailMs, nullptr);
        child.setProperty("cm", s.customModeOrRate, nullptr);
        child.setProperty("cx", s.customMix, nullptr);
        child.setProperty("sm", s.customStutterMask, nullptr);
        strokesTree.appendChild(child, nullptr);
    }
    state.appendChild(strokesTree, nullptr);
    state.setProperty("selectedEffect", static_cast<int>(selectedEffect), nullptr);
    state.setProperty("snapEnabled", snapEnabled, nullptr);
    state.setProperty("captureArmed", engine.isCaptureArmed(), nullptr);

    juce::MemoryBlock audioBlock;
    engine.getTimeline().writeToMemoryBlock(audioBlock);
    state.setProperty("audioBlob", audioBlock.toBase64Encoding(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void AydinDrawAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        const auto tree = juce::ValueTree::fromXml(*xml);
        if (!tree.isValid())
            return;

        if (tree.hasProperty("selectedEffect"))
            selectedEffect = static_cast<EffectType>(juce::jlimit(0, kNumEffects - 1, static_cast<int>(tree["selectedEffect"])));
        if (tree.hasProperty("snapEnabled"))
            snapEnabled = static_cast<bool>(tree["snapEnabled"]);
        if (tree.hasProperty("captureArmed"))
            engine.setCaptureArmed(static_cast<bool>(tree["captureArmed"]));

        if (tree.hasProperty("audioBlob"))
        {
            juce::MemoryBlock decoded;
            if (decoded.fromBase64Encoding(tree["audioBlob"].toString()) && decoded.getSize() > 0)
                engine.getTimeline().readFromMemoryBlock(decoded.getData(), static_cast<int>(decoded.getSize()), currentSampleRate);
        }

        uiStrokes.clear();
        const auto strokesTree = tree.getChildWithName("STROKES");
        if (strokesTree.isValid())
        {
            uint64_t maxId = 0;
            for (const auto& child : strokesTree)
            {
                StrokeRegion s;
                s.id = static_cast<uint64_t>(static_cast<juce::int64>(child["id"]));
                s.effect = static_cast<EffectType>(juce::jlimit(0, kNumEffects - 1, static_cast<int>(child["eff"])));
                s.startBeat = static_cast<double>(child["sb"]);
                s.endBeat = static_cast<double>(child["eb"]);
                s.shape.fadeIn = static_cast<float>(child["fi"]);
                s.shape.fadeOut = static_cast<float>(child["fo"]);
                s.shape.intensity = static_cast<float>(child["in"]);
                s.shape.curve = static_cast<float>(child["cv"]);
                s.shape.tailMs = child.hasProperty("tl") ? static_cast<float>(child["tl"]) : ShapeCurve::defaultFor(s.effect).tailMs;
                s.customModeOrRate = child.hasProperty("cm") ? static_cast<int>(child["cm"]) : -1;
                s.customMix = child.hasProperty("cx") ? static_cast<float>(child["cx"]) : -1.0f;
                s.customStutterMask = child.hasProperty("sm") ? static_cast<int>(child["sm"]) : -1;
                maxId = std::max(maxId, s.id);
                uiStrokes.push_back(s);
            }
            nextStrokeId = maxId + 1;
        }

        // Restore APVTS parameters cleanly (strip custom child/properties before replaceState)
        auto cleanParams = tree.createCopy();
        cleanParams.removeChild(cleanParams.getChildWithName("STROKES"), nullptr);
        cleanParams.removeProperty("audioBlob", nullptr);
        apvts.replaceState(cleanParams);

        syncStrokesToEngine();
    }
}

juce::AudioProcessorEditor* AydinDrawAudioProcessor::createEditor()
{
    return new AydinDrawAudioProcessorEditor(*this);
}

} // namespace aydin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new aydin::AydinDrawAudioProcessor();
}
