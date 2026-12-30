module;

#include <common.hxx>
#include "plantfade.hxx"
#include <d3d9.h>
#include <wrl/client.h>
#include <atomic>
#include <cmath>
#include <unordered_map>

export module plantfade;

import common;
import comvars;
import settings;
import temporal;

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

    void(__thiscall* CViewportManager__ComputeCompositeRenderSettings)(void*, void*, void*, CRenderSettings*) = nullptr;
    void* gVpMan = nullptr;
    void** gameViewport = nullptr;
    const float* detailFade = nullptr;
    const float* CRenderer__ms_globalLodDistScale = nullptr;
    std::atomic<float> visibilityExtension{0.0f};
    SafetyHookInline plantMgrBeginUpdateHook;
    SafetyHookInline plantMgrPreUpdateOnceForNewCameraPosInternalHook;

    constexpr uint32_t PlantTriangleCapacity = 4096;
    constexpr uint32_t ProcObjectCapacity = 2500;
    constexpr uint32_t NativeProcObjectCapacity = 512;
    constexpr size_t PendingProcObjectsOffset = 0x5220;

    struct CListItem
    {
        CListItem* next;
        CListItem* previous;
    };

    struct CEntityItem
    {
        CListItem links;
        void* entity;
        void* triangle;
        void* sourceEntity;
        uint8_t usesMatrix;
        uint8_t padding[3];
    };
    static_assert(offsetof(CEntityItem, links) == 0);
    static_assert(sizeof(CEntityItem) == 24);
    constexpr size_t ProcObjectFreeListOffset = 8 + NativeProcObjectCapacity * sizeof(CEntityItem);

    struct CList
    {
        uint32_t count;
        CListItem* head;
        CListItem* tail;
    };
    static_assert(sizeof(CList) == 12);

    struct PendingProcObjects
    {
        uint32_t limit;
        void* entries;
        uint16_t count;
        uint16_t capacity;
    };
    static_assert(sizeof(PendingProcObjects) == 12);

    int(__thiscall* CList__AddItem)(CList*, CListItem*) = nullptr;
    SafetyHookInline procObjectManInitSessionHook;
    // CProcObjectMan::ShutdownSession returns active records and clears the free list without
    // freeing its nodes. These records must survive session and camera resets.
    std::array<CEntityItem, ProcObjectCapacity - NativeProcObjectCapacity> extraProcObjects{};

    bool __fastcall InitProcObjectSession(void* manager, void*)
    {
        const bool result = procObjectManInitSessionHook.unsafe_thiscall<bool>(manager);
        if (!result)
            return result;

        auto* bytes = static_cast<uint8_t*>(manager);
        auto* pending = reinterpret_cast<PendingProcObjects*>(bytes + PendingProcObjectsOffset);
        if (!pending->entries || pending->count != 0 ||
            pending->limit != NativeProcObjectCapacity || pending->capacity != NativeProcObjectCapacity)
            return result;

        auto* nativeItems = reinterpret_cast<CEntityItem*>(bytes + 8);
        auto* freeList = reinterpret_cast<CList*>(bytes + ProcObjectFreeListOffset);
        // InitSession pushes the inline array in order. Do not attach our slab if
        // another pool modification changed the layout or already extended the list.
        if (freeList->count != NativeProcObjectCapacity || freeList->tail != &nativeItems[0].links)
            return result;
        auto* item = freeList->head;
        CListItem* previous = nullptr;
        for (size_t i = NativeProcObjectCapacity; i != 0; --i)
        {
            if (item != &nativeItems[i - 1].links || item->previous != previous)
                return result;
            previous = item;
            item = item->next;
        }
        if (item)
            return result;

        for (auto& extra : extraProcObjects)
        {
            extra = {};
            CList__AddItem(freeList, &extra.links);
        }
        // Publish both queue limits only after the matching live records are available.
        pending->limit = ProcObjectCapacity;
        pending->capacity = ProcObjectCapacity;
        return result;
    }

    #include "grassinstances.inl"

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
            return;
        }
        const bool legacy = *init.get_first<uint8_t>(3) == 0x57;
        if (pending.get_first<uint8_t>() != init.get_first<uint8_t>(legacy ? 0x66 : 0x74))
        {
            OutputDebugStringA("FusionFix plant capacities: unexpected InitSession layout\n");
            return;
        }

        CList__AddItem = reinterpret_cast<decltype(CList__AddItem)>(
            injector::GetBranchDestination(init.get_first(legacy ? 0x25 : 0x32)).as_int());
        procObjectManInitSessionHook = safetyhook::create_inline(init.get_first(), InitProcObjectSession);
        if (!procObjectManInitSessionHook)
            return;

        // CPlantMgr::Initialise supplies the capacity used by ReloadConfig for the
        // triangle array and both render copies, including their linked indices.
        injector::WriteMemory<uint32_t>(triangles.get_first(3), PlantTriangleCapacity, true);
        // InitSession allocates 32 bytes per pending addition. The session hook
        // raises the capacity fields after validating the native record list.
        injector::WriteMemory<uint32_t>(pending.get_first(1), ProcObjectCapacity * 32, true);
    }

    // The viewport manager stores the composite settings after the plant update.
    // Compute them from the current main scene phase before preparing plants.
    std::optional<float> MainCameraMultiplier()
    {
        auto* viewport = *gameViewport;
        auto* phase = PlantFade::FindMainScenePhase(viewport, [](void* value)
        {
            using GetDrawListType = int(__thiscall*)(void*);
            const auto vtable = *static_cast<void***>(value);
            return reinterpret_cast<GetDrawListType>(vtable[9])(value);
        });
        if (!phase)
            return std::nullopt;

        CRenderSettings settings{};
        CViewportManager__ComputeCompositeRenderSettings(gVpMan, viewport, phase, &settings);
        const float multiplier = settings.lodMultiplier * *CRenderer__ms_globalLodDistScale;
        if (!std::isfinite(multiplier) || multiplier <= 0.0f)
            return std::nullopt;
        return multiplier;
    }

    void UpdateRanges(void* manager)
    {
        const auto multiplier = MainCameraMultiplier();
        const auto ranges = PlantFade::CalculateRanges(*detailFade, multiplier.value_or(0.0f));
        if (!ranges)
        {
            visibilityExtension.store(0.0f, std::memory_order_relaxed);
            return;
        }
        PlantFade::ApplyRanges(manager, *ranges);
        visibilityExtension.store(ranges->visibilityExtension, std::memory_order_relaxed);
    }

    bool __fastcall BeginUpdateWithPlantPreparation(void* manager, void*, const void* cameraPosition)
    {
        UpdateRanges(manager);
        return plantMgrBeginUpdateHook.unsafe_thiscall<bool>(manager, cameraPosition);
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
                // gVpMan owns gameViewport at +0x10 on the supported PC layouts.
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

    std::array<SafetyHookMid, 3> plantVisibilityHooks;

    bool IsUnlinkedPlant(const SafetyHookContext& regs)
    {
        if (regs.edi || !EntityLights::pModelInfos)
            return false;
        const auto info = EntityLights::ModelInfo(regs.esi);
        if (!info)
            return false;

        // Vegetation from procedural.dat. Other surface objects share the same manager.
        static constexpr uint32_t hashes[] = {
            0x02AA451A, // cj_proc_plant_2
            0x078F4E26, // sm_weed4_
            0x07ACDE81, // sm_weed2_
            0x1BFE839C, // sm_weed3_
            0x22E5469D, // cj_proc_plant_28
            0x235CEB3A, // sm_bush2
            0x2AA7F90E, // cj_proc_plant_17
            0x2D229BA0, // sm_weed6_
            0x4DF49CBF, // cj_proc_plant_29
            0x4E611D94, // cj_proc_plant_26
            0x4F06EBEC, // sm_weed5_
            0x706B2A4C, // sm_weed1_
            0x807022C4, // sm_plant3
            0x85824AC8, // cj_proc_plant_9
            0x9BD55927, // cj_proc_plant_30
            0xA45F6D41, // sm_bush1
            0xAA24140F, // cj_proc_plant_5
            0xB0D86281, // cj_proc_plant_20
            0xB82894D3, // sm_bush4
            0xB86DB09E, // cj_proc_plant_8
            0xB89794EF, // cj_proc_plant_13
            0xBDDD3B81, // cj_proc_plant_6
            0xC6513062, // cj_proc_plant_14
            0xC6703094, // cj_proc_plant_12
            0xC99337A8, // sm_bush3
            0xCD052480, // cj_daisy_1
            0xCE869DE1, // cj_proc_plant_23
            0xCF94DEF0, // cj_proc_plant_3
            0xD61B4FF6, // cj_proc_plant_15
            0xDC45395E, // cj_proc_plant_24
            0xDC7BF734, // sm_weed7_
            0xE1325AD1, // cj_proc_weed
            0xE13F0244, // cj_proc_plant_4
            0xED6AFF57, // sm_bush5
            0xF0EBA19D, // cj_proc_plant_1
            0xF5848F92, // sm_bush6
            0xFF6EA29C, // cj_proc_plant_18
        };
        return std::binary_search(std::begin(hashes), std::end(hashes), *reinterpret_cast<const uint32_t*>(info + 0x3C));
    }

    template<bool Legacy> bool InstallPlantVisibility()
    {
        hook::pattern early(Legacy ?
            "F3 0F 10 05 ? ? ? ? 0F 28 D0 75 3F F3 0F 10 4C 24 28 0F 2F D9 77 03 0F 28 CB" :
            "F3 0F 10 15 ? ? ? ? 0F 28 EA 85 FF 75 3F F3 0F 10 44 24 10 0F 2F D8 77 03 0F 28 C3");
        hook::pattern map(Legacy ?
            "F3 0F 10 05 ? ? ? ? 75 65 85 FF 74 61 80 7F 61 01 76 5B F3 0F 10 5C 24 1C" :
            "F3 0F 10 1D ? ? ? ? F3 0F 10 64 24 1C F3 0F 10 54 24 20 84 C0 75 61 85 FF 74 5D");
        hook::pattern alpha(Legacy ?
            "F3 0F 10 05 ? ? ? ? F3 0F 58 44 24 18 F3 0F 5C 44 24 20 F3 0F 5E 44 24 1C" :
            "F3 0F 10 0D ? ? ? ? F3 0F 58 4C 24 1C F3 0F 10 1D ? ? ? ? F3 0F 5C CA F3 0F 5E 4C 24 20");
        if (early.size() != 1 || map.size() != 1 || alpha.size() != 1 ||
            *early.get_first<const float*>(4) != detailFade || *map.get_first<const float*>(4) != detailFade ||
            *alpha.get_first<const float*>(4) != detailFade)
            return false;

        // CRenderer::ProcessEarlyReject holds the effective model distance in XMM3.
        // The next instruction copies the range to XMM2 on legacy and XMM5 on CE.
        // Here and in SetupMapEntityVisibility ESI is the entity and EDI its LOD parent.
        plantVisibilityHooks[0] = safetyhook::create_mid(early.get_first(8), [](SafetyHookContext& regs)
        {
            if (IsUnlinkedPlant(regs))
            {
                regs.xmm3.f32[0] += visibilityExtension.load(std::memory_order_relaxed);
                (Legacy ? regs.xmm0 : regs.xmm2).f32[0] = PlantFade::PlantAlphaRange;
            }
        });
        // CRenderer::SetupMapEntityVisibility uses both ranges for rejection, then
        // reloads the numerator offset. Both layouts save the divisor at ESP+1C here.
        plantVisibilityHooks[1] = safetyhook::create_mid(map.get_first(8), [](SafetyHookContext& regs)
        {
            if (IsUnlinkedPlant(regs))
            {
                (Legacy ? regs.xmm0 : regs.xmm3).f32[0] = PlantFade::PlantAlphaRange;
                *reinterpret_cast<float*>(regs.esp + 0x1C) = PlantFade::PlantAlphaRange;
            }
        });
        plantVisibilityHooks[2] = safetyhook::create_mid(alpha.get_first(8), [](SafetyHookContext& regs)
        {
            // Shift only the numerator. The saved range still divides by 50.
            if (IsUnlinkedPlant(regs))
                (Legacy ? regs.xmm0 : regs.xmm1).f32[0] = PlantFade::PlantAlphaRange + visibilityExtension.load(std::memory_order_relaxed);
        });
        return plantVisibilityHooks[0] && plantVisibilityHooks[1] && plantVisibilityHooks[2];
    }

    struct InstallPlantFade
    {
        InstallPlantFade()
        {
            FusionFix::onInitEventAsync() += []
            {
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
                // CPlantMgr::ReloadConfig reads the PC Detail fade before deriving its native ranges.
                auto reloadConfig = find_pattern(
                    "55 8B EC 83 E4 F0 F3 0F 10 05 ? ? ? ? F3 0F 59 05 ? ? ? ? 83 EC 14 F3 0F 58 05 ? ? ? ? 53 56 8B F1 57 F3 0F 11 46 14",
                    "55 8B EC 83 E4 F0 F3 0F 10 05 ? ? ? ? F3 0F 59 05 ? ? ? ? F3 0F 58 05 ? ? ? ? 83 EC 14 53 56 8B F1 F3 0F 11 46 14");
                // CRenderer::ConstructRenderList applies ms_globalLodDistScale to the per-list LOD.
                auto globalLodDistScale = find_pattern(
                    "F3 0F 59 05 ? ? ? ? 83 C4 04 F3 0F 11 86 34 09 00 00 F3 0F 59 0D ? ? ? ? F3 0F 11 0D",
                    "F3 0F 59 0D ? ? ? ? F3 0F 11 8E 34 09 00 00 F3 0F 59 05 ? ? ? ? F3 0F 11 05");

                if (begin.size() != 1 || preUpdate.size() != 1 || composite.size() != 1 || reloadConfig.size() != 1 ||
                    globalLodDistScale.size() != 1 || !ResolveMainViewport())
                {
                    OutputDebugStringA("FusionFix plant fade: unsupported executable signatures\n");
                    return;
                }
                CViewportManager__ComputeCompositeRenderSettings =
                    reinterpret_cast<decltype(CViewportManager__ComputeCompositeRenderSettings)>(composite.get_first());
                detailFade = *reloadConfig.get_first<const float*>(10);
                CRenderer__ms_globalLodDistScale = *globalLodDistScale.get_first<const float*>(4);
                // BeginUpdate reserves 12 bytes on legacy and 20 on Complete Edition.
                const bool legacy = *begin.get_first<uint8_t>(2) == 0x0C;
                plantMgrBeginUpdateHook = safetyhook::create_inline(begin.get_first(), BeginUpdateWithPlantPreparation);
                plantMgrPreUpdateOnceForNewCameraPosInternalHook =
                    safetyhook::create_inline(preUpdate.get_first(), PreUpdateWithPlantPreparation);
                const bool installed = plantMgrBeginUpdateHook && plantMgrPreUpdateOnceForNewCameraPosInternalHook &&
                    (legacy ? InstallPlantVisibility<true>() : InstallPlantVisibility<false>());
                if (!installed)
                {
                    for (auto& hook : plantVisibilityHooks)
                        hook.reset();
                    plantMgrBeginUpdateHook.reset();
                    plantMgrPreUpdateOnceForNewCameraPosInternalHook.reset();
                }
            };
        }
    } installPlantFade;
}

export void InstallGrassInstances()
{
    if (!GrassInstances::Install())
        OutputDebugStringA("FusionFix grass instancing unavailable\n");
}
