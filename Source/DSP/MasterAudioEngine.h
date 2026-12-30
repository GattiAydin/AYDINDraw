#pragma once

#include "../Core/EffectTypes.h"
#include "TimelineBuffer.h"
#include "VocalEffects.h"
#include <array>
#include <vector>

namespace aydin
{

struct GlobalAudioSettings
{
    bool bypassed = false;
    float outputGainDb = 0.0f;
    float autoDuckDepth = 0.65f; // 0 = off, 0.65 = smooth studio vocal ducking on Throw/Reverse
};

class MasterAudioEngine
{
public:
    MasterAudioEngine() = default;

    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        timeline.prepare(sampleRate);
        throwDsp.prepare(sampleRate);
        reverseDsp.prepare(sampleRate);
        stutterDsp.prepare(sampleRate);
        tapeDsp.prepare(sampleRate);
        demonDsp.prepare(sampleRate);
        doublerDsp.prepare(sampleRate);
        phoneDsp.prepare(sampleRate);
        reverseDirty.store(true, std::memory_order_release);
        reset();
    }

    void reset()
    {
        throwDsp.reset();
        reverseDsp.reset();
        stutterDsp.reset();
        tapeDsp.reset();
        demonDsp.reset();
        doublerDsp.reset();
        phoneDsp.reset();
        internalPlaySample.store(0, std::memory_order_release);
        wasHostPlaying = false;
        mismatchSilentSamples = 0;
        trackMutedFlag = false;
        reverseLiveGate = 1.0f;
        dryVoiceEnv = 0.0f;
        smoothedBypass = 0.0f;
        smoothedOutGain = 1.0f;
        uiInputLevel.store(0.0f, std::memory_order_relaxed);
        uiAudioLevel.store(0.0f, std::memory_order_relaxed);
        for (auto& a : uiEffectActivity)
            a.store(0.0f, std::memory_order_relaxed);
    }

    TimelineBuffer& getTimeline() noexcept { return timeline; }
    const TimelineBuffer& getTimeline() const noexcept { return timeline; }

    void setStrokes(const std::vector<StrokeRegion>& newStrokes)
    {
        {
            const juce::SpinLock::ScopedLockType lock(strokesLock);
            strokes = newStrokes;
        }
        reverseDirty.store(true, std::memory_order_release);
    }

    std::vector<StrokeRegion> getStrokesCopy() const
    {
        const juce::SpinLock::ScopedLockType lock(strokesLock);
        return strokes;
    }

    void markReverseDirty() noexcept { reverseDirty.store(true, std::memory_order_release); }

    void updateBackgroundCachesIfNeeded(const EffectSettingsSnapshot& reverseCfg)
    {
        const uint64_t tlVer = timeline.getVersion();
        const bool cfgChanged = (reverseCfg.modeOrRate != lastReverseCfg.modeOrRate)
                             || (std::abs(reverseCfg.param1 - lastReverseCfg.param1) > 0.005f)
                             || (std::abs(reverseCfg.param2 - lastReverseCfg.param2) > 0.005f)
                             || (std::abs(reverseCfg.param3 - lastReverseCfg.param3) > 0.005f);
        const bool needRebuild = reverseDirty.exchange(false, std::memory_order_acq_rel)
                              || (tlVer != lastReverseTimelineVersion)
                              || cfgChanged;

        if (needRebuild)
        {
            lastReverseTimelineVersion = tlVer;
            lastReverseCfg = reverseCfg;
            auto copy = getStrokesCopy();
            reverseDsp.rebuildClips(copy, timeline, reverseCfg);
        }
    }

    void setInternalPlay(bool shouldPlay) noexcept { internalPlaying.store(shouldPlay, std::memory_order_release); }
    bool isInternalPlaying() const noexcept { return internalPlaying.load(std::memory_order_acquire); }

    void setLoopEnabled(bool shouldLoop) noexcept { loopEnabled.store(shouldLoop, std::memory_order_release); }
    bool isLoopEnabled() const noexcept { return loopEnabled.load(std::memory_order_acquire); }

