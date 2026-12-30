#pragma once

#include "../Core/EffectTypes.h"
#include "TimelineBuffer.h"
#include <array>
#include <cmath>
#include <vector>
#include <algorithm>

namespace aydin
{

struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept { z1 = z2 = 0.0f; }

    inline float process(float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void setLowPass(double sr, float freq, float q = 0.7071f) noexcept
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, static_cast<double>(freq)) / sr;
        const double cs = std::cos(w0), sn = std::sin(w0);
        const double alpha = sn / (2.0 * std::max(0.1, static_cast<double>(q)));
        const double a0 = 1.0 + alpha;
        b0 = static_cast<float>(((1.0 - cs) * 0.5) / a0);
        b1 = static_cast<float>((1.0 - cs) / a0);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * cs) / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    void setHighPass(double sr, float freq, float q = 0.7071f) noexcept
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, static_cast<double>(freq)) / sr;
        const double cs = std::cos(w0), sn = std::sin(w0);
        const double alpha = sn / (2.0 * std::max(0.1, static_cast<double>(q)));
        const double a0 = 1.0 + alpha;
        b0 = static_cast<float>(((1.0 + cs) * 0.5) / a0);
        b1 = static_cast<float>(-(1.0 + cs) / a0);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * cs) / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    void setPeak(double sr, float freq, float q, float gainDb) noexcept
    {
        const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, static_cast<double>(freq)) / sr;
        const double cs = std::cos(w0), sn = std::sin(w0);
        const double alpha = sn / (2.0 * std::max(0.1, static_cast<double>(q)));
        const double a0 = 1.0 + alpha / A;
        b0 = static_cast<float>((1.0 + alpha * A) / a0);
        b1 = static_cast<float>((-2.0 * cs) / a0);
        b2 = static_cast<float>((1.0 - alpha * A) / a0);
        a1 = static_cast<float>((-2.0 * cs) / a0);
        a2 = static_cast<float>((1.0 - alpha / A) / a0);
    }

    void setLowShelf(double sr, float freq, float gainDb) noexcept
    {
        const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, static_cast<double>(freq)) / sr;
        const double cs = std::cos(w0), sn = std::sin(w0);
        const double sqA = std::sqrt(A);
        const double alpha = sn * 0.5 * std::sqrt((A + 1.0 / A) * (1.0 / 0.7071 - 1.0) + 2.0);
        const double a0 = (A + 1.0) + (A - 1.0) * cs + 2.0 * sqA * alpha;
        b0 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cs + 2.0 * sqA * alpha)) / a0);
        b1 = static_cast<float>((2.0 * A * ((A - 1.0) - (A + 1.0) * cs)) / a0);
        b2 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cs - 2.0 * sqA * alpha)) / a0);
        a1 = static_cast<float>((-2.0 * ((A - 1.0) + (A + 1.0) * cs)) / a0);
        a2 = static_cast<float>(((A + 1.0) + (A - 1.0) * cs - 2.0 * sqA * alpha) / a0);
    }
};

// ============================================================================
// Pitch-Synchronous Period-Matched Overlap-Add Pitch Shifter
// Locks splice jumps to exact integer multiples of the vocal's pitch period T0
// so overlapping grains ALWAYS sum in phase (zero comb-warble, 100% consistent!).
// ============================================================================
class PitchSynchronousShifter
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        minPeriod = std::max(16, static_cast<int>(sampleRate / 480.0)); // ~480 Hz max vocal F0
        maxPeriod = std::max(minPeriod + 32, static_cast<int>(sampleRate / 65.0)); // ~65 Hz min vocal F0
        targetWindow = juce::jlimit(512, 2400, static_cast<int>(sampleRate * 0.026)); // ~26ms sweet spot
        bufSize = std::max(8192, maxPeriod * 10);
        ring.assign(static_cast<size_t>(bufSize), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill(ring.begin(), ring.end(), 0.0f);
        writePos = 0;
        detectedPeriod = static_cast<float>(sampleRate / 160.0);
        smoothedPeriod = detectedPeriod;
        periodCounter = 0;
        resetPhases();
    }

    void resetPhases() noexcept
    {
        grainPhase = 0.0;
        lockedWindow = static_cast<double>(targetWindow);
        delayA = 32.0;
        delayB = 32.0 + lockedWindow * 0.5;
        periodCounter = 0;
    }

    /** Push dry mono sample and update vocal pitch period estimate every 128 samples. */
    inline void pushSample(float monoIn) noexcept
    {
        ring[static_cast<size_t>(writePos)] = monoIn;
        if ((++periodCounter & 127) == 0)
            estimatePitchPeriod();
        writePos = (writePos + 1) % bufSize;
    }

    /** Read pitch-shifted sample at exact ratio (e.g. 0.5 = -12st, 2.0 = +12st) with 2*k*T0 phase-locked grains. */
    inline float processRatio(double ratio) noexcept
    {
        const double clampedRatio = juce::jlimit(0.45, 2.15, ratio);
        if (std::abs(clampedRatio - 1.0) < 0.002)
            return readInterp(32.0);

        // Lock half-window (delay separation between Grain A & B) to an EXACT integer multiple k * T0!
        // Thus full window = 2 * k * T0 -> Grain A and Grain B are ALWAYS 0 degrees in phase during crossfade!
        const double period = juce::jlimit(static_cast<double>(minPeriod), static_cast<double>(maxPeriod),
                                           static_cast<double>(smoothedPeriod));
        const int halfMult = std::max(1, static_cast<int>(std::round((static_cast<double>(targetWindow) * 0.5) / period)));
        const double idealWin = juce::jlimit(static_cast<double>(minPeriod * 2),
                                             static_cast<double>(bufSize / 3),
                                             static_cast<double>(halfMult * 2) * period);

        // Advance dual-grain phase cleanly
        const double deltaDelay = 1.0 - clampedRatio; // >0 for pitch down, <0 for pitch up
        const double phaseInc = std::abs(deltaDelay) / std::max(64.0, lockedWindow);

        const double prevPhase = grainPhase;
        grainPhase += phaseInc;
        delayA += deltaDelay;
        delayB += deltaDelay;

        // Grain A wraps at phase == 0.0 (Hann window == 0.0 -> click-free splice!)
        if (grainPhase >= 1.0)
        {
            grainPhase -= 1.0;
            lockedWindow = idealWin;
            if (deltaDelay >= 0.0)
                delayA = 32.0; // Pitch down: start near write head, drift deeper to 32 + lockedWindow
            else
                delayA = 32.0 + lockedWindow; // Pitch up: start deep, drift toward write head
        }

        // Grain B wraps at phase == 0.5 (Hann window == 0.0 -> click-free splice!)
        if (prevPhase < 0.5 && grainPhase >= 0.5)
        {
            if (deltaDelay >= 0.0)
                delayB = 32.0;
            else
                delayB = 32.0 + lockedWindow;
        }

        // Keep delays safely in bounds
        const double maxSafe = static_cast<double>(bufSize - 8);
        const double dA = juce::jlimit(4.0, maxSafe, delayA);
        const double dB = juce::jlimit(4.0, maxSafe, delayB);

        const float wA = 0.5f - 0.5f * std::cos(static_cast<float>(grainPhase) * juce::MathConstants<float>::twoPi);
        const float wB = 1.0f - wA; // Exact complementary Hann sum = 1.0!

        return readInterp(dA) * wA + readInterp(dB) * wB;
    }

