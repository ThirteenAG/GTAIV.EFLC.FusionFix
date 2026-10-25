module;

#include <common.hxx>
#include "plantfade.hxx"
#include <fstream>

export module plantfade;

import common;

namespace
{
    struct CompositeSettings
    {
        uint32_t flags;
        float lodMultiplier;
        float fovMultiplier;
    };
    static_assert(sizeof(CompositeSettings) == 12);

    using CalcCompositeSettings = void(__thiscall*)(void*, void*, void*, CompositeSettings*);
    CalcCompositeSettings calculateComposite = nullptr;
    void* viewportManager = nullptr;
    void** gameViewport = nullptr;
    float* detailFade = nullptr;
    float* rendererScale = nullptr;
    SafetyHookInline beginUpdateHook;
    SafetyHookInline preUpdateHook;
    std::ofstream diagnostics;

    // CalcCompositeSettings is the game's side-effect-free settings combiner.
    // Recompute from live inputs: its cached phase result is updated AFTER plants.
    std::optional<float> MainCameraMultiplier()
    {
        auto* viewport = *gameViewport;
        auto* phase = PlantFade::FindMainScenePhase(viewport, [](void* value)
        {
            const auto vtable = *static_cast<void***>(value);
            return reinterpret_cast<int(__thiscall*)(void*)>(vtable[9])(value);
        });
        if (!phase)
            return std::nullopt;

        CompositeSettings settings{};
        calculateComposite(viewportManager, viewport, phase, &settings);
        const float multiplier = settings.lodMultiplier * *rendererScale;
        if (!std::isfinite(multiplier) || multiplier <= 0.0f)
            return std::nullopt;
        return multiplier;
    }

    void UpdateRanges(void* manager)
    {
        const auto multiplier = MainCameraMultiplier();
        if (!multiplier)
        {
            static bool reported = false;
            if (diagnostics && !reported)
            {
                diagnostics << "Main scene unavailable; retaining native ranges" << std::endl;
                reported = true;
            }
            return;
        }
        const auto ranges = PlantFade::CalculateRanges(*detailFade, *multiplier);
        if (!ranges)
            return;
        PlantFade::ApplyRanges(manager, *ranges);

        if (diagnostics)
        {
            static ULONGLONG lastWrite = 0;
            static float lastDetail = -1.0f, lastMultiplier = -1.0f;
            const auto now = GetTickCount64();
            if ((!lastWrite || now - lastWrite >= 1000) &&
                (lastDetail != *detailFade || lastMultiplier != *multiplier))
            {
                diagnostics << "W=" << *detailFade << " mainM=" << *multiplier
                    << " generation=" << ranges->generation
                    << " discovery=" << ranges->discovery
                    << " minimumNominalMargin=" << ranges->generation -
                        (20.0f * *multiplier + 0.4f * *detailFade) << std::endl;
                lastWrite = now;
                lastDetail = *detailFade;
                lastMultiplier = *multiplier;
            }
        }
    }

    char __fastcall BeginUpdate(void* manager, void*, const void* cameraPosition)
    {
        UpdateRanges(manager);
        return beginUpdateHook.unsafe_thiscall<char>(manager, cameraPosition);
    }

    char __fastcall PreUpdateForNewCamera(void* manager, void*, const void* cameraPosition)
    {
        UpdateRanges(manager);
        return preUpdateHook.unsafe_thiscall<char>(manager, cameraPosition);
    }

    bool ResolveMainViewport()
    {
        std::set<std::pair<uintptr_t, uintptr_t>> candidates;
        const auto collect = [&candidates](const char* signature, ptrdiff_t pointerOffset)
        {
            auto pattern = hook::pattern(signature);
            for (size_t i = 0; i < pattern.size(); ++i)
            {
                const auto* match = pattern.get(i).get<uint8_t>();
                const auto manager = PlantFade::Read<uint32_t>(match, 7);
                const auto viewport = PlantFade::Read<uint32_t>(match, pointerOffset);
                // gVpMan owns gameViewport at+10 in CE and1070/1080.
                if (manager + 0x10 == viewport)
                    candidates.emplace(manager, viewport);
            }
        };
        collect("FF 35 ? ? ? ? B9 ? ? ? ? E8", 2);
        collect("A1 ? ? ? ? 50 B9 ? ? ? ? E8", 1);
        if (candidates.size() != 1)
            return false;
        viewportManager = reinterpret_cast<void*>(candidates.begin()->first);
        gameViewport = reinterpret_cast<void**>(candidates.begin()->second);
        return true;
    }

    struct InstallPlantFade
    {
        InstallPlantFade()
        {
            FusionFix::onInitEventAsync() += []
            {
                CIniReader iniReader("");
                if (iniReader.ReadInteger("DEBUG", "PlantFade", 0))
                    diagnostics.open(GetThisModulePath<>() / "GTAIV.PlantFade.log", std::ios::trunc);

                auto begin = find_pattern(
                    "83 EC 14 A1 ? ? ? ? 33 C4 89 44 24 10 53 56 8B 74 24 20 57 8B F9 E8 ? ? ? ? 66 FF 87 6C 0F 00 00",
                    "83 EC 0C 56 57 8B F1 E8 ? ? ? ? 66 83 86 6C 0F 00 00 01");
                auto composite = find_pattern(
                    "83 EC 0C 56 8B F1 8D 4C 24 04 E8 ? ? ? ? 8B 4C 24 14 8B 54 24 18 F3 0F 10 81 10 04 00 00",
                    "83 EC 20 53 55 56 8B F1 57 8D 4C 24 10 E8 ? ? ? ? 8B 54 24 38 8B 82 D0 08 00 00");
                auto preUpdate = find_pattern(
                    "56 57 8B F9 6A 00 B9 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 66 FF 87 6C 0F 00 00",
                    "56 57 8B F1 6A 00 B9 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 66 83 86 6C 0F 00 00 01");
                auto detail = hook::pattern("F3 0F 10 44 24 04 F3 0F 11 05 ? ? ? ? B9 ? ? ? ? E9");
                auto scale = find_pattern(
                    "F3 0F 11 86 34 09 00 00 F3 0F 59 0D ? ? ? ? F3 0F 11 0D",
                    "F3 0F 11 8E 34 09 00 00 F3 0F 59 05 ? ? ? ? F3 0F 11 05");

                if (begin.size() != 1 || preUpdate.size() != 1 || composite.size() != 1 || detail.size() != 1 ||
                    scale.size() != 1 || !ResolveMainViewport())
                {
                    OutputDebugStringA("FusionFix plant fade: unsupported executable signatures\n");
                    if (diagnostics) diagnostics << "Signature resolution failed" << std::endl;
                    return;
                }
                calculateComposite = reinterpret_cast<CalcCompositeSettings>(composite.get_first());
                detailFade = *detail.get_first<float*>(10);
                rendererScale = *scale.get_first<float*>(12);
                beginUpdateHook = safetyhook::create_inline(begin.get_first(), BeginUpdate);
                preUpdateHook = safetyhook::create_inline(preUpdate.get_first(), PreUpdateForNewCamera);
                const bool installed = beginUpdateHook && preUpdateHook;
                if (!installed)
                {
                    beginUpdateHook.reset();
                    preUpdateHook.reset();
                }
                if (diagnostics)
                    diagnostics << (installed ? "Plant range hooks installed" : "Plant range hooks failed") << std::endl;
            };
        }
    } installPlantFade;
}
