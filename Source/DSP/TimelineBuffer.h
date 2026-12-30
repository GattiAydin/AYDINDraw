#pragma once

#include "../Core/EffectTypes.h"
#include <atomic>
#include <vector>
#include <cmath>
#include <algorithm>

namespace aydin
{

/**
 * Lock-free friendly stereo timeline audio buffer with multi-resolution peak summary
 * and vocal transient detection for SNAP mode.
 */
class TimelineBuffer
{
public:
    static constexpr double kMaxDurationSeconds = 64.0;
    static constexpr int kPeakBlockSize = 128; // ~2.6ms @ 48kHz per peak summary bin

    TimelineBuffer() = default;

    void prepare(double newSampleRate)
    {
        sampleRate = std::max(8000.0, newSampleRate);
        capacitySamples = static_cast<int>(std::ceil(sampleRate * kMaxDurationSeconds));

        const juce::SpinLock::ScopedLockType lock(bufferLock);
        left.assign(static_cast<size_t>(capacitySamples), 0.0f);
        right.assign(static_cast<size_t>(capacitySamples), 0.0f);
        peakBins.assign(static_cast<size_t>(capacitySamples / kPeakBlockSize + 2), 0.0f);
        rmsBins.assign(static_cast<size_t>(capacitySamples / kPeakBlockSize + 2), 0.0f);
        validSamples.store(0, std::memory_order_release);
        version.fetch_add(1, std::memory_order_release);
    }

    void clear()
    {
        const juce::SpinLock::ScopedLockType lock(bufferLock);
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        std::fill(peakBins.begin(), peakBins.end(), 0.0f);
        std::fill(rmsBins.begin(), rmsBins.end(), 0.0f);
        validSamples.store(0, std::memory_order_release);
        originBeat.store(0.0, std::memory_order_release);
        hasOriginBeat.store(false, std::memory_order_release);
        transientsDirty.store(true, std::memory_order_release);
        version.fetch_add(1, std::memory_order_release);
    }

    double getSampleRate() const noexcept { return sampleRate; }
    int getCapacitySamples() const noexcept { return capacitySamples; }
    int getValidSamples() const noexcept { return validSamples.load(std::memory_order_acquire); }
    uint64_t getVersion() const noexcept { return version.load(std::memory_order_acquire); }

    double getCaptureBpm() const noexcept { return captureBpm.load(std::memory_order_acquire); }
    void setCaptureBpm(double bpm) noexcept { captureBpm.store(juce::jlimit(40.0, 260.0, bpm), std::memory_order_release); }

    double getOriginBeat() const noexcept { return originBeat.load(std::memory_order_acquire); }
    bool hasValidOrigin() const noexcept { return hasOriginBeat.load(std::memory_order_acquire); }
    void setOriginBeat(double beat) noexcept
    {
        originBeat.store(beat, std::memory_order_release);
        hasOriginBeat.store(true, std::memory_order_release);
    }

    double beatToSample(double localBeat) const noexcept
    {
        const double bpm = getCaptureBpm();
        return localBeat * (60.0 / bpm) * sampleRate;
    }

    double sampleToBeat(double sampleIdx) const noexcept
    {
        const double bpm = getCaptureBpm();
        return (sampleIdx / sampleRate) * (bpm / 60.0);
    }

    double getValidBeats() const noexcept
    {
        return sampleToBeat(static_cast<double>(getValidSamples()));
    }