    void setCaptureArmed(bool armed) noexcept { captureArmed.store(armed, std::memory_order_release); }
    bool isCaptureArmed() const noexcept { return captureArmed.load(std::memory_order_acquire); }

    void setInternalPlayBeat(double localBeat) noexcept
    {
        const int s = std::max(0, static_cast<int>(std::round(timeline.beatToSample(localBeat))));
        internalPlaySample.store(s, std::memory_order_release);
    }

    double getDisplayPlayheadBeat() const noexcept { return displayPlayheadBeat.load(std::memory_order_acquire); }
    float getUiInputLevel() const noexcept { return uiInputLevel.load(std::memory_order_relaxed); }
    float getUiAudioLevel() const noexcept { return uiAudioLevel.load(std::memory_order_relaxed); }
    float getEffectActivity(EffectType t) const noexcept
    {
        return uiEffectActivity[static_cast<size_t>(juce::jlimit(0, kNumEffects - 1, static_cast<int>(t)))].load(std::memory_order_relaxed);
    }

    /** Main real-time audio callback (handles arbitrary FL Studio buffer sizes cleanly). */
    void process(juce::AudioBuffer<float>& buffer,
                 const std::array<EffectSettingsSnapshot, kNumEffects>& settings,
                 const GlobalAudioSettings& globalCfg,
                 bool hostIsPlaying,
                 double hostPpq,
                 double hostBpm,
                 double hostBarStartPpq)
    {
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();
        if (numSamples <= 0 || numChannels <= 0)
            return;

        const double bpm = juce::jlimit(40.0, 260.0, hostBpm > 0.0 ? hostBpm : timeline.getCaptureBpm());
        timeline.setCaptureBpm(bpm);

        float* chL = buffer.getWritePointer(0);
        float* chR = numChannels > 1 ? buffer.getWritePointer(1) : chL;

        float inPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            inPeak = std::max(inPeak, std::max(std::abs(chL[i]), std::abs(chR[i])));

        const bool useInternalAudition = !hostIsPlaying && internalPlaying.load(std::memory_order_acquire);
        std::array<float, kNumEffects> blockActivity {};

        if (hostIsPlaying)
        {
            if (!wasHostPlaying)
            {
                wasHostPlaying = true;
                mismatchSilentSamples = 0;
                trackMutedFlag = false;
                reverseLiveGate = 1.0f;
            }
            isCurrentlyCapturing.store(captureArmed.load(std::memory_order_acquire), std::memory_order_release);

            bool hasStrokes = false;
            {
                const juce::SpinLock::ScopedTryLockType lock(strokesLock);
                hasStrokes = lock.isLocked() && !strokes.empty();
            }

            if (!timeline.hasValidOrigin() || (captureArmed.load(std::memory_order_acquire) && timeline.getValidSamples() == 0 && !hasStrokes))
            {
                if (inPeak > 1e-4f || hasStrokes)
                {
                    const double anchor = (hostBarStartPpq >= 0.0 && hostPpq >= hostBarStartPpq)
                                              ? hostBarStartPpq
                                              : std::floor(std::max(0.0, hostPpq) / 4.0) * 4.0;
                    timeline.setOriginBeat(anchor);
                }
            }
            else if (hostPpq < timeline.getOriginBeat() - 0.05)
            {
                if (captureArmed.load(std::memory_order_acquire))
                {
                    timeline.clear();
                    if (inPeak > 1e-4f || hasStrokes)
                    {
                        const double anchor = (hostBarStartPpq >= 0.0 && hostPpq >= hostBarStartPpq)
                                                  ? hostBarStartPpq
                                                  : std::floor(std::max(0.0, hostPpq) / 4.0) * 4.0;
                        timeline.setOriginBeat(anchor);
                    }
                }
            }

            const double origin = timeline.hasValidOrigin() ? timeline.getOriginBeat() : 0.0;
            const double startLocalBeat = std::max(0.0, hostPpq - origin);
            const int startSample = static_cast<int>(std::round(timeline.beatToSample(startLocalBeat)));

            if (captureArmed.load(std::memory_order_acquire) && timeline.hasValidOrigin())
            {
                if (inPeak > 1e-5f || startSample < timeline.getValidSamples())
                    timeline.writeAudioBlock(startSample, chL, chR, numSamples);
            }

            processSamplesLive(chL, chR, numSamples, startLocalBeat, startSample, bpm, settings, globalCfg, blockActivity);

            float outPeak = 0.0f;
            for (int i = 0; i < numSamples; ++i)
                outPeak = std::max(outPeak, std::max(std::abs(chL[i]), std::abs(chR[i])));

            uiInputLevel.store(inPeak, std::memory_order_relaxed);
            uiAudioLevel.store(outPeak, std::memory_order_relaxed);
            const double endBeat = startLocalBeat + (numSamples / sampleRate) * (bpm / 60.0);
            displayPlayheadBeat.store(endBeat, std::memory_order_release);
        }
        else if (useInternalAudition)
        {
            wasHostPlaying = false;
            isCurrentlyCapturing.store(false, std::memory_order_release);
            const int valid = timeline.getValidSamples();
            if (valid <= 0)
            {
                internalPlaying.store(false, std::memory_order_release);
                return;
            }

            int cursor = internalPlaySample.load(std::memory_order_acquire);
            const int loopLimitSamples = std::min(valid, static_cast<int>(std::round(timeline.beatToSample(getAuditionEndBeat()))));
            const int effectiveEnd = std::max(64, loopLimitSamples);

            float auditionInPeak = 0.0f;
            float auditionOutPeak = 0.0f;
            const float targetGain = juce::Decibels::decibelsToGain(globalCfg.outputGainDb);
            const float targetBypass = globalCfg.bypassed ? 1.0f : 0.0f;

            for (int i = 0; i < numSamples; ++i)
            {
                if (cursor >= effectiveEnd)
                {
                    if (loopEnabled.load(std::memory_order_acquire))
                        cursor = 0;
                    else
                    {
                        internalPlaying.store(false, std::memory_order_release);
                        for (int k = i; k < numSamples; ++k)
                        {
                            chL[k] = 0.0f;
                            if (numChannels > 1) chR[k] = 0.0f;
                        }
                        break;
                    }
                }

                float dryL = 0.0f, dryR = 0.0f;
                timeline.readSample(cursor, dryL, dryR);
                auditionInPeak = std::max(auditionInPeak, std::max(std::abs(dryL), std::abs(dryR)));

                const double localBeat = timeline.sampleToBeat(static_cast<double>(cursor));
                float wetL = dryL, wetR = dryR;
                processSingleSample(dryL, dryR, localBeat, cursor, bpm, settings, globalCfg, false, 1.0f, blockActivity, wetL, wetR);

                smoothedBypass += 0.005f * (targetBypass - smoothedBypass);
                smoothedOutGain += 0.004f * (targetGain - smoothedOutGain);

                float finalL = (wetL + smoothedBypass * (dryL - wetL)) * smoothedOutGain;
                float finalR = (wetR + smoothedBypass * (dryR - wetR)) * smoothedOutGain;
                finalL = softLimit(finalL);
                finalR = softLimit(finalR);

                chL[i] = finalL;
                if (numChannels > 1) chR[i] = finalR;
                auditionOutPeak = std::max(auditionOutPeak, std::max(std::abs(finalL), std::abs(finalR)));
                ++cursor;
            }
            internalPlaySample.store(cursor, std::memory_order_release);
            uiInputLevel.store(auditionInPeak, std::memory_order_relaxed);
            uiAudioLevel.store(auditionOutPeak, std::memory_order_relaxed);
            displayPlayheadBeat.store(timeline.sampleToBeat(static_cast<double>(cursor)), std::memory_order_release);
        }
        else
        {
            wasHostPlaying = false;
            isCurrentlyCapturing.store(false, std::memory_order_release);
            float outPeak = 0.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                float tailL = 0.0f, tailR = 0.0f;
                throwDsp.processSample(0.0f, 0.0f, 0.0f, bpm, settings[0], tailL, tailR);
                chL[i] = softLimit(chL[i] + tailL);
                if (numChannels > 1) chR[i] = softLimit(chR[i] + tailR);
                outPeak = std::max(outPeak, std::max(std::abs(chL[i]), std::abs(chR[i])));
            }
            uiInputLevel.store(inPeak, std::memory_order_relaxed);
            uiAudioLevel.store(outPeak, std::memory_order_relaxed);
        }

