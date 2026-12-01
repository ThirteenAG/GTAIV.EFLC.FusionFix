module;

#include <common.hxx>
#include "plantfade.hxx"
#include <fstream>

export module plantfade;

import common;

namespace
{
    // PC CRenderSettings also stores the FOV multiplier separately.
    struct CRenderSettings
    {
        uint32_t flags;
        float lodMultiplier;
        float fovMultiplier;
    };
    static_assert(sizeof(CRenderSettings) == 12);

    void(__thiscall* CViewportManager_ComputeCompositeRenderSettings)(void*, void*, void*, CRenderSettings*) = nullptr;
    void* gVpMan = nullptr;
    void** gameViewport = nullptr;
    float* detailFade = nullptr;
    float* rendererScale = nullptr;
    SafetyHookInline plantMgrBeginUpdateHook;
    SafetyHookInline plantMgrPreUpdateOnceForNewCameraPosInternalHook;
    std::ofstream diagnostics;

    constexpr uint32_t PlantTriangleCapacity = 4096;
    constexpr uint32_t ProcObjectCapacity = 1024;
    constexpr uint32_t NativeProcObjectCapacity = 512;

    struct CEntityItem
    {
        CEntityItem* next;
        CEntityItem* previous;
        void* entity;
        void* triangle;
        void* sourceEntity;
        uint8_t usesMatrix;
        uint8_t padding[3];
    };
    static_assert(sizeof(CEntityItem) == 24);

    struct CList
    {
        uint32_t count;
        CEntityItem* head;
        CEntityItem* tail;
    };
    static_assert(sizeof(CList) == 12);

    int(__thiscall* CList_AddItem)(CList*, CEntityItem*) = nullptr;
    SafetyHookInline procObjectManInitSessionHook;
    // CProcObjectMan::ShutdownSession returns active records and clears the free list without
    // freeing its nodes. These records must survive session and camera resets.
    std::array<CEntityItem, ProcObjectCapacity - NativeProcObjectCapacity> extraProcObjects{};

    bool __fastcall InitProcObjectSession(void* manager, void*)
    {
        const bool result = procObjectManInitSessionHook.unsafe_thiscall<bool>(manager);
        if (!result)
            return result;

        auto* nativeItems = reinterpret_cast<CEntityItem*>(static_cast<uint8_t*>(manager) + 8);
        auto* freeList = reinterpret_cast<CList*>(nativeItems + NativeProcObjectCapacity);
        // InitSession pushes the inline array in order. Do not attach our slab if
        // another pool modification changed the layout or already extended the list.
        if (freeList->count != NativeProcObjectCapacity || freeList->tail != nativeItems)
            return result;
        auto* item = freeList->head;
        CEntityItem* previous = nullptr;
        for (size_t i = NativeProcObjectCapacity; i != 0; --i)
        {
            if (item != nativeItems + i - 1 || item->previous != previous)
                return result;
            previous = item;
            item = item->next;
        }
        if (item)
            return result;

        for (auto& extra : extraProcObjects)
        {
            extra = {};
            CList_AddItem(freeList, &extra);
        }
        if (diagnostics)
            diagnostics << "Procedural object records=" << freeList->count << std::endl;
        return result;
    }