    /** Called on the audio thread to write captured dry vocal samples at localSampleStart. */
    void writeAudioBlock(int localSampleStart, const float* inL, const float* inR, int numSamples)
    {
        if (localSampleStart < 0 || numSamples <= 0 || capacitySamples <= 0)
            return;

        const juce::SpinLock::ScopedTryLockType tryLock(bufferLock);
        if (!tryLock.isLocked())
            return;

        const int endSample = std::min(capacitySamples, localSampleStart + numSamples);
        if (endSample <= localSampleStart)
            return;

        const int count = endSample - localSampleStart;
        for (int i = 0; i < count; ++i)
        {
            const int idx = localSampleStart + i;
            const float l = inL[i];
            const float r = inR ? inR[i] : l;
            left[static_cast<size_t>(idx)] = l;
            right[static_cast<size_t>(idx)] = r;

            const size_t bin = static_cast<size_t>(idx / kPeakBlockSize);
            if (bin < peakBins.size())
            {
                const float mag = std::max(std::abs(l), std::abs(r));
                const float sq = 0.5f * (l * l + r * r);
                if ((idx % kPeakBlockSize) == 0)
                {
                    peakBins[bin] = mag;
                    rmsBins[bin] = sq;
                }
                else
                {
                    peakBins[bin] = std::max(peakBins[bin], mag);
                    rmsBins[bin] = rmsBins[bin] * 0.92f + sq * 0.08f;
                }
            }
        }

        const int prevValid = validSamples.load(std::memory_order_relaxed);
        if (endSample > prevValid)
            validSamples.store(endSample, std::memory_order_release);

        transientsDirty.store(true, std::memory_order_release);
        version.fetch_add(1, std::memory_order_release);
    }

    /** Called from UI/non-realtime thread when loading an external audio file. */
    void loadFromAudioBuffer(const juce::AudioBuffer<float>& src, double srcSampleRate, double bpm)
    {
        const juce::SpinLock::ScopedLockType lock(bufferLock);
        if (left.empty())
            prepare(srcSampleRate);

        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        std::fill(peakBins.begin(), peakBins.end(), 0.0f);
        std::fill(rmsBins.begin(), rmsBins.end(), 0.0f);

        const int srcChannels = src.getNumChannels();
        const int srcSamples = src.getNumSamples();
        const double ratio = srcSampleRate / sampleRate;
        const int outSamples = std::min(capacitySamples, static_cast<int>(std::floor(srcSamples / ratio)));

        const float* sL = src.getReadPointer(0);
        const float* sR = srcChannels > 1 ? src.getReadPointer(1) : sL;

        for (int i = 0; i < outSamples; ++i)
        {
            const double srcPos = i * ratio;
            const int idx0 = juce::jlimit(0, srcSamples - 1, static_cast<int>(srcPos));
            const int idx1 = juce::jlimit(0, srcSamples - 1, idx0 + 1);
            const float frac = static_cast<float>(srcPos - idx0);
            const float l = sL[idx0] + frac * (sL[idx1] - sL[idx0]);
            const float r = sR[idx0] + frac * (sR[idx1] - sR[idx0]);
            left[static_cast<size_t>(i)] = l;
            right[static_cast<size_t>(i)] = r;

            const size_t bin = static_cast<size_t>(i / kPeakBlockSize);
            if (bin < peakBins.size())
            {
                peakBins[bin] = std::max(peakBins[bin], std::max(std::abs(l), std::abs(r)));
                rmsBins[bin] += 0.5f * (l * l + r * r) / static_cast<float>(kPeakBlockSize);
            }
        }

        captureBpm.store(juce::jlimit(40.0, 260.0, bpm), std::memory_order_release);
        originBeat.store(0.0, std::memory_order_release);
        hasOriginBeat.store(true, std::memory_order_release);
        validSamples.store(outSamples, std::memory_order_release);
        transientsDirty.store(true, std::memory_order_release);
        version.fetch_add(1, std::memory_order_release);
    }