        for (size_t i = 0; i < kNumEffects; ++i)
            uiEffectActivity[i].store(blockActivity[i], std::memory_order_relaxed);
    }

    /** Offline WAV export for TO DAW drag-and-drop. */
    juce::File renderProcessedWavToFile(const std::array<EffectSettingsSnapshot, kNumEffects>& settings,
                                        const GlobalAudioSettings& globalCfg,
                                        const juce::File& targetFile)
    {
        const int valid = timeline.getValidSamples();
        if (valid <= 0)
            return {};

        const double bpm = timeline.getCaptureBpm();
        const int tailSamples = static_cast<int>(sampleRate * 1.5);
        const int totalSamples = valid + tailSamples;

        ThrowDSP offThrow;     offThrow.prepare(sampleRate);
        StutterDSP offStutter; offStutter.prepare(sampleRate);
        TapeDSP offTape;       offTape.prepare(sampleRate);
        DemonDSP offDemon;     offDemon.prepare(sampleRate);
        DoublerDSP offDoubler; offDoubler.prepare(sampleRate);
        PhoneDSP offPhone;     offPhone.prepare(sampleRate);

        auto localStrokes = getStrokesCopy();
        reverseDsp.rebuildClips(localStrokes, timeline, settings[static_cast<int>(EffectType::Reverse)]);

        juce::AudioBuffer<float> outBuf(2, totalSamples);
        float* outL = outBuf.getWritePointer(0);
        float* outR = outBuf.getWritePointer(1);

        const float outGain = juce::Decibels::decibelsToGain(globalCfg.outputGainDb);
        float offVoiceEnv = 0.0f;
        std::array<float, kNumEffects> dummyAct {};

        for (int s = 0; s < totalSamples; ++s)
        {
            float dryL = 0.0f, dryR = 0.0f;
            if (s < valid)
                timeline.readSample(s, dryL, dryR);

            const double localBeat = timeline.sampleToBeat(static_cast<double>(s));
            float resL = dryL, resR = dryR;
            if (!globalCfg.bypassed)
            {
                processSingleSampleWithEngines(dryL, dryR, localBeat, s, bpm, settings, globalCfg,
                                               localStrokes, timeline, false, 1.0f, offVoiceEnv, dummyAct,
                                               offThrow, reverseDsp, offStutter, offTape, offDemon, offDoubler, offPhone,
                                               resL, resR);
            }
            outL[s] = softLimit(resL * outGain);
            outR[s] = softLimit(resR * outGain);
        }

        targetFile.getParentDirectory().createDirectory();
        if (targetFile.existsAsFile())
            targetFile.deleteFile();

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream(targetFile.createOutputStream());
        if (stream != nullptr)
        {
            const auto opts = juce::AudioFormatWriterOptions{}
                                  .withSampleRate(sampleRate)
                                  .withNumChannels(2)
                                  .withBitsPerSample(24);
            if (auto writer = wav.createWriterFor(stream, opts))
            {
                writer->writeFromAudioSampleBuffer(outBuf, 0, totalSamples);
                return targetFile;
            }
        }
        return {};
    }