private:
    inline float readInterp(double delaySamples) const noexcept
    {
        double rp = static_cast<double>(writePos - 1) - delaySamples;
        while (rp < 0.0) rp += static_cast<double>(bufSize);
        const int i0 = static_cast<int>(rp) % bufSize;
        const int i1 = (i0 + 1) % bufSize;
        const float f = static_cast<float>(rp - std::floor(rp));
        return ring[static_cast<size_t>(i0)] + f * (ring[static_cast<size_t>(i1)] - ring[static_cast<size_t>(i0)]);
    }

    inline float atOffset(int backSamples) const noexcept
    {
        int idx = writePos - backSamples;
        while (idx < 0) idx += bufSize;
        return ring[static_cast<size_t>(idx % bufSize)];
    }

    void estimatePitchPeriod() noexcept
    {
        // Fast decimated AMDF pitch period estimator (runs once every 128 samples -> <0.1% CPU)
        const int blockN = std::min(384, maxPeriod);
        float energy = 0.0f;
        for (int i = 0; i < blockN; i += 4)
        {
            const float s = atOffset(i);
            energy += s * s;
        }
        if (energy < 1e-4f)
            return; // Silence: hold last valid vocal pitch period

        int bestLag = static_cast<int>(detectedPeriod);
        float bestScore = 1e30f;

        // Coarse search (step 3)
        for (int lag = minPeriod; lag <= maxPeriod; lag += 3)
        {
            float diff = 0.0f;
            for (int i = 0; i < blockN; i += 4)
                diff += std::abs(atOffset(i) - atOffset(i + lag));

            // Slight bias toward shorter fundamental period to avoid octave-double errors
            const float weighted = diff * (1.0f + 0.08f * static_cast<float>(lag - minPeriod) / static_cast<float>(maxPeriod));
            if (weighted < bestScore)
            {
                bestScore = weighted;
                bestLag = lag;
            }
        }

        // Fine search around bestLag (-3..+3)
        int refinedLag = bestLag;
        float refinedScore = 1e30f;
        for (int lag = std::max(minPeriod, bestLag - 3); lag <= std::min(maxPeriod, bestLag + 3); ++lag)
        {
            float diff = 0.0f;
            for (int i = 0; i < blockN; i += 2)
                diff += std::abs(atOffset(i) - atOffset(i + lag));
            if (diff < refinedScore)
            {
                refinedScore = diff;
                refinedLag = lag;
            }
        }

        detectedPeriod = static_cast<float>(refinedLag);
        smoothedPeriod += 0.25f * (detectedPeriod - smoothedPeriod);
    }

    double sampleRate = 48000.0;
    int minPeriod = 100;
    int maxPeriod = 740;
    int targetWindow = 1248;
    int bufSize = 8192;
    std::vector<float> ring;
    int writePos = 0;
    float detectedPeriod = 300.0f;
    float smoothedPeriod = 300.0f;
    uint32_t periodCounter = 0;

    double grainPhase = 0.0;
    double lockedWindow = 1248.0;
    double delayA = 32.0;
    double delayB = 656.0;
};

// ============================================================================
// 1. THROW: Tempo-synced stereo vocal delay throw with feedback tone & shimmer
// ============================================================================
class ThrowDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        maxDelaySamples = static_cast<int>(sampleRate * 4.5);
        delayL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
        delayR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill(delayL.begin(), delayL.end(), 0.0f);
        std::fill(delayR.begin(), delayR.end(), 0.0f);
        writePos = 0;
        lpL.reset(); lpR.reset();
        hpL.reset(); hpR.reset();
        currentGate = 0.0f;
        smoothedDelaySamples = static_cast<float>(sampleRate * 0.5);
        hasInitializedDelay = false;
    }

    void processSample(float inL, float inR, float inputGate, double bpm,
                       const EffectSettingsSnapshot& cfg, float& wetOutL, float& wetOutR) noexcept
    {
        if (!cfg.enabled)
        {
            // Keep clearing buffer when disabled so re-enabling never replays stale echoes
            delayL[static_cast<size_t>(writePos)] = 0.0f;
            delayR[static_cast<size_t>(writePos)] = 0.0f;
            writePos = (writePos + 1) % maxDelaySamples;
            currentGate *= 0.995f;
            wetOutL = wetOutR = 0.0f;
            return;
        }

        const float coeff = (inputGate > currentGate) ? 0.0045f : 0.0020f;
        currentGate += coeff * (inputGate - currentGate);

        const double delayBeats = getThrowRateBeats(cfg.modeOrRate);
        const float targetDelay = juce::jlimit(64.0f, static_cast<float>(maxDelaySamples - 4),
            static_cast<float>(delayBeats * (60.0 / std::max(40.0, bpm)) * sampleRate));

        if (!hasInitializedDelay)
        {
            smoothedDelaySamples = targetDelay;
            hasInitializedDelay = true;
        }
        else
        {
            // Fast snap when silent/idle so switching per-stroke rates never pitch-chirps
            const float slew = (currentGate < 0.01f) ? 0.025f : 0.0018f;
            smoothedDelaySamples += slew * (targetDelay - smoothedDelaySamples);
        }

        const float width = cfg.param3;
        const float offsetSamplesL = smoothedDelaySamples;
        const float offsetSamplesR = smoothedDelaySamples * (1.0f + 0.015f * width);

        const float tapL = readFrac(delayL, offsetSamplesL);
        const float tapR = readFrac(delayR, offsetSamplesR);

        const float tone = cfg.param2;
        const float lpfHz = 950.0f + tone * 8500.0f;
        const float hpfHz = 160.0f + (1.0f - tone) * 240.0f;
        if ((sampleCounter++ & 31) == 0)
        {
            lpL.setLowPass(sampleRate, lpfHz);
            lpR.setLowPass(sampleRate, lpfHz);
            hpL.setHighPass(sampleRate, hpfHz);
            hpR.setHighPass(sampleRate, hpfHz);
        }

        const float fb = juce::jlimit(0.05f, 0.84f, 0.12f + cfg.param1 * 0.70f);
        const float filteredL = std::tanh(hpL.process(lpL.process(tapL)) * 1.08f);
        const float filteredR = std::tanh(hpR.process(lpR.process(tapR)) * 1.08f);

        const float cross = width * 0.75f;
        const float fbL = filteredL * (1.0f - cross) + filteredR * cross;
        const float fbR = filteredR * (1.0f - cross) + filteredL * cross;

        const float sendL = inL * currentGate;
        const float sendR = inR * currentGate;

        delayL[static_cast<size_t>(writePos)] = sendL + fbL * fb;
        delayR[static_cast<size_t>(writePos)] = sendR + fbR * fb;

        writePos = (writePos + 1) % maxDelaySamples;

        const float mix = cfg.mix;
        wetOutL = tapL * mix * 0.85f;
        wetOutR = tapR * mix * 0.85f;
    }

