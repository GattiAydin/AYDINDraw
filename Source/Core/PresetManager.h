#pragma once

#include "EffectTypes.h"

namespace aydin
{

struct EffectPreset
{
    juce::String name;
    EffectType effect = EffectType::Throw;
    float mix = 1.0f;
    float param1 = 0.5f;
    float param2 = 0.5f;
    float param3 = 0.5f;
    int modeOrRate = 1;
    uint16_t stutterMask = 0xFFFF;
    bool isUserPreset = false;
};

class PresetLibrary
{
public:
    PresetLibrary()
    {
        initFactoryPresets();
        loadUserPresets();
    }

    const std::vector<EffectPreset>& getPresetsFor(EffectType t) const
    {
        return buckets[static_cast<size_t>(juce::jlimit(0, kNumEffects - 1, static_cast<int>(t)))];
    }

    void addUserPreset(const EffectPreset& preset)
    {
        auto p = preset;
        p.isUserPreset = true;
        auto& list = buckets[static_cast<size_t>(p.effect)];
        for (auto& existing : list)
        {
            if (existing.isUserPreset && existing.name.equalsIgnoreCase(p.name))
            {
                existing = p;
                saveUserPresets();
                return;
            }
        }
        list.push_back(p);
        saveUserPresets();
    }

    void removeUserPreset(EffectType t, const juce::String& name)
    {
        auto& list = buckets[static_cast<size_t>(t)];
        list.erase(std::remove_if(list.begin(), list.end(), [&](const EffectPreset& p)
        {
            return p.isUserPreset && p.name == name;
        }), list.end());
        saveUserPresets();
    }

private:
    std::array<std::vector<EffectPreset>, kNumEffects> buckets;

    juce::File getUserPresetFile() const
    {
        auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                       .getChildFile("AYDIN Audio")
                       .getChildFile("AYDIN Draw");
        dir.createDirectory();
        return dir.getChildFile("user_presets.json");
    }

