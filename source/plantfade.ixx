module;

#include <common.hxx>
#include "plantfade.hxx"
#include <d3d9.h>
#include <wrl/client.h>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>

export module plantfade;

import common;
import comvars;
import natives;
import settings;
import temporal;
import cutscenecam;
import nightshadows;
import memory;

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
    // Plant preparation sets this before BuildRenderLists submits the scan jobs.
    // FinishBuildRenderList waits for them before the next update.
    float visibilityExtension = 0.0f;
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

    enum class PlantKind : uint8_t { None, Mixed, Vegetation, Brush, Grass, Tree };

    // Model indices are signed 16-bit values. A clump can occur in several
    // surface rules, including both grass and non-grass groups.
    // List preparation can update Vegetation <-> Tree while the render thread
    // reads the previous list. Only the classification byte is shared.
    std::array<std::atomic<PlantKind>, 0x8000> plantKinds{};
    std::vector<uint16_t> swayCandidates;
    SafetyHookMid procModelLookupHook;

    // Only whole plants participate in extended visibility and reclamation.
    bool IsSurfacePlant(unsigned model)
    {
        return plantKinds[model] > PlantKind::Mixed;
    }

    PlantKind ClassifyPlant(std::string_view tag, std::string_view name)
    {
        auto vegetation = [](std::string_view text)
        {
            return text.contains("GRASS") || text.contains("PLANT") || text.contains("WEED") ||
                   text.contains("BUSH") || text.contains("FLOWER");
        };
        if (!vegetation(tag))
            return PlantKind::None;

        // Mixed groups such as EXT_WEEDS_ROCKS also place rigid litter.
        if ((tag.contains("ROCK") || tag.contains("RUBBLE") || tag.contains("STONE") || tag.contains("DEBRIS")) &&
            !vegetation(name))
            return PlantKind::Mixed;

        if (tag.starts_with("EXT_GRASS_"))
            return PlantKind::Grass;
        if (tag.contains("WOODLAND") || tag.contains("BUSHES"))
            return PlantKind::Brush;
        return PlantKind::Vegetation;
    }

    void ClassifyProcModel(SafetyHookContext& regs)
    {
        // ESI is CProceduralInfo. Reset on its first rule. Camera relocations
        // restart CProcObjectMan without reloading the model definitions.
        if (!*reinterpret_cast<const uint32_t*>(regs.esi + 4))
        {
            swayCandidates.clear();
            for (auto& kind : plantKinds)
                kind.store(PlantKind::None, std::memory_order_relaxed);
        }

        // CProceduralInfo::InitSession has just called CModelInfo::GetModelInfo.
        // EAX is the result. Both cdecl arguments are still on the stack.
        // GetIsTypeObject selects the CObject allocation path.
        if (!regs.eax || (*reinterpret_cast<const uint32_t*>(regs.eax + 0x40) & 4))
            return;
        const auto* token = *reinterpret_cast<const char* const*>(regs.esp);
        const auto model = **reinterpret_cast<const uint32_t* const*>(regs.esp + 4);
        if (model >= plantKinds.size())
            return;

        // The parser keeps the current tag immediately after the model buffer,
        // including on consecutive rows that skip ProcessProcTag.
        auto upper = [](const char* text)
        {
            std::string value(text, strnlen(text, 128));
            for (char& c : value)
                if (c >= 'a' && c <= 'z')
                    c -= 'a' - 'A';
            return value;
        };
        auto& kind = plantKinds[model];
        const auto next = ClassifyPlant(upper(token + 128), upper(token));
        if (next > kind.load(std::memory_order_relaxed))
        {
            if (next == PlantKind::Vegetation)
                swayCandidates.push_back(static_cast<uint16_t>(model));
            kind.store(next, std::memory_order_relaxed);
        }
    }

    struct ProcObjectEntry
    {
        uintptr_t entity;
        bool extendRange;
    };

    // ProcessAddAndRemoveLists updates this before the parallel sector scans.
    // No deletions between rebuilds, and at most one entry per live record.
    constexpr unsigned ProcObjectSlotBits = 13;
    constexpr size_t ProcObjectSlots = 1u << ProcObjectSlotBits;
    static_assert(ProcObjectCapacity < ProcObjectSlots);
    std::array<ProcObjectEntry, ProcObjectSlots> procObjects{};
    SafetyHookMid procObjectListsHook;
    bool hadEffectObjects = false;

    ProcObjectEntry& ProcObjectSlot(uintptr_t entity)
    {
        size_t i = (static_cast<uint32_t>(entity) * 2654435761u) >> (32 - ProcObjectSlotBits);
        while (procObjects[i].entity && procObjects[i].entity != entity)
            i = (i + 1) % ProcObjectSlots;
        return procObjects[i];
    }

    // Temporal history and reclamation both need a static procedural building
    // without a linked LOD. The caller also checks ownership by a surface rule.
    bool IsStaticProcBuilding(const void* entity)
    {
        return (PlantFade::Read<uint32_t>(entity, 0x24) & 0x200000) &&
            (PlantFade::Read<uint32_t>(entity, 0x28) & 0x3C0) == 0x40 &&
            !PlantFade::Read<uintptr_t>(entity, 0x4C) && !PlantFade::Read<uint8_t>(entity, 0x61);
    }

    void IndexProcObjects(const CEntityItem* items, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
        {
            const auto& item = items[i];
            // Exactly one owner: a surface triangle or a type-12 effect's source entity.
            if (!item.entity || (item.triangle != nullptr) == (item.sourceEntity != nullptr))
                continue;

            const auto entity = reinterpret_cast<uintptr_t>(item.entity);
            const auto model = PlantFade::Read<uint16_t>(item.entity, 0x2E);
            if (model < plantKinds.size() && EntityLights::pModelInfos[model])
                ProcObjectSlot(entity) = {entity, item.triangle && IsSurfacePlant(model)};
        }
    }

    float effectMultiplier = 0.0f;
    #include "plantqueue.inl"

    void RefreshProcObjects(SafetyHookContext& regs)
    {
        // ESI is CProcObjectMan immediately before the two queue counts are cleared.
        const auto* manager = reinterpret_cast<const uint8_t*>(regs.esi);
        // Update adds and removes 2D effects directly before draining the triangle
        // queues. Refresh while the effect list is populated and once when it empties.
        constexpr size_t effectListOffset = ProcObjectFreeListOffset + sizeof(CList);
        const bool hasEffects = PlantFade::Read<uint32_t>(manager, effectListOffset) != 0;
        if (!PlantQueue::reclaimed && !hasEffects && !hadEffectObjects && !PlantFade::Read<uint16_t>(manager, 0x5228) &&
            !PlantFade::Read<uint16_t>(manager, 0x5230))
            return;
        PlantQueue::reclaimed = false;
        hadEffectObjects = hasEffects;

        procObjects.fill({});
        if (!EntityLights::pModelInfos)
            return;
        IndexProcObjects(reinterpret_cast<const CEntityItem*>(manager + 8), NativeProcObjectCapacity);
        IndexProcObjects(extraProcObjects.data(), extraProcObjects.size());
    }

    bool __fastcall InitProcObjectSession(void* manager, void*)
    {
        PlantQueue::Reset();
        hadEffectObjects = false;
        procObjects.fill({});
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

        auto procModel = find_pattern(
            "8D 04 86 50 8D 84 24 48 02 00 00 50 E8 ? ? ? ? 8B E8 83 C4 08 85 ED 0F 84 ? ? ? ? 8B 56 04",
            "8D 54 8E 0C 52 8D 84 24 44 02 00 00 50 E8 ? ? ? ? 8B E8 83 C4 08 3B EF 0F 84 ? ? ? ? 8B 46 04");
        if (procModel.size() == 1)
        {
            auto* site = procModel.get_first<uint8_t>(legacy ? 18 : 17);
            // ProcessProcTag and GetModelInfo must address adjacent 128-byte buffers.
            if (site[-5] == 0xE8 && PlantFade::Read<uint32_t>(site - (legacy ? 94 : 99), 0) ==
                PlantFade::Read<uint32_t>(site - 10, 0) + 128)
                procModelLookupHook = safetyhook::create_mid(site, ClassifyProcModel);
        }
        if (!procModelLookupHook)
            OutputDebugStringA("FusionFix procedural plant classification unavailable\n");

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

    // CProcObjectMan::Update scans sources once, then retires children whose source
    // was not marked in that scan. Both hooks run inside the same update.
    SafetyHookMid effectQueryHook, effectSourceHook;
    uintptr_t (__thiscall* CBaseModelInfo__Get2dEffect)(uintptr_t, int) = nullptr;
    uintptr_t (__cdecl* CModelInfo__GetModelInfoFromHashKey)(uint32_t, int*) = nullptr;
    uintptr_t nextEffectSource = 0;

    float EffectRange(float distance)
    {
        return std::max(30.0f, distance * effectMultiplier + PlantFade::FixedFadeWidth + PlantFade::MinimumMargin);
    }

    void ExpandEffectQuery(SafetyHookContext& regs)
    {
        effectMultiplier = EntityLights::pModelInfos ? std::min(MainCameraMultiplier().value_or(0.0f), 2.0f) : 0.0f;
        // The phIterator argument is already pushed. Vanilla type-12 children
        // have at most 20 units of authored reach, including construction debris.
        auto* query = *reinterpret_cast<float**>(regs.esp);
        std::copy_n(query, 3, PlantQueue::eye);
        if (!effectMultiplier)
            return;
        query[4] = query[5] = query[6] = EffectRange(20.0f);
    }

    template<bool Legacy> void FilterEffectSource(SafetyHookContext& regs)
    {
        if (!effectMultiplier)
            return;

        // EDI is the source. ESI is the first type-12 effect found by Update.
        const auto model = EntityLights::ModelInfo(regs.edi);
        if (!model)
            return;
        const auto matrix = *reinterpret_cast<const uintptr_t*>(regs.edi + 0x20);
        const auto* position = reinterpret_cast<const float*>(matrix ? matrix + 0x30 : regs.edi + 0x10);
        const auto* center = reinterpret_cast<const float*>(regs.esp + (Legacy ? 0x218 : 0x21C));
        const float distance = std::max({std::abs(position[0] - center[0]), std::abs(position[1] - center[1]),
            std::abs(position[2] - center[2])});
        if (distance <= 30.0f)
            return;

        // Include the source bounds even when its pivot is outside the search box.
        const auto* bounds = reinterpret_cast<const float*>(model + 0x10);
        const float radius = bounds[3] + std::sqrt(bounds[0] * bounds[0] + bounds[1] * bounds[1] + bounds[2] * bounds[2]);
        if (distance <= radius + 30.0f)
            return;

        // A single source can generate several models. Retain it if any child is in range.
        const auto count = Legacy ? regs.ebx : regs.ebp;
        for (auto i = regs.esi; i < count; ++i)
        {
            const auto effect = CBaseModelInfo__Get2dEffect(model, i);
            if (!effect)
                continue;
            const auto vtable = *reinterpret_cast<const uintptr_t* const*>(effect);
            if (i != regs.esi && reinterpret_cast<uint8_t(__thiscall*)(uintptr_t)>(vtable[1])(effect) != 12)
                continue;
            const auto data = reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t)>(vtable[13])(effect);
            if (!data)
                continue;
            const auto child = CModelInfo__GetModelInfoFromHashKey(*reinterpret_cast<const uint32_t*>(data + 0x18), nullptr);
            if (child && distance <= radius + EffectRange(*reinterpret_cast<const float*>(child + 0x2C)))
                return;
        }
        regs.eip = nextEffectSource;
    }

    template<bool Legacy> bool InstallEffectSearch()
    {
        hook::pattern query(Legacy ?
            "F3 0F 11 84 24 28 02 00 00 89 BC 24 68 02 00 00 89 B4 24 78 02 00 00 E8" :
            "C7 84 24 30 02 00 00 00 00 F0 41 89 AC 24 70 02 00 00 C7 84 24 80 02 00 00 07 00 00 00 E8");
        hook::pattern effects(Legacy ?
            "56 8B CD E8 ? ? ? ? 8B 10 8B C8 8B 42 04 FF D0 3C 0C 74 09 83 C6 01 3B F3 7C E4 EB 4E 8B 57 28 0F B7 0D" :
            "8B 4C 24 14 56 E8 ? ? ? ? 8B 10 8B C8 8B 42 04 FF D0 3C 0C 0F 84 B9 00 00 00 46 3B F5 7C E0 8B 6C 24 10");
        // Resolve the same child lookup used by the 2D-effect overload of AddObjects.
        hook::pattern lookup(Legacy ?
            "8B 50 34 56 FF D2 8B F0 8B 4E 18 8D 44 24 08 50 51 E8 ? ? ? ? 83 C4 08 85 C0" :
            "FF 50 34 8B F0 8D 44 24 10 50 FF 76 18 E8 ? ? ? ? 83 C4 08 85 C0");
        if (query.size() != 1 || effects.size() != 1 || lookup.size() != 1)
            return false;

        auto* scan = effects.get_first<uint8_t>();
        auto* mark = scan + (Legacy ? 0x1E : 0xD4);
        auto* resume = scan + (Legacy ? 0x6C : 0x20);
        if (scan != query.get_first<uint8_t>(Legacy ? 0x91 : 0x8E) ||
            std::memcmp(mark, Legacy ? "\x8B\x57\x28\x0F\xB7\x0D" : "\x0F\xB7\x05", Legacy ? 6 : 3) ||
            std::memcmp(resume, Legacy ? "\x8B\x5C\x24\x14" : "\x8B\x6C\x24\x10", 4))
            return false;

        CBaseModelInfo__Get2dEffect = reinterpret_cast<decltype(CBaseModelInfo__Get2dEffect)>(
            injector::GetBranchDestination(scan + (Legacy ? 3 : 5)).as_int());
        CModelInfo__GetModelInfoFromHashKey = reinterpret_cast<decltype(CModelInfo__GetModelInfoFromHashKey)>(
            injector::GetBranchDestination(lookup.get_first(Legacy ? 17 : 13)).as_int());
        nextEffectSource = reinterpret_cast<uintptr_t>(resume);
        effectSourceHook = safetyhook::create_mid(mark, FilterEffectSource<Legacy>);
        if (!effectSourceHook)
            return false;
        effectQueryHook = safetyhook::create_mid(query.get_first(Legacy ? 9 : 11), ExpandEffectQuery);
        if (!effectQueryHook)
        {
            effectSourceHook.reset();
            return false;
        }
        return true;
    }

    void UpdateRanges(void* manager)
    {
        const auto multiplier = MainCameraMultiplier();
        const auto ranges = PlantFade::CalculateRanges(multiplier.value_or(0.0f));
        if (!ranges)
        {
            visibilityExtension = 0.0f;
            return;
        }
        PlantFade::ApplyRanges(manager, *ranges);
        visibilityExtension = ranges->visibilityExtension;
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

    SafetyHookInline loadObjectTypesHook;
    const uint32_t* modelCount = nullptr;
    uint32_t firstProcModel = 0;
    uint32_t endProcModel = 0;

    // CFileLoader::LoadObjectTypes appends an IDE's models consecutively to
    // ms_modelInfoPtrs before the IPLs load. Capture that interval once per load.
    void __cdecl LoadObjectTypesWithProcRange(const char* filename)
    {
        std::string path(filename);
        std::replace(path.begin(), path.end(), '\\', '/');
        const bool proc = _stricmp(path.c_str(), "platform:/data/maps/generic/procobj.ide") == 0;
        const auto first = *modelCount;
        loadObjectTypesHook.unsafe_call<void>(filename);
        const auto end = *modelCount;
        if (first < endProcModel || proc)
        {
            firstProcModel = 0;
            endProcModel = 0;
        }
        if (proc && first < end && end <= 0x8000)
        {
            firstProcModel = first;
            endProcModel = end;
        }
    }

    void InstallProcModelRange()
    {
        hook::pattern loader("81 EC ? 01 00 00 A1 ? ? ? ? 33 C4 89 84 24 ? 01 00 00 53 55 56 8B B4 24 ? 01 00 00 57 68 ? ? ? ? 56 89 74 24 ? 33 FF 33 ED C7 44 24 18 FF FF FF FF E8");
        if (loader.size() != 1)
            return;

        // CModelInfo::AddBaseModel inlines SetModelInfo on PC. Read the
        // shared model index, not the base model store's allocation count.
        const bool legacy = *loader.get_first<uint8_t>(2) == 0x10;
        hook::pattern addBaseModel(legacy ?
            "8D 34 40 C1 E6 05 03 35 ? ? ? ? 83 C0 01 A3 ? ? ? ? 8B 06 8B 50 04 57 8B CE FF D2 8B 44 24 0C 50 E8 ? ? ? ? 89 46 3C 8B 0D ? ? ? ? 83 C4 04 89 34 8D" :
            "8D 3C 40 C1 E7 05 03 3D ? ? ? ? 40 A3 ? ? ? ? 8B 07 8B CF FF 50 04 FF 74 24 0C E8 ? ? ? ? 89 47 3C A1 ? ? ? ? 83 C4 04 89 3C 85");
        if (addBaseModel.size() != 1)
            return;

        modelCount = *addBaseModel.get_first<const uint32_t*>(legacy ? 45 : 38);
        loadObjectTypesHook = safetyhook::create_inline(loader.get_first(), LoadObjectTypesWithProcRange);
    }

    std::optional<float> ProcFadeExtension(const SafetyHookContext& regs)
    {
        const auto entity = regs.esi;
        if (regs.edi)
            return {};

        // Both sources use the fixed fade. Only surface plants gain extra reach.
        if (*reinterpret_cast<const uint32_t*>(entity + 0x24) & 0x200000)
        {
            const auto& entry = ProcObjectSlot(entity);
            if (!entry.entity)
                return {};
            return entry.extendRange ? visibilityExtension : 0.0f;
        }

        const auto model = *reinterpret_cast<const uint16_t*>(entity + 0x2E);
        if (model < firstProcModel || model >= endProcModel)
            return {};

        // CIplStore::LoadBinary assigns the IPL index to map buildings and
        // dummies. Exclude CObjects (including scripts) and LOD parents.
        const auto type = (*reinterpret_cast<const uint32_t*>(entity + 0x28) >> 6) & 0xF;
        if ((type != 1 && type != 5) || !(*reinterpret_cast<const uint16_t*>(entity + 0x5C) & 0x1FFF) ||
            *reinterpret_cast<const uint8_t*>(entity + 0x61))
            return {};
        return 0.0f;
    }

    template<bool Legacy> bool InstallPlantVisibility()
    {
        hook::pattern lists(Legacy ?
            "66 89 AE 28 52 00 00 66 89 AE 30 52 00 00 8B CE 5E 5D 83 C4 04 E9" :
            "66 89 86 28 52 00 00 66 89 86 30 52 00 00 8B CE 5E E9");
        hook::pattern early(Legacy ?
            "F3 0F 10 05 ? ? ? ? 0F 28 D0 75 3F F3 0F 10 4C 24 28 0F 2F D9 77 03 0F 28 CB" :
            "F3 0F 10 15 ? ? ? ? 0F 28 EA 85 FF 75 3F F3 0F 10 44 24 10 0F 2F D8 77 03 0F 28 C3");
        hook::pattern map(Legacy ?
            "F3 0F 10 05 ? ? ? ? 75 65 85 FF 74 61 80 7F 61 01 76 5B F3 0F 10 5C 24 1C" :
            "F3 0F 10 1D ? ? ? ? F3 0F 10 64 24 1C F3 0F 10 54 24 20 84 C0 75 61 85 FF 74 5D");
        hook::pattern alpha(Legacy ?
            "F3 0F 10 05 ? ? ? ? F3 0F 58 44 24 18 F3 0F 5C 44 24 20 F3 0F 5E 44 24 1C" :
            "F3 0F 10 0D ? ? ? ? F3 0F 58 4C 24 1C F3 0F 10 1D ? ? ? ? F3 0F 5C CA F3 0F 5E 4C 24 20");
        if (lists.size() != 1 || early.size() != 1 || map.size() != 1 || alpha.size() != 1 ||
            *early.get_first<const float*>(4) != detailFade || *map.get_first<const float*>(4) != detailFade ||
            *alpha.get_first<const float*>(4) != detailFade)
            return false;

        // The loaded-model comparison must still consume XMM4 on legacy or XMM1 on CE.
        const auto* gate = early.get_first<const uint8_t>(8 + (Legacy ? 0x8C : 0x95));
        if (std::memcmp(gate, Legacy ? "\x0F\x28\xE9\xF3\x0F\x5C\xE8\x0F\x2F\xE5\x0F\x86" :
            "\x0F\x28\xC4\xF3\x0F\x5C\xC2\x0F\x2F\xC8\x0F\x86", 12) != 0)
            return false;

        procObjectListsHook = safetyhook::create_mid(lists.get_first(), RefreshProcObjects);
        if (!procObjectListsHook)
            return false;

        // ProcessEarlyReject tests the loaded model distance separately from
        // the capped distance used for alpha. Extend both before the range copy.
        plantVisibilityHooks[0] = safetyhook::create_mid(early.get_first(8), [](SafetyHookContext& regs)
        {
            const auto extension = ProcFadeExtension(regs);
            if (!extension)
                return;
            if (*extension != 0.0f)
            {
                (Legacy ? regs.xmm4 : regs.xmm1).f32[0] += *extension;
                regs.xmm3.f32[0] += *extension;
            }
            (Legacy ? regs.xmm0 : regs.xmm2).f32[0] = PlantFade::FixedFadeWidth;
        });
        // SetupMapEntityVisibility compares distance + divisor - offset, then
        // reloads the offset for alpha. Extend the offset only, never the divisor.
        plantVisibilityHooks[1] = safetyhook::create_mid(map.get_first(8), [](SafetyHookContext& regs)
        {
            if (const auto extension = ProcFadeExtension(regs))
            {
                (Legacy ? regs.xmm0 : regs.xmm3).f32[0] = PlantFade::FixedFadeWidth + *extension;
                *reinterpret_cast<float*>(regs.esp + 0x1C) = PlantFade::FixedFadeWidth;
            }
        });
        plantVisibilityHooks[2] = safetyhook::create_mid(alpha.get_first(8), [](SafetyHookContext& regs)
        {
            if (const auto extension = ProcFadeExtension(regs))
                (Legacy ? regs.xmm0 : regs.xmm1).f32[0] = PlantFade::FixedFadeWidth + *extension;
        });
        return plantVisibilityHooks[0] && plantVisibilityHooks[1] && plantVisibilityHooks[2];
    }

    struct InstallPlantFade
    {
        InstallPlantFade()
        {
            FusionFix::onInitEvent() += InstallProcModelRange;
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
                const bool installed = procObjectManInitSessionHook && plantMgrBeginUpdateHook &&
                    plantMgrPreUpdateOnceForNewCameraPosInternalHook &&
                    (legacy ? InstallPlantVisibility<true>() : InstallPlantVisibility<false>());
                if (installed && !(legacy ? InstallEffectSearch<true>() : InstallEffectSearch<false>()))
                    OutputDebugStringA("FusionFix plant fade: unsupported procedural effect search signatures\n");
                else if (installed && !(legacy ? PlantQueue::Install<true>() : PlantQueue::Install<false>()))
                    OutputDebugStringA("FusionFix plant scheduling unavailable\n");
                if (!installed)
                {
                    for (auto& hook : plantVisibilityHooks)
                        hook.reset();
                    procObjectListsHook.reset();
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