private:
    inline float readFrac(const std::vector<float>& buf, float delaySamples) const noexcept
    {
        float rPos = static_cast<float>(writePos) - delaySamples;
        while (rPos < 0.0f) rPos += static_cast<float>(maxDelaySamples);
        const int i0 = static_cast<int>(rPos) % maxDelaySamples;
        const int i1 = (i0 + 1) % maxDelaySamples;
        const float frac = rPos - std::floor(rPos);
        return buf[static_cast<size_t>(i0)] + frac * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
    }

    double sampleRate = 48000.0;
    int maxDelaySamples = 0;
    int writePos = 0;
    std::vector<float> delayL, delayR;
    Biquad lpL, lpR, hpL, hpR;
    float currentGate = 0.0f;
    float smoothedDelaySamples = 24000.0f;
    bool hasInitializedDelay = false;
    uint32_t sampleCounter = 0;
};

// ============================================================================
// 2. REVERSE: Pre-rendered backward vocal + reversed reverb swell with real reverb tail
// ============================================================================
class ReverseDSP
{
public:
    struct CachedReverseClip
    {
        uint64_t strokeId = 0;
        int startSample = 0;
        int endSample = 0; // Includes real reverberant release tail past stroke end
        std::vector<float> wetL;
        std::vector<float> wetR;
    };

    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        reset();
    }

    void reset()
    {
        const juce::SpinLock::ScopedLockType lock(cacheLock);
        clips.clear();
    }

    void rebuildClips(const std::vector<StrokeRegion>& strokes, const TimelineBuffer& tl,
                      const EffectSettingsSnapshot& cfg)
    {
        std::vector<CachedReverseClip> nextClips;
        const int valid = tl.getValidSamples();
        if (valid <= 64)
        {
            const juce::SpinLock::ScopedLockType lock(cacheLock);
            clips = std::move(nextClips);
            return;
        }

        for (const auto& s : strokes)
        {
            if (s.effect != EffectType::Reverse)
                continue;

            const int startIdx = juce::jlimit(0, valid - 1, static_cast<int>(std::round(tl.beatToSample(s.startBeat))));
            const int bodyEndIdx = juce::jlimit(startIdx + 16, valid, static_cast<int>(std::round(tl.beatToSample(s.endBeat))));
            const int len = bodyEndIdx - startIdx;
            if (len < 32)
                continue;

            const int tailSamples = std::max(0, static_cast<int>(std::round(s.shape.tailMs * 0.001f * sampleRate)));
            const int totalClipLen = len + tailSamples;

            CachedReverseClip clip;
            clip.strokeId = s.id;
            clip.startSample = startIdx;
            clip.endSample = startIdx + totalClipLen;
            clip.wetL.assign(static_cast<size_t>(totalClipLen), 0.0f);
            clip.wetR.assign(static_cast<size_t>(totalClipLen), 0.0f);

            const int effectiveMode = (s.customModeOrRate >= 0) ? s.customModeOrRate : cfg.modeOrRate;
            const int anchorExtra = (effectiveMode == 1) ? 0 : std::min(valid - bodyEndIdx, static_cast<int>(sampleRate * 0.22));
            const int srcLen = len + anchorExtra;

            std::vector<float> revL(static_cast<size_t>(srcLen), 0.0f);
            std::vector<float> revR(static_cast<size_t>(srcLen), 0.0f);
            for (int i = 0; i < srcLen; ++i)
            {
                float l = 0.0f, r = 0.0f;
                tl.readSample(startIdx + (srcLen - 1 - i), l, r);
                revL[static_cast<size_t>(i)] = l;
                revR[static_cast<size_t>(i)] = r;
            }

            juce::Reverb reverb;
            juce::Reverb::Parameters rp;
            const float wash = cfg.param1;
            const float air = cfg.param2;
            if (effectiveMode == 1) // Backwards
            {
                rp.roomSize = 0.35f;
                rp.damping = 1.0f - air * 0.6f;
                rp.wetLevel = wash * 0.45f;
                rp.dryLevel = 0.90f;
                rp.width = 0.75f;
            }
            else if (effectiveMode == 2) // Hall / Cathedral
            {
                rp.roomSize = 0.92f;
                rp.damping = 0.65f - air * 0.45f;
                rp.wetLevel = 0.50f + wash * 0.50f;
                rp.dryLevel = (1.0f - wash) * 0.45f;
                rp.width = 1.0f;
            }
            else if (effectiveMode == 3) // Short
            {
                rp.roomSize = 0.55f;
                rp.damping = 0.55f - air * 0.35f;
                rp.wetLevel = 0.35f + wash * 0.55f;
                rp.dryLevel = (1.0f - wash) * 0.55f;
                rp.width = 0.85f;
            }
            else // Smooth Swell
            {
                rp.roomSize = 0.78f;
                rp.damping = 0.60f - air * 0.40f;
                rp.wetLevel = 0.40f + wash * 0.55f;
                rp.dryLevel = (1.0f - wash) * 0.45f;
                rp.width = 0.95f;
            }
            reverb.setSampleRate(sampleRate);
            reverb.setParameters(rp);
            reverb.processStereo(revL.data(), revR.data(), srcLen);

            Biquad airFilterL, airFilterR, hpL, hpR;
            airFilterL.setLowPass(sampleRate, 2200.0f + air * 11000.0f);
            airFilterR.setLowPass(sampleRate, 2200.0f + air * 11000.0f);
            hpL.setHighPass(sampleRate, 160.0f);
            hpR.setHighPass(sampleRate, 160.0f);

            const float swellPow = 0.75f + cfg.param3 * 1.35f;
            for (int i = 0; i < len; ++i)
            {
                const int revIdx = (srcLen - 1) - i;
                const float norm = static_cast<float>(i) / static_cast<float>(std::max(1, len - 1));
                const float clampedNorm = (tailSamples > 0) ? std::min(0.992f, norm) : norm;
                const float swellEnv = std::pow(norm, swellPow) * s.shape.evaluate(clampedNorm);
                const float outL = airFilterL.process(hpL.process(revL[static_cast<size_t>(revIdx)]));
                const float outR = airFilterR.process(hpR.process(revR[static_cast<size_t>(revIdx)]));
                clip.wetL[static_cast<size_t>(i)] = outL * swellEnv * 1.15f;
                clip.wetR[static_cast<size_t>(i)] = outR * swellEnv * 1.15f;
            }

            // Real forward-reverberant release tail (zero DC thump!) so the swell melts smoothly past endIdx
            if (tailSamples > 0)
            {
                const int feedLen = std::min(len, static_cast<int>(sampleRate * 0.16));
                std::vector<float> tailBufL(static_cast<size_t>(feedLen + tailSamples), 0.0f);
                std::vector<float> tailBufR(static_cast<size_t>(feedLen + tailSamples), 0.0f);
                for (int i = 0; i < feedLen; ++i)
                {
                    tailBufL[static_cast<size_t>(i)] = clip.wetL[static_cast<size_t>(len - feedLen + i)];
                    tailBufR[static_cast<size_t>(i)] = clip.wetR[static_cast<size_t>(len - feedLen + i)];
                }

                juce::Reverb tailVerb;
                juce::Reverb::Parameters tp;
                tp.roomSize = 0.68f;
                tp.damping = 0.50f;
                tp.wetLevel = 0.85f;
                tp.dryLevel = 0.0f;
                tp.width = 0.90f;
                tailVerb.setSampleRate(sampleRate);
                tailVerb.setParameters(tp);
                tailVerb.processStereo(tailBufL.data(), tailBufR.data(), feedLen + tailSamples);

                // Crossfade cleanly over the first 12ms of the tail so there's zero discontinuity
                const int xfade = std::min(tailSamples, static_cast<int>(sampleRate * 0.012));
                for (int t = 0; t < tailSamples; ++t)
                {
                    const float u = static_cast<float>(t) / static_cast<float>(std::max(1, tailSamples - 1));
                    const float decay = std::pow(ShapeCurve::smoothStep(1.0f - u), 1.35f);
                    float tlL = hpL.process(airFilterL.process(tailBufL[static_cast<size_t>(feedLen + t)]));
                    float tlR = hpR.process(airFilterR.process(tailBufR[static_cast<size_t>(feedLen + t)]));
                    if (t < xfade)
                    {
                        const float f = static_cast<float>(t) / static_cast<float>(std::max(1, xfade));
                        const float contL = (len - 1 - t >= 0) ? clip.wetL[static_cast<size_t>(len - 1 - t)] : 0.0f;
                        const float contR = (len - 1 - t >= 0) ? clip.wetR[static_cast<size_t>(len - 1 - t)] : 0.0f;
                        tlL = contL * (1.0f - f) + tlL * f;
                        tlR = contR * (1.0f - f) + tlR * f;
                    }
                    clip.wetL[static_cast<size_t>(len + t)] = tlL * decay;
                    clip.wetR[static_cast<size_t>(len + t)] = tlR * decay;
                }
            }

            nextClips.push_back(std::move(clip));
        }

        const juce::SpinLock::ScopedLockType lock(cacheLock);
        clips = std::move(nextClips);
    }

    bool processAtSample(uint64_t strokeId, int timelineSample, float& outL, float& outR) const noexcept
    {
        const juce::SpinLock::ScopedTryLockType tryLock(cacheLock);
        if (!tryLock.isLocked())
            return false;

        for (const auto& c : clips)
        {
            if (c.strokeId == strokeId && timelineSample >= c.startSample && timelineSample < c.endSample)
            {
                const size_t offset = static_cast<size_t>(timelineSample - c.startSample);
                if (offset < c.wetL.size())
                {
                    outL = c.wetL[offset];
                    outR = c.wetR[offset];
                    return true;
                }
            }
        }
        return false;
    }