    /** Safe fractional-sample Hermite read for audio DSP. */
    inline void readInterpolated(double samplePos, float& outL, float& outR) const noexcept
    {
        const int valid = validSamples.load(std::memory_order_acquire);
        if (valid < 4 || samplePos < 0.0 || samplePos >= static_cast<double>(valid - 1))
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        const int i1 = static_cast<int>(samplePos);
        const float t = static_cast<float>(samplePos - i1);
        const int i0 = std::max(0, i1 - 1);
        const int i2 = std::min(valid - 1, i1 + 1);
        const int i3 = std::min(valid - 1, i1 + 2);

        outL = hermite(left[static_cast<size_t>(i0)], left[static_cast<size_t>(i1)],
                       left[static_cast<size_t>(i2)], left[static_cast<size_t>(i3)], t);
        outR = hermite(right[static_cast<size_t>(i0)], right[static_cast<size_t>(i1)],
                       right[static_cast<size_t>(i2)], right[static_cast<size_t>(i3)], t);
    }

    /** Direct integer-sample read for offline/cached processors. */
    inline void readSample(int idx, float& outL, float& outR) const noexcept
    {
        const int valid = validSamples.load(std::memory_order_acquire);
        if (idx < 0 || idx >= valid)
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }
        outL = left[static_cast<size_t>(idx)];
        outR = right[static_cast<size_t>(idx)];
    }

    /** Fast UI peak summary query between two sample indices. */
    float getPeakInRange(int startSample, int endSample) const noexcept
    {
        const int valid = validSamples.load(std::memory_order_acquire);
        if (valid <= 0 || endSample <= 0 || startSample >= valid)
            return 0.0f;

        const int clampedStart = std::max(0, startSample);
        const int clampedEnd = std::min(valid, endSample);
        if (clampedEnd <= clampedStart)
            return 0.0f;

        if ((clampedEnd - clampedStart) < kPeakBlockSize * 2)
        {
            float peak = 0.0f;
            for (int i = clampedStart; i < clampedEnd; ++i)
                peak = std::max(peak, std::max(std::abs(left[static_cast<size_t>(i)]),
                                               std::abs(right[static_cast<size_t>(i)])));
            return peak;
        }

        const int b0 = clampedStart / kPeakBlockSize;
        const int b1 = std::min(static_cast<int>(peakBins.size()) - 1, clampedEnd / kPeakBlockSize);
        float peak = 0.0f;
        for (int b = b0; b <= b1; ++b)
            peak = std::max(peak, peakBins[static_cast<size_t>(b)]);
        return peak;
    }

    /** Fast UI RMS summary query between two sample indices for dual-layer modern waveform. */
    float getRmsInRange(int startSample, int endSample) const noexcept
    {
        const int valid = validSamples.load(std::memory_order_acquire);
        if (valid <= 0 || endSample <= 0 || startSample >= valid)
            return 0.0f;

        const int clampedStart = std::max(0, startSample);
        const int clampedEnd = std::min(valid, endSample);
        if (clampedEnd <= clampedStart)
            return 0.0f;

        if ((clampedEnd - clampedStart) < kPeakBlockSize * 2)
        {
            float sumSq = 0.0f;
            for (int i = clampedStart; i < clampedEnd; ++i)
            {
                const float l = left[static_cast<size_t>(i)];
                const float r = right[static_cast<size_t>(i)];
                sumSq += 0.5f * (l * l + r * r);
            }
            return std::sqrt(sumSq / static_cast<float>(clampedEnd - clampedStart));
        }

        const int b0 = clampedStart / kPeakBlockSize;
        const int b1 = std::min(static_cast<int>(rmsBins.size()) - 1, clampedEnd / kPeakBlockSize);
        float sumSq = 0.0f;
        for (int b = b0; b <= b1; ++b)
            sumSq += rmsBins[static_cast<size_t>(b)];
        return std::sqrt(std::max(0.0f, sumSq / static_cast<float>(std::max(1, b1 - b0 + 1))));
    }

    /** Computes/returns word onset & offset beats for magnetic SNAP mode. */
    const std::vector<double>& getTransientBeats()
    {
        if (transientsDirty.exchange(false, std::memory_order_acq_rel))
            rebuildTransients();
        return cachedTransientBeats;
    }

