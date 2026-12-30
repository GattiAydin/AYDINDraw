#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aydin
{

enum class EffectType : int
{
    Throw = 0,
    Reverse,
    Stutter,
    Tape,
    Demon,
    Doubler,
    Phone,
    Count
};

inline constexpr int kNumEffects = static_cast<int>(EffectType::Count);

struct EffectDescriptor
{
    EffectType type;
    const char* id;
    const char* displayName;
    const char* shortTag;
    juce::uint32 accentHex;
    const char* param1Name;
    const char* param2Name;
    const char* param3Name;
};

inline const std::array<EffectDescriptor, kNumEffects>& getEffectDescriptors()
{
    static const std::array<EffectDescriptor, kNumEffects> descriptors {{
        { EffectType::Throw,   "throw",   "THROW",   "ECHO",  0xFF38BDF8, "Feedback",  "Tone",    "Width"   },
        { EffectType::Reverse, "reverse", "REVERSE", "SWELL", 0xFF60A5FA, "Wash",      "Air",     "Swell"   },
        { EffectType::Stutter, "stutter", "STUTTER", "CHOP",  0xFFFBBF24, "Gate",      "Filter",  "Pitch"   },
        { EffectType::Tape,    "tape",    "TAPE",    "STOP",  0xFFF472B6, "Curve",     "Warmth",  "Flutter" },
        { EffectType::Demon,   "demon",   "DEMON",   "LAYER", 0xFFF87171, "Pitch",     "Formant", "Drive"   },
        { EffectType::Doubler, "doubler", "DOUBLER", "WIDE",  0xFFA78BFA, "Width",     "Detune",  "Tone"    },
        { EffectType::Phone,   "phone",   "PHONE",   "LO-FI", 0xFF34D399, "Focus",     "Drive",   "Box"     }
    }};
    return descriptors;
}

inline const EffectDescriptor& getDescriptor(EffectType t)
{
    const int idx = juce::jlimit(0, kNumEffects - 1, static_cast<int>(t));
    return getEffectDescriptors()[static_cast<size_t>(idx)];
}

inline juce::Colour getEffectColour(EffectType t)
{
    return juce::Colour(getDescriptor(t).accentHex);
}

enum class ShapePreset : int
{
    Flat = 0,
    SwellIn,
    FadeOut,
    Bell,
    Punch
};

struct ShapeCurve
{
    float fadeIn    = 0.14f;  // 0.01 .. 0.48 normalized duration
    float fadeOut   = 0.24f;  // 0.01 .. 0.48 normalized duration
    float intensity = 1.0f;   // 0.10 .. 1.00 peak level
    float curve     = 0.0f;   // -1.0 (convex punch) .. +1.0 (concave swell)
    float tailMs    = 200.0f; // 0.0 .. 600.0 ms release tail past region end

    static ShapeCurve defaultFor(EffectType type)
    {
        switch (type)
        {
            case EffectType::Throw:   return { 0.12f, 0.18f, 1.0f,  0.00f,   0.0f };
            case EffectType::Reverse: return { 0.48f, 0.10f, 1.0f,  0.45f, 180.0f };
            case EffectType::Stutter: return { 0.05f, 0.14f, 1.0f,  0.00f,  95.0f };
            case EffectType::Tape:    return { 0.05f, 0.16f, 1.0f, -0.10f, 110.0f };
            case EffectType::Demon:   return { 0.16f, 0.28f, 1.0f,  0.15f, 260.0f };
            case EffectType::Doubler: return { 0.18f, 0.28f, 1.0f,  0.10f, 240.0f };
            case EffectType::Phone:   return { 0.14f, 0.24f, 1.0f,  0.05f, 180.0f };
            case EffectType::Count:
            default:                  return {};
        }
    }

    static ShapeCurve fromPreset(ShapePreset p, float preserveTailMs = -1.0f)
    {
        ShapeCurve out;
        switch (p)
        {
            case ShapePreset::Flat:    out = { 0.08f, 0.10f, 1.0f,  0.00f, 140.0f }; break;
            case ShapePreset::SwellIn: out = { 0.46f, 0.12f, 1.0f,  0.50f, 200.0f }; break;
            case ShapePreset::FadeOut: out = { 0.10f, 0.46f, 1.0f,  0.30f, 280.0f }; break;
            case ShapePreset::Bell:    out = { 0.36f, 0.36f, 1.0f,  0.15f, 240.0f }; break;
            case ShapePreset::Punch:   out = { 0.04f, 0.30f, 1.0f, -0.45f, 150.0f }; break;
        }
        if (preserveTailMs >= 0.0f)
            out.tailMs = preserveTailMs;
        return out;
    }

    static inline float smoothStep(float u) noexcept
    {
        const float c = juce::jlimit(0.0f, 1.0f, u);
        return 0.5f - 0.5f * std::cos(c * juce::MathConstants<float>::pi);
    }

    float evaluate(float normPos) const noexcept
    {
        const float t = juce::jlimit(0.0f, 1.0f, normPos);
        const float inLen = juce::jlimit(0.01f, 0.48f, fadeIn);
        const float outLen = juce::jlimit(0.01f, 0.48f, fadeOut);
        const float expPow = std::pow(2.0f, juce::jlimit(-1.2f, 1.2f, curve * 1.15f));

        float env = 1.0f;
        if (t < inLen)
        {
            const float s = smoothStep(t / inLen);
            env = std::pow(s, expPow);
        }
        else if (t > (1.0f - outLen))
        {
            const float s = smoothStep((1.0f - t) / outLen);
            env = std::pow(s, expPow);
        }

        // Smooth edge feathering so extreme boundaries never click
        if (t < 0.008f)
            env *= smoothStep(t / 0.008f);
        else if (t > 0.992f && tailMs <= 1.0f)
            env *= smoothStep((1.0f - t) / 0.008f);

        return juce::jlimit(0.0f, 1.0f, env * intensity);
    }

    /** Evaluates envelope across [startBeat, endBeat] AND smooth release across [endBeat, endBeat + tailBeats]. */
    float evaluateAtBeat(double beat, double startBeat, double endBeat, double bpm) const noexcept
    {
        const double dur = std::max(0.01, endBeat - startBeat);
        if (beat < startBeat)
            return 0.0f;

        if (beat <= endBeat)
        {
            const float norm = static_cast<float>((beat - startBeat) / dur);
            if (tailMs > 1.0f && norm > 0.992f)
            {
                // Seamless handoff from main curve into tail wing
                return evaluate(0.992f);
            }
            return evaluate(norm);
        }

        if (tailMs <= 1.0f)
            return 0.0f;

        const double tailBeats = (static_cast<double>(tailMs) * 0.001) * (std::max(40.0, bpm) / 60.0);
        if (beat >= endBeat + tailBeats)
            return 0.0f;

        const float tailNorm = static_cast<float>((beat - endBeat) / std::max(0.001, tailBeats));
        const float exitStart = evaluate(0.992f);
        const float decay = std::pow(smoothStep(1.0f - tailNorm), 1.35f);
        return juce::jlimit(0.0f, 1.0f, exitStart * decay);
    }
};

struct StrokeRegion
{
    uint64_t id = 0;
    EffectType effect = EffectType::Throw;
    double startBeat = 0.0;
    double endBeat = 1.0;
    ShapeCurve shape;

    // Optional per-stroke overrides (-1 = inherit global effect setting)
    int customModeOrRate = -1;
    float customMix = -1.0f;
    int customStutterMask = -1;

    double durationBeats() const noexcept { return std::max(0.01, endBeat - startBeat); }

    double getTailBeats(double bpm) const noexcept
    {
        if (shape.tailMs <= 1.0f)
            return 0.0;
        return (static_cast<double>(shape.tailMs) * 0.001) * (std::max(40.0, bpm) / 60.0);
    }

    bool containsBeat(double beat) const noexcept
    {
        return beat >= startBeat && beat < endBeat;
    }

    bool containsBeatWithTail(double beat, double bpm) const noexcept
    {
        return beat >= startBeat && beat < (endBeat + getTailBeats(bpm));
    }
};

enum class ToolMode : int
{
    Draw = 0,
    Erase
};

struct EffectSettingsSnapshot
{
    bool enabled = true;
    float mix = 1.0f;
    float param1 = 0.5f;
    float param2 = 0.5f;
    float param3 = 0.5f;
    int modeOrRate = 1;
    uint16_t stutterMask = 0xFFFF;
};

inline const juce::StringArray& getThrowRateLabels()
{
    static const juce::StringArray labels { "1/2", "1/4", "1/8D", "1/8", "1/16" };
    return labels;
}

inline double getThrowRateBeats(int index)
{
    static constexpr std::array<double, 5> beats { 2.0, 1.0, 0.75, 0.5, 0.25 };
    return beats[static_cast<size_t>(juce::jlimit(0, 4, index))];
}

inline const juce::StringArray& getStutterRateLabels()
{
    static const juce::StringArray labels { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return labels;
}

inline double getStutterRateBeats(int index)
{
    static constexpr std::array<double, 6> beats { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return beats[static_cast<size_t>(juce::jlimit(0, 5, index))];
}

inline const juce::StringArray& getTapeModeLabels()
{
    static const juce::StringArray labels { "Stop", "Start", "Half Time", "Vinyl Drop" };
    return labels;
}

inline const juce::StringArray& getReverseModeLabels()
{
    static const juce::StringArray labels { "Swell", "Back", "Hall", "Short" };
    return labels;
}

inline const juce::StringArray& getDemonModeLabels()
{
    static const juce::StringArray labels { "Layer", "Wide", "Throat", "Solo" };
    return labels;
}

inline const juce::StringArray& getDoublerModeLabels()
{
    static const juce::StringArray labels { "Wide", "Chorus", "Tight", "Angel", "Pan" };
    return labels;
}

inline const juce::StringArray& getPhoneModeLabels()
{
    static const juce::StringArray labels { "Phone", "Radio", "Megaphone", "Lo-Fi" };
    return labels;
}

inline juce::StringArray getModeLabelsFor(EffectType t)
{
    switch (t)
    {
        case EffectType::Throw:   return getThrowRateLabels();
        case EffectType::Reverse: return getReverseModeLabels();
        case EffectType::Stutter: return getStutterRateLabels();
        case EffectType::Tape:    return getTapeModeLabels();
        case EffectType::Demon:   return getDemonModeLabels();
        case EffectType::Doubler: return getDoublerModeLabels();
        case EffectType::Phone:   return getPhoneModeLabels();
        case EffectType::Count:
        default:                  return {};
    }
}

} // namespace aydin