    void InstallPlantCapacities()
    {
        auto triangles = find_pattern(
            "C7 41 18 00 02 00 00 C7 41 1C 00 00 A0 42 C7 41 20 00 20 FD 44",
            "C7 41 18 00 02 00 00 89 81 30 0F 00 00 88 81 74 0F 00 00 F3 0F 11 81 78 0F 00 00");
        auto init = find_pattern(
            "53 55 56 8B D9 57 8D 73 14 BF 00 02 00 00 8B FF 8D 46 F4 50 8D 8B 08 30 00 00 C7 46 FC 00 00 00 00 C7 06 00 00 00 00 C7 46 04 00 00 00 00 C6 46 08 00 E8",
            "53 55 56 57 8B F9 8D 77 14 BD 00 02 00 00 33 DB 8D 46 F4 50 8D 8F 08 30 00 00 89 5E FC 89 1E 89 5E 04 88 5E 08 E8");
        auto pending = find_pattern(
            "68 00 40 00 00 E8 ? ? ? ? 83 C4 04 89 83 24 52 00 00 5F B8 00 02 00 00 5E 66 89 83 2A 52 00 00 89 83 20 52 00 00",
            "68 00 40 00 00 E8 ? ? ? ? 89 87 24 52 00 00 B8 00 02 00 00 83 C4 04 66 89 87 2A 52 00 00 89 87 20 52 00 00");
        if (triangles.size() != 1 || init.size() != 1 || pending.size() != 1)
        {
            OutputDebugStringA("FusionFix plant capacities: unsupported executable signatures\n");
            if (diagnostics) diagnostics << "Plant capacity signatures unavailable" << std::endl;
            return;
        }
        const bool legacy = *init.get_first<uint8_t>(3) == 0x57;
        if (pending.get_first<uint8_t>() != init.get_first<uint8_t>(legacy ? 0x66 : 0x74))
        {
            OutputDebugStringA("FusionFix plant capacities: unexpected InitSession layout\n");
            if (diagnostics) diagnostics << "Plant capacity layout mismatch" << std::endl;
            return;
        }

        CList_AddItem = reinterpret_cast<decltype(CList_AddItem)>(
            injector::GetBranchDestination(init.get_first(legacy ? 0x25 : 0x32)).as_int());
        procObjectManInitSessionHook = safetyhook::create_inline(init.get_first(), InitProcObjectSession);
        if (!procObjectManInitSessionHook)
            return;

        // CPlantMgr::Initialise supplies the capacity used by ReloadConfig for the
        // triangle array and both render copies, including their linked indices.
        injector::WriteMemory<uint32_t>(triangles.get_first(3), PlantTriangleCapacity, true);
        // InitSession uses the same value for the enqueue limit and array capacity.
        // Each pending addition occupies 32 bytes; allocation must match both.
        injector::WriteMemory<uint32_t>(pending.get_first(1), ProcObjectCapacity * 32, true);
        injector::WriteMemory<uint32_t>(pending.get_first(legacy ? 17 : 21), ProcObjectCapacity, true);
        if (diagnostics)
            diagnostics << "Plant capacities installed: triangles=4096 objects=1024 pending=1024" << std::endl;
    }

    // The viewport manager stores the composite settings after the plant update.
    // Compute them from the current main scene phase before preparing plants.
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

        CRenderSettings settings{};
        CViewportManager_ComputeCompositeRenderSettings(gVpMan, viewport, phase, &settings);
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

    char __fastcall BeginUpdateWithPlantPreparation(void* manager, void*, const void* cameraPosition)
    {
        UpdateRanges(manager);
        return plantMgrBeginUpdateHook.unsafe_thiscall<char>(manager, cameraPosition);
    }

    char __fastcall PreUpdateWithPlantPreparation(void* manager, void*, const void* cameraPosition)
    {
        UpdateRanges(manager);
        return plantMgrPreUpdateOnceForNewCameraPosInternalHook.unsafe_thiscall<char>(manager, cameraPosition);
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
        gVpMan = reinterpret_cast<void*>(candidates.begin()->first);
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

                InstallPlantCapacities();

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
                CViewportManager_ComputeCompositeRenderSettings =
                    reinterpret_cast<decltype(CViewportManager_ComputeCompositeRenderSettings)>(composite.get_first());
                detailFade = *detail.get_first<float*>(10);
                rendererScale = *scale.get_first<float*>(12);
                plantMgrBeginUpdateHook = safetyhook::create_inline(begin.get_first(), BeginUpdateWithPlantPreparation);
                plantMgrPreUpdateOnceForNewCameraPosInternalHook =
                    safetyhook::create_inline(preUpdate.get_first(), PreUpdateWithPlantPreparation);
                const bool installed = plantMgrBeginUpdateHook && plantMgrPreUpdateOnceForNewCameraPosInternalHook;
                if (!installed)
                {
                    plantMgrBeginUpdateHook.reset();
                    plantMgrPreUpdateOnceForNewCameraPosInternalHook.reset();
                }
                if (diagnostics)
                    diagnostics << (installed ? "Plant range hooks installed" : "Plant range hooks failed") << std::endl;
            };
        }
    } installPlantFade;
}