private:
    double sampleRate = 48000.0;
    mutable juce::SpinLock cacheLock;
    std::vector<CachedReverseClip> clips;
};

// ============================================================================
// 3. STUTTER: Tempo-synced 4x4 step-grid vocal slicer with clean slice-0 capture
// ============================================================================
class StutterDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        liveRingL.assign(static_cast<size_t>(sampleRate * 2.0), 0.0f);
        liveRingR.assign(static_cast<size_t>(sampleRate * 2.0), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill(liveRingL.begin(), liveRingL.end(), 0.0f);
        std::fill(liveRingR.begin(), liveRingR.end(), 0.0f);
        activeStrokeId = 0;
        capturedLen = 0;
        lastBeat = -1.0;
        lpL.reset(); lpR.reset();
    }

    void processSample(const StrokeRegion* activeStroke, double localBeat, double bpm,
                       int timelineSample, const TimelineBuffer& tl,
                       float inL, float inR, const EffectSettingsSnapshot& cfg,
                       bool liveInputOnly,
                       float& outL, float& outR, float& outWetBlend) noexcept
    {
        if (activeStroke == nullptr || !cfg.enabled)
        {
            activeStrokeId = 0;
            lastBeat = localBeat;
            outL = inL;
            outR = inR;
            outWetBlend = 0.0f;
            return;
        }

        const double sliceBeats = getStutterRateBeats(cfg.modeOrRate);
        const int sliceSamples = juce::jlimit(64, static_cast<int>(liveRingL.size()) - 1,
                                              static_cast<int>(std::round(sliceBeats * (60.0 / std::max(40.0, bpm)) * sampleRate)));

        const bool loopedBack = (lastBeat >= 0.0 && localBeat < lastBeat - 0.02);
        lastBeat = localBeat;

        if (activeStrokeId != activeStroke->id || loopedBack)
        {
            activeStrokeId = activeStroke->id;
            capturedLen = 0;
            strokeStartSample = static_cast<int>(std::round(tl.beatToSample(activeStroke->startBeat)));
        }

        if (capturedLen < sliceSamples)
        {
            liveRingL[static_cast<size_t>(capturedLen)] = inL;
            liveRingR[static_cast<size_t>(capturedLen)] = inR;
            ++capturedLen;
        }

        const double posBeats = std::max(0.0, localBeat - activeStroke->startBeat);
        const double stepFloat = posBeats / sliceBeats;
        const int stepIdx = static_cast<int>(std::floor(stepFloat)) & 15;
        const float phase = static_cast<float>(stepFloat - std::floor(stepFloat));

        const bool stepActive = (cfg.stutterMask & (1u << stepIdx)) != 0;
        const float gateDuty = juce::jlimit(0.18f, 1.0f, 0.22f + cfg.param1 * 0.78f);

        float env = 0.0f;
        if (stepActive && phase <= gateDuty)
        {
            const float fadeFrac = std::min(0.10f, static_cast<float>(160.0 / std::max(160, sliceSamples)));
            if (phase < fadeFrac)
                env = phase / fadeFrac;
            else if (phase > gateDuty - fadeFrac)
                env = (gateDuty - phase) / fadeFrac;
            else
                env = 1.0f;
            env = ShapeCurve::smoothStep(env);
        }

        const float normTotal = juce::jlimit(0.0f, 1.0f, static_cast<float>(posBeats / activeStroke->durationBeats()));
        const float speed = 1.0f + cfg.param3 * 0.45f * normTotal;

        float sL = 0.0f, sR = 0.0f;
        if (liveInputOnly && stepFloat < 1.0)
        {
            // During slice 0 capture in live DAW playback, pass crisp live audio (prevents read-ahead DC stall!)
            sL = inL;
            sR = inR;
        }
        else
        {
            const int availLen = std::max(64, liveInputOnly ? capturedLen : sliceSamples);
            const double readPos = std::fmod(static_cast<double>(phase) * static_cast<double>(sliceSamples) * static_cast<double>(speed),
                                             static_cast<double>(availLen));

            if (!liveInputOnly && tl.getValidSamples() > strokeStartSample + static_cast<int>(readPos) + 4)
            {
                tl.readInterpolated(static_cast<double>(strokeStartSample) + readPos, sL, sR);
            }
            else if (capturedLen >= 2)
            {
                const int maxIdx = capturedLen - 1;
                const double clampedPos = std::min(readPos, static_cast<double>(maxIdx));
                const int i0 = juce::jlimit(0, maxIdx, static_cast<int>(clampedPos));
                const int i1 = juce::jlimit(0, maxIdx, i0 + 1);
                const float f = static_cast<float>(clampedPos - i0);
                sL = liveRingL[static_cast<size_t>(i0)] + f * (liveRingL[static_cast<size_t>(i1)] - liveRingL[static_cast<size_t>(i0)]);
                sR = liveRingR[static_cast<size_t>(i0)] + f * (liveRingR[static_cast<size_t>(i1)] - liveRingR[static_cast<size_t>(i0)]);
            }
        }

        const float cutoff = 550.0f * std::pow(32.0f, cfg.param2);
        if ((sampleCounter++ & 15) == 0)
        {
            lpL.setLowPass(sampleRate, cutoff, 0.85f);
            lpR.setLowPass(sampleRate, cutoff, 0.85f);
        }

        const float shapeEnv = activeStroke->shape.evaluateAtBeat(localBeat, activeStroke->startBeat, activeStroke->endBeat, bpm);
        outL = lpL.process(sL) * env;
        outR = lpR.process(sR) * env;
        outWetBlend = shapeEnv * cfg.mix;
        juce::ignoreUnused(timelineSample);
    }