    void initFactoryPresets()
    {
        // THROW: Feedback, Tone, Width, Rate (0=1/2, 1=1/4, 2=1/8D, 3=1/8, 4=1/16)
        buckets[0] = {
            { "Starting Point",  EffectType::Throw, 0.90f, 0.48f, 0.55f, 0.65f, 1, 0xFFFF, false },
            { "Quick Flutter",   EffectType::Throw, 0.85f, 0.42f, 0.68f, 0.75f, 4, 0xFFFF, false },
            { "Half Bar Crushed",EffectType::Throw, 0.95f, 0.56f, 0.36f, 0.50f, 0, 0xFFFF, false },
            { "One Bar Swirl",   EffectType::Throw, 0.90f, 0.64f, 0.48f, 0.95f, 2, 0xFFFF, false },
            { "Clean Quarter",   EffectType::Throw, 0.82f, 0.38f, 0.62f, 0.35f, 1, 0xFFFF, false },
            { "Wide Ping-Pong",  EffectType::Throw, 0.92f, 0.52f, 0.58f, 1.00f, 3, 0xFFFF, false },
            { "Dark Dub Tail",   EffectType::Throw, 0.95f, 0.68f, 0.25f, 0.70f, 2, 0xFFFF, false },
            { "Tight Slap",      EffectType::Throw, 0.78f, 0.20f, 0.52f, 0.45f, 4, 0xFFFF, false }
        };

        // REVERSE: Wash, Air, Swell, Mode (0=Swell, 1=Backwards, 2=Cathedral, 3=Short)
        buckets[1] = {
            { "Smooth Swell",    EffectType::Reverse, 0.85f, 0.72f, 0.62f, 0.65f, 0, 0xFFFF, false },
            { "Short Lead-In",   EffectType::Reverse, 0.80f, 0.55f, 0.72f, 0.50f, 3, 0xFFFF, false },
            { "Cathedral Pull",  EffectType::Reverse, 0.95f, 0.90f, 0.50f, 0.85f, 2, 0xFFFF, false },
            { "Ghost Backwards", EffectType::Reverse, 0.90f, 0.20f, 0.58f, 0.40f, 1, 0xFFFF, false },
            { "Airy Pre-Verb",   EffectType::Reverse, 0.75f, 0.82f, 0.85f, 0.75f, 0, 0xFFFF, false },
            { "Dark Rise",       EffectType::Reverse, 0.88f, 0.75f, 0.30f, 0.80f, 2, 0xFFFF, false }
        };

        // STUTTER: Gate, Filter, Pitch, Rate (0=1/4, 1=1/8, 2=1/8T, 3=1/16, 4=1/16T, 5=1/32)
        buckets[2] = {
            { "1/8 Classic",     EffectType::Stutter, 1.00f, 0.72f, 0.85f, 0.00f, 1, 0xFFFF, false },
            { "1/16 Trap Chop",  EffectType::Stutter, 1.00f, 0.55f, 0.90f, 0.00f, 3, 0xFFFF, false },
            { "1/32 Roll Build", EffectType::Stutter, 1.00f, 0.80f, 0.75f, 0.45f, 5, 0xFFFF, false },
            { "Syncopated Gate", EffectType::Stutter, 1.00f, 0.62f, 0.80f, 0.00f, 3, 0b1011011010110101, false },
            { "Triplet Bounce",  EffectType::Stutter, 1.00f, 0.68f, 0.78f, 0.15f, 2, 0b1101110111011101, false },
            { "Filtered Drop",   EffectType::Stutter, 0.95f, 0.50f, 0.38f, 0.00f, 1, 0b1111001111110101, false }
        };

        // TAPE: Curve, Warmth, Flutter, Mode (0=Stop, 1=Start, 2=Half Time, 3=Vinyl Drop)
        buckets[3] = {
            { "Tape Stop",       EffectType::Tape, 1.00f, 0.55f, 0.45f, 0.15f, 0, 0xFFFF, false },
            { "Quick Brake",     EffectType::Tape, 1.00f, 0.80f, 0.35f, 0.10f, 0, 0xFFFF, false },
            { "Tape Start",      EffectType::Tape, 1.00f, 0.50f, 0.50f, 0.20f, 1, 0xFFFF, false },
            { "Half Time",       EffectType::Tape, 0.90f, 0.45f, 0.38f, 0.25f, 2, 0xFFFF, false },
            { "Heavy Vinyl",     EffectType::Tape, 1.00f, 0.68f, 0.28f, 0.65f, 3, 0xFFFF, false },
            { "Subtle Slow",     EffectType::Tape, 0.75f, 0.35f, 0.55f, 0.18f, 2, 0xFFFF, false }
        };

        // DEMON: Pitch (0%=0st .. 100%=-12st), Formant, Drive, Mode (0=Layer, 1=Wide, 2=Throat, 3=Solo)
        buckets[4] = {
            { "Clean Layer",     EffectType::Demon, 0.72f, 1.00f, 0.44f, 0.18f, 0, 0xFFFF, false },
            { "Fifth Shadow",    EffectType::Demon, 0.68f, 0.58f, 0.38f, 0.16f, 1, 0xFFFF, false },
            { "Throat Double",   EffectType::Demon, 0.74f, 0.42f, 0.58f, 0.24f, 2, 0xFFFF, false },
            { "Wide Choir",      EffectType::Demon, 0.80f, 1.00f, 0.38f, 0.18f, 1, 0xFFFF, false },
            { "Dark Octave",     EffectType::Demon, 0.86f, 1.00f, 0.64f, 0.34f, 0, 0xFFFF, false },
            { "Solo Monster",    EffectType::Demon, 1.00f, 0.92f, 0.78f, 0.50f, 3, 0xFFFF, false }
        };

        // DOUBLER: Width, Detune, Tone, Mode (0=Wide, 1=Chorus, 2=Tight, 3=+12 Angel, 4=Auto-Pan)
        buckets[5] = {
            { "Wide",            EffectType::Doubler, 0.85f, 0.78f, 0.48f, 0.62f, 0, 0xFFFF, false },
            { "Light",           EffectType::Doubler, 0.55f, 0.52f, 0.30f, 0.58f, 2, 0xFFFF, false },
            { "Heavy Stack",     EffectType::Doubler, 0.95f, 0.92f, 0.70f, 0.55f, 1, 0xFFFF, false },
            { "Warm Chorus",     EffectType::Doubler, 0.78f, 0.68f, 0.58f, 0.35f, 1, 0xFFFF, false },
            { "Angel +12",       EffectType::Doubler, 0.65f, 0.76f, 0.45f, 0.82f, 3, 0xFFFF, false },
            { "Auto-Pan Sweep",  EffectType::Doubler, 0.90f, 0.85f, 0.52f, 0.60f, 4, 0xFFFF, false }
        };

        // PHONE: Focus, Drive, Box, Mode (0=Phone, 1=Radio, 2=Megaphone, 3=Lo-Fi)
        buckets[6] = {
            { "Telephone",       EffectType::Phone, 1.00f, 0.52f, 0.42f, 0.55f, 0, 0xFFFF, false },
            { "Walkie Talkie",   EffectType::Phone, 1.00f, 0.72f, 0.65f, 0.78f, 2, 0xFFFF, false },
            { "Old Radio",       EffectType::Phone, 0.92f, 0.35f, 0.30f, 0.45f, 1, 0xFFFF, false },
            { "Megaphone",       EffectType::Phone, 1.00f, 0.62f, 0.82f, 0.85f, 2, 0xFFFF, false },
            { "Soft Lo-Fi",      EffectType::Phone, 0.80f, 0.28f, 0.22f, 0.30f, 3, 0xFFFF, false },
            { "Crispy Adlib",    EffectType::Phone, 0.95f, 0.48f, 0.55f, 0.65f, 0, 0xFFFF, false }
        };
    }