    /** Snap a beat position to nearest vocal word edge (priority) or musical 1/8th grid. */
    double snapBeat(double rawBeat, double gridStep = 0.25)
    {
        const double clamped = std::max(0.0, rawBeat);
        const auto& transients = getTransientBeats();

        double bestBeat = std::round(clamped / gridStep) * gridStep;
        double bestDist = std::abs(bestBeat - clamped);

        // Word/transient snap wins when within 0.18 beats
        for (double tb : transients)
        {
            const double d = std::abs(tb - clamped);
            if (d < 0.18 && d <= bestDist * 1.35)
            {
                bestDist = d;
                bestBeat = tb;
            }
        }
        return std::max(0.0, bestBeat);
    }

    /** Finds the word/phrase [startBeat, endBeat] around a double-clicked beat using RMS peak bins. */
    std::pair<double, double> detectWordBoundsAt(double clickBeat) const
    {
        const int valid = validSamples.load(std::memory_order_acquire);
        const int numBins = std::min(static_cast<int>(peakBins.size()), valid / kPeakBlockSize);
        if (numBins < 8)
            return { std::max(0.0, std::floor(clickBeat * 2.0) * 0.5), std::max(0.5, std::floor(clickBeat * 2.0) * 0.5 + 1.0) };

        const int centerSample = static_cast<int>(std::round(beatToSample(std::max(0.0, clickBeat))));
        int centerBin = juce::jlimit(0, numBins - 1, centerSample / kPeakBlockSize);
        const float thresh = 0.020f;

        // If clicked in a tiny silence gap, search +/- 40 bins (~100ms) for nearest word energy
        if (peakBins[static_cast<size_t>(centerBin)] < thresh)
        {
            int bestBin = -1;
            int bestDist = 45;
            for (int off = -40; off <= 40; ++off)
            {
                const int b = centerBin + off;
                if (b >= 0 && b < numBins && peakBins[static_cast<size_t>(b)] >= thresh)
                {
                    if (std::abs(off) < bestDist)
                    {
                        bestDist = std::abs(off);
                        bestBin = b;
                    }
                }
            }
            if (bestBin >= 0)
                centerBin = bestBin;
            else
            {
                const double s = std::max(0.0, std::floor(clickBeat * 2.0) * 0.5);
                return { s, s + 1.0 };
            }
        }

        // Expand left & right until sustained silence (>= 16 bins ~ 42ms)
        int leftBin = centerBin;
        int silentRun = 0;
        for (int b = centerBin; b >= 0; --b)
        {
            if (peakBins[static_cast<size_t>(b)] >= thresh)
            {
                leftBin = b;
                silentRun = 0;
            }
            else if (++silentRun >= 16)
                break;
        }

        int rightBin = centerBin;
        silentRun = 0;
        for (int b = centerBin; b < numBins; ++b)
        {
            if (peakBins[static_cast<size_t>(b)] >= thresh)
            {
                rightBin = b;
                silentRun = 0;
            }
            else if (++silentRun >= 18)
                break;
        }

        double bStart = sampleToBeat(static_cast<double>(std::max(0, leftBin - 2) * kPeakBlockSize));
        double bEnd = sampleToBeat(static_cast<double>(std::min(numBins - 1, rightBin + 4) * kPeakBlockSize));
        if (bEnd - bStart < 0.20)
            bEnd = bStart + 0.50;
        if (bEnd - bStart > 8.0)
            bEnd = bStart + 4.0;
        return { std::max(0.0, bStart), bEnd };
    }

    /** Serialization helpers for DAW state saving. */
    void writeToMemoryBlock(juce::MemoryBlock& dest) const
    {
        const juce::SpinLock::ScopedLockType lock(bufferLock);
        const int valid = validSamples.load(std::memory_order_acquire);
        juce::MemoryOutputStream out(dest, false);
        out.writeInt(1); // version
        out.writeDouble(sampleRate);
        out.writeDouble(getCaptureBpm());
        out.writeDouble(getOriginBeat());
        out.writeBool(hasValidOrigin());
        out.writeInt(valid);
        if (valid > 0)
        {
            out.write(left.data(), static_cast<size_t>(valid) * sizeof(float));
            out.write(right.data(), static_cast<size_t>(valid) * sizeof(float));
        }
    }