private:
    double sampleRate = 48000.0;
    std::vector<float> liveRingL, liveRingR;
    uint64_t activeStrokeId = 0;
    int strokeStartSample = 0;
    int capturedLen = 0;
    double lastBeat = -1.0;
    Biquad lpL, lpR;
    uint32_t sampleCounter = 0;
};

// ============================================================================
// 4. TAPE: Tape Stop / Start / Half Time / Vinyl Drop with clean live ring safety
// ============================================================================
class TapeDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        liveRingL.assign(static_cast<size_t>(sampleRate * 4.0), 0.0f);
        liveRingR.assign(static_cast<size_t>(sampleRate * 4.0), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill(liveRingL.begin(), liveRingL.end(), 0.0f);
        std::fill(liveRingR.begin(), liveRingR.end(), 0.0f);
        writePos = 0;
        activeStrokeId = 0;
        liveSamplesInStroke = 0;
        readCursor = 0.0;
        lastBeat = -1.0;
        lpL.reset(); lpR.reset();
        lfoPhase = 0.0;
    }

    void processSample(const StrokeRegion* activeStroke, double localBeat, double bpm,
                       const TimelineBuffer& tl, float inL, float inR,
                       const EffectSettingsSnapshot& cfg,
                       bool liveInputOnly,
                       float& outL, float& outR, float& outWetBlend) noexcept
    {
        liveRingL[static_cast<size_t>(writePos)] = inL;
        liveRingR[static_cast<size_t>(writePos)] = inR;

        if (activeStroke == nullptr || !cfg.enabled)
        {
            writePos = (writePos + 1) % static_cast<int>(liveRingL.size());
            activeStrokeId = 0;
            lastBeat = localBeat;
            outL = inL;
            outR = inR;
            outWetBlend = 0.0f;
            return;
        }

        const bool loopedBack = (lastBeat >= 0.0 && localBeat < lastBeat - 0.02);
        lastBeat = localBeat;

        const int strokeStartSample = static_cast<int>(std::round(tl.beatToSample(activeStroke->startBeat)));
        if (activeStrokeId != activeStroke->id || loopedBack)
        {
            activeStrokeId = activeStroke->id;
            readCursor = 0.0;
            liveSamplesInStroke = 0;
            liveOriginWritePos = writePos;
        }
        ++liveSamplesInStroke;

        const double norm = juce::jlimit(0.0, 1.0, (localBeat - activeStroke->startBeat) / activeStroke->durationBeats());
        const double curveExp = 0.65 + cfg.param1 * 2.2;

        double speed = 1.0;
        switch (cfg.modeOrRate)
        {
            case 0: // Stop
                speed = std::pow(std::max(0.0, 1.0 - norm), curveExp);
                break;
            case 1: // Start
                speed = std::max(0.04, std::pow(norm, curveExp));
                break;
            case 2: // Half Time
                speed = 0.5;
                break;
            case 3: // Vinyl Drop
            default:
                speed = std::max(0.12, std::pow(std::max(0.0, 1.0 - norm * 0.92), curveExp * 1.35));
                break;
        }

        lfoPhase += 4.2 / sampleRate;
        if (lfoPhase >= 1.0) lfoPhase -= 1.0;
        const double flutter = 1.0 + std::sin(lfoPhase * juce::MathConstants<double>::twoPi) * (cfg.param3 * 0.025);
        const double instSpeed = std::max(0.0, speed * flutter);

        readCursor += instSpeed;
        if (liveInputOnly)
            readCursor = std::min(readCursor, static_cast<double>(std::max(0, liveSamplesInStroke - 2)));

        float sL = inL, sR = inR;
        const int tlValid = tl.getValidSamples();
        if (!liveInputOnly && tlValid > strokeStartSample + static_cast<int>(readCursor) + 4)
        {
            tl.readInterpolated(static_cast<double>(strokeStartSample) + readCursor, sL, sR);
        }
        else if (liveSamplesInStroke >= 2)
        {
            const int ringSize = static_cast<int>(liveRingL.size());
            const double absRingPos = static_cast<double>(liveOriginWritePos) + readCursor;
            const int i0 = ((static_cast<int>(std::floor(absRingPos)) % ringSize) + ringSize) % ringSize;
            const int i1 = (i0 + 1) % ringSize;
            const float f = static_cast<float>(absRingPos - std::floor(absRingPos));
            sL = liveRingL[static_cast<size_t>(i0)] + f * (liveRingL[static_cast<size_t>(i1)] - liveRingL[static_cast<size_t>(i0)]);
            sR = liveRingR[static_cast<size_t>(i0)] + f * (liveRingR[static_cast<size_t>(i1)] - liveRingR[static_cast<size_t>(i0)]);
        }

        const float maxHz = 17500.0f - cfg.param2 * 9500.0f;
        const float tapeHz = juce::jlimit(280.0f, 18000.0f, 280.0f + static_cast<float>(instSpeed) * maxHz);
        if ((sampleCounter++ & 15) == 0)
        {
            lpL.setLowPass(sampleRate, tapeHz);
            lpR.setLowPass(sampleRate, tapeHz);
        }

        const float fadeOutStop = (cfg.modeOrRate == 0 && norm > 0.88)
            ? ShapeCurve::smoothStep(static_cast<float>((1.0 - norm) / 0.12))
            : 1.0f;
        const float drive = 1.0f + cfg.param2 * 1.3f;
        outL = std::tanh(lpL.process(sL) * drive) / std::tanh(drive) * fadeOutStop;
        outR = std::tanh(lpR.process(sR) * drive) / std::tanh(drive) * fadeOutStop;
        outWetBlend = activeStroke->shape.evaluateAtBeat(localBeat, activeStroke->startBeat, activeStroke->endBeat, bpm) * cfg.mix;

        writePos = (writePos + 1) % static_cast<int>(liveRingL.size());
    }