    void loadUserPresets()
    {
        const auto file = getUserPresetFile();
        if (!file.existsAsFile())
            return;

        const auto json = juce::JSON::parse(file);
        if (!json.isArray())
            return;

        for (const auto& item : *json.getArray())
        {
            if (!item.isObject())
                continue;
            const int eff = juce::jlimit(0, kNumEffects - 1, static_cast<int>(item["effect"]));
            EffectPreset p;
            p.name = item["name"].toString();
            p.effect = static_cast<EffectType>(eff);
            p.mix = static_cast<float>(item["mix"]);
            p.param1 = static_cast<float>(item["param1"]);
            p.param2 = static_cast<float>(item["param2"]);
            p.param3 = static_cast<float>(item["param3"]);
            p.modeOrRate = static_cast<int>(item["modeOrRate"]);
            p.stutterMask = static_cast<uint16_t>(static_cast<int>(item["stutterMask"]));
            p.isUserPreset = true;
            if (p.name.isNotEmpty())
                buckets[static_cast<size_t>(eff)].push_back(p);
        }
    }

    void saveUserPresets() const
    {
        juce::Array<juce::var> arr;
        for (const auto& list : buckets)
        {
            for (const auto& p : list)
            {
                if (!p.isUserPreset)
                    continue;
                auto* obj = new juce::DynamicObject();
                obj->setProperty("name", p.name);
                obj->setProperty("effect", static_cast<int>(p.effect));
                obj->setProperty("mix", p.mix);
                obj->setProperty("param1", p.param1);
                obj->setProperty("param2", p.param2);
                obj->setProperty("param3", p.param3);
                obj->setProperty("modeOrRate", p.modeOrRate);
                obj->setProperty("stutterMask", static_cast<int>(p.stutterMask));
                arr.add(juce::var(obj));
            }
        }
        getUserPresetFile().replaceWithText(juce::JSON::toString(juce::var(arr)));
    }
};

} // namespace aydin