    void readFromMemoryBlock(const void* data, int sizeBytes, double targetSampleRate)
    {
        if (data == nullptr || sizeBytes < 32)
            return;

        juce::MemoryInputStream in(data, static_cast<size_t>(sizeBytes), false);
        const int ver = in.readInt();
        if (ver != 1)
            return;

        const double savedSr = in.readDouble();
        const double savedBpm = in.readDouble();
        const double savedOrigin = in.readDouble();
        const bool savedHasOrigin = in.readBool();
        const int savedValid = in.readInt();

        if (savedValid <= 0 || savedSr <= 0.0)
            return;

        const int expectedBytes = savedValid * static_cast<int>(sizeof(float)) * 2;
        if (in.getNumBytesRemaining() < expectedBytes)
            return;

        juce::AudioBuffer<float> temp(2, savedValid);
        const int byteCount = savedValid * static_cast<int>(sizeof(float));
        in.read(temp.getWritePointer(0), byteCount);
        in.read(temp.getWritePointer(1), byteCount);

        if (capacitySamples <= 0)
            prepare(targetSampleRate > 0.0 ? targetSampleRate : savedSr);

        loadFromAudioBuffer(temp, savedSr, savedBpm);
        originBeat.store(savedOrigin, std::memory_order_release);
        hasOriginBeat.store(savedHasOrigin, std::memory_order_release);
    }

private:
    static inline float hermite(float y0, float y1, float y2, float y3, float t) noexcept
    {
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    void rebuildTransients()
    {
        cachedTransientBeats.clear();
        const int valid = validSamples.load(std::memory_order_acquire);
        const int numBins = std::min(static_cast<int>(peakBins.size()), valid / kPeakBlockSize);
        if (numBins < 8)
            return;

        // Group ~12ms frames (4 bins = 512 samples) to detect syllable onsets & ends
        constexpr int group = 4;
        const float noiseFloor = 0.018f;
        float prevEnv = 0.0f;
        bool inWord = false;
        int lastMarkerBin = -100;

        for (int b = 0; b + group <= numBins; b += group)
        {
            float env = 0.0f;
            for (int k = 0; k < group; ++k)
                env = std::max(env, peakBins[static_cast<size_t>(b + k)]);

            const bool onset = (!inWord && env > noiseFloor * 1.4f && env > prevEnv * 1.8f);
            const bool syllableSpike = (inWord && env > noiseFloor * 3.0f && env > prevEnv * 2.4f && (b - lastMarkerBin) > 20);
            const bool offset = (inWord && env < noiseFloor && prevEnv >= noiseFloor && (b - lastMarkerBin) > 12);

            if (onset || syllableSpike)
            {
                inWord = true;
                lastMarkerBin = b;
                cachedTransientBeats.push_back(sampleToBeat(static_cast<double>(b * kPeakBlockSize)));
            }
            else if (offset)
            {
                inWord = false;
                lastMarkerBin = b;
                cachedTransientBeats.push_back(sampleToBeat(static_cast<double>(b * kPeakBlockSize)));
            }
            prevEnv = prevEnv * 0.55f + env * 0.45f;
        }
    }

    double sampleRate = 48000.0;
    int capacitySamples = 0;

    juce::SpinLock bufferLock;
    std::vector<float> left;
    std::vector<float> right;
    std::vector<float> peakBins;
    std::vector<float> rmsBins;

    std::atomic<int> validSamples { 0 };
    std::atomic<uint64_t> version { 0 };
    std::atomic<double> captureBpm { 120.0 };
    std::atomic<double> originBeat { 0.0 };
    std::atomic<bool> hasOriginBeat { false };
    std::atomic<bool> transientsDirty { false };
    std::vector<double> cachedTransientBeats;
};

} // namespace aydin
