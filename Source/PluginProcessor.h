#pragma once

#include <JuceHeader.h>
#include "Core/EffectTypes.h"
#include "Core/PresetManager.h"
#include "DSP/MasterAudioEngine.h"
#include <array>
#include <atomic>
#include <vector>

namespace aydin
{

class AydinDrawAudioProcessor : public juce::AudioProcessor,
                                private juce::Timer
{
public:
    AydinDrawAudioProcessor();
    ~AydinDrawAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    MasterAudioEngine& getEngine() noexcept { return engine; }
    const MasterAudioEngine& getEngine() const noexcept { return engine; }
    PresetLibrary& getPresetLibrary() noexcept { return presetLibrary; }

    // Parameter ID helpers
    static juce::String paramId(EffectType t, const juce::String& suffix)
    {
        return juce::String(getDescriptor(t).id) + "_" + suffix;
    }

    std::array<EffectSettingsSnapshot, kNumEffects> readCurrentSettings() const noexcept;
    GlobalAudioSettings readGlobalSettings() const noexcept;
    void applyPreset(const EffectPreset& preset);
    EffectPreset captureCurrentAsPreset(EffectType t, const juce::String& name) const;
    juce::String getActivePresetName(EffectType t) const { return activePresetNames[static_cast<size_t>(t)]; }

    // A/B comparison slots (swaps full parameter set + strokes!)
    bool isUsingSlotB() const noexcept { return usingSlotB; }
    void toggleABSlot();
    void copyActiveSlotToAlternate();

    // Stroke management with Undo / Redo
    const std::vector<StrokeRegion>& getStrokes() const noexcept { return uiStrokes; }
    void addStroke(const StrokeRegion& s);
    void updateStroke(const StrokeRegion& s, bool pushUndoSnapshot = false);
    void beginStrokeEditTransaction();
    void removeStroke(uint64_t id);
    void clearAllStrokes();
    bool canUndo() const noexcept { return !undoStack.empty(); }
    bool canRedo() const noexcept { return !redoStack.empty(); }
    void undo();
    void redo();

    uint64_t allocateStrokeId() noexcept { return nextStrokeId++; }
    uint64_t getStrokeVersion() const noexcept { return strokeVersion.load(std::memory_order_acquire); }

    // UI selection & tool state
    EffectType getSelectedEffect() const noexcept { return selectedEffect; }
    void setSelectedEffect(EffectType t) noexcept { selectedEffect = t; }
    ToolMode getToolMode() const noexcept { return toolMode; }
    void setToolMode(ToolMode m) noexcept { toolMode = m; }
    bool isSnapEnabled() const noexcept { return snapEnabled; }
    void setSnapEnabled(bool e) noexcept { snapEnabled = e; }
    bool isShapeModeEnabled() const noexcept { return shapeModeEnabled; }
    void setShapeModeEnabled(bool e) noexcept { shapeModeEnabled = e; }

    // Host / Timeline info
    bool isHostSynced() const noexcept { return hostPlayingAtomic.load(std::memory_order_acquire); }
    double getCurrentBpm() const noexcept { return hostBpmAtomic.load(std::memory_order_acquire); }
    int getTimeSigNumerator() const noexcept { return hostTimeSigNum.load(std::memory_order_acquire); }

    // Audio loading & To DAW export
    bool loadAudioFile(const juce::File& file);
    juce::File exportToDawWav();

private:
    void timerCallback() override;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void pushUndoSnapshot();
    void syncStrokesToEngine();

    juce::AudioProcessorValueTreeState apvts;
    MasterAudioEngine engine;
    PresetLibrary presetLibrary;
    juce::AudioFormatManager formatManager;

    std::vector<StrokeRegion> uiStrokes;
    std::vector<std::vector<StrokeRegion>> undoStack;
    std::vector<std::vector<StrokeRegion>> redoStack;
    uint64_t nextStrokeId = 1;
    std::atomic<uint64_t> strokeVersion { 1 };

    std::array<juce::String, kNumEffects> activePresetNames;
    EffectType selectedEffect = EffectType::Throw;
    ToolMode toolMode = ToolMode::Draw;
    bool snapEnabled = true;
    bool shapeModeEnabled = false;

    struct ABSnapshot
    {
        bool initialized = false;
        juce::ValueTree paramTree;
        std::vector<StrokeRegion> strokes;
        std::array<juce::String, kNumEffects> presetNames;
    };
    ABSnapshot alternateSlot;
    bool usingSlotB = false;

    std::atomic<bool> hostPlayingAtomic { false };
    std::atomic<double> hostBpmAtomic { 120.0 };
    std::atomic<int> hostTimeSigNum { 4 };
    double currentSampleRate = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AydinDrawAudioProcessor)
};

} // namespace aydin