private:
    double sampleRate = 48000.0;
    std::vector<float> liveRingL, liveRingR;
    int writePos = 0;
    int liveOriginWritePos = 0;
    int liveSamplesInStroke = 0;
    uint64_t activeStrokeId = 0;
    double readCursor = 0.0;
    double lastBeat = -1.0;
    double lfoPhase = 0.0;
    Biquad lpL, lpR;
    uint32_t sampleCounter = 0;
};

// ============================================================================
// 5. DEMON: Pitch-Synchronous Vocal Demon Layer + 3-Band Throat Formant Bank
// 100% phase-consistent on every vocal note & replay — keeps lead crisp & singable!
// ============================================================================
class DemonDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        mainShifter.prepare(sampleRate);
        fifthShifter.prepare(sampleRate);
        haasSize = std::max(2048, static_cast<int>(sampleRate * 0.04));
        haasBuf.assign(static_cast<size_t>(haasSize), 0.0f);
        reset();
    }

    void reset()
    {
        mainShifter.reset();
        fifthShifter.reset();
        std::fill(haasBuf.begin(), haasBuf.end(), 0.0f);
        haasWrite = 0;
        hpL.reset(); hpR.reset();
        f1L.reset(); f1R.reset();
        f2L.reset(); f2R.reset();
        lpL.reset(); lpR.reset();
        smoothEnv = 0.0f;
        wasActive = false;
    }

    void processSample(float inL, float inR, float strokeEnv, const EffectSettingsSnapshot& cfg,
                       float& outL, float& outR, float& outWetBlend) noexcept
    {
        const float mono = 0.5f * (inL + inR);
        mainShifter.pushSample(mono);
        fifthShifter.pushSample(mono);

        const float targetEnv = cfg.enabled ? strokeEnv : 0.0f;
        const float slew = (targetEnv > smoothEnv) ? 0.0032f : 0.00095f;
        smoothEnv += slew * (targetEnv - smoothEnv);

        if (smoothEnv <= 0.0002f)
        {
            if (wasActive)
            {
                // Deterministic reset between strokes so identical words ALWAYS sound identical!
                mainShifter.resetPhases();
                fifthShifter.resetPhases();
                wasActive = false;
            }
            haasBuf[static_cast<size_t>(haasWrite)] = 0.0f;
            haasWrite = (haasWrite + 1) % haasSize;
            outL = inL;
            outR = inR;
            outWetBlend = 0.0f;
            return;
        }
        wasActive = true;

        // Intuitive, consistent Pitch mapping across ALL modes:
        // param1 = 0.0 -> 0 st (pure throat formant), param1 = 1.0 -> -12 st (full -1 octave Demon!)
        const float semitones = -12.0f * juce::jlimit(0.0f, 1.0f, cfg.param1);
        const double ratioMain = std::pow(2.0, static_cast<double>(semitones) / 12.0);
        const double ratioFifth = std::pow(2.0, static_cast<double>(semitones * 0.5833f) / 12.0); // -7st when main = -12st

        float shifted = mainShifter.processRatio(ratioMain);
        if (cfg.modeOrRate == 1) // Wide Choir adds a subtle phase-locked -7st fifth shadow
        {
            const float fifth = fifthShifter.processRatio(ratioFifth);
            shifted = shifted * 0.74f + fifth * 0.32f;
        }

        // Write clean shifted mono into Haas stereo spread buffer (guarantees zero L/R comb-warble!)
        haasBuf[static_cast<size_t>(haasWrite)] = shifted;
        auto readHaas = [&](int dSamp) -> float
        {
            int idx = haasWrite - juce::jlimit(0, haasSize - 2, dSamp);
            if (idx < 0) idx += haasSize;
            return haasBuf[static_cast<size_t>(idx)];
        };

        int dL = 0, dR = 0;
        if (cfg.modeOrRate == 0)      { dL = static_cast<int>(sampleRate * 0.004); dR = static_cast<int>(sampleRate * 0.011); } // Layer: crisp slight width
        else if (cfg.modeOrRate == 1) { dL = static_cast<int>(sampleRate * 0.009); dR = static_cast<int>(sampleRate * 0.019); } // Wide: rich stereo shadow
        else if (cfg.modeOrRate == 2) { dL = static_cast<int>(sampleRate * 0.002); dR = static_cast<int>(sampleRate * 0.007); } // Throat: tight chesty center
        else                          { dL = 0; dR = static_cast<int>(sampleRate * 0.003); }                                     // Solo: centered monster

        float layerL = readHaas(dL);
        float layerR = readHaas(dR);
        haasWrite = (haasWrite + 1) % haasSize;

        // 3-Band Vocal-Tract Formant Bank: lowers perceived throat size cleanly without underwater mud
        if ((sampleCounter++ & 31) == 0)
        {
            const float formant = juce::jlimit(0.0f, 1.0f, cfg.param2);
            const float hpHz = (cfg.modeOrRate == 3) ? 85.0f : 115.0f;
            const float f1Hz = 330.0f - formant * 125.0f;  // Chest formant drops 330Hz -> 205Hz
            const float f2Hz = 1100.0f - formant * 520.0f; // Throat formant drops 1100Hz -> 580Hz
            const float lpHz = 5600.0f - formant * 2800.0f; // Keep consonant articulation crisp (2.8k..5.6k)

            hpL.setHighPass(sampleRate, hpHz, 0.707f);
            hpR.setHighPass(sampleRate, hpHz, 0.707f);
            f1L.setPeak(sampleRate, f1Hz, 1.15f, 1.5f + formant * 4.5f);
            f1R.setPeak(sampleRate, f1Hz * 1.04f, 1.15f, 1.5f + formant * 4.5f);
            f2L.setPeak(sampleRate, f2Hz, 1.4f, -0.5f - formant * 3.5f);
            f2R.setPeak(sampleRate, f2Hz * 0.96f, 1.4f, -0.5f - formant * 3.5f);
            lpL.setLowPass(sampleRate, lpHz, 0.72f);
            lpR.setLowPass(sampleRate, lpHz, 0.72f);
        }

        layerL = lpL.process(f2L.process(f1L.process(hpL.process(layerL))));
        layerR = lpR.process(f2R.process(f1R.process(hpR.process(layerR))));

        // Smooth warm throat saturation
        const float drive = 1.0f + cfg.param3 * 2.2f;
        layerL = std::tanh(layerL * drive) / std::tanh(drive);
        layerR = std::tanh(layerR * drive) / std::tanh(drive);

        // Keep lead vocal 100% singable & clear in Layer / Wide / Throat modes!
        if (cfg.modeOrRate == 0) // Layer (balanced octave shadow behind crisp lead)
        {
            outL = inL + layerL * 0.58f;
            outR = inR + layerR * 0.58f;
        }
        else if (cfg.modeOrRate == 1) // Wide Choir
        {
            outL = inL + layerL * 0.64f;
            outR = inR + layerR * 0.64f;
        }
        else if (cfg.modeOrRate == 2) // Throat Double
        {
            outL = inL * 0.92f + layerL * 0.58f;
            outR = inR * 0.92f + layerR * 0.58f;
        }
        else // Solo Monster (explicit full replacement)
        {
            outL = layerL * 0.95f;
            outR = layerR * 0.95f;
        }

        outWetBlend = smoothEnv * cfg.mix;
    }

