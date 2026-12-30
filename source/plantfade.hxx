#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

namespace PlantFade
{
    // Maximum IDE distance of vegetation referenced by vanilla's surface rules.
    constexpr float MaxAuthoredPlantDistance = 20.0f;
    constexpr float FixedFadeWidth = 20.0f;
    constexpr float PlantAlphaRange = FixedFadeWidth / 0.4f; // Shader keeps the last 40% of object alpha.
    constexpr float MinimumMargin = 5.0f;

    struct Ranges
    {
        float generation;
        float discovery;
        float generationSquared;
    };

    inline std::optional<Ranges> CalculateRanges(float detailFade, float multiplier)
    {
        if (!std::isfinite(detailFade) || detailFade <= 0.0f ||
            !std::isfinite(multiplier) || multiplier <= 0.0f)
            return std::nullopt;

        const float original = 20.0f + 0.5f * detailFade;
        const float required = MaxAuthoredPlantDistance * multiplier +
            FixedFadeWidth + MinimumMargin;
        const float generation = std::max(original, required);
        const float squared = generation * generation;
        if (!std::isfinite(squared) || !std::isfinite(generation + 40.0f))
            return std::nullopt;
        return Ranges{generation, generation + 40.0f, squared};
    }

    template<typename T> T Read(const void* object, std::size_t offset)
    {
        T value;
        std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof(value));
        return value;
    }

    inline void ApplyRanges(void* manager, const Ranges& ranges)
    {
        // Shared admission/retention range, discovery extent, and squared range.
        // +0x18 holds the existing triangle capacity and must not be touched.
        auto* bytes = static_cast<std::byte*>(manager);
        std::memcpy(bytes + 0x14, &ranges.generation, sizeof(float));
        std::memcpy(bytes + 0x1C, &ranges.discovery, sizeof(float));
        std::memcpy(bytes + 0x20, &ranges.generationSquared, sizeof(float));
    }

    // Select from the actual game viewport, never the current render viewport.
    // The main scene's GetDrawListType returns 31 and its constructor sets the flag at 0x1A.
    template<typename PhaseType> void* FindMainScenePhase(const void* viewport, PhaseType getType)
    {
        if (!viewport)
            return nullptr;
        const auto count = Read<uint16_t>(viewport, 0x404);
        const auto phases = Read<void**>(viewport, 0x400);
        if (!phases || count > 128)
            return nullptr;
        for (uint16_t i = 0; i < count; ++i)
        {
            auto* phase = phases[i];
            if (phase && Read<uint8_t>(phase, 0x1A) && getType(phase) == 31)
                return phase;
        }
        return nullptr;
    }
}