private:
    static inline float softLimit(float x) noexcept
    {
        const float ax = std::abs(x);
        if (ax <= 0.88f)
            return x;
        const float sign = (x >= 0.0f) ? 1.0f : -1.0f;
        return sign * (0.88f + 0.105f * std::tanh((ax - 0.88f) / 0.105f));
    }

    double getAuditionEndBeat() const
    {
        double maxStrokeBeat = 0.0;
        {
            const juce::SpinLock::ScopedTryLockType lock(strokesLock);
            if (lock.isLocked())
            {
                for (const auto& s : strokes)
                    maxStrokeBeat = std::max(maxStrokeBeat, s.endBeat + s.getTailBeats(timeline.getCaptureBpm()));
            }
        }
        const double audioBeats = timeline.getValidBeats();
        return std::max(4.0, std::max(audioBeats, maxStrokeBeat));
    }

    void processSamplesLive(float* chL, float* chR, int numSamples, double startBeat, int startSample,
                            double bpm, const std::array<EffectSettingsSnapshot, kNumEffects>& settings,
                            const GlobalAudioSettings& globalCfg,
                            std::array<float, kNumEffects>& blockActivity) noexcept
    {
        const double beatsPerSample = (bpm / 60.0) / sampleRate;

        const juce::SpinLock::ScopedTryLockType tryLock(strokesLock);
        const std::vector<StrokeRegion>* activeList = tryLock.isLocked() ? &strokes : nullptr;

        const int mismatchLimit = static_cast<int>(sampleRate * 0.008);
        const float targetGain = juce::Decibels::decibelsToGain(globalCfg.outputGainDb);
        const float targetBypass = globalCfg.bypassed ? 1.0f : 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const double beat = startBeat + i * beatsPerSample;
            const int tlSample = startSample + i;
            const float dryL = chL[i];
            const float dryR = chR[i];
            const float liveMag = std::max(std::abs(dryL), std::abs(dryR));

            if (liveMag > 1e-4f)
            {
                mismatchSilentSamples = 0;
                trackMutedFlag = false;
            }
            else
            {
                float tlL = 0.0f, tlR = 0.0f;
                timeline.readSample(tlSample, tlL, tlR);
                if (std::max(std::abs(tlL), std::abs(tlR)) > 0.015f)
                {
                    ++mismatchSilentSamples;
                    if (mismatchSilentSamples >= mismatchLimit)
                        trackMutedFlag = true;
                }
            }

            const float gateTarget = trackMutedFlag ? 0.0f : 1.0f;
            const float gateSlew = (gateTarget < reverseLiveGate) ? 0.015f : 0.004f;
            reverseLiveGate += gateSlew * (gateTarget - reverseLiveGate);

            float wetL = dryL, wetR = dryR;
            if (activeList != nullptr)
            {
                processSingleSampleWithEngines(dryL, dryR, beat, tlSample, bpm, settings, globalCfg,
                                               *activeList, timeline, true, reverseLiveGate, dryVoiceEnv, blockActivity,
                                               throwDsp, reverseDsp, stutterDsp, tapeDsp, demonDsp, doublerDsp, phoneDsp,
                                               wetL, wetR);
            }

            smoothedBypass += 0.005f * (targetBypass - smoothedBypass);
            smoothedOutGain += 0.004f * (targetGain - smoothedOutGain);

            const float outL = softLimit((wetL + smoothedBypass * (dryL - wetL)) * smoothedOutGain);
            const float outR = softLimit((wetR + smoothedBypass * (dryR - wetR)) * smoothedOutGain);
            chL[i] = outL;
            if (chR != chL) chR[i] = outR;
        }
    }

    void processSingleSample(float dryL, float dryR, double beat, int timelineSample, double bpm,
                             const std::array<EffectSettingsSnapshot, kNumEffects>& settings,
                             const GlobalAudioSettings& globalCfg,
                             bool liveInputOnly, float revGate,
                             std::array<float, kNumEffects>& blockActivity,
                             float& outL, float& outR) noexcept
    {
        const juce::SpinLock::ScopedTryLockType tryLock(strokesLock);
        if (!tryLock.isLocked())
        {
            outL = dryL;
            outR = dryR;
            return;
        }

        processSingleSampleWithEngines(dryL, dryR, beat, timelineSample, bpm, settings, globalCfg,
                                       strokes, timeline, liveInputOnly, revGate, dryVoiceEnv, blockActivity,
                                       throwDsp, reverseDsp, stutterDsp, tapeDsp, demonDsp, doublerDsp, phoneDsp,
                                       outL, outR);
    }

    static inline EffectSettingsSnapshot resolveSettings(const EffectSettingsSnapshot& base,
                                                         const StrokeRegion* stroke) noexcept
    {
        EffectSettingsSnapshot cfg = base;
        if (stroke != nullptr)
        {
            if (stroke->customModeOrRate >= 0)
                cfg.modeOrRate = stroke->customModeOrRate;
            if (stroke->customMix >= 0.0f)
                cfg.mix = stroke->customMix;
            if (stroke->customStutterMask >= 0)
                cfg.stutterMask = static_cast<uint16_t>(stroke->customStutterMask);
        }
        return cfg;
    }

    static void processSingleSampleWithEngines(
        float dryL, float dryR, double beat, int timelineSample, double bpm,
        const std::array<EffectSettingsSnapshot, kNumEffects>& settings,
        const GlobalAudioSettings& globalCfg,
        const std::vector<StrokeRegion>& strokeList,
        const TimelineBuffer& tl,
        bool liveInputOnly,
        float revGate,
        float& voiceEnvState,
        std::array<float, kNumEffects>& blockActivity,
        ThrowDSP& eThrow, ReverseDSP& eReverse, StutterDSP& eStutter,
        TapeDSP& eTape, DemonDSP& eDemon, DoublerDSP& eDoubler, PhoneDSP& ePhone,
        float& outL, float& outR) noexcept
    {
        // Fast attack (~6ms) / smooth release (~170ms) dry vocal detector for Auto-Ducking
        const float dryMag = std::max(std::abs(dryL), std::abs(dryR));
        const float envCoeff = (dryMag > voiceEnvState) ? 0.004f : 0.00018f;
        voiceEnvState += envCoeff * (dryMag - voiceEnvState);

        const float duckGain = (globalCfg.autoDuckDepth > 0.01f)
            ? juce::jlimit(0.30f, 1.0f, 1.0f / (1.0f + voiceEnvState * globalCfg.autoDuckDepth * 5.2f))
            : 1.0f;

        std::array<const StrokeRegion*, kNumEffects> active {};
        std::array<float, kNumEffects> env {};

        for (const auto& s : strokeList)
        {
            if (s.containsBeatWithTail(beat, bpm))
            {
                const int idx = static_cast<int>(s.effect);
                const float e = s.shape.evaluateAtBeat(beat, s.startBeat, s.endBeat, bpm);
                if (e > env[static_cast<size_t>(idx)] || active[static_cast<size_t>(idx)] == nullptr)
                {
                    active[static_cast<size_t>(idx)] = &s;
                    env[static_cast<size_t>(idx)] = e;
                }
            }
        }

        for (size_t idx = 0; idx < kNumEffects; ++idx)
            if (settings[idx].enabled && env[idx] > blockActivity[idx])
                blockActivity[idx] = env[idx];

        float curL = dryL;
        float curR = dryR;

        // 1. Time/pitch replacement effects first (Tape, Stutter, Reverse)
        {
            const auto* tapeStroke = active[static_cast<int>(EffectType::Tape)];
            const auto tapeCfg = resolveSettings(settings[static_cast<int>(EffectType::Tape)], tapeStroke);
            if (tapeStroke != nullptr)
            {
                float tL = curL, tR = curR, blend = 0.0f;
                eTape.processSample(tapeStroke, beat, bpm, tl, curL, curR, tapeCfg, liveInputOnly, tL, tR, blend);
                curL += blend * (tL - curL);
                curR += blend * (tR - curR);
            }
            else
            {
                float dL, dR, dB;
                eTape.processSample(nullptr, beat, bpm, tl, curL, curR, tapeCfg, liveInputOnly, dL, dR, dB);
            }
        }

        {
            const auto* stStroke = active[static_cast<int>(EffectType::Stutter)];
            const auto stCfg = resolveSettings(settings[static_cast<int>(EffectType::Stutter)], stStroke);
            if (stStroke != nullptr)
            {
                float stL = curL, stR = curR, blend = 0.0f;
                eStutter.processSample(stStroke, beat, bpm, timelineSample, tl, curL, curR, stCfg, liveInputOnly, stL, stR, blend);
                curL += blend * (stL - curL);
                curR += blend * (stR - curR);
            }
            else
            {
                float dL, dR, dB;
                eStutter.processSample(nullptr, beat, bpm, timelineSample, tl, curL, curR, stCfg, liveInputOnly, dL, dR, dB);
            }
        }

        // Reverse swell with Auto-Ducking when dry vocal speaks
        if (const auto* revStroke = active[static_cast<int>(EffectType::Reverse)])
        {
            const auto revCfg = resolveSettings(settings[static_cast<int>(EffectType::Reverse)], revStroke);
            if (revCfg.enabled && revGate > 0.001f)
            {
                float rL = 0.0f, rR = 0.0f;
                if (eReverse.processAtSample(revStroke->id, timelineSample, rL, rR))
                {
                    const float mix = revCfg.mix * revGate;
                    const float e = env[static_cast<int>(EffectType::Reverse)];
                    const float revDuck = 0.55f + 0.45f * duckGain;
                    curL = curL * (1.0f - mix * e * 0.50f) + rL * mix * revDuck;
                    curR = curR * (1.0f - mix * e * 0.50f) + rR * mix * revDuck;
                }
            }
        }

        // 2. Character & Pitch effects (Demon, Phone, Doubler)
        {
            const auto* s = active[static_cast<int>(EffectType::Demon)];
            const auto cfg = resolveSettings(settings[static_cast<int>(EffectType::Demon)], s);
            float dL = curL, dR = curR, blend = 0.0f;
            eDemon.processSample(curL, curR, env[static_cast<int>(EffectType::Demon)], cfg, dL, dR, blend);
            curL += blend * (dL - curL);
            curR += blend * (dR - curR);
        }
        {
            const auto* s = active[static_cast<int>(EffectType::Phone)];
            const auto cfg = resolveSettings(settings[static_cast<int>(EffectType::Phone)], s);
            float pL = curL, pR = curR, blend = 0.0f;
            ePhone.processSample(curL, curR, env[static_cast<int>(EffectType::Phone)], cfg, pL, pR, blend);
            curL += blend * (pL - curL);
            curR += blend * (pR - curR);
        }
        {
            const auto* s = active[static_cast<int>(EffectType::Doubler)];
            const auto cfg = resolveSettings(settings[static_cast<int>(EffectType::Doubler)], s);
            float wL = curL, wR = curR, blend = 0.0f;
            eDoubler.processSample(curL, curR, env[static_cast<int>(EffectType::Doubler)], bpm, cfg, wL, wR, blend);
            curL += blend * (wL - curL);
            curR += blend * (wR - curR);
        }

        // 3. Throw with automatic studio vocal ducking on the echo tail
        {
            const auto* s = active[static_cast<int>(EffectType::Throw)];
            const auto cfg = resolveSettings(settings[static_cast<int>(EffectType::Throw)], s);
            float thL = 0.0f, thR = 0.0f;
            eThrow.processSample(curL, curR, env[static_cast<int>(EffectType::Throw)], bpm, cfg, thL, thR);
            curL += thL * duckGain;
            curR += thR * duckGain;
        }

        outL = curL;
        outR = curR;
    }

    double sampleRate = 48000.0;
    TimelineBuffer timeline;

    ThrowDSP throwDsp;
    ReverseDSP reverseDsp;
    StutterDSP stutterDsp;
    TapeDSP tapeDsp;
    DemonDSP demonDsp;
    DoublerDSP doublerDsp;
    PhoneDSP phoneDsp;

    mutable juce::SpinLock strokesLock;
    std::vector<StrokeRegion> strokes;

    std::atomic<bool> internalPlaying { false };
    std::atomic<bool> loopEnabled { true };
    std::atomic<bool> captureArmed { true };
    std::atomic<bool> isCurrentlyCapturing { false };
    std::atomic<int> internalPlaySample { 0 };
    std::atomic<double> displayPlayheadBeat { 0.0 };
    std::atomic<float> uiInputLevel { 0.0f };
    std::atomic<float> uiAudioLevel { 0.0f };
    std::array<std::atomic<float>, kNumEffects> uiEffectActivity {};
    std::atomic<bool> reverseDirty { false };
    uint64_t lastReverseTimelineVersion = 0;
    EffectSettingsSnapshot lastReverseCfg;

    bool wasHostPlaying = false;
    int mismatchSilentSamples = 0;
    bool trackMutedFlag = false;
    float reverseLiveGate = 1.0f;
    float dryVoiceEnv = 0.0f;
    float smoothedBypass = 0.0f;
    float smoothedOutGain = 1.0f;
};

} // namespace aydin