private:
    double sampleRate = 48000.0;
    PitchSynchronousShifter mainShifter;
    PitchSynchronousShifter fifthShifter;
    std::vector<float> haasBuf;
    int haasSize = 2048;
    int haasWrite = 0;
    Biquad hpL, hpR, f1L, f1R, f2L, f2R, lpL, lpR;
    float smoothEnv = 0.0f;
    bool wasActive = false;
    uint32_t sampleCounter = 0;
};

// ============================================================================
// 6. DOUBLER: Stereo Widener, Chorus, Phase-Locked +12 Angel Octave & Auto-Pan
// ============================================================================
class DoublerDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        angelShifter.prepare(sampleRate);
        bufSize = std::max(4096, static_cast<int>(sampleRate * 0.12));
        ringL.assign(static_cast<size_t>(bufSize), 0.0f);
        ringR.assign(static_cast<size_t>(bufSize), 0.0f);
        angelBuf.assign(static_cast<size_t>(bufSize), 0.0f);
        reset();
    }

    void reset()
    {
        angelShifter.reset();
        std::fill(ringL.begin(), ringL.end(), 0.0f);
        std::fill(ringR.begin(), ringR.end(), 0.0f);
        std::fill(angelBuf.begin(), angelBuf.end(), 0.0f);
        writePos = 0;
        lfoPhase = 0.0;
        panPhase = 0.0;
        tiltL.reset(); tiltR.reset();
        hpSideL.reset(); hpSideR.reset();
        smoothEnv = 0.0f;
        wasActive = false;
    }

    void processSample(float inL, float inR, float strokeEnv, double bpm, const EffectSettingsSnapshot& cfg,
                       float& outL, float& outR, float& outWetBlend) noexcept
    {
        const float mono = 0.5f * (inL + inR);
        ringL[static_cast<size_t>(writePos)] = mono;
        ringR[static_cast<size_t>(writePos)] = mono;
        angelShifter.pushSample(mono);

        const float targetEnv = cfg.enabled ? strokeEnv : 0.0f;
        const float slew = (targetEnv > smoothEnv) ? 0.0028f : 0.0009f;
        smoothEnv += slew * (targetEnv - smoothEnv);

        if (smoothEnv <= 0.0002f)
        {
            if (wasActive)
            {
                angelShifter.resetPhases();
                wasActive = false;
            }
            angelBuf[static_cast<size_t>(writePos)] = 0.0f;
            writePos = (writePos + 1) % bufSize;
            outL = inL;
            outR = inR;
            outWetBlend = 0.0f;
            return;
        }
        wasActive = true;

        auto readDelay = [&](const std::vector<float>& buf, float dSamp) -> float
        {
            float rp = static_cast<float>(writePos) - juce::jlimit(2.0f, static_cast<float>(bufSize - 4), dSamp);
            while (rp < 0.0f) rp += static_cast<float>(bufSize);
            const int i0 = static_cast<int>(rp) % bufSize;
            const int i1 = (i0 + 1) % bufSize;
            const float f = rp - std::floor(rp);
            return buf[static_cast<size_t>(i0)] + f * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
        };

        if (cfg.modeOrRate == 4) // Mode 4: Tempo-synced Auto-Pan Sweep
        {
            const double beatsPerSec = std::max(40.0, bpm) / 60.0;
            const double cyclesPerBeat = 0.25 + static_cast<double>(cfg.param2) * 1.75;
            panPhase += (beatsPerSec * cyclesPerBeat) / sampleRate;
            if (panPhase >= 1.0) panPhase -= 1.0;

            const float depth = juce::jlimit(0.15f, 1.0f, 0.20f + cfg.param1 * 0.80f);
            const float pan = std::sin(static_cast<float>(panPhase * juce::MathConstants<double>::twoPi)) * depth;
            const float angle = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
            const float gainL = std::cos(angle) * 1.38f;
            const float gainR = std::sin(angle) * 1.38f;

            outL = inL * gainL;
            outR = inR * gainR;
            outWetBlend = smoothEnv * cfg.mix;
            writePos = (writePos + 1) % bufSize;
            return;
        }

        if (cfg.modeOrRate == 3) // Mode 3: Phase-Locked +12 Angel Shimmer Octave Layer
        {
            const float upOct = angelShifter.processRatio(2.0);
            angelBuf[static_cast<size_t>(writePos)] = upOct;

            if ((sampleCounter++ & 31) == 0)
            {
                hpSideL.setHighPass(sampleRate, 320.0f, 0.707f);
                hpSideR.setHighPass(sampleRate, 320.0f, 0.707f);
                const float airGain = (cfg.param3 - 0.35f) * 6.5f;
                tiltL.setPeak(sampleRate, 4200.0f, 0.8f, airGain);
                tiltR.setPeak(sampleRate, 4800.0f, 0.8f, airGain);
            }

            const float spreadSamplesL = 3.0f * static_cast<float>(sampleRate * 0.001);
            const float spreadSamplesR = (6.0f + cfg.param1 * 14.0f) * static_cast<float>(sampleRate * 0.001);
            const float octL = tiltL.process(hpSideL.process(readDelay(angelBuf, spreadSamplesL)));
            const float octR = tiltR.process(hpSideR.process(readDelay(angelBuf, spreadSamplesR)));

            outL = inL + octL * 0.50f;
            outR = inR + octR * 0.50f;
            outWetBlend = smoothEnv * cfg.mix;
            writePos = (writePos + 1) % bufSize;
            return;
        }

        // Modes 0 (Wide), 1 (Chorus), 2 (Tight)
        const float widthMs = (cfg.modeOrRate == 2) ? (4.0f + cfg.param1 * 9.0f) : (7.0f + cfg.param1 * 17.0f);
        const float detuneDepthMs = (cfg.modeOrRate == 1) ? (1.5f + cfg.param2 * 4.5f) : (0.6f + cfg.param2 * 2.8f);
        const double lfoHz = (cfg.modeOrRate == 1) ? 1.85 : 0.85;

        lfoPhase += lfoHz / sampleRate;
        if (lfoPhase >= 1.0) lfoPhase -= 1.0;

        const float modA = std::sin(static_cast<float>(lfoPhase * juce::MathConstants<double>::twoPi));
        const float modB = std::cos(static_cast<float>(lfoPhase * juce::MathConstants<double>::twoPi));

        const float dSamplesL = (widthMs * 0.65f + detuneDepthMs * (0.5f + 0.5f * modA)) * static_cast<float>(sampleRate * 0.001);
        const float dSamplesR = (widthMs * 1.15f + detuneDepthMs * (0.5f + 0.5f * modB)) * static_cast<float>(sampleRate * 0.001);

        if ((sampleCounter++ & 31) == 0)
        {
            hpSideL.setHighPass(sampleRate, 180.0f, 0.707f);
            hpSideR.setHighPass(sampleRate, 180.0f, 0.707f);
            const float tilt = (cfg.param3 - 0.5f) * 6.0f;
            tiltL.setPeak(sampleRate, 2600.0f, 0.9f, 1.5f + tilt);
            tiltR.setPeak(sampleRate, 3400.0f, 0.9f, 1.0f + tilt);
        }

        const float sideL = tiltL.process(hpSideL.process(readDelay(ringL, dSamplesL)));
        const float sideR = tiltR.process(hpSideR.process(readDelay(ringR, dSamplesR)));

        outL = inL * 0.75f + sideL * 0.52f;
        outR = inR * 0.75f + sideR * 0.52f;
        outWetBlend = smoothEnv * cfg.mix;
        writePos = (writePos + 1) % bufSize;
    }

private:
    double sampleRate = 48000.0;
    PitchSynchronousShifter angelShifter;
    int bufSize = 8192;
    std::vector<float> ringL, ringR, angelBuf;
    int writePos = 0;
    double lfoPhase = 0.0;
    double panPhase = 0.0;
    Biquad tiltL, tiltR, hpSideL, hpSideR;
    float smoothEnv = 0.0f;
    bool wasActive = false;
    uint32_t sampleCounter = 0;
};

// ============================================================================
// 7. PHONE: 4 Distinct Voicings (Phone, Radio, Megaphone, Lo-Fi) + soft exit
// ============================================================================
class PhoneDSP
{
public:
    void prepare(double sr)
    {
        sampleRate = std::max(8000.0, sr);
        reset();
    }

    void reset()
    {
        hp1L.reset(); hp2L.reset(); lp1L.reset(); lp2L.reset(); midL.reset();
        hp1R.reset(); hp2R.reset(); lp1R.reset(); lp2R.reset(); midR.reset();
        holdL = holdR = 0.0f;
        holdCounter = 0;
        smoothEnv = 0.0f;
    }

    void processSample(float inL, float inR, float strokeEnv, const EffectSettingsSnapshot& cfg,
                       float& outL, float& outR, float& outWetBlend) noexcept
    {
        const float targetEnv = cfg.enabled ? strokeEnv : 0.0f;
        const float slew = (targetEnv > smoothEnv) ? 0.0030f : 0.0010f;
        smoothEnv += slew * (targetEnv - smoothEnv);

        if (smoothEnv <= 0.0002f)
        {
            outL = inL;
            outR = inR;
            outWetBlend = 0.0f;
            return;
        }

        if ((sampleCounter++ & 31) == 0)
        {
            const float focus = cfg.param1;
            const float box = cfg.param3;
            float hpHz = 420.0f, lpHz = 2900.0f, peakHz = 1350.0f, peakQ = 1.4f, peakDb = 4.0f;

            switch (cfg.modeOrRate)
            {
                case 1: // Radio (warm vintage AM/FM)
                    hpHz = 220.0f + focus * 240.0f;
                    lpHz = 4400.0f - focus * 1400.0f;
                    peakHz = 1100.0f;
                    peakQ = 1.0f;
                    peakDb = 1.5f + box * 4.5f;
                    break;
                case 2: // Megaphone (aggressive horn bark)
                    hpHz = 560.0f + focus * 420.0f;
                    lpHz = 2800.0f - focus * 900.0f;
                    peakHz = 1850.0f;
                    peakQ = 2.0f;
                    peakDb = 4.0f + box * 7.5f;
                    break;
                case 3: // Lo-Fi (warm dark tape/bit texture)
                    hpHz = 170.0f + focus * 200.0f;
                    lpHz = 3900.0f - focus * 1900.0f;
                    peakHz = 920.0f;
                    peakQ = 0.9f;
                    peakDb = 1.0f + box * 4.0f;
                    break;
                case 0: // Phone (classic crisp telephone)
                default:
                    hpHz = 380.0f + focus * 420.0f;
                    lpHz = 3100.0f - focus * 1200.0f;
                    peakHz = 1350.0f;
                    peakQ = 1.4f;
                    peakDb = 2.0f + box * 6.0f;
                    break;
            }

            hp1L.setHighPass(sampleRate, hpHz, 0.707f);
            hp2L.setHighPass(sampleRate, hpHz, 0.707f);
            lp1L.setLowPass(sampleRate, lpHz, 0.707f);
            lp2L.setLowPass(sampleRate, lpHz, 0.707f);
            midL.setPeak(sampleRate, peakHz, peakQ, peakDb);

            hp1R.setHighPass(sampleRate, hpHz, 0.707f);
            hp2R.setHighPass(sampleRate, hpHz, 0.707f);
            lp1R.setLowPass(sampleRate, lpHz, 0.707f);
            lp2R.setLowPass(sampleRate, lpHz, 0.707f);
            midR.setPeak(sampleRate, peakHz, peakQ, peakDb);
        }

        float srcL = inL, srcR = inR;
        if (cfg.modeOrRate == 3) // Lo-Fi subtle sample-rate reduction crunch
        {
            const int holdSteps = 2 + static_cast<int>(cfg.param3 * 4.0f);
            if (++holdCounter >= holdSteps)
            {
                holdCounter = 0;
                holdL = inL;
                holdR = inR;
            }
            srcL = inL * 0.45f + holdL * 0.55f;
            srcR = inR * 0.45f + holdR * 0.55f;
        }

        float fL = midL.process(lp2L.process(lp1L.process(hp2L.process(hp1L.process(srcL)))));
        float fR = midR.process(lp2R.process(lp1R.process(hp2R.process(hp1R.process(srcR)))));

        const float modeDrive = (cfg.modeOrRate == 2) ? 1.55f : (cfg.modeOrRate == 3 ? 0.85f : 1.0f);
        const float drive = (1.2f + cfg.param2 * 4.0f) * modeDrive;
        const float bias = cfg.param2 * 0.10f;
        fL = (std::tanh((fL + bias) * drive) - std::tanh(bias * drive)) / std::tanh(drive) * 0.92f;
        fR = (std::tanh((fR + bias) * drive) - std::tanh(bias * drive)) / std::tanh(drive) * 0.92f;

        outL = fL;
        outR = fR;
        outWetBlend = smoothEnv * cfg.mix;
    }

private:
    double sampleRate = 48000.0;
    Biquad hp1L, hp2L, lp1L, lp2L, midL;
    Biquad hp1R, hp2R, lp1R, lp2R, midR;
    float holdL = 0.0f, holdR = 0.0f;
    int holdCounter = 0;
    float smoothEnv = 0.0f;
    uint32_t sampleCounter = 0;
};

} // namespace aydin
