module;

#include <common.hxx>

export module fixes;

import common;
import comvars;
import natives;
import settings;
import shaders;
import plantfade;

namespace CTaskComplexGangDriveby
{
    SafetyHookInline shPlayerWantsToDoDriveby = {};
    char __cdecl PlayerWantsToDoDriveby(int a1)
    {
        if (CPhoneMgr::bDisplayMobile && *CPhoneMgr::bDisplayMobile)
            return 0;

        return shPlayerWantsToDoDriveby.unsafe_ccall<char>(a1);
    }
}

namespace CCamGame
{
    SafetyHookInline shPostProcessHeightBasedFOV = {};
    void __fastcall PostProcessHeightBasedFOV(int _this, void* edx)
    {
        shPostProcessHeightBasedFOV.unsafe_fastcall<void>(_this, edx);

        static auto FieldOfView = FusionFixSettings.GetRef("PREF_CUSTOMFOV");

        *(float*)(_this + 0x60) += FieldOfView->get() * 5.0f;
    }
}

namespace CPedWeaponMgr
{
    injector::hook_back<int(__fastcall*)(char* _this, void* edx, int a2)> hbGetNextActiveSlot;
    int __fastcall GetNextActiveSlot(char* _this, void* edx, int a2)
    {
        auto ret = hbGetNextActiveSlot.fun(_this, edx, a2);

        if (ret == 4 && _this[21] == 32) // P90
            ret = hbGetNextActiveSlot.fun(_this, edx, ret);

        return ret;
    }
}

namespace CCamSys
{
    // Whether the player is left out of motion blur. Each frame the camera update turns it on and the shake of explosions
    // and drunkenness turns it back off, while the render thread draws the frame before: it saw either value and the
    // player's deferred material flickered between them, and the lights with it. The renderer reads the update's final value.
    uint8_t bPlayerMotionBlurMask = 1;
    GameRef<uint8_t> bCameraPlayerMotionBlurMask;
}

namespace DrawListEnd
{
    // The render thread runs a draw list until a command with the 14-bit id of the list's end command. A list of more
    // than 16383 commands repeats ids (the reflection list gets there in dense areas), so it stopped early and skipped
    // the rest: the reflection's forced paraboloid technique stayed on and the next shadow draw crashed in
    // grmShader::Bind. Only the end command itself ends a list.
    uintptr_t pEndDrawListVTable = 0;
    uintptr_t pNextCommand = 0;
    uintptr_t pListEnd = 0;

    // 1.2.0.x: the command in edi, the end id in ebx
    __declspec(naked) void IsListEnd()
    {
        __asm
        {
            mov     eax, [edi]
            cmp     eax, pEndDrawListVTable
            jne     next
            mov     eax, [edi + 4]
            and     eax, 0x3FFF
            cmp     ebx, eax
            jne     next
            jmp     dword ptr [pListEnd]
        next:
            jmp     dword ptr [pNextCommand]
        }
    }

    // 1.0.7.0 - 1.1.3.0: the command in esi
    __declspec(naked) void IsListEndLegacy()
    {
        __asm
        {
            mov     ecx, [esi]
            cmp     ecx, pEndDrawListVTable
            jne     next
            mov     ecx, [esi + 4]
            and     ecx, 0x3FFF
            cmp     ebx, ecx
            jne     next
            jmp     dword ptr [pListEnd]
        next:
            jmp     dword ptr [pNextCommand]
        }
    }

    void Install()
    {
        // CEndDrawListDC constructor
        auto pattern = hook::pattern("C7 06 ? ? ? ? E8 ? ? ? ? 8B C6 C7 05 ? ? ? ? 01 00 00 00");
        pEndDrawListVTable = *pattern.get_first<uintptr_t>(2);

        // The draw list loop, after each command: id & 0x3FFF, compare with the end id, loop
        pattern = hook::pattern("FF 50 04 8B 47 04 25 FF 3F 00 00 3B D8 75");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            pNextCommand = resolve_next_displacement(pattern.get_first(13)).value();
            pListEnd = uintptr_t(pattern.get_first(15));
            injector::MakeNOP(pattern.get_first(3), 12, true);
            injector::MakeJMP(pattern.get_first(3), IsListEnd, true);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("FF D0 8B 4E 04 81 E1 FF 3F 00 00 3B D9 75");
            pNextCommand = resolve_next_displacement(pattern.get_first(13)).value();
            pListEnd = uintptr_t(pattern.get_first(15));
            injector::MakeNOP(pattern.get_first(2), 13, true);
            injector::MakeJMP(pattern.get_first(2), IsListEndLegacy, true);
        }
    }
}

uint32_t nRadarZoomDelay = 0;

namespace CRadarNY
{
    injector::hook_back<bool(*)()> hbsub_5DCA80;
    bool sub_5DCA80()
    {
        static uint32_t ZoomOutEndTime = 0;
        uint32_t CurrentTime = *CTimer::m_snTimeInMilliseconds;

        // Call the original function to check the zoom key state
        if (hbsub_5DCA80.fun())
        {
            // The zoom key is pressed, start the timer
            ZoomOutEndTime = CurrentTime + nRadarZoomDelay;

            // Zoom out
            return true;
        }

        // After e.g. loading a save, ZoomOutEndTime would become garbage.
        // If the remaining time is larger than the configured delay, force a reset, so that the radar doesn't stay zoomed out forever.
        if (ZoomOutEndTime - CurrentTime >= nRadarZoomDelay)
        {
            ZoomOutEndTime = 0;

            // Zoom in
            return false;
        }

        // The zoom key is not pressed and the timer has not expired, keep zooming out
        if (CurrentTime < ZoomOutEndTime)
        {
            // Zoom out
            return true;
        }

        // Timer has expired, zoom in
        return false;
    }
}

namespace CHeli
{
    static uint32_t* lastSearchlightFrame;

    // Local view of the entity array traversed by CRenderer::PreRenderEntities.
    struct PreRenderList
    {
        uintptr_t* entities;
        uint16_t count;
    };
    static PreRenderList* preRenderList;
    static bool legacy;

    static uintptr_t SelectSearchlight(uintptr_t heli, uintptr_t previous)
    {
        uintptr_t best = 0;
        float bestDistance = 0.0f;
        const auto vtable = *(uintptr_t*)heli;
        for (int i = 0; i < preRenderList->count; ++i)
        {
            auto vehicle = preRenderList->entities[i];
            if (!vehicle || *(uintptr_t*)vehicle != vtable)
                continue;

            // The vehicle status and engine checks of CHeli::PreRender2, then the searchlight that
            // CHeli::ProcessSearchLight updates: aim point, strength (+0x0C), on (+0x14) and beam
            // blocked (+0xD8). A blocked beam doesn't draw, so only lit, unobstructed searchlights compete.
            // Legacy CVehicle has 0x50 extra bytes before these fields.
            auto target = vehicle + (legacy ? 0x1FA8 : 0x1F58);
            if ((*(uint32_t*)(vehicle + 0x28) & 0x7C00) == 0xC00 || !(*(uint8_t*)(vehicle + (legacy ? 0xF64 : 0xF14)) & 8) ||
                !*(uint8_t*)(target + 0x14) || *(float*)(target + 0xC) <= 0.0f || *(uint8_t*)(target + 0xD8))
                continue;

            auto matrix = *(uintptr_t*)(vehicle + 0x20);
            if (!matrix)
                continue;

            auto distance = (*(rage::Vector3*)target - *(rage::Vector3*)(matrix + 0x30)).Magnitude();
            // Keep the previous owner until another helicopter is 30% closer to its target.
            // Break exact ties by address so a change in render order cannot switch the beam.
            if (vehicle == previous)
                distance *= 0.7f;

            if (!best || distance < bestDistance || (distance == bestDistance && vehicle < best))
            {
                best = vehicle;
                bestDistance = distance;
            }
        }
        return best;
    }

    void OnPreRender2(SafetyHookContext& regs)
    {
        static uint32_t lastFrame = UINT32_MAX;
        static uintptr_t owner = 0;
        auto frame = *CTimer::m_frameCount;
        if (lastFrame != frame)
        {
            // CDynamicEntity::PreRender can call CHeli::PreRender2 immediately, before the deferred
            // pass in CRenderer::PreRenderEntities. Pick once at the first call, with the helicopter
            // in ECX, and only carry priority over from the immediately preceding frame.
            owner = SelectSearchlight(regs.ecx, frame - lastFrame == 1 ? owner : 0);
            lastFrame = frame;
        }

        // The game skips the beam and projector if the frame matches. Leave the frame open
        // for the selected helicopter and mark it taken for every other one.
        *lastSearchlightFrame = regs.ecx == owner ? frame - 1 : frame;
    }
}

namespace CStoredCar
{
    void** ms_modelInfoPtrs = nullptr;
    uint32_t nModelInfoCount = 0;
    bool(__fastcall* IsOccupied)(uint8_t* car, void* edx) = nullptr;

    // A garage keeps its cars' raw model index. A save made with other mods can hold an index that isn't
    // a vehicle in this session (a ped, for example), and restoring that car crashes: drop it instead.
    bool __fastcall IsOccupiedByVehicle(uint8_t* car, void* edx)
    {
        auto model = *reinterpret_cast<uint16_t*>(car + 0x10);
        auto modelInfo = model < nModelInfoCount ? ms_modelInfoPtrs[model] : nullptr;
        if (!modelInfo || (*reinterpret_cast<uint8_t(__thiscall***)(void*)>(modelInfo))[3](modelInfo) != 5) // GetModelType: vehicle
        {
            car[0x30] &= ~1;
            return false;
        }
        return IsOccupied(car, edx);
    }
}

injector::hook_back<decltype(&Natives::CompareString)> hbCOMPARE_STRING;
bool __cdecl NATIVE_COMPARE_STRING_1(const char* a1, const char* a2)
{
    return a1 && a2 && IsBadReadPtr(a1, 1) == 0 && IsBadReadPtr(a2, 1) == 0 && strcmp(a1, a2) == 0;
}

SafetyHookInline shNATIVE_COMPARE_STRING = {};
bool __cdecl NATIVE_COMPARE_STRING_2(const char* a1, const char* a2)
{
    return a1 && a2 && IsBadReadPtr(a1, 1) == 0 && IsBadReadPtr(a2, 1) == 0 && strcmp(a1, a2) == 0;
}

namespace CWater
{
    static uint32_t* pBufferIndex = nullptr;
    static uint32_t* pSharedBufferIndex = nullptr;
    static uint32_t RenderBufferIndex = 0;
    static uint8_t* pSyncMode = nullptr;
    static uintptr_t FlipResume = 0;
    static uintptr_t SafetyHookContext::*pFlipRegister = nullptr;
    // Both callbacks access this state on the producer thread.
    static uint32_t PendingBufferIndex = 0;
    static bool bFlipPending = false;

    void DeferBufferFlip(SafetyHookContext& regs)
    {
        // Mode 1 already waits at the end of the previous Synchronise.
        if (*pSyncMode != 0)
            return;

        if (!bFlipPending)
        {
            PendingBufferIndex = regs.*pFlipRegister;
            bFlipPending = true;
        }
        regs.eip = FlipResume;
    }

    void CommitBufferFlip(SafetyHookContext&)
    {
        if (pSharedBufferIndex)
            RenderBufferIndex = *pSharedBufferIndex;
        else if (bFlipPending)
        {
            *pBufferIndex = PendingBufferIndex;
            bFlipPending = false;
        }
    }

    void FixBufferFlip()
    {
        auto pattern = find_pattern(
            "2B 0D ? ? ? ? FF 05 ? ? ? ? 89 0D ? ? ? ? 5E C3",                    // 1.2.0.32, 1.2.0.43, 1.2.0.59
            "BA 01 00 00 00 2B 15 ? ? ? ? 89 15 ? ? ? ? 83 05 ? ? ? ? 01 C3",     // 1.0.7.0, 1.1.2.0
            "B8 01 00 00 00 2B 05 ? ? ? ? 83 05 ? ? ? ? 01 A3 ? ? ? ? C3");       // 1.0.8.0, 1.1.3.0

        auto pFlip = pattern.get_first<uint8_t>();
        uint8_t* pStore = nullptr;
        if (*pFlip == 0x2B) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            pStore = pFlip + 12;
            pFlipRegister = &SafetyHookContext::ecx;
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pStore = pFlip + (*pFlip == 0xBA ? 11 : 18);
            pFlipRegister = *pFlip == 0xBA ? &SafetyHookContext::edx : &SafetyHookContext::eax;
        }
        pBufferIndex = *(uint32_t**)(pStore + (*pStore == 0xA3 ? 1 : 2));
        FlipResume = (uintptr_t)pStore + (*pStore == 0xA3 ? 5 : 6);

        pattern = find_pattern(
            "51 56 8B F1 80 BE C8 0F 00 00 00 75 0B 8D 8E AC 0F 00 00 E8 ? ? ? ? ? ? ? ? ? ? ? 57 BF 01 00 00 00",
            "51 56 8B F1 80 BE C8 0F 00 00 00 75 0F 8B 86 B8 0F 00 00 50 E8 ? ? ? ? 83 C4 04 ? ? ? ? ? ? ? 57 BF 01 00 00 00");

        auto pSynchronise = pattern.get_first<uint8_t>();
        // The mode check branches to the first instruction after the wait.
        auto pAfterWait = pSynchronise + 13 + pSynchronise[12];
        pattern = hook::pattern("B9 ? ? ? ? E8 ? ? ? ? 83 3F 00 76 ? FF");
        pSyncMode = *pattern.get_first<uint8_t*>(1) + 0xFC8;

        std::vector<uint32_t**> RenderBufferReads;
        if (*pFlip == 0xBA) // 1.0.7.0, 1.1.2.0
        {
            // Patch 7 shares its selector with surface textures; redirect only geometry reads.
            for (auto signature : {
                "A1 ? ? ? ? 69 C0 C4 10 00 00 89 0D ? ? ? ? 89 15",
                "8B 0D ? ? ? ? 8B 7D 08 8B D1 69 D2 31 04 00 00 8B C7 2B C2 03 C0 8B B4",
                "8B 0D ? ? ? ? 8B D1 69 D2 31 04 00 00 8B C7 2B C2 03 C0 8B 94",
                "8B 0D ? ? ? ? 8B 7D 08 8B D1 69 D2 31 04 00 00 8B C7 2B C2 03 C0 8B 94",
                "8B 0D ? ? ? ? F3 0F 10 0D ? ? ? ? 83 C4 20 8B D1 69 D2 31 04 00 00" })
            {
                auto pRead = hook::pattern(signature).get_first<uint8_t>();
                auto pOperand = (uint32_t**)(pRead + (*pRead == 0xA1 ? 1 : 2));
                RenderBufferReads.push_back(pOperand);
            }
            pSharedBufferIndex = pBufferIndex;
            RenderBufferIndex = *pSharedBufferIndex;
        }

        // Skip the seven-byte device-mode comparison used by HDR's frame-start hook.
        // Install the commit hook before changing any selector access.
        static auto CommitBufferFlipHook = safetyhook::create_mid(pAfterWait + 7, CommitBufferFlip);
        if (!CommitBufferFlipHook)
            return;

        if (pSharedBufferIndex)
        {
            for (auto pOperand : RenderBufferReads)
                injector::WriteMemory(pOperand, &RenderBufferIndex, true);
            return;
        }

        static auto DeferBufferFlipHook = safetyhook::create_mid(pStore, DeferBufferFlip);
        if (!DeferBufferFlipHook)
            (void)CommitBufferFlipHook.disable();
    }
}

// Mounting a ladder from the top moves the player with the animation's mover. The physics instance and its bounds
// stay at the old place until the next physics update, and the player isn't drawn for a moment: update them right away.
namespace LadderTopMount
{
    ptrdiff_t nPedFragInst = 0;
    void (__thiscall* SetInstanceMatrix)(uintptr_t instance, const void* matrix);
    void (__thiscall* UpdateSkeleton)(uintptr_t ped);
    void (__thiscall* CalculateCompositeExtents)(uintptr_t bound, bool onlyAdjustForInternalMotion);
    void (__thiscall* UpdateObjectLocation)(uintptr_t level, int index, const void* lastMatrix);
    void (__thiscall* UpdateObjectLocationAndRadius)(uintptr_t level, int index, float oldRadius, const void* lastMatrix);
    uintptr_t* pPhysicsLevel = nullptr;

    template <typename R, typename... Args>
    R CallVirtual(uintptr_t object, ptrdiff_t offset, Args... args)
    {
        return reinterpret_cast<R(__thiscall*)(uintptr_t, Args...)>((*reinterpret_cast<uintptr_t**>(object))[offset / 4])(object, args...);
    }

    void UpdatePhysicsInstance(uintptr_t ped, uintptr_t instance)
    {
        // An animated (not ragdoll) instance in the physics level
        if (*reinterpret_cast<const int*>(ped + nPedFragInst + 4) != 2 || !(*reinterpret_cast<const uint8_t*>(ped + 0xF4) & 2)
            || CallVirtual<uintptr_t>(ped, 0xA0) != instance || !CallVirtual<uintptr_t>(instance, 0xE0))
            return;
        const auto matrix = *reinterpret_cast<const uintptr_t*>(ped + 0x20);
        const auto archetype = *reinterpret_cast<const uintptr_t*>(instance + 4);
        const auto bound = archetype ? *reinterpret_cast<const uintptr_t*>(archetype + 12) : 0;
        const auto level = *pPhysicsLevel;
        const auto index = *reinterpret_cast<const uint16_t*>(instance + 8);
        if (!matrix || !bound || !level || index == 0xFFFF)
            return;

        // The previous matrix too, so no motion is seen
        CallVirtual<void>(instance, 0x10, reinterpret_cast<const void*>(instance + 16));
        SetInstanceMatrix(instance, reinterpret_cast<const void*>(matrix));
        CallVirtual<void>(instance, 0x10, reinterpret_cast<const void*>(instance + 16));
        UpdateSkeleton(ped);
        // PoseBoundsFromSkeleton
        CallVirtual<void>(instance, 0xBC);
        CallVirtual<void>(instance, 0xBC);
        const float oldRadius = *reinterpret_cast<const float*>(bound + 8);
        CalculateCompositeExtents(bound, true);
        if (oldRadius == *reinterpret_cast<const float*>(bound + 8))
            UpdateObjectLocation(level, index, nullptr);
        else
            UpdateObjectLocationAndRadius(level, index, oldRadius, nullptr);
    }

    SafetyHookInline shOffsetPedPosition;
    void __fastcall OffsetPedPosition(uintptr_t task, void* edx, uintptr_t ped)
    {
        bool topMount = false;
        if (ped && ped == CPlayer::getLocalPlayerPed())
        {
            const auto intelligence = *reinterpret_cast<const uintptr_t*>(ped + 0x224);
            const auto climbLadder = intelligence ? CTaskManager::FindActiveTaskByType(intelligence + 0x44, std::to_underlying(TaskID::TaskComplexClimbLadder)) : 0;
            // CTaskComplexClimbLadder entry mode: from the top
            topMount = climbLadder && *reinterpret_cast<const int*>(climbLadder + 20) == 4;
        }
        // The mover offset waiting to be applied
        const bool pending = topMount && (*reinterpret_cast<const uint8_t*>(task + 25) & 1);
        const auto instance = topMount ? *reinterpret_cast<const uintptr_t*>(ped + nPedFragInst) : 0;
        shOffsetPedPosition.unsafe_fastcall(task, edx, ped);
        if (pending && instance && !(*reinterpret_cast<const uint8_t*>(task + 25) & 1) && instance == *reinterpret_cast<const uintptr_t*>(ped + nPedFragInst))
            UpdatePhysicsInstance(ped, instance);
    }

    void Init()
    {
        auto pattern = hook::pattern("FF 52 10 FF 77 20 8B 8F B4 07 00 00 E8 ? ? ? ?");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            nPedFragInst = *pattern.get_first<int32_t>(8);
            SetInstanceMatrix = (decltype(SetInstanceMatrix))injector::GetBranchDestination(pattern.get_first(12)).as_int();
            pattern = hook::pattern("FF 50 04 8B CE E8 ? ? ? ? 81 8E 9C 02 00 00");
            UpdateSkeleton = (decltype(UpdateSkeleton))injector::GetBranchDestination(pattern.get_first(5)).as_int();
            pattern = hook::pattern("55 8B EC 83 E4 F8 83 EC 08 80 7D 08 00 56 8B D1");
            CalculateCompositeExtents = (decltype(CalculateCompositeExtents))pattern.get_first(0);
            pattern = hook::pattern("55 8B EC 83 E4 F8 83 EC 18 83 3D ? ? ? ? 00 56 8B D1");
            UpdateObjectLocationAndRadius = (decltype(UpdateObjectLocationAndRadius))pattern.get_first(0);
            pattern = hook::pattern("8B 0D ? ? ? ? 50 E8 ? ? ? ? 81 A7 18 01 00 00");
            UpdateObjectLocation = (decltype(UpdateObjectLocation))injector::GetBranchDestination(pattern.get_first(7)).as_int();
            pPhysicsLevel = *pattern.get_first<uintptr_t*>(2);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("E8 ? ? ? ? 8B 8E C4 07 00 00 8B 51 04 8B 42 0C F3 0F 10 40 08 8B 11 8B 82 BC 00 00 00 F3 0F 11 44 24 08 FF D0");
            nPedFragInst = *pattern.get_first<int32_t>(7);
            UpdateSkeleton = (decltype(UpdateSkeleton))injector::GetBranchDestination(pattern.get_first(0)).as_int();
            pattern = hook::pattern("8B 44 24 04 D9 00 D9 59 10 D9 40 04 D9 59 14 D9 40 08 D9 59 18 D9 40 10 D9 59 20");
            SetInstanceMatrix = (decltype(SetInstanceMatrix))pattern.get_first(0);
            pattern = hook::pattern("55 8B EC 83 E4 F0 83 EC 08 80 7D 08 00 56 57 8B F1 0F 85");
            CalculateCompositeExtents = (decltype(CalculateCompositeExtents))pattern.get_first(0);
            pattern = hook::pattern("55 8B EC 83 E4 F0 83 EC 14 83 3D ? ? ? ? 00 53 56 8B F1 57 89 74 24 10");
            UpdateObjectLocationAndRadius = (decltype(UpdateObjectLocationAndRadius))pattern.get_first(0);
            pattern = hook::pattern("55 8B EC 83 E4 F0 81 EC 24 01 00 00 83 3D ? ? ? ? 00 53 56 57 8B F9");
            UpdateObjectLocation = (decltype(UpdateObjectLocation))pattern.get_first(0);
            pattern = hook::pattern("6A 07 6A FF 53 50 52 8D 44 24 2C 50 E8");
            pPhysicsLevel = *pattern.get_first<uintptr_t*>(-4);
        }

        pattern = hook::pattern("F6 46 19 01 74 ? 57 8B CE E8");
        shOffsetPedPosition = safetyhook::create_inline(injector::GetBranchDestination(pattern.get_first(9)).as_int(), OffsetPedPosition);
    }
}

// Automatic Camera Centering off: with a pad, the camera doesn't level itself on foot (it still turns behind the
// player) and doesn't center at all in vehicles
namespace CameraAutoCenter
{
    uintptr_t (__thiscall* GetSimplestActiveMovementTask)(uintptr_t taskManager);
    ptrdiff_t nPedIntelligence = 0;
    ptrdiff_t nTaskManager = 0;
    ptrdiff_t nPedVehicle = 0;
    // The stack frame of 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0 in the camera hooks
    bool legacyFrame = false;

    // The player's task manager while this applies, else 0
    uintptr_t GetPlayerTaskManager()
    {
        static auto AutoCenterCamera = FusionFixSettings.GetRef("PREF_AUTOCENTERCAMERA");
        if (AutoCenterCamera->get() || !Natives::IsUsingController())
            return 0;
        const auto ped = CPlayer::getLocalPlayerPed();
        if (!ped || !Natives::IsPlayerControlOn(Natives::GetPlayerId()) || Natives::IsHintRunning())
            return 0;
        const auto intelligence = *reinterpret_cast<const uintptr_t*>(ped + nPedIntelligence);
        return intelligence ? intelligence + nTaskManager : 0;
    }

    bool HasTask(uintptr_t manager, TaskID type)
    {
        return CTaskManager::FindActiveTaskByType(manager, std::to_underlying(type)) != 0;
    }

    int GetTaskType(uintptr_t task)
    {
        return reinterpret_cast<int (__thiscall*)(uintptr_t)>((*reinterpret_cast<uintptr_t**>(task))[3])(task);
    }

    // The gameplay camera follows, not a script camera
    bool IsGameplayFollow(uintptr_t camera)
    {
        const auto parent = *reinterpret_cast<const uintptr_t*>(camera + 0x118);
        if (!parent || *reinterpret_cast<const uint32_t*>(camera + 0x130) == 0)
            return false;
        // CCam::GetType of CCamGame
        return reinterpret_cast<int (__thiscall*)(uintptr_t)>((*reinterpret_cast<uintptr_t**>(parent))[10])(parent) == 7;
    }

    bool HoldPedPitch(uintptr_t camera, uintptr_t ped, uintptr_t control)
    {
        const auto manager = GetPlayerTaskManager();
        // Not while the camera is reset or forced
        if (!manager || !control || ped != CPlayer::getLocalPlayerPed() || !IsGameplayFollow(camera)
            || (*reinterpret_cast<const uint8_t*>(camera + 0x38C) & 0x88) || (*reinterpret_cast<const uint8_t*>(camera + 0x38D) & 0x1C))
            return false;
        if (HasTask(manager, TaskID::TaskComplexPlayerInCover) || HasTask(manager, TaskID::TaskSimpleAimGun)
            || HasTask(manager, TaskID::TaskSimplePlayerAimProjectile))
            return false;
        if (HasTask(manager, TaskID::TaskComplexClimbLadder))
            return true;
        // Only the player's own walking, not scripted movement
        const auto movement = GetSimplestActiveMovementTask(manager);
        return movement && GetTaskType(movement) == std::to_underlying(TaskID::TaskSimpleMovePlayer)
            && HasTask(manager, TaskID::TaskComplexPlayerOnFoot);
    }

    bool HoldVehicle(uintptr_t camera, uintptr_t control)
    {
        const auto manager = GetPlayerTaskManager();
        if (!manager || !control || !IsGameplayFollow(camera) || (*reinterpret_cast<const uint8_t*>(camera + 0x18C) & 0x60))
            return false;
        // The camera follows the player's vehicle
        const auto ped = CPlayer::getLocalPlayerPed();
        if (!(*reinterpret_cast<const uint8_t*>(ped + 0x26C) & 4)
            || *reinterpret_cast<const uintptr_t*>(ped + nPedVehicle) != *reinterpret_cast<const uintptr_t*>(camera + 0x170))
            return false;
        // Not while getting in or out, or during drive-bys
        return HasTask(manager, TaskID::TaskComplexPlayerDrive) && !HasTask(manager, TaskID::TaskSimpleNewGangDriveBy)
            && !HasTask(manager, TaskID::TaskComplexNewGetInVehicle) && !HasTask(manager, TaskID::TaskComplexNewExitVehicle);
    }

    // CCamFollowPed::Process: the pad's look input moves a pitch target the camera then follows. Applying the input to
    // the pitch directly keeps vertical look working without the follow.
    void PedPitch(SafetyHookContext& regs)
    {
        if (!HoldPedPitch(regs.esi, regs.edi, regs.ebx))
            return;
        const float pitch = *reinterpret_cast<const float*>(regs.esi + 0x304);
        const float speed = *reinterpret_cast<const float*>(regs.esi + 0x310);
        const float timeStep = *reinterpret_cast<const float*>(regs.esp + (legacyFrame ? 0x20 : 0x2C));
        *reinterpret_cast<float*>(regs.esp + (legacyFrame ? 0x10 : 0x1C)) = pitch;
        *reinterpret_cast<float*>(regs.esp + (legacyFrame ? 0x1C : 0x24)) = speed * timeStep;
    }

    void Init()
    {
        auto pattern = find_pattern("56 8B F1 33 C9 8D 46 2C 8B 10 85 D2 74 ? F6 42 0C 01",
            "33 C0 8D 51 2C 56 8B 32 85 F6 74 ? F6 46 0C 01 74 ? 83 C0 01 83 C2 04 83 F8 03 7C ? 33 C0 5E C3 8B 44 81 2C 85 C0 74 ? 8B C8");
        GetSimplestActiveMovementTask = (decltype(GetSimplestActiveMovementTask))pattern.get_first(0);

        pattern = find_pattern("8B 88 ? ? ? ? 8D 49 ? E8 ? ? ? ? 8B 4E 04 89 44 24 0C", "8B 80 24 02 00 00 8D 48 44 E8 ? ? ? ? 8B 4E 04 89 44 24");
        nPedIntelligence = *pattern.get_first<int32_t>(2);
        nTaskManager = *pattern.get_first<uint8_t>(8);

        pattern = hook::pattern("85 DB 74 ? 80 BB 8D 32 00 00 00 74 ? F3 0F 10 86 10 03 00 00");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            nPedVehicle = 0xB30;
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("85 DB 74 ? 80 BB 8D 32 00 00 00 74 ? D9 86 10 03 00 00");
            nPedVehicle = 0xB40;
            legacyFrame = true;
        }
        static auto CCamFollowPed__Process_PitchHook = safetyhook::create_mid(pattern.get_first(0), PedPitch);
    }
}

// Restore Xenon's neighboring-sector scan in CRenderer::ScanWorld. Offscreen entities
// can need CEntity::PreRender for lights, animation and effects even when the normal
// CRenderer::ScanSectorList and CRenderer::ScanBigBuildingList callbacks miss them.
// CRenderer::PreRenderEntities handles the queue before FixtureLights checks skipped fixtures.
namespace ConsolePreRender
{
    struct PtrNode
    {
        uintptr_t entity;
        PtrNode* next;
    };
    using PtrList = PtrNode*;

    PtrList* (__cdecl* CWorld__GetSector)(int, int) = nullptr;
    void (__cdecl* CRenderer__AddEntityToPreRenderList)(uintptr_t) = nullptr;
    PtrList* ms_aRepeatSectors = nullptr;
    PtrList* ms_aLodPtrLists = nullptr;

    // Supplemental entries start with no visibility in any phase. The native queue checks
    // the pre-render and already-queued bits. Normal sector scans still determine visibility.
    void QueueEntity(uintptr_t entity)
    {
        *(uint32_t*)(entity + 8) = 0;
        *(uint32_t*)(entity + 12) = 0;
        CRenderer__AddEntityToPreRenderList(entity);
    }

    // Xenon's CRenderer::ConstructPtrList filters the seven lists by render phase.
    // Buildings and dummies use the 120x120 grid. Repeat sectors wrap every 16 cells.
    void ConstructPtrList(int x, int y, PtrList** lists, uintptr_t phase)
    {
        auto flags = *(uint32_t*)(phase + 0x8E8);
        auto repeat = ms_aRepeatSectors + 5 * ((y & 15) * 16 + (x & 15));
        auto sector = unsigned(x) < 120 && unsigned(y) < 120 ? CWorld__GetSector(x, y) : nullptr;
        lists[0] = (flags & 0x80) && sector ? sector : nullptr;
        lists[1] = flags & 4 ? repeat + 2 : nullptr;
        lists[2] = (flags & 4) && sector ? sector + 1 : nullptr;
        lists[3] = flags & 2 ? repeat : nullptr;
        lists[4] = flags & 1 ? repeat + 1 : nullptr;
        lists[5] = flags & 0x800000 ? repeat + 3 : nullptr;
        lists[6] = flags & 0x800000 ? repeat + 4 : nullptr;
    }

    // CRenderer::AddToPreRenderList uses a 30 m range for ordinary non-ped entities.
    // The phase distance origin differs from the camera position used to choose sectors.
    void AddToPreRenderList(int x, int y, uintptr_t phase)
    {
        PtrList* lists[7];
        ConstructPtrList(x, y, lists, phase);
        auto camera = (const float*)(phase + 0x910); // PC equivalent of Xenon's phase +0x900
        for (auto list : lists)
        {
            for (auto node = list ? *list : nullptr; node; node = node->next)
            {
                auto entity = node->entity;
                auto flags = *(uint32_t*)(entity + 0x24);
                if (!(flags & 0x20)) // CEntity rendering enabled
                    continue;
                auto state = *(uint32_t*)(entity + 0x28);
                auto type = (state >> 6) & 15;
                if (!(flags & 0x800000) && type != 2) // Lights and vehicles bypass PRE_RENDER_DIST.
                {
                    if (!(state & 0x10) || type == 3)
                        continue;
                    auto matrix = *(uintptr_t*)(entity + 0x20);
                    auto position = (const float*)(matrix ? matrix + 0x30 : entity + 0x10);
                    auto dx = position[0] - camera[0], dy = position[1] - camera[1], dz = position[2] - camera[2];
                    if (!(dx * dx + dz * dz + dy * dy < 900.0f))
                        continue;
                }
                QueueEntity(entity);
            }
        }
    }

    // CRenderer::AddToLodPreRenderList skips entries with children and has no 30 m test.
    void AddToLodPreRenderList(int x, int y)
    {
        if (unsigned(x) >= 30 || unsigned(y) >= 30)
            return;
        for (auto node = ms_aLodPtrLists[y * 30 + x]; node; node = node->next)
        {
            auto entity = node->entity;
            auto state = *(uint32_t*)(entity + 0x28);
            if (*(uint8_t*)(entity + 0x61) || (!(state & 0x10) && ((state >> 6) & 15) != 2))
                continue;
            QueueEntity(entity);
        }
    }

    void ScanNearbySectors(uintptr_t phase)
    {
        // Only phases included in CRenderer::ms_canPreRender request the extra scan.
        if (!(*(uint32_t*)(phase + 0x8E8) & 0x2000000))
            return;
        auto camera = (const float*)(phase + 0x120); // ScanWorld's viewport camera-to-world translation
        // CWorldScan::ScanWorld already covers the camera cell. Complete the nearest
        // 2x2 block of 50 m sectors in Xenon's order.
        auto fx = camera[0] * 0.02f + 60.0f, fy = camera[1] * 0.02f + 60.0f;
        // The viewport can be invalid during shutdown. Leave room for the neighbor offset.
        if (!(std::abs(fx) < float(INT_MAX) && std::abs(fy) < float(INT_MAX)))
            return;
        auto x = int(std::floor(fx)), y = int(std::floor(fy));
        auto nx = x + (x < int(fx + 0.5f) ? 1 : -1);
        auto ny = y + (y < int(fy + 0.5f) ? 1 : -1);
        AddToPreRenderList(nx, ny, phase);
        AddToPreRenderList(x, ny, phase);
        AddToPreRenderList(nx, y, phase);

        // LOD sectors are 200 m across.
        fx = camera[0] * 0.005f + 15.0f;
        fy = camera[1] * 0.005f + 15.0f;
        x = int(fx);
        y = int(fy);
        // Xenon always takes the negative neighbor on each axis, unlike the HD half-cell test.
        AddToLodPreRenderList(x - 1, y);
        AddToLodPreRenderList(x, y - 1);
        AddToLodPreRenderList(x - 1, y - 1);
    }

    void Init()
    {
        // The repeat and LOD bases come from CRenderer::ConstructPtrList and
        // CRenderer::ScanBigBuildingList respectively.
        const bool legacy = EntityLights::legacy;
        auto scan = hook::pattern(legacy
            ? "F7 80 E8 08 00 00 00 01 00 00 0F 84 ? ? ? ? 80 BB F0 02 00 00 00"
            : "F7 80 E8 08 00 00 00 01 00 00 0F 84 ? ? ? ? 80 BE F0 02 00 00 00");
        auto queue = hook::pattern("56 8B 74 24 08 8B 46 28 A8 10 74 16 A8 20 75 12 6A 10 B9 ? ? ? ? E8 ? ? ? ? 89 30 83 4E 28 20 5E C3");
        auto sector = hook::pattern(legacy
            ? "8B 44 24 04 33 C9 85 C0 0F 9E C1 83 E9 01 23 C8 83 F9 77 7C 05 B9 77 00 00 00"
            : "8B 44 24 04 56 33 F6 85 C0 0F 4F F0 8B 44 24 0C 33 C9 85 C0 0F 4F C8 BA 77 00 00 00");
        auto repeat = hook::pattern(legacy
            ? "8D 3C 80 8B DE 8D 3C BD ? ? ? ? 7C 3D 85 D2 7C 39 83 F9 78 7D 34 83 FA 78 7D 2F 52 51 E8"
            : "8D 04 89 57 8B EE 8D 3C 85 ? ? ? ? 85 DB 78 5F 85 D2 78 5B");
        auto lod = hook::pattern(legacy
            ? "C1 E2 04 2B D0 8B 45 08 8D 04 50 8B 1C 85 ? ? ? ? 85 DB 8D 04 85"
            : "8D 04 48 8B 3C 85 ? ? ? ? 85 FF 0F 84 ? ? ? ? 8B 37");
        CWorld__GetSector = (decltype(CWorld__GetSector))sector.get_first();
        CRenderer__AddEntityToPreRenderList = (decltype(CRenderer__AddEntityToPreRenderList))queue.get_first();
        ms_aRepeatSectors = *repeat.get_first<PtrList*>(legacy ? 8 : 9);
        ms_aLodPtrLists = *lod.get_first<PtrList*>(legacy ? 14 : 6);
        // CRenderer::ScanWorld holds the current phase in EAX between the HD and LOD scans.
        static auto ScanWorldHook = safetyhook::create_mid(scan.get_first(), [](SafetyHookContext& regs)
        {
            ScanNearbySectors(regs.eax);
        });
    }
}

// IV's 35 m allowance for offscreen lights only helps if a render phase finds the fixture.
// With Night Shadows off, IV can miss a lamppost behind the camera even if its pool of light is in view.
// Track exterior fixtures as they stream in and process skipped ones after pre-render, even on camera cuts.
namespace FixtureLights
{
    constexpr float LightRange = 35.0f; // CEntity::ProcessLightsForEntity's offscreen allowance

    enum class InitialAlpha : uint8_t { Native, Opaque, Reset };
    uint32_t lastPreservedFrame = 0;

    struct Fixture
    {
        int32_t handle;
        uintptr_t model;
        float left, right, bottom, top;
        bool processed = false;
        bool modelOnly = false;
        InitialAlpha initialAlpha = InitialAlpha::Native;
        uint8_t step = 0;
        uintptr_t resource = 0;
        uint32_t lastFrame = 0;

        // A new object can go straight from opaque to transparent while its first model
        // is still streaming. An intermediate alpha or a fade after loading belongs to IV.
        void ObserveAlpha(uint8_t alpha, bool loaded)
        {
            if (initialAlpha == InitialAlpha::Opaque)
            {
                if (!loaded && !alpha)
                    initialAlpha = InitialAlpha::Reset;
                else if (loaded || alpha != 255)
                    initialAlpha = InitialAlpha::Native;
            }
            else if (alpha)
                initialAlpha = InitialAlpha::Native;
        }

        void Include(const float* point, float range)
        {
            left = std::min(left, point[0] - range);
            right = std::max(right, point[0] + range);
            bottom = std::min(bottom, point[1] - range);
            top = std::max(top, point[1] + range);
        }
    };

    float* pCameraPosition = nullptr;
    uintptr_t* pGameViewport = nullptr;

    uintptr_t (__thiscall* CBaseModelInfo__Get2dEffect)(uintptr_t, int32_t) = nullptr;
    void (__thiscall* CEntity__TransformIntoWorldSpace)(uintptr_t, float*, const float*) = nullptr;

    float DistanceSquared(const float* position)
    {
        auto dx = position[0] - pCameraPosition[0], dy = position[1] - pCameraPosition[1], dz = position[2] - pCameraPosition[2];
        return dx * dx + dy * dy + dz * dz;
    }

    bool IsNear(const float* position, float range)
    {
        return DistanceSquared(position) <= range * range;
    }

    const float* Position(uintptr_t entity)
    {
        auto matrix = *(uintptr_t*)(entity + 0x20);
        return (const float*)(matrix ? matrix + 0x30 : entity + 0x10);
    }

    float GetBoundCentreAndRadius(uintptr_t entity, float* centre)
    {
        // CEntity::GetBoundCentreAndRadius writes the world centre and returns the radius.
        // CDynamicEntity uses the fragment bounds when available.
        auto getBounds = (float (__thiscall*)(uintptr_t, float*))(*(uintptr_t**)entity)[23];
        return getBounds(entity, centre);
    }

    bool IsSphereVisible(const rage::grcViewport* viewport, const float* position, float radius)
    {
        // Leave clipping to IV if the viewport was popped or belongs to another camera.
        if (!viewport || !IsNear(viewport->mCameraMatrix[3], 0.5f))
            return true;

        for (const auto& plane : viewport->mFrustumClipPlanes)
        {
            if (plane.x * position[0] + plane.y * position[1] + plane.z * position[2] + plane.w < -radius)
                return false;
        }
        return true;
    }

    // A building's origin can be far from its bulbs. Measure the 35 m allowance from each fixed bulb.
    // Keep larger lights while the camera is inside their radius. Beyond it, test the sphere up to twice the radius.
    bool IsLightInRange(const float* position, float radius)
    {
        auto distanceSq = DistanceSquared(position);
        auto range = std::max(LightRange, radius);
        if (distanceSq <= range * range)
            return true;
        if (!(radius > LightRange && distanceSq <= 4.0f * radius * radius))
            return false;

        auto viewport = rage::pCurrentViewport ? rage::GetCurrentViewport() : nullptr;
        return IsSphereVisible(viewport, position, radius);
    }

    // Registration builds search bounds for buildings and dummies. At pre-render, one light admits
    // the whole fixture. IV still checks each light against the view and applies time, room and distance fades.
    bool CheckLights(uintptr_t entity, uintptr_t model, uint32_t count, Fixture* bounds = nullptr)
    {
        bool hasLight = false, hasFixedEffect = false;
        float boneReach = 0.0f;
        for (uint32_t i = 0; i < count; i++)
        {
            auto effect = CBaseModelInfo__Get2dEffect(model, i);
            if (!effect)
                continue;
            auto vtable = *(uintptr_t**)effect;
            auto GetType = (uint8_t (__thiscall*)(uintptr_t))vtable[1];
            auto type = GetType(effect);
            if (type == 18) // Light shafts use the native allowance at the fixture origin.
                hasLight = hasFixedEffect = true;
            if (type != 0) // CLightAttr
                continue;
            auto GetLight = (uint8_t* (__thiscall*)(uintptr_t))vtable[3]; // Non-const C2dEffect::GetLight
            auto attributes = GetLight(effect);
            if (!attributes)
                continue;

            hasLight = true;
            auto offset = (const float*)(effect + 4); // C2dEffect position
            auto radius = *(float*)(attributes + 56); // CLightAttr falloff
            auto bone = *(int32_t*)(attributes + 104); // CLightAttr bone tag
            if (bone != -1 && bone != 0)
            {
                // The sum of absolute offsets bounds the bulb's distance from the bone under any rotation.
                // Leave the current pose and broken parts to IV.
                boneReach = std::max(boneReach, radius + std::abs(offset[0]) + std::abs(offset[1]) + std::abs(offset[2]));
                continue;
            }

            // Unbound (-1) and root (0) lights use the fixture transform.
            hasFixedEffect = true;
            alignas(16) float local[4] = { offset[0], offset[1], offset[2] }, world[4];
            CEntity__TransformIntoWorldSpace(entity, world, local);
            if (bounds)
                bounds->Include(world, radius > LightRange ? 2.0f * radius : LightRange);
            else if (IsLightInRange(world, radius))
                return true;
        }

        // Extending the range of a mixed fixture would also bring back its fixed lights or shafts.
        if (hasFixedEffect || boneReach <= 0.0f)
            return bounds && hasLight;

        auto drawDistance = *(float*)(entity + 0x50); // Placement override or model draw distance
        if (!std::isfinite(drawDistance) || drawDistance <= LightRange)
            return bounds != nullptr;
        if (bounds)
        {
            bounds->Include(Position(entity), drawDistance);
            return true;
        }

        // Beyond 35 m require a drawable and nonzero alpha. Exclude interiors and phase-restricted fixtures.
        if (!*(uintptr_t*)(entity + 0x34) || !*(uint8_t*)(entity + 0x63) ||
            (*(uint32_t*)(entity + 0x24) & 0x80000C0) || !IsNear(Position(entity), drawDistance))
            return false;

        alignas(16) float centre[4];
        auto radius = GetBoundCentreAndRadius(entity, centre);
        if (!(radius > 0.0f) || !std::isfinite(radius) || !*pGameViewport)
            return true;
        // CViewport embeds the scene grcViewport at +0x10.
        return IsSphereVisible((rage::grcViewport*)(*pGameViewport + 0x10), centre, radius + boneReach);
    }

    uintptr_t ModelResource(uintptr_t model)
    {
        if (auto drawable = *(uintptr_t*)(model + 8))
            return drawable;
        auto data = *(uintptr_t*)(model + 0xC);
        return data ? *(uintptr_t*)data : 0;
    }

    bool CanPreserveAlpha(uintptr_t entity)
    {
        auto distance = *(float*)(entity + 0x50);
        return distance > 0.0f && IsNear(Position(entity), distance);
    }

    bool LodBlocksDetailLights(uintptr_t entity, bool embedded)
    {
        auto lod = *(uintptr_t*)(entity + 0x4C);
        if (!lod)
            return false;

        // Leave the crossfade to CEntity::PreRender when the LOD has its own lights.
        auto flags = *(uint32_t*)(lod + 0x24);
        if (embedded && (flags & 0x800000))
            return true;

        // Even an unlit LOD can be selected while the detailed model still has full alpha.
        if (!(flags & 0x20) || *(uint8_t*)(lod + 0x63) != 255)
            return false;

        auto mask = *CRenderer::ms_canPreRender & *(uint32_t*)(entity + 8) & *(uint32_t*)(lod + 8);
        if (flags & 0xC0)
            mask &= ~*(uint32_t*)(lod + 0xC);
        return mask != 0;
    }

    bool CanShowEmbeddedLights(uintptr_t entity, uintptr_t model)
    {
        // CEntity::PreRender clamps the light fade to zero when model +0x5C is zero.
        return *(uint32_t*)(model + 0x5C) && !LodBlocksDetailLights(entity, true) &&
            !EntityLights::CPortal__GetNoExteriorLights();
    }

    // A lamppost can switch between a dummy and an object as it streams. Index the fixture list
    // by pool slot and check the handle's generation before reading the entity.
    struct FixturePool
    {
        CPool<void*>* pool = nullptr;
        uint8_t* storage = nullptr;
        std::vector<int32_t> indices;
        std::vector<Fixture> fixtures;

        void Bind(CPool<void*>* current)
        {
            auto data = current ? current->m_aStorage : nullptr;
            auto size = current ? current->GetSize() : 0;
            if (pool == current && storage == data && int32_t(indices.size()) == size)
                return;
            pool = current;
            storage = data;
            indices.assign(size, -1);
            fixtures.clear();
        }

        int32_t Slot(uintptr_t entity) const
        {
            if (!storage || pool->m_nStorageSize <= 0)
                return -1;
            auto offset = entity - uintptr_t(storage);
            auto slot = offset / pool->m_nStorageSize;
            return slot < indices.size() && offset == slot * pool->m_nStorageSize ? int32_t(slot) : -1;
        }

        Fixture* Find(int32_t handle)
        {
            auto slot = handle >> 8;
            if (slot < 0 || slot >= int32_t(indices.size()) || indices[slot] < 0)
                return nullptr;
            auto& fixture = fixtures[indices[slot]];
            return fixture.handle == handle ? &fixture : nullptr;
        }

        void Remove(int32_t index)
        {
            auto slot = fixtures[index].handle >> 8;
            fixtures[index] = fixtures.back();
            indices[fixtures[index].handle >> 8] = index;
            indices[slot] = -1;
            fixtures.pop_back();
        }

        void Update(uintptr_t entity, bool add)
        {
            auto slot = Slot(entity);
            if (slot < 0)
                return;
            Fixture previous{};
            if (indices[slot] >= 0)
            {
                previous = fixtures[indices[slot]];
                Remove(indices[slot]);
            }
            if (!add || uintptr_t(pool->GetSlot(slot)) != entity)
                return;
            auto flags = *(uint32_t*)(entity + 0x24);
            if (flags & 0x8000000)
                return;
            bool early = !(flags & 0x800000);
            if (early && (pool != CObject::GetObjectsPool() || (flags & 0x120) != 0x20 ||
                *(uintptr_t*)(entity + 0x34) || !(*(uint32_t*)(entity + 0x28) & 0x10)))
                return;

            auto model = EntityLights::ModelInfo(entity);
            if (!model)
                return;
            auto p = Position(entity);
            Fixture fixture{ pool->GetIndex((void*)entity), model, p[0], p[0], p[1], p[1] };
            fixture.Include(p, LightRange);
            fixture.modelOnly = early;
            bool same = previous.handle == fixture.handle && previous.model == model;
            if (early)
            {
                if (same && previous.modelOnly)
                    fixture = previous;
                else if (!same && *(uint8_t*)(entity + 0x63) == 255 && !ModelResource(model))
                    fixture.initialAlpha = InitialAlpha::Opaque;
            }
            else
            {
                if (!CheckLights(entity, model, EntityLights::CBaseModelInfo__GetNum2dEffects((void*)model), &fixture))
                    return;
                if (same && previous.initialAlpha == InitialAlpha::Reset && previous.resource)
                {
                    fixture.initialAlpha = previous.initialAlpha;
                    fixture.resource = previous.resource;
                    fixture.step = previous.step;
                    fixture.lastFrame = previous.lastFrame;
                }
            }
            indices[slot] = int32_t(fixtures.size());
            fixtures.push_back(fixture);
        }

        // A streamed model can supply embedded lights before IV creates its drawable.
        bool UpdateModel(Fixture& fixture, uintptr_t entity)
        {
            auto flags = *(uint32_t*)(entity + 0x24);
            if ((flags & 0x88001E0) != 0x20 || *(uintptr_t*)(entity + 0x34) || !(*(uint32_t*)(entity + 0x28) & 0x10))
                return false;

            auto model = fixture.model;
            auto resource = ModelResource(model);
            fixture.ObserveAlpha(*(uint8_t*)(entity + 0x63), resource != 0);
            if (resource == fixture.resource)
                return true;
            if (fixture.resource)
                fixture.initialAlpha = InitialAlpha::Native;
            fixture.resource = resource;
            if (!resource)
                return true;

            // Only check the model if its resource adds effects beyond the count at +0x5A.
            auto count = EntityLights::CBaseModelInfo__GetNum2dEffects((void*)model);
            return count > *(uint8_t*)(model + 0x5A) && CheckLights(entity, model, count, &fixture);
        }

        void Process(bool movable)
        {
            auto x = pCameraPosition[0], y = pCameraPosition[1];
            for (int32_t i = 0; i < int32_t(fixtures.size());)
            {
                auto& fixture = fixtures[i];
                // Objects can move without a drawable change. Buildings and dummies keep fixed bounds.
                if (std::exchange(fixture.processed, false) ||
                    (!movable && (x < fixture.left || x > fixture.right || y < fixture.bottom || y > fixture.top)))
                {
                    ++i;
                    continue;
                }
                auto entity = uintptr_t(pool->GetAt(fixture.handle));
                if (!entity || EntityLights::ModelInfo(entity) != fixture.model ||
                    (fixture.modelOnly && !UpdateModel(fixture, entity)))
                {
                    Remove(i);
                    continue;
                }
                ++i;

                // Interior lights go through their rooms. The camera's room must allow exterior lights.
                float fade;
                if (fixture.modelOnly)
                {
                    if (!fixture.resource || !CanShowEmbeddedLights(entity, fixture.model))
                        continue;
                    auto alpha = *(uint8_t*)(entity + 0x63);
                    if (!alpha && (fixture.initialAlpha != InitialAlpha::Reset || !CanPreserveAlpha(entity)))
                        continue;
                    fade = alpha ? float(alpha) / 255.0f : 1.0f;
                }
                else if (!EntityLights::GetLightFade((uint8_t*)entity, false, fade) || LodBlocksDetailLights(entity, false))
                    continue;

                if (!IsNear(Position(entity), LightRange) && !CheckLights(entity, fixture.model,
                    EntityLights::CBaseModelInfo__GetNum2dEffects((void*)fixture.model)))
                    continue;

                if (fixture.modelOnly && fixture.initialAlpha == InitialAlpha::Reset)
                    lastPreservedFrame = fixture.lastFrame = *CTimer::m_frameCount;
                EntityLights::CEntity__ProcessLightsForEntity((void*)entity, fade);
            }
        }
    };
    FixturePool buildings, objects, dummies;

    FixturePool* GetPool(uintptr_t entity)
    {
        switch ((*(uint32_t*)(entity + 0x28) >> 6) & 0xF)
        {
        case 1: return &buildings;
        case 4: return &objects;
        case 5: return &dummies;
        default: return nullptr;
        }
    }

    struct Change
    {
        FixturePool* pool;
        uintptr_t entity;
        bool add;
    };
    std::mutex changeLock;
    std::vector<Change> pending, changes;
    std::vector<std::pair<FixturePool*, int32_t>> processed;

    void BindPools()
    {
        buildings.Bind(*EntityLights::pBuildingPool);
        objects.Bind(CObject::GetObjectsPool());
        dummies.Bind(*EntityLights::pDummyPool);
    }

    // Resolve changes on the pre-render thread. Objects can acquire embedded lights
    // before CEntity::CreateDrawable sets the entity's light flag.
    void QueueChange(uintptr_t entity, bool add)
    {
        if (auto pool = GetPool(entity))
        {
            std::scoped_lock lock(changeLock);
            pending.push_back({ pool, entity, add });
        }
    }

    // Keep the light steady through CRenderer::ProcessAlphaOnList's 16/255 fade-in.
    // Leave the entity's own alpha unchanged.
    void ContinueLight(Fixture& fixture, uintptr_t entity, float& fade)
    {
        auto alpha = *(uint8_t*)(entity + 0x63);
        auto now = uint32_t(*CTimer::m_frameCount);
        auto elapsed = now - fixture.lastFrame;
        if (!alpha || elapsed > 1 || alpha != fixture.step + 16 * elapsed ||
            std::abs(fade - float(alpha) / 255.0f) > 0.00001f ||
            (*(uint32_t*)(entity + 0x24) & 0x88001E0) != 0x800020 || !(*(uint32_t*)(entity + 0x28) & 0x10) ||
            ModelResource(fixture.model) != fixture.resource ||
            !CanPreserveAlpha(entity) || !CanShowEmbeddedLights(entity, fixture.model))
        {
            fixture.initialAlpha = InitialAlpha::Native;
            return;
        }
        fixture.step = alpha;
        lastPreservedFrame = fixture.lastFrame = now;
        fade = 1.0f;
    }

    void NoteProcessed(uintptr_t entity, float& fade)
    {
        auto list = GetPool(entity);
        if (!list)
            return;
        if (processed.empty())
            BindPools();
        if (list->Slot(entity) < 0)
            return;

        // A slot can be reused between the native visit and the end of pre-render.
        auto handle = list->pool->GetIndex((void*)entity);
        processed.emplace_back(list, handle);
        if (list != &objects || uint32_t(*CTimer::m_frameCount) - lastPreservedFrame > 1 || !*(uintptr_t*)(entity + 0x34))
            return;

        auto fixture = objects.Find(handle);
        if (fixture && fixture->initialAlpha == InitialAlpha::Reset && fixture->resource &&
            EntityLights::ModelInfo(entity) == fixture->model)
            ContinueLight(*fixture, entity, fade);
    }

    // A shared LOD can stay visible for another child. Suppress a duplicate only when
    // the corresponding detail light has reached the scene list at full strength.
    struct LinkedLight
    {
        uintptr_t owner; // Only shared LODs without shafts can lose their light.
        uintptr_t lod;
        uintptr_t slod;
        rage::CLightSource* record;
    };

    thread_local uintptr_t currentEntity = 0;
    thread_local std::vector<LinkedLight> linkedLights;
    thread_local uint32_t linkedFrame = 0;

    void CollectLinkedLight(rage::CLightSource* record)
    {
        if (!record)
            return;

        if (linkedFrame != *CTimer::m_frameCount)
        {
            linkedLights.clear();
            linkedFrame = *CTimer::m_frameCount;
        }

        // CLights::AddSceneLightOrdered can replace an earlier entry when the list fills.
        for (auto& light : linkedLights)
        {
            if (light.record == record)
            {
                light = linkedLights.back();
                linkedLights.pop_back();
                break;
            }
        }

        // CEntity::ProcessLightsForEntity uses the entity address plus the effect index as the source.
        auto owner = currentEntity;
        if (!owner || EntityLights::fullStrengthSource - owner >= 256 ||
            record->mShadowTrackingID || record->mInteriorIndex != -1 ||
            record->mIntensity <= 0.0f || *(uint8_t*)(owner + 0x63) != 255)
            return;

        // A detailed model and its SLOD can both submit lights while the intermediate LOD is absent.
        auto lod = *(uintptr_t*)(owner + 0x4C);
        auto slod = lod ? *(uintptr_t*)(lod + 0x4C) : 0;
        if (*(uint8_t*)(owner + 0x61) <= 1 || record->mVolumeIntensity > 0.0f)
            owner = 0;
        if (!owner && !lod)
            return;
        linkedLights.push_back({ owner, lod, slod, record });
    }

    void ResolveLinkedLights()
    {
        currentEntity = 0;
        if (linkedFrame == *CTimer::m_frameCount)
        {
            for (const auto& parent : linkedLights)
            {
                if (!parent.owner)
                    continue;
                auto& a = *parent.record;

                for (const auto& child : linkedLights)
                {
                    if (child.record == parent.record || (child.lod != parent.owner && child.slod != parent.owner))
                        continue;
                    auto& b = *child.record;
                    if (a.mType != b.mType || a.mRoomIndex != b.mRoomIndex || a.mRadius != b.mRadius)
                        continue;

                    // Bulbs on the two models can be offset by up to a metre.
                    auto x = a.mPosition.x - b.mPosition.x;
                    auto y = a.mPosition.y - b.mPosition.y;
                    auto z = a.mPosition.z - b.mPosition.z;
                    if (x * x + y * y + z * z <= 1.0f)
                    {
                        a.mIntensity = 0.0f;
                        break;
                    }
                }
            }
        }
        linkedLights.clear();
    }

    void ProcessSkipped()
    {
        if (processed.empty())
            BindPools();
        {
            std::scoped_lock lock(changeLock);
            changes.swap(pending);
        }
        for (const auto& change : changes)
            change.pool->Update(change.entity, change.add);
        // Release the initial world load's allocation. Keep the small queues for normal streaming.
        if (changes.size() > buildings.indices.size() + objects.indices.size() + dummies.indices.size())
            std::vector<Change>().swap(changes);
        else
            changes.clear();

        // Mark visits after registration so a fixture added this frame cannot be submitted twice.
        for (auto [list, handle] : processed)
        {
            if (auto fixture = list->Find(handle))
                fixture->processed = true;
        }
        buildings.Process(false);
        objects.Process(true);
        dummies.Process(false);
        processed.clear();
    }

    void Init()
    {
        auto add = hook::pattern("56 8B 74 24 08 8B CE 89 35 ? ? ? ? E8 ? ? ? ? 84 C0 75 ? 8B 06 8B");
        auto remove = hook::pattern("F7 46 24 00 00 00 08 8B 06");
        auto create = hook::pattern("88 ? 5B 8B CF E8 ? ? ? ? 85 C0 7F 13 F6 47 5B 40 75 0D 6A 12 8B CF E8 ? ? ? ? 85 C0 7E 07 81 4E 24 00 00 80 00");
        auto beforePush = hook::pattern("84 C0 74 0D F3 0F 10 05 ? ? ? ? F3 0F 11 04 24 E8 ? ? ? ? 83 3D");

        // Coronas::Push reads the same scene viewport as CLights::AddSceneLight, even after
        // pre-render has popped the current viewport.
        auto push = (uint8_t*)injector::GetBranchDestination(beforePush.get_first(17)).as_int();
        pGameViewport = *(uintptr_t**)(push + (EntityLights::legacy ? 0x13 : 0x11));

        // CWorld::Add (exterior path), CWorld::Remove and CEntity::CreateDrawable all
        // hold the entity in ESI. The drawable can arrive after the entity joins the world.
        static auto WorldAddHook = safetyhook::create_mid(add.get_first(0x16), [](SafetyHookContext& regs)
        {
            if ((*(uint32_t*)(regs.esi + 0x24) & 0x800000) || GetPool(regs.esi) == &objects)
                QueueChange(regs.esi, true);
        });
        static auto WorldRemoveHook = safetyhook::create_mid(remove.get_first(), [](SafetyHookContext& regs)
        {
            QueueChange(regs.esi, false);
        });
        static auto CreateDrawableHook = safetyhook::create_mid(create.get_first(0x21), [](SafetyHookContext& regs)
        {
            QueueChange(regs.esi, true);
        });

        // CEntity::ProcessLightsForEntity receives the entity in ECX and its fade at [ESP+4].
        static auto ProcessLightsHook = safetyhook::create_mid(EntityLights::CEntity__ProcessLightsForEntity, [](SafetyHookContext& regs)
        {
            if (!EntityLights::gatheringShadows)
            {
                currentEntity = regs.ecx;
                NoteProcessed(regs.ecx, *(float*)(regs.esp + 4));
            }
        });

        // Submit skipped fixtures in CVisualEffects::UpdateAfterPreRender before Coronas::Push
        // publishes and clears the list, so their coronas do not carry into the next frame.
        static auto BeforeCoronaPushHook = safetyhook::create_mid(beforePush.get_first(17), [](SafetyHookContext&)
        {
            ProcessSkipped();
            ResolveLinkedLights();
        });

        CRenderPhaseDeferredLighting_LightsToScreen::OnAfterCopyLight() += CollectLinkedLight;
    }
}

namespace OffscreenVehicleLights
{
    uint8_t (__thiscall* CVehicle__GetVehicleLightsStatus)(uintptr_t) = nullptr;

    bool ShouldProcess(uintptr_t vehicle)
    {
        // Legacy CVehicle has 0x50 extra bytes before the vehicle-specific fields.
        auto fields = vehicle + (EntityLights::legacy ? 0x50 : 0);
        auto type = *(uint32_t*)(fields + 0x1304);
        if (type != VEHICLETYPE_AUTOMOBILE && type != VEHICLETYPE_BIKE)
            return false;
        auto matrix = *(uintptr_t*)(vehicle + 0x20);
        auto render = *(uintptr_t*)(vehicle + 0x34);
        if (!matrix || !render || !*(uintptr_t*)(render + 4) || !EntityLights::ModelInfo(vehicle))
            return false;

        // The front of a bus or truck can still be within 50 m after its origin leaves the search.
        auto position = (const float*)(matrix + 0x30);
        if (!FixtureLights::IsNear(position, 50.0f))
        {
            alignas(16) float centre[4];
            auto radius = FixtureLights::GetBoundCentreAndRadius(vehicle, centre);
            if (radius <= 0.0f || !std::isfinite(radius) || !FixtureLights::IsNear(centre, 50.0f + radius))
                return false;
        }

        // Keep traffic's light state current within 20 m. Farther away, only update active sources.
        // CVehicle::DoVehicleLights still handles damage, distance fades and individual light culling.
        if ((void*)vehicle == FindPlayerVehicle(0))
            return false;
        if (FixtureLights::IsNear(position, 20.0f))
            return true;

        auto lights = *(uint8_t*)(fields + 0x10C2) & 3; // 1 forces off, 2 forces on
        if (lights == 2 || (*(uint8_t*)(fields + 0xF1E) & 0x20)) // Forced on or siren
            return true;
        if (!(*(uint8_t*)(fields + 0xF14) & 8)) // Engine off
            return false;
        if (*(uint32_t*)(fields + 0xF2C) > *CTimer::m_snTimeInMilliseconds || (*(uint8_t*)(fields + 0xF19) & 2))
            return true;

        // The stored light bit isn't updated while the vehicle is skipped.
        return lights != 1 && ((*(uint8_t*)(fields + 0xF15) & 1) || CVehicle__GetVehicleLightsStatus(vehicle));
    }
}

// TV videos are Bink movies that Bink decodes straight into the textures shown on the screen. The game gives Bink the
// pointers from one lock of each texture when the movie opens; each frame it locks only the textures of the frame being
// decoded and never hands Bink the new pointers. Bink also reads the previous frame, from textures that aren't locked.
// That works only while a texture's pixels stay at one address: with -managed (Direct3D keeps the pixels) under DXVK
// or wined3d, or with the texture copies of memory.ixx (mapped only while locked), Bink writes and reads memory that is
// gone and the game crashes in binkw32 when a TV shows. Every frame's textures are locked while Bink decodes, and Bink
// gets the pointers of these locks.
namespace BinkFrameBuffers
{
    // BINKFRAMEBUFFERS: TotalFrames, YABufferWidth, YABufferHeight, cRcBBufferWidth, cRcBBufferHeight, FrameNum, then per
    // frame the Y, cR, cB and A planes, each { Allocate, Buffer, BufferPitch }
    constexpr ptrdiff_t TotalFramesOffset = 0x00;
    constexpr ptrdiff_t FrameNumOffset = 0x14;
    constexpr ptrdiff_t FramesOffset = 0x18;
    constexpr ptrdiff_t FrameSize = 0x30;
    constexpr ptrdiff_t PlaneSize = 0x0C;
    constexpr int32_t nPlanes = 4;

    // The movie: Bink handle, its frame buffers, the textures (4 per frame), their count, the lock of each texture
    constexpr ptrdiff_t FrameBuffersOffset = 0x04;
    constexpr ptrdiff_t TexturesOffset = 0x08;
    constexpr ptrdiff_t LocksOffset = 0x10;
    constexpr ptrdiff_t LockSize = 0x20;      // grcTextureLock: MipLevel, Base, Pitch, ...

    ptrdiff_t LockSlot = 0;                   // grcTexture vtable: lock, unlock right after it
    bool bLockTakesFlags = false;

    std::vector<uint8_t> Locks;
    std::vector<uintptr_t> Locked;

    void* Texture(uintptr_t movie, int32_t index)
    {
        return reinterpret_cast<void**>(*reinterpret_cast<uintptr_t*>(movie + TexturesOffset))[index];
    }

    void Lock(void* texture, void* lock)
    {
        auto fn = (*reinterpret_cast<void***>(texture))[LockSlot];
        if (bLockTakesFlags)
            reinterpret_cast<bool(__thiscall*)(void*, int32_t, int32_t, void*, int32_t)>(fn)(texture, 0, 0, lock, 3);
        else
            reinterpret_cast<bool(__thiscall*)(void*, int32_t, int32_t, void*)>(fn)(texture, 0, 0, lock);
    }

    void Unlock(void* texture, void* lock)
    {
        auto fn = (*reinterpret_cast<void***>(texture))[LockSlot + 1];
        reinterpret_cast<void(__thiscall*)(void*, void*)>(fn)(texture, lock);
    }

    // After the game locked the textures of the frame about to be decoded (into the movie's first 4 locks)
    void LockAll(uintptr_t movie)
    {
        auto fb = *reinterpret_cast<uintptr_t*>(movie + FrameBuffersOffset);
        auto nFrames = *reinterpret_cast<int32_t*>(fb + TotalFramesOffset);
        auto next = *reinterpret_cast<int32_t*>(fb + FrameNumOffset) + 1;
        if (next >= nFrames)
            next = 0;

        Locks.resize(size_t(nFrames) * nPlanes * LockSize);
        Locked.clear();
        for (int32_t frame = 0; frame < nFrames; frame++)
        {
            for (int32_t plane = 0; plane < nPlanes; plane++)
            {
                auto texture = Texture(movie, frame * nPlanes + plane);
                if (!texture)
                    continue;

                uint8_t* lock = nullptr;
                if (frame == next)
                    lock = reinterpret_cast<uint8_t*>(*reinterpret_cast<uintptr_t*>(movie + LocksOffset) + plane * LockSize);
                else
                {
                    lock = &Locks[(frame * nPlanes + plane) * LockSize];
                    std::fill_n(lock, LockSize, 0);
                    Lock(texture, lock);
                    Locked.push_back(frame * nPlanes + plane);
                }

                auto bink = fb + FramesOffset + frame * FrameSize + plane * PlaneSize;
                if (*reinterpret_cast<int32_t*>(bink))
                {
                    *reinterpret_cast<uintptr_t*>(bink + 4) = *reinterpret_cast<uintptr_t*>(lock + 4);
                    *reinterpret_cast<uint32_t*>(bink + 8) = *reinterpret_cast<uint32_t*>(lock + 8);
                }
            }
        }
    }

    // After the game unlocked its textures
    void UnlockAll(uintptr_t movie)
    {
        for (auto index : Locked)
            Unlock(Texture(movie, index), &Locks[index * LockSize]);
        Locked.clear();
    }
}

// The audio engine's submixes each have a lock. The mixing thread takes a submix's lock and then those of its inputs;
// connecting an input takes the input's lock and then the lock of the submix it goes into. When an effect chain is
// made while the mixing thread is at the same two submixes, each thread holds the lock the other waits for: the game
// stays on its loading screen forever (seen at start, in the audio engine's init). Both paths take one common lock
// first, so one of them finishes before the other starts.
namespace AudioSubmixLocks
{
    CRITICAL_SECTION Lock;

    SafetyHookInline shConnect = {};
    int __fastcall Connect(void* submix, void* edx, void* input)
    {
        EnterCriticalSection(&Lock);
        auto ret = shConnect.unsafe_fastcall<int>(submix, edx, input);
        LeaveCriticalSection(&Lock);
        return ret;
    }

    SafetyHookInline shMix = {};
    int __fastcall Mix(void* submix, void* edx, void* out, int32_t samples, void* buffer)
    {
        EnterCriticalSection(&Lock);
        auto ret = shMix.unsafe_fastcall<int>(submix, edx, out, samples, buffer);
        LeaveCriticalSection(&Lock);
        return ret;
    }
}

namespace VehicleHorn
{
    bool (__thiscall* GetHornState)(uintptr_t audioEntity) = nullptr;

    bool __fastcall GetHornStateUnlessWrecked(uintptr_t audioEntity)
    {
        constexpr ptrdiff_t VehicleOffset = 0x820; // audVehicleAudioEntity
        constexpr ptrdiff_t StatusOffset = 0x28;   // CEntity
        constexpr uint32_t StatusMask = 0x7C00;    // status, bits 10-14
        constexpr uint32_t Wrecked = 3 << 10;

        auto vehicle = *reinterpret_cast<const uintptr_t*>(audioEntity + VehicleOffset);
        auto status = *reinterpret_cast<const uint32_t*>(vehicle + StatusOffset) & StatusMask;
        return status != Wrecked && GetHornState(audioEntity);
    }

    void Install()
    {
        // audVehicleAudioEntity::UpdateHornAndSiren calls GetHornState for fresh requests. Replay can use the cached state.
        void* call = nullptr;
        auto pattern = hook::pattern("8B CF E8 ? ? ? ? 8A C8 88 8F 41 0B 00 00 EB ? 8A 8F 41 0B 00 00");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            call = pattern.get_first(2);
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            call = hook::get_pattern("8B CE E8 ? ? ? ? 88 86 41 0B 00 00 EB 06 8A 86 41 0B 00 00", 2);

        // The native update calls rage::audSound::StopAndForget when a held horn's request goes false.
        GetHornState = (decltype(GetHornState))injector::GetBranchDestination(call).as_int();
        injector::MakeCALL(call, GetHornStateUnlessWrecked, true);
    }
}

class Fixes
{
public:
    Fixes()
    {
        FusionFix::onInitEvent() += []()
        {
            DrawListEnd::Install();
            InstallGrassInstances();

            auto pattern = hook::pattern("83 EC 08 53 55 8B D9 56 57 8D 83 5C 04 00 00 50 8D 4C 24 14 E8 ? ? ? ? 83 BB 48 04 00 00 08");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                InitializeCriticalSection(&AudioSubmixLocks::Lock);
                AudioSubmixLocks::shConnect = safetyhook::create_inline(pattern.get_first(0), AudioSubmixLocks::Connect);
                pattern = hook::pattern("83 EC 08 53 8B 5C 24 14 55 56 8B F1 57 80 BE 59 04 00 00 00");
                AudioSubmixLocks::shMix = safetyhook::create_inline(pattern.get_first(0), AudioSubmixLocks::Mix);
            }

            // Bink frame buffers: the game's lock call in its per-frame loop gives the vtable slot and the arguments
            pattern = hook::pattern("8B 11 6A 03 03 C7 50 6A 00 6A 00 FF 52 4C");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                BinkFrameBuffers::LockSlot = 0x4C / 4;
                BinkFrameBuffers::bLockTakesFlags = true;
            }
            else
            {
                pattern = hook::pattern("8B 40 4C 6A 03 03 D7 52 6A 00 6A 00 FF D0");
                if (!pattern.empty()) // 1.0.8.0, 1.1.3.0
                {
                    BinkFrameBuffers::LockSlot = 0x4C / 4;
                    BinkFrameBuffers::bLockTakesFlags = true;
                }
                else // 1.0.7.0, 1.1.2.0
                {
                    pattern = hook::pattern("8B 40 48 03 D7 52 6A 00 6A 00 FF D0");
                    pattern.get_first(0);
                    BinkFrameBuffers::LockSlot = 0x48 / 4;
                    BinkFrameBuffers::bLockTakesFlags = false;
                }
            }

            // Movie in esi: after the lock loop, before BinkDoFrame; after the unlock loop
            pattern = find_pattern("81 FF 80 00 00 00 7C ? FF 36 8B 3D", "81 FF 80 00 00 00 7C ? 8B 0E 8B 3D");
            static auto BinkLockHook = safetyhook::create_mid(pattern.get_first(8), [](SafetyHookContext& regs)
            {
                BinkFrameBuffers::LockAll(regs.esi);
            });
            pattern = hook::pattern("81 FF 80 00 00 00 7C ? 5F 5D C6 46 60 01");
            static auto BinkUnlockHook = safetyhook::create_mid(pattern.get_first(8), [](SafetyHookContext& regs)
            {
                BinkFrameBuffers::UnlockAll(regs.esi);
            });
        };

        FusionFix::onInitEventAsync() += []()
        {
            VehicleHorn::Install();

            SettingsReader reader;

            // [MAIN]
            int nAimingZoomFix = reader.ReadInteger("MAIN", "AimingZoomFix", 1);
            bool bRecoilFix = reader.ReadInteger("MAIN", "RecoilFix", 1) != 0;

            // [MISC]
            bool bDefaultCameraAngleInTLaD = reader.ReadInteger("MISC", "DefaultCameraAngleInTLaD", 1) != 0;
            bool bPedDeathAnimFixFromTBoGT = reader.ReadInteger("MISC", "PedDeathAnimFixFromTBoGT", 1) != 0;
            bool bDisableCameraCenteringInCover = reader.ReadInteger("MISC", "DisableCameraCenteringInCover", 1) != 0;
            bool bAlwaysDisplayHealthOnReticle = reader.ReadInteger("MISC", "AlwaysDisplayHealthOnReticle", 1) != 0;
            int bFixHelicopterSearchlights = reader.ReadInteger("MISC", "FixHelicopterSearchlights", 1);

            int nMenuEnteringDelay = std::clamp(reader.ReadInteger("MISC", "MenuEnteringDelay", 0), 20, 400);
            int nMenuExitingDelay = std::clamp(reader.ReadInteger("MISC", "MenuExitingDelay", 0), 0, 800);
            int nMenuAccessDelayOnStartup = std::clamp(reader.ReadInteger("MISC", "MenuAccessDelayOnStartup", 0), 300, 3000);
            nRadarZoomDelay = std::clamp(reader.ReadInteger("MISC", "RadarZoomDelay", 3000), 0, 60000);

            // Fix weapon zoom states in TBoGT
            if (nAimingZoomFix)
            {
                auto pattern = find_pattern("83 3D ? ? ? ? 02 75 ? 8A C1 32 05", "83 3D ? ? ? ? 02 75 ? 8A D0 32 15");
                static auto byte_103C111 = *pattern.get_first<uint8_t*>(13);

                // If 2 or higher, remove the episode ID check and allow the fixed feature to work in other episodes
                if (nAimingZoomFix > 1)
                {
                    injector::MakeNOP(pattern.get_first(7), 2, true);
                }
                // If -1 or lower, disable the feature in TBoGT
                else if (nAimingZoomFix < 0)
                {
                    injector::WriteMemory<uint8_t>(pattern.get_first(7), 0xEB, true); // jnz --> jmp
                }

                // Default the weapon zoom state to 0, used to be always forced to 1 (In TBoGT only)
                pattern = hook::pattern("C6 05 ? ? ? ? ? 74 ? 83 3D ? ? ? ? ? 75 ? 80 3D");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint8_t>(pattern.get_first(6), 0, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("88 1D ? ? ? ? 74 ? 39 1D");
                    injector::WriteMemory<uint8_t>(pattern.get_first(1), 0x25, true);
                }

                pattern = hook::pattern("80 8E ? ? ? ? ? EB ? 84 D2 74 ? 8A 81");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 7, true);
                    static auto AimZoomHook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(uint8_t*)(regs.esi + 0x200) |= 1;
                        *byte_103C111 = 1;
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("08 9E ? ? ? ? E9");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto AimZoomHook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(uint8_t*)(regs.esi + 0x200) |= 1;
                        *byte_103C111 = 1;
                    });
                }

                pattern = hook::pattern("80 A6 ? ? ? ? ? EB ? 81 C1");
                injector::MakeNOP(pattern.get_first(0), 7, true);
                static auto AimZoomHook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    *(uint8_t*)(regs.esi + 0x200) &= 0xFE;
                    *byte_103C111 = 0;
                });

                pattern = find_pattern("88 8E ? ? ? ? 84 DB", "88 8E ? ? ? ? 80 7C 24");
                injector::MakeNOP(pattern.get_first(0), 6, true);
                static auto AimZoomHook3 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    *(uint8_t*)(regs.esi + 0x200) = regs.ecx & 0xFF;
                    *byte_103C111 = *(uint8_t*)(regs.esi + 0x200);
                });
            }

            // Fix nerfed weapon recoil on mouse
            // NOTE: This still isn't enough to bring it to par with the gamepad path it seems, Xbox code also seems entirely different.
            if (bRecoilFix)
            {
                auto pattern = hook::pattern("F3 0F 59 05 ? ? ? ? EB ? E8 ? ? ? ? 84 C0");
                injector::MakeNOP(pattern.get_first(0), 8, true);
                static auto CWeapon__DoAccuracy_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    regs.xmm0.f32[0] *= 0.65f;
                });
            }

            // Disable the different camera offset on bikes in TLAD
            if (bDefaultCameraAngleInTLaD)
            {
                auto pattern = hook::pattern("0F 44 C2 89 01 B0 ? C2 ? ? 8B 4C 24");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 5, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("C7 00 ? ? ? ? B0 ? C2 ? ? 8B 44 24 ? C7 00 ? ? ? ? 83 3D");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                }
            }

            // Disable the legacy 3D-era death animation played after an enemy falls and dies from a melee counter attack (TBoGT exclusive fix enabled for all episodes)
            if (bPedDeathAnimFixFromTBoGT)
            {
                auto pattern = hook::pattern("75 ? 80 7B ? ? 75 ? 51");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 2, true); // jnz --> nop
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("75 ? 80 7F ? ? 75 ? D9 EE");
                    injector::MakeNOP(pattern.get_first(0), 2, true); // jnz --> nop
                }
            }

            // Keep the previous camera pitch when starting free aim with the mouse.
            {
                auto pattern = hook::pattern("0F 2F 0D ? ? ? ? 0F 86 ? ? ? ? C7 86 18 02 00 00 00 00 00 00");
                if (!pattern.empty() && pattern.size() == 2)
                {
                    auto KeepPitch = [](SafetyHookContext& regs)
                    {
                        // CControl + 0x328D keeps the input mode when the mouse stops moving.
                        constexpr uint32_t FLAG_CF = 1u << 0;
                        const auto control = CPlayerPed::GetControlFromPlayer(regs.edi);
                        if (control && *(uint8_t*)(control + 0x328D))
                            regs.eflags |= FLAG_CF; // Take the JBE past the reset to the horizon.
                    };
                    static auto FollowPedPitchHook = safetyhook::create_mid(pattern.get(0).get<void>(7), KeepPitch);
                    static auto VehiclePitchHook = safetyhook::create_mid(pattern.get(1).get<void>(7), KeepPitch);
                }
            }

            // Disable the forced camera auto centering when getting to corners in cover
            if (bDisableCameraCenteringInCover)
            {
                auto pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 58 47 ? F3 0F 11 47 ? 8B D1", "F3 0F 10 05 ? ? ? ? F3 0F 58 46 ? 89 8C 24");
                injector::MakeNOP(pattern.get_first(0), 8, true);
                static auto CTaskComplexNewUseCover__UpdateCoverStatus_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    // This operates on or replaces CTimer::fTimeStep. Is this safe? At least for other related aspects; It works just fine to disable the centering for instance.
                    regs.xmm0.f32[0] = FLT_MAX / 2.0f;
                });
            }

            // Fix centered/twin reversing lights being attached to the headlights bone instead of the taillights bone
            {
                auto pattern = find_pattern("8B 40 ? FF D0 F3 0F 10 40 ? 8D 44 24 ? 50 FF 74 24", "8B 42 ? 8B CE FF D0 F3 0F 10 40 ? 8D 4C 24");
                injector::WriteMemory<uint8_t>(pattern.get_first(2), 0x60, true);
            }

            // Fix for the player not putting a foot down on bikes when stationary while talking on cellphone (TLAD/TBoGT fix enabled for IV)
            {
                auto pattern = find_pattern("83 3D ? ? ? ? ? 0F 8C ? ? ? ? F6 87", "83 3D ? ? ? ? ? 0F 8C ? ? ? ? F6 86");
                injector::MakeNOP(pattern.get_first(0), 13, true);
            }

            // Fix for the player not using feet for reversing on bikes (TLAD exclusive fix enabled for all episodes)
            {
                auto pattern = hook::pattern("0F 85 ? ? ? ? 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 83 C4");
                injector::MakeNOP(pattern.get_first(0), 6, true); // jnz --> nop
            }

            // Fix draw distance sliders not using the actual set values in the Graphics menu unless its opened at least once after game boot
            {
                auto pattern = find_pattern("E8 ? ? ? ? 8D 4C 24 ? F3 0F 11 05", "E8 ? ? ? ? 8D 44 24 ? 83 C4 ? 50 F3 0F 11 05");
                auto sub_59F200 = injector::GetBranchDestination(pattern.get_first(0));

                // The fix should consist of initializing the graphics menu settings in CGame::Init in the place of some random nullsub which does nothing.
                // Thus, somehow it avoids the issue.
                pattern = find_pattern("E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? 83 C4", "E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? 8B 35 ? ? ? ? E8 ? ? ? ? 25");
                injector::MakeCALL(pattern.get_first(0), sub_59F200, true);
            }

            // Make LOD lights/vehicle impostors appear at the appropriate time like on the console versions (Consoles: 7 PM, PC: 10 PM)
            {
                static uint32_t TimeOffset = 0;

                auto pattern = find_pattern("8B 15 ? ? ? ? 8B 0D ? ? ? ? 0F 45 0D", "8B 0D ? ? ? ? 8D 51 ? 3B C2");
                injector::WriteMemory(pattern.get_first(2), &TimeOffset, true);

                pattern = find_pattern("2B 05 ? ? ? ? 3B C8 75", "2B 0D ? ? ? ? 3B C1");
                injector::WriteMemory(pattern.get_first(2), &TimeOffset, true);

                // Remove the episode ID check that resulted in flickering LOD lights at certain camera angles in TBoGT
                pattern = hook::pattern("0F 85 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 10 8C 24");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jnz --> jmp
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("75 ? F3 0F 10 05 ? ? ? ? F3 0F 10 4C 24 ? F3 0F 59 C8");
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true); // jnz --> jmp
                }
            }

            // Enable LOD lights/vehicle impostors during cutscenes, like on the console versions
            {
                auto pattern = hook::pattern("E8 ? ? ? ? 84 C0 0F 85 ? ? ? ? A1 ? ? ? ? 83 F8 ? 0F 84");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 13, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("E8 ? ? ? ? 84 C0 75 ? A1 ? ? ? ? 83 F8 ? 74 ? 83 F8 ? 74 ? 83 F8");
                    injector::MakeNOP(pattern.get_first(0), 9, true);
                }
            }

            LadderTopMount::Init();

            // Look Behind Camera Tilt
            {
                auto pattern = hook::pattern("75 08 F3 0F 11 96 90 01 00 00 F3 0F 5C D0 F3 0F 10 44 24 18");
                static const bool legacy = pattern.empty();
                if (legacy)
                    pattern = hook::pattern("75 08 F3 0F 11 86 90 01 00 00 F3 0F 5C 44 24 20 0F 28 C8");

                static auto CCamFollowVehicle__ProcessLookBehindHook = safetyhook::create_mid(pattern.get_first(legacy ? 0x10 : 0x0E), [](SafetyHookContext& regs)
                {
                    static auto LookBehindCameraTilt = FusionFixSettings.GetRef("PREF_LOOKBEHINDCAMERATILT");
                    if (LookBehindCameraTilt->get() || *(uint32_t*)(regs.esi + 0x130) != 0) // First frame only
                        return;

                    auto vehicle = *(uintptr_t*)(regs.ebp + 0x10);
                    auto type = *(uint32_t*)(vehicle + (legacy ? 0x1354 : 0x1304));
                    // Keep the zoom-specific pitch as the target before applying the camera limits.
                    if (type == VEHICLETYPE_AUTOMOBILE || type == VEHICLETYPE_BIKE)
                        (legacy ? regs.xmm0 : regs.xmm2).f32[0] = *(float*)(regs.esi + 0x190);
                });
            }

            // Camera centering delay/turn speed
            {
                CameraAutoCenter::Init();

                // Timers
                static uint32_t nTimeToPassBeforeCenteringCameraFollowPed = 0;
                static uint32_t nTimeToPassBeforeCenteringCameraFollowVehicle = 0;

                // Settings
                static auto nTimeToWaitBeforeCenteringCameraFollowPed_KB = FusionFixSettings.GetRef("PREF_KBCAMCENTERDELAY");
                static auto nTimeToWaitBeforeCenteringCameraFollowPed_Pad = FusionFixSettings.GetRef("PREF_PADCAMCENTERDELAY");

                static auto nTimeToWaitBeforeCenteringCameraFollowVehicle_KB = FusionFixSettings.GetRef("PREF_KBCAMCENTERDELAYVEH");
                static auto nTimeToWaitBeforeCenteringCameraFollowVehicle_Pad = FusionFixSettings.GetRef("PREF_PADCAMCENTERDELAYVEH");

                static auto nCameraTurnSpeedFollowVehicle_KB = FusionFixSettings.GetRef("PREF_KBCAMTURNSPEEDVEH");
                static auto nCameraTurnSpeedFollowVehicle_Pad = FusionFixSettings.GetRef("PREF_PADCAMTURNSPEEDVEH");

                static auto ShouldCenter = [&](uint32_t& DelayTime, int DelaySetting, bool IsUsingPad) -> bool
                {
                    static uint32_t LastTime = 0;
                    uint32_t CurrentTime = *CTimer::m_snTimeInMilliseconds;

                    if (CurrentTime < LastTime)
                        DelayTime = 0;

                    LastTime = CurrentTime;

                    int32_t X = 0, Y = 0;

                    if (IsUsingPad)
                    {
                        Natives::GetPadState(0, 2, &X);
                        Natives::GetPadState(0, 3, &Y);
                    }
                    else
                        Natives::GetMouseInput(&X, &Y);

                    if (X || Y)
                    {
                        DelayTime = CurrentTime + (DelaySetting * 500);
                    }

                    if (IsUsingPad && DelaySetting == 0)
                        DelayTime = 0;

                    return DelayTime < CurrentTime;
                };

                // CCamFollowPed
                {
                    auto pattern = find_pattern("F3 0F 11 4C 24 ? 85 DB 74", "F3 0F 11 44 24 ? 74 ? F6 86 ? ? ? ? ? 74");
                    static auto reg = *pattern.get_first<uint8_t>(5);
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto CCamFollowPed__Process_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        bool IsUsingPad = Natives::IsUsingController();
                        int DelaySetting = IsUsingPad ? nTimeToWaitBeforeCenteringCameraFollowPed_Pad->get() : nTimeToWaitBeforeCenteringCameraFollowPed_KB->get();

                        float f = (reg != 0x48) ? regs.xmm1.f32[0] : regs.xmm0.f32[0];
                        float& AutoCenterValue = *(float*)(regs.esp + reg);

                        if (ShouldCenter(nTimeToPassBeforeCenteringCameraFollowPed, DelaySetting, IsUsingPad))
                            AutoCenterValue = f;
                        else
                            AutoCenterValue = 0.0f;
                    });
                }

                // CCamFollowVehicle X axis
                {
                    auto pattern = hook::pattern("F3 0F 5E C1 F3 0F 11 44 24 ? 0F 84");
                    static auto reg = *pattern.get_first<uint8_t>(9);
                    injector::MakeNOP(pattern.get_first(0), 10, true);
                    static auto CCamFollowVehicle__Process_Hook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        bool IsUsingPad = Natives::IsUsingController();
                        int DelaySetting = IsUsingPad ? nTimeToWaitBeforeCenteringCameraFollowVehicle_Pad->get() : nTimeToWaitBeforeCenteringCameraFollowVehicle_KB->get();

                        int TurnSpeed = IsUsingPad ? nCameraTurnSpeedFollowVehicle_Pad->get() : nCameraTurnSpeedFollowVehicle_KB->get();
                        float f = regs.xmm0.f32[0] / (regs.xmm1.f32[0] * (1.0f - TurnSpeed * 0.1f));
                        if (CameraAutoCenter::legacyFrame ? CameraAutoCenter::HoldVehicle(regs.esi, *(uintptr_t*)(regs.esp + 0x24)) : CameraAutoCenter::HoldVehicle(regs.edi, regs.esi))
                            f = 0.0f;

                        float& AutoCenterValue = *(float*)(regs.esp + reg);

                        if (ShouldCenter(nTimeToPassBeforeCenteringCameraFollowVehicle, DelaySetting, IsUsingPad))
                            AutoCenterValue = f;
                        else
                            AutoCenterValue = 0.0f;
                    });
                }

                // CCamFollowVehicle Y axis
                {
                    auto pattern = hook::pattern("F3 0F 5E C8 F3 0F 10 04 85");
                    if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                    {
                        static auto dword_E9AA1C = *pattern.get_first<float*>(9);
                        injector::MakeNOP(pattern.get_first(0), 22, true);
                        static auto CCamFollowVehicle__Process_Hook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                        {
                            bool IsUsingPad = Natives::IsUsingController();
                            int DelaySetting = IsUsingPad ? nTimeToWaitBeforeCenteringCameraFollowVehicle_Pad->get() : nTimeToWaitBeforeCenteringCameraFollowVehicle_KB->get();

                            int TurnSpeed = IsUsingPad ? nCameraTurnSpeedFollowVehicle_Pad->get() : nCameraTurnSpeedFollowVehicle_KB->get();
                            float f = regs.xmm1.f32[0] / (regs.xmm0.f32[0] * (1.0f - TurnSpeed * 0.1f));
                            if (CameraAutoCenter::HoldVehicle(regs.edi, regs.esi))
                            {
                                f = 0.0f;
                                // The pitch target, also used to follow the ground
                                *(float*)(regs.esp + 0x20) = *(float*)(regs.edi + 0x190);
                            }
                            regs.xmm0.f32[0] = dword_E9AA1C[regs.eax];

                            float& AutoCenterValue = *(float*)(regs.esp + 0x110 - 0x90);

                            if (ShouldCenter(nTimeToPassBeforeCenteringCameraFollowVehicle, DelaySetting, IsUsingPad))
                                AutoCenterValue = f;
                            else
                                AutoCenterValue = 0.0f;
                        });
                    }
                    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                    {
                        pattern = hook::pattern("F3 0F 5E C2 F3 0F 11 84 24 ? ? ? ? F3 0F 10 43");
                        injector::MakeNOP(pattern.get_first(0), 13, true);
                        static auto CCamFollowVehicle__Process_Hook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                        {
                            bool IsUsingPad = Natives::IsUsingController();
                            int DelaySetting = IsUsingPad ? nTimeToWaitBeforeCenteringCameraFollowVehicle_Pad->get() : nTimeToWaitBeforeCenteringCameraFollowVehicle_KB->get();

                            int TurnSpeed = IsUsingPad ? nCameraTurnSpeedFollowVehicle_Pad->get() : nCameraTurnSpeedFollowVehicle_KB->get();
                            float f = regs.xmm0.f32[0] / (regs.xmm2.f32[0] * (1.0f - TurnSpeed * 0.1f));
                            if (CameraAutoCenter::HoldVehicle(regs.esi, *(uintptr_t*)(regs.esp + 0x24)))
                            {
                                f = 0.0f;
                                // The pitch target, also used to follow the ground
                                *(float*)(regs.esp + 0x18) = *(float*)(regs.esi + 0x190);
                            }

                            float& AutoCenterValue = *(float*)(regs.esp + 0x100 - 0x44);

                            if (ShouldCenter(nTimeToPassBeforeCenteringCameraFollowVehicle, DelaySetting, IsUsingPad))
                                AutoCenterValue = f;
                            else
                                AutoCenterValue = 0.0f;
                        });
                    }
                }
            }

            // Disable driveby while using the cellphone
            {
                auto pattern = find_pattern("51 57 8B 7C 24 ? 80 BF ? ? ? ? ? 75", "55 8B 6C 24 ? 80 BD ? ? ? ? ? 75 ? 80 BD ? ? ? ? ? 74 ? 8B 85");
                CTaskComplexGangDriveby::shPlayerWantsToDoDriveby = safetyhook::create_inline(pattern.get_first(0), CTaskComplexGangDriveby::PlayerWantsToDoDriveby);
            }

            // Custom FOV
            {
                auto pattern = hook::pattern("56 6A ? 6A ? 8B F1 E8 ? ? ? ? 85 C0 0F 85");
                CCamGame::shPostProcessHeightBasedFOV = safetyhook::create_inline(pattern.get_first(0), CCamGame::PostProcessHeightBasedFOV);

                FusionFixSettings.SetCallback("PREF_CUSTOMFOV", [](int32_t value)
                {
                    nCameraUnpauseTimer1 = 2;
                    nCameraUnpauseTimer2 = 2;
                });

                // The crosshair is above or beside the middle of the screen in vehicles. Shots are aimed at it with the field
                // of view of the vehicle camera, which doesn't have the custom one, so they missed it
                static auto FieldOfView = FusionFixSettings.GetRef("PREF_CUSTOMFOV");
                pattern = hook::pattern("F3 0F 10 56 60 8B 0C 85 ? ? ? ? F3 0F 59 15");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    static auto AimAtCrosshairHook = safetyhook::create_mid(pattern.get_first(5), [](SafetyHookContext& regs)
                    {
                        regs.xmm2.f32[0] += FieldOfView->get() * 5.0f;
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("F3 0F 10 46 60 F3 0F 5C CA F3 0F 59 0D ? ? ? ? 83 C1 10 F3 0F 59 C2");
                    if (!pattern.empty())
                    {
                        static auto AimAtCrosshairHook = safetyhook::create_mid(pattern.get_first(5), [](SafetyHookContext& regs)
                        {
                            regs.xmm0.f32[0] += FieldOfView->get() * 5.0f;
                        });
                    }
                }
            }

            // Fix TVs showing the last picture scripts drew (e.g. the darts scoreboard) in cutscenes, and looking broken after the
            // first device reset. The game fills that render target with black for a few frames when it creates it, this does it again.
            {
                auto pattern = hook::pattern("C6 05 ? ? ? ? 01 C7 05 ? ? ? ? 0A 00 00 00");
                if (!pattern.empty())
                {
                    static auto pScriptRTClearFrames = *pattern.get_first<int32_t*>(9);
                    static std::atomic<bool> bDeviceReset = false;

                    FusionFix::onBeforeReset() += []()
                    {
                        bDeviceReset = true;
                    };

                    FusionFix::onGameProcessEvent() += []()
                    {
                        static uint32_t prevState = 0;
                        auto state = *CCutsceneManager::ms_State;
                        if (bDeviceReset.exchange(false) || (state && !prevState))
                            *pScriptRTClearFrames = 10;
                        prevState = state;
                    };
                }
            }

            // Fix mouse cursor scaling
            {
                auto pattern = hook::pattern("F3 0F 11 44 24 ? E8 ? ? ? ? D9 5C 24 ? 80 3D ? ? ? ? ? 74 ? F3 0F 10 05 ? ? ? ? EB ? F3 0F 10 44 24 ? F3 0F 59 05");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto MouseHeightHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x40 - 0x24) = 30.0f * (1.0f / 768.0f);
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("F3 0F 11 44 24 ? E8 ? ? ? ? D9 5C 24 ? 80 3D ? ? ? ? ? 74 ? F3 0F 10 05 ? ? ? ? EB ? F3 0F 10 44 24 ? F3 0F 10 4C 24");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto MouseHeightHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x40 - 0x18) = 30.0f * (1.0f / 768.0f);
                    });
                }

                pattern = hook::pattern("F3 0F 11 44 24 ? FF 50 ? 66 0F 6E C0 0F 5B C0 6A");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto MouseWidthHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x3C - 0x2C) = 30.0f * (1.0f / 1024.0f);
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("F3 0F 11 44 24 ? FF D2 F3 0F 2A C0 F3 0F 59 05");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto MouseWidthHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x3C - 0x1C) = 30.0f * (1.0f / 1024.0f);
                    });
                }
            }

            // Hide the mouse cursor texture when using a gamepad
            // Note: It only disables it visually, so a mouse can still be used simultaneously with a controller to select things. The start menu also uses a different cursor, so this won't also hide that one.
            // TODO: Improve and refactor this properly in the future? Like locking the mouse positions in place at least when a gamepad is used?
            {
                auto pattern = hook::pattern("75 ? 83 3D ? ? ? ? ? 75 ? 6A ? E8 ? ? ? ? 83 C4 ? 84 C0");
                injector::WriteMemory<uint16_t>(pattern.get_first(0), 0x840F, true); // jnz short --> jz long
                injector::WriteMemory(pattern.get_first(2), (uintptr_t)hook::get_pattern("C6 05 ? ? ? ? ? 5F 5E 5D 5B 83 C4 ? C3", 7) - (uintptr_t)pattern.get_first(6), true);
                injector::MakeNOP(pattern.get_first(6), 23, true);
            }

            // Pause menu map crosshair aspect ratio scaling
            {
                auto pattern = hook::pattern("8B 44 24 ? 56 8B 35 ? ? ? ? 85 F6");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    static auto CFrontEnd__GetWidgetValue = (rage::Vector2 * (__cdecl*)(rage::Vector2*, int))pattern.get_first(0);

                    static rage::Vector2 mapCursorThickness{};
                    pattern = hook::pattern("F3 0F 11 4C 24 ? FF D7 39 05 ? ? ? ? 8B 0D ? ? ? ? 0F 44 0D ? ? ? ? F3 0F 10 0D ? ? ? ? 66 0F 6E C1 0F 5B C0 8D 44 24");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto CCustomMenu__RenderMapCrosshairHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        CFrontEnd__GetWidgetValue(&mapCursorThickness, 166); // 0xA6 (166); FE_MAP_CURSOR_THICKNESS
                        *(float*)(regs.esp + 0x64 - 0x50) = mapCursorThickness.x / (((float)*rage::grcDevice::ms_nActiveWidth / (float)*rage::grcDevice::ms_nActiveHeight) * 0.75f);
                    });

                    pattern = hook::pattern("F3 0F 11 4C 24 ? E8 ? ? ? ? F3 0F 10 44 24 ? 8B 08");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto CCustomMenu__RenderMapCrosshairHook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x6C - 0x38) = mapCursorThickness.y;
                    });

                    pattern = hook::pattern("F3 0F 10 15 ? ? ? ? F3 0F 10 5C 24 ? 0F B6 C0");
                    static auto CCustomMenu__RenderMapCrosshairHook3 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x64 - 0x30) /= ((float)*rage::grcDevice::ms_nActiveWidth / (float)*rage::grcDevice::ms_nActiveHeight) * 0.75f; // 0x4C (76); MAP_CURSOR_FADE
                    });
                }
                else if (auto pattern = hook::pattern("F3 0F 10 1D ? ? ? ? F3 0F 10 54 24 28 0F B6 D0"); !pattern.empty()) // 1.0.7.0, 1.1.2.0
                {
                    static auto CFrontEnd__GetWidgetValue = (rage::Vector2 * (__cdecl*)(rage::Vector2*, int))hook::get_pattern("8B 0D ? ? ? ? 85 C9 8B 44 24 ? 74");

                    // Both aspect-ratio paths join here; these builds use different stack locals from 1.0.8.0/1.1.3.0.
                    static auto CCustomMenu__RenderMapCrosshairHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        rage::Vector2 mapCursorThickness{};
                        CFrontEnd__GetWidgetValue(&mapCursorThickness, 166); // 0xA6 (166); FE_MAP_CURSOR_THICKNESS
                        const float aspect = ((float)*rage::grcDevice::ms_nActiveWidth / (float)*rage::grcDevice::ms_nActiveHeight) * 0.75f;
                        *(float*)(regs.esp + 0x28) = mapCursorThickness.x / aspect;
                        *(float*)(regs.esp + 0x2C) = mapCursorThickness.y;
                        *(float*)(regs.esp + 0x20) /= aspect; // 0x4C (76); MAP_CURSOR_FADE
                    });
                }
                else // 1.0.8.0, 1.1.3.0
                {
                    pattern = hook::pattern("8B 0D ? ? ? ? 85 C9 8B 44 24 ? 74");
                    static auto CFrontEnd__GetWidgetValue = (rage::Vector2 * (__cdecl*)(rage::Vector2*, int))pattern.get_first(0);

                    static rage::Vector2 crosshairThickness{};
                    pattern = hook::pattern("F3 0F 11 44 24 ? FF D6 39 05 ? ? ? ? A1 ? ? ? ? 74 ? A1 ? ? ? ? F3 0F 10 05 ? ? ? ? 8D 4C 24");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto CCustomMenu__RenderMapCrosshairHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        CFrontEnd__GetWidgetValue(&crosshairThickness, 166);  // 0xA6 (166); FE_MAP_CURSOR_THICKNESS
                        *(float*)(regs.esp + 0x5C - 0x2C) = crosshairThickness.x / (((float)*rage::grcDevice::ms_nActiveWidth / (float)*rage::grcDevice::ms_nActiveHeight) * 0.75f);
                    });

                    pattern = hook::pattern("F3 0F 11 44 24 ? E8 ? ? ? ? 8B 10 8B 40");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                    static auto CCustomMenu__RenderMapCrosshairHook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x64 - 0x28) = crosshairThickness.y;
                    });

                    pattern = hook::pattern("F3 0F 10 1D ? ? ? ? F3 0F 10 54 24 ? 0F B6 C8");
                    static auto CCustomMenu__RenderMapCrosshairHook3 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(float*)(regs.esp + 0x5C - 0x3C) /= ((float)*rage::grcDevice::ms_nActiveWidth / (float)*rage::grcDevice::ms_nActiveHeight) * 0.75f;  // 0x4C (76); MAP_CURSOR_FADE
                    });
                }
            }

            // Hide hats for regular and fat cops in vehicles, like on consoles
            {
                auto pattern = find_pattern("3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 8B 4D",
                                            "3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 3B 05 ? ? ? ? 74 ? 8B 7F");
                injector::MakeNOP(pattern.get_first(0), 16, true);
            }

            // Remove free camera boundary limits in the video editor
            {
                auto pattern = hook::pattern("39 77 14 73 ? 56 6A 00 6A 01 E8");
                injector::WriteMemory<uint8_t>(pattern.get_first(3), 0xEB, true); // jnb --> jmp

                pattern = hook::pattern("0F 86 ? ? ? ? 0F 2E FA");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jbe --> jmp

                    pattern = hook::pattern("0F 82 ? ? ? ? 80 8F");
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jb --> jmp

                    pattern = hook::pattern("72 ? 0F 2F 44 24 ? 72 ? 0F 28 C3");
                    injector::WriteMemory(pattern.get_first(0), 0x12EB, true); // jb --> jmp

                    pattern = hook::pattern("0F 2F 05 ? ? ? ? 72 ? 83 3D ? ? ? ? 01 74 ? A1");
                    injector::WriteMemory<uint8_t>(pattern.get_first(7), 0xEB, true); // jb --> jmp
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("0F 86 ? ? ? ? F3 0F 10 54 24 ? 0F 2E D4");
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jbe --> jmp

                    pattern = hook::pattern("0F 82 ? ? ? ? 80 8E");
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jb --> jmp

                    pattern = hook::pattern("72 ? 0F 2F C5 72 ? 0F 2F FA");
                    injector::WriteMemory(pattern.get_first(0), 0x20EB, true); // jb --> jmp

                    pattern = hook::pattern("0F 82 ? ? ? ? 83 3D ? ? ? ? ? 74 ? A1");
                    injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true); // jb --> jmp
                }
            }

            // Fix vehicle glass shard type names
            {
                static auto veh_glass_red = "veh_glass_red";
                static auto veh_glass_amber = "veh_glass_amber";

                auto pattern = find_pattern("68 ? ? ? ? EB ? 6A ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 89 44 24", "68 ? ? ? ? EB ? 6A ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 6A ? 6A ? 50");
                injector::WriteMemory(pattern.get_first(1), &veh_glass_red[0], true);

                pattern = find_pattern("68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 89 44 24 ? 6A ? 6A ? 50", "68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 6A ? 6A ? 50 B9 ? ? ? ? 89 44 24 ? E8 ? ? ? ? 8B F0 85 F6 0F 84");
                injector::WriteMemory(pattern.get_first(1), &veh_glass_amber[0], true);
            }

            // Fix P90 previous key selection in vehicles
            // Note: This doesn't seem to work? There is also not only one condition broken with the P90 so that might need to be looked into as well.
            {
                auto pattern = find_pattern("E8 ? ? ? ? 8B F0 3B 37 75", "E8 ? ? ? ? 8B F0 3B 77 ? 75");
                CPedWeaponMgr::hbGetNextActiveSlot.fun = injector::MakeCALL(pattern.get_first(0), CPedWeaponMgr::GetNextActiveSlot).get();
            }

            // Disable z-write for emissive shaders
            // Fixes visual bugs (e.g. strobe lights in Bahama Mamas (TBoGT)) and more.
            {
                auto pattern = hook::pattern("83 FF ? 74 ? 83 FF ? 75 ? 6A ? 6A");
                static auto loc_AE39CD = resolve_next_displacement(pattern.get_first(5)).value();
                struct CRenderer__AddToDrawListEntityListStandard_Hook
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        // Fix for visual bugs in QUB3D that would occur with this fix. Only enable z-write for emissive shaders when the camera/player height is 3000 or higher.
                        // This height check was present in patch 1.0.4.0 and was removed in patch 1.0.6.0+, in addition z-write for emissive shaders was enabled permanently.
                        const bool IsEmissiveShader = regs.edi == 5 || regs.edi == 4;
                        const float CameraHeight = *(float*)(*CRenderPhase::sm_pCurrent + 0x128 /* CRenderPhase::m_grcViewport1::m_CameraMatrix::d::z */);

                        if (!_stricmp(pszCurrentCutsceneName, "intro"))
                        {
                            return_to(loc_AE39CD);
                        }

                        if (IsEmissiveShader && CameraHeight < 3000.0f)
                        {
                            return;
                        }

                        if (IsEmissiveShader && CameraHeight >= 3000.0f)
                        {
                            bIsQUB3D = true;
                        }

                        return_to(loc_AE39CD);
                    }
                }; injector::MakeInline<CRenderer__AddToDrawListEntityListStandard_Hook>(pattern.get_first(0), pattern.get_first(10));

                // Disable z-write
                pattern = find_pattern("6A ? 8B C8 E8 ? ? ? ? EB ? 33 C0 50 E8 ? ? ? ? 83 C4 ? 8B 45", "6A ? 8B C8 E8 ? ? ? ? EB ? 33 C0 8B C8 E8 ? ? ? ? 8B 4D");
                injector::WriteMemory<uint8_t>(pattern.get_first(1), 0, true);
            }

            // Always show the "friendly"/green state on the health reticle, used to be a gamepad + multiplayer only feature
            // NOTE: In some brief moments this patch may show the "friendly" state even for enemies or police if they are aimed at while being far enough from the player.
            //       There is a chance the reason this state is hidden in the vanilla game is to hide this flaw. It was probably enabled in Multiplayer because you can't notice this as easily maybe.
            if (bAlwaysDisplayHealthOnReticle)
            {
                auto pattern = hook::pattern("74 ? 56 57 E8 ? ? ? ? 83 C4 ? 84 C0 75 ? 8B 46");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);

                    pattern = hook::pattern("75 ? 38 83 ? ? ? ? 0F 84");
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("74 ? 56 57 E8 ? ? ? ? 83 C4 ? 84 C0 75 ? 8B 56");
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);

                    pattern = hook::pattern("75 ? 38 86 ? ? ? ? 0F 84");
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);
                }
            }

            // Enable the first-person "hood-mode" aim reticle (Active while piloting the Annihilator or Buzzard) on gamepads, this used to be a keyboard & mouse only feature
            // NOTE: This patch removes the ability to switch to the cinematic camera while scrolling through cameras with "Select" on a gamepad while in helicopters.
            //       Same thing happens on keyboard & mouse, but by default. Needs research to see if these two can be decoupled.
            {
                auto pattern = find_pattern("0F 84 ? ? ? ? 85 C9 0F 84 ? ? ? ? 8B 89", "0F 84 ? ? ? ? 85 C0 0F 84 ? ? ? ? 8B 88");
                injector::MakeNOP(pattern.get_first(0), 6, true); // jz --> nop
            }

            // Fix streamed radio stations resetting/restarting after playing a cutscene
            {
                auto pattern = find_pattern("74 ? 85 C9 75 ? 32 C0 50", "74 ? 85 C0 75 ? D9 EE");
                injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true); // jz --> jmp
            }

            // Fix missing background radio in Roman's cab depot during cutscenes (CE only)
            {
                auto pattern = hook::pattern("75 ? 80 3D ? ? ? ? ? 74 ? F3 0F 10 05 ? ? ? ? F3 0F 11 44 24 ? EB ? F3 0F 10 44 24");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true); // jnz --> jmp
                }
            }

            // Radar zoom delay
            {
                auto pattern = hook::pattern("E8 ? ? ? ? 84 C0 74 ? F3 0F 10 05 ? ? ? ? F3 0F 11 44 24 ? 6A ? E8");
                CRadarNY::hbsub_5DCA80.fun = injector::MakeCALL(pattern.get_first(0), CRadarNY::sub_5DCA80, true).get();
            }

            // Lights flickering while the camera shakes: the player's motion blur mask is drawn with the camera's final value
            {
                auto pattern = hook::pattern("0F 45 C1 5E A2 ? ? ? ? C6 05");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    CCamSys::bCameraPlayerMotionBlurMask.SetAddress(*pattern.get_first<uint8_t*>(5));
                    static auto LatchHook = safetyhook::create_mid(pattern.get_first(9), [](SafetyHookContext& regs)
                    {
                        CCamSys::bPlayerMotionBlurMask = CCamSys::bCameraPlayerMotionBlurMask;
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("C6 05 ? ? ? ? 01 5F 5E 88 1D");
                    CCamSys::bCameraPlayerMotionBlurMask.SetAddress(*pattern.get_first<uint8_t*>(2));
                    static auto LatchHook = safetyhook::create_mid(pattern.get_first(7), [](SafetyHookContext& regs)
                    {
                        CCamSys::bPlayerMotionBlurMask = CCamSys::bCameraPlayerMotionBlurMask;
                    });
                }

                // The two places the renderer reads it, when the player's material is set
                pattern = hook::pattern("80 3D ? ? ? ? 00 74 20 E8 ? ? ? ? 3B 05");
                for (size_t i = 0; i < 2; i++)
                    injector::WriteMemory(pattern.count(2).get(i).get<void>(2), &CCamSys::bPlayerMotionBlurMask, true);
            }

            // Fix police helicopter searchlights flickering when several helicopters follow the player.
            // CHeli::PreRender2 lets the first eligible helicopter claim the searchlight for the frame, and the
            // pre-render order can change every frame, so two helicopters can alternate.
            // One at a time keeps the beam on the helicopter nearest its target, favoring the previous owner.
            // All independently drops the shared frame check, as in the Xbox 360 bankrelease build; each extra
            // helicopter then takes another light and night shadow slot.
            if (bFixHelicopterSearchlights)
            {
                auto gate = hook::pattern("A1 ? ? ? ? 3B 05 ? ? ? ? 0F 84 ? ? ? ? E8 ? ? ? ? F3 0F 10 87");
                CHeli::legacy = gate.empty();
                if (CHeli::legacy) // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                    gate = hook::pattern("8B 15 ? ? ? ? 3B 15 ? ? ? ? 0F 84 ? ? ? ? E8");

                if (bFixHelicopterSearchlights == 2)
                    injector::MakeNOP(gate.get_first(0), CHeli::legacy ? 18 : 17, true);
                else
                {
                    auto preRenderEntities = hook::pattern(CHeli::legacy
                        ? "A1 ? ? ? ? 8B 0C B8 8B 11 8B 82 CC 00 00 00 FF D0 83 C7 01 3B FB"
                        : "A1 ? ? ? ? 8B 0C B0 8B 01 FF 90 CC 00 00 00 8B 45 F8 46 3B F7");
                    auto preRender2 = hook::pattern(CHeli::legacy
                        ? "55 8B EC 83 E4 ? 81 EC ? ? ? ? 56 57 8B F1 E8 ? ? ? ? 8B 46"
                        : "55 8B EC 83 E4 ? 81 EC ? ? ? ? 57 8B F9");
                    CHeli::lastSearchlightFrame = *gate.get_first<uint32_t*>(CHeli::legacy ? 2 : 1);
                    CHeli::preRenderList = *preRenderEntities.get_first<CHeli::PreRenderList*>(1);
                    static auto PreRender2Hook = safetyhook::create_mid(preRender2.get_first(0), CHeli::OnPreRender2);
                }
            }

            // Menu input delays
            {
                auto pattern = find_pattern("68 ? ? ? ? E8 ? ? ? ? 6A ? E8 ? ? ? ? 8B 0D", "68 ? ? ? ? E8 ? ? ? ? 6A ? E8 ? ? ? ? A1");
                injector::WriteMemory(pattern.get_first(1), nMenuEnteringDelay, true);

                pattern = hook::pattern("68 ? ? ? ? EB ? 6A ? 68 ? ? ? ? 6A");
                injector::WriteMemory(pattern.get_first(1), nMenuExitingDelay, true);

                pattern = hook::pattern("81 F9 ? ? ? ? 72 ? EB ? E8");
                injector::WriteMemory(pattern.get_first(2), nMenuAccessDelayOnStartup, true);
            }

            // Bullet traces
            {
                auto pattern = hook::pattern("0F 2F C8 72 ? FF 76");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    static auto loc_B5D8D8 = resolve_next_displacement(pattern.get_first(0)).value();
                    injector::MakeNOP(pattern.get_first(0), 5, true);
                    static auto CWeapon__DoWeaponFireFx_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        static auto AlwaysShowBulletTraces = FusionFixSettings.GetRef("PREF_BULLETTRACES");
                        if (AlwaysShowBulletTraces->get())
                        {
                            return;
                        }

                        if (regs.xmm0.f32[0] >= regs.xmm1.f32[0])
                            return_to(loc_B5D8D8);
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("DF F1 DD D8 72 ? 8B 56 ? 52");
                    static auto loc_9D2329 = resolve_displacement(pattern.get_first(4)).value();
                    injector::MakeNOP(pattern.get_first(4), 5, true);
                    static auto CWeapon__DoWeaponFireFx_Hook = safetyhook::create_mid(pattern.get_first(4), [](SafetyHookContext& regs)
                    {
                        static auto AlwaysShowBulletTraces = FusionFixSettings.GetRef("PREF_BULLETTRACES");
                        if (AlwaysShowBulletTraces->get())
                        {
                            regs.edx = *(uint32_t*)(regs.esi + 0x18);

                            return;
                        }

                        // fcomip  st, st(1)
                        constexpr uint32_t FLAG_CF = 1u << 0;
                        if (regs.eflags & FLAG_CF)
                            return_to(loc_9D2329);

                        regs.edx = *(uint32_t*)(regs.esi + 0x18);
                    });
                }

                // Trace particles: the game picks TBoGT's (E2) in TBoGT, IV/TLAD's otherwise. Force IV/TLAD's, TBoGT's have
                // weird/wrong positioning; with Episodic Weapons (episodiccontent.ixx, read once at start) force E2's in all
                // episodes instead. Both choices live here, so only one thread writes this branch.
                pattern = find_pattern("75 ? 68 ? ? ? ? EB ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 8B F8", "75 ? 68 ? ? ? ? EB ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 6A");
                if (reader.ReadInteger("EPISODICCONTENT", "EpisodicWeapons", 0) != 0)
                    injector::MakeNOP(pattern.get_first(0), 2, true); // jnz --> nop: E2 traces
                else
                    injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true); // jnz --> jmp: IV/TLAD traces
            }

            // Fix TLAD Marta Full of Grace crash (https://github.com/GTAmodding/GTAIV-Issues-List/issues/235)
            {
                auto pattern = hook::pattern("F6 80 ? ? ? ? ? 74 ? 8B 80 ? ? ? ? 56");
                static auto loc_BA91F2 = resolve_next_displacement(pattern.get_first(0)).value();
                injector::MakeNOP(pattern.get_first(0), 9, true);
                static auto IS_CHAR_SITTING_IN_ANY_CAR_HOOK = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    if (!regs.eax || (*(uint8_t*)(regs.eax + 0x26C) & 4) == 0)
                        return_to(loc_BA91F2);
                });
            }

            // Keep the water render buffer stable until the render thread finishes.
            CWater::FixBufferFlip();

            // Restore console/pre-1.0.6.0 pause menu info spacing
            {
                // These also had a %s at the start on console but the sprintf call on PC doesn't support it and replacing it is too much for such a little thing
                static auto a02d02d_0 = "  /  %02d:%02d";
                static auto a02d02d_1 = "  /  %02d:%02d  /  %d$";
                static auto a02d02d_2 = "  /  %02d:%02d  /  $%d";

                auto pattern = find_pattern("68 ? ? ? ? 64 A1 ? ? ? ? 8B 00 05 ? ? ? ? 50 E8 ? ? ? ? 83 C4 ? 64 A1", "68 ? ? ? ? 81 C1 ? ? ? ? 51 E8 ? ? ? ? 83 C4");
                injector::WriteMemory(pattern.get_first(1), a02d02d_0, true);

                pattern = find_pattern("68 ? ? ? ? EB ? 83 3D ? ? ? ? ? 8B 0D ? ? ? ? 0F 45 0D ? ? ? ? 83 3D ? ? ? ? ? 51", "68 ? ? ? ? 81 C2 ? ? ? ? 52 EB ? E8");
                injector::WriteMemory(pattern.get_first(1), a02d02d_0, true);

                pattern = find_pattern("68 ? ? ? ? 64 A1 ? ? ? ? 8B 00 05 ? ? ? ? 50 E8 ? ? ? ? 83 C4 ? E9", "68 ? ? ? ? 50 E8 ? ? ? ? 83 C4 ? EB ? A1");
                injector::WriteMemory(pattern.get_first(1), a02d02d_1, true);

                pattern = find_pattern("68 ? ? ? ? EB ? 83 3D ? ? ? ? ? 8B 0D ? ? ? ? 0F 45 0D ? ? ? ? 83 3D ? ? ? ? ? 56", "68 ? ? ? ? 51 E8 ? ? ? ? 83 C4 ? E9 ? ? ? ? 56");
                injector::WriteMemory(pattern.get_first(1), a02d02d_2, true);
            }

            // Fix NPC vehicles swerving lanes due to trains running above/below them, kind of hacky probably but it works (Clippy95)
            {
                auto pattern = hook::pattern("F3 0F 10 0D ? ? ? ? 0F 2F C8 76 ? 3B F1");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    static auto dword_FE8AFC = *pattern.get_first<float*>(4);
                    injector::MakeNOP(pattern.get_first(0), 8, true);
                    static auto CCarAI__WeaveThroughCarsSectorList_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        regs.xmm1.f32[0] = *dword_FE8AFC;

                        auto Vehicle = regs.esi;
                        auto m_nVehicleType = *(uint32_t*)(Vehicle + 0x1304);

                        // The delta height check is normally always 8.0f, we make it 2.5f for trains only
                        if (m_nVehicleType == VEHICLETYPE_TRAIN)
                        {
                            regs.xmm1.f32[0] = 2.5f;
                        }
                    });
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("F3 0F 10 0D ? ? ? ? 0F 2F C8 76 ? 3B F7");
                    static auto flt_D6E58C = *pattern.get_first<float*>(4);
                    injector::MakeNOP(pattern.get_first(0), 8, true);
                    static auto CCarAI__WeaveThroughCarsSectorList_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        regs.xmm1.f32[0] = *flt_D6E58C;

                        auto Vehicle = regs.esi;
                        auto m_nVehicleType = *(uint32_t*)(Vehicle + 0x1354);

                        // The delta height check is normally always 8.0f, we make it 2.5f for trains only
                        if (m_nVehicleType == VEHICLETYPE_TRAIN)
                        {
                            regs.xmm1.f32[0] = 2.5f;
                        }
                    });
                }
            }

            // Fix the date going backwards when dying or getting busted between 12pm and 11pm, and respraying between 9pm and 11:59pm (https://github.com/GTAmodding/GTAIV-Issues-List/issues/164)
            {
                auto pattern = hook::pattern("6A ? 53 55 56 E8 ? ? ? ? 69 FF 88 13");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    uint8_t* ptr = (uint8_t*)pattern.get_first(0);

                    injector::scoped_unprotect protect{ ptr, 3 };

                    ptr[0] = 0x53; // Push day register
                    ptr[1] = 0x6A;
                    ptr[2] = 0xFF;
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("6A ? 56 53 55 E8 ? ? ? ? 69 FF");

                    uint8_t* ptr = (uint8_t*)pattern.get_first(0);

                    injector::scoped_unprotect protect{ ptr, 3 };

                    ptr[0] = 0x56; // Push day register
                    ptr[1] = 0x6A;
                    ptr[2] = 0xFF;
                }
            }

            // Garage cars whose model isn't a vehicle in this session (CGarage::RestoreCarsForThisHideOut)
            {
                // The model info table and its size, from a loop over all model infos
                auto pattern = find_pattern(
                    "8B 3C B5 ? ? ? ? 85 FF 74 ? 8B 07 8B CF FF 50 ? 8B D8 85 DB 74 ? 39 6F ? 74 ? 46 81 FE",                   // 1.2.0.32, 1.2.0.43, 1.2.0.59
                    "8B 34 BD ? ? ? ? 85 F6 74 ? 8B 06 8B 50 14 8B CE FF D2 8B D8 85 DB 74 ? 39 6E ? 74 ? 83 C7 01 81 FF");    // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                bool legacy = *pattern.get_first<uint8_t>(1) == 0x34;
                CStoredCar::ms_modelInfoPtrs = *pattern.get_first<void**>(3);
                CStoredCar::nModelInfoCount = *pattern.get_first<uint32_t>(legacy ? 36 : 32);

                // The check before the model request
                pattern = find_pattern("8D 4F F0 E8 ? ? ? ? 84 C0 74 ? 0F B7 07", "8D 4E F0 E8 ? ? ? ? 84 C0 74 ? A1");
                CStoredCar::IsOccupied = injector::GetBranchDestination(pattern.get_first(3)).get<std::remove_pointer_t<decltype(CStoredCar::IsOccupied)>>();
                injector::MakeCALL(pattern.get_first(3), CStoredCar::IsOccupiedByVehicle, true);

                // The check before CStoredCar::RestoreVehicle
                pattern = find_pattern("8D 7B 02 8B CE E8 ? ? ? ? 84 C0 74 ? 8B CE E8", "02 00 00 00 8B FF 8B CE E8 ? ? ? ? 84 C0 74 ? 8B CE E8");
                injector::MakeCALL(pattern.get_first(legacy ? 8 : 5), CStoredCar::IsOccupiedByVehicle, true);
            }

            // Native patches
            {
                // Fix TLAD phone calls crash (https://github.com/GTAmodding/GTAIV-Issues-List/issues/232)
                {
                    if (!NativeOverride::FindCall(Natives::NativeHashes::COMPARE_STRING, "E8 ? ? ? ? ? ? ? ? ? 83 C4 ? 89 ? 5E C3", 30).empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                        hbCOMPARE_STRING.fun = NativeOverride::Register(Natives::NativeHashes::COMPARE_STRING, NATIVE_COMPARE_STRING_1, "E8 ? ? ? ? ? ? ? ? ? 83 C4 ? 89 ? 5E C3", 30);
                    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0: no such call in the handler
                    {
                        auto pattern = hook::pattern("8B 44 24 ? 85 C0 75 ? 32 C0 C3 8B 4C 24 ? 85 C9");
                        shNATIVE_COMPARE_STRING = safetyhook::create_inline(pattern.get_first(0), NATIVE_COMPARE_STRING_2);
                    }
                }

                // Allow ACTIVATE_SAVE_MENU to work while in vehicles, this complements the quick save feature from the scripts side
                {
                    auto pattern = find_pattern("F6 80 ? ? ? ? ? 75 ? 8D 04 24", "F6 80 ? ? ? ? ? 75 ? 0F 57 C0 8D 04 24");
                    injector::MakeNOP(pattern.get_first(7), 2, true);
                }
            }

            ConsolePreRender::Init();

            // Keep the lights of fixtures just out of view
            {
                using namespace FixtureLights;
                const bool legacy = EntityLights::legacy;
                auto processLights = (uint8_t*)EntityLights::CEntity__ProcessLightsForEntity;
                // The camera position CEntity::ProcessLightsForEntity measures the light distance from
                pCameraPosition = *(float**)(processLights + (legacy ? 0x5B : 0x75));

                auto effect = hook::pattern(legacy
                    ? "53 8B CE E8 ? ? ? ? 8B F0 F3 0F 10 46 04 8B D3 83 E2 07"
                    : "8B 4C 24 2C 57 E8 ? ? ? ? 8B 4C 24 24 8B F8 83 E1 07");
                auto transform = hook::pattern("8D ? 24 40 ? 8D 84 24 84 00 00 00 50 8B ? E8 ? ? ? ?");
                CBaseModelInfo__Get2dEffect = (decltype(CBaseModelInfo__Get2dEffect))injector::GetBranchDestination(effect.get_first(legacy ? 3 : 5)).as_int();
                CEntity__TransformIntoWorldSpace = (decltype(CEntity__TransformIntoWorldSpace))injector::GetBranchDestination(transform.get_first(15)).as_int();

                // CEntity::ProcessLightsForEntity reaches this comparison only when the pre-render mask
                // missed. Resume at the phase exclusion test, without changing the entity's visibility.
                auto distance = hook::pattern(legacy
                    ? "0F 2F 1D ? ? ? ? 0F 87 ? ? ? ? F6 C3 C0 74 0F 8B 47 0C F7 D0 23 C1 85 C2"
                    : "0F 2F 15 ? ? ? ? 0F 87 ? ? ? ? F6 C1 C0 74 0F 8B 46 0C F7 D0 23 C2 85 C7");
                static auto afterDistance = uintptr_t(distance.get_first(13));
                static auto LightDistanceHook = safetyhook::create_mid(distance.get_first(), [](SafetyHookContext& regs)
                {
                    auto distanceSq = EntityLights::legacy ? regs.xmm3.f32[0] : regs.xmm2.f32[0];
                    auto flags = EntityLights::legacy ? regs.ebx : regs.ecx;
                    if (distanceSq <= LightRange * LightRange || (flags & 0x80000C0) || EntityLights::gatheringShadows)
                        return;
                    auto entity = EntityLights::legacy ? regs.edi : regs.esi;
                    if (!GetPool(entity))
                        return;
                    auto model = EntityLights::ModelInfo(entity);
                    if (model && CheckLights(entity, model, EntityLights::CBaseModelInfo__GetNum2dEffects((void*)model)))
                        regs.eip = afterDistance;
                });

                FixtureLights::Init();
            }

            // CVehicle::DoVehicleLights tests the vehicle body before it even builds the beams. A car
            // behind the camera can still light the road in front, including through a tunnel portal.
            {
                using namespace OffscreenVehicleLights;
                auto visibility = hook::pattern(EntityLights::legacy
                    ? "85 43 08 0F 84 ? ? ? ? A1 ? ? ? ? 3B 83 7C 0F 00 00 73 0C"
                    : "85 46 08 0F 84 ? ? ? ? A1 ? ? ? ? 3B 86 2C 0F 00 00 73 0B");
                auto status = hook::pattern(EntityLights::legacy
                    ? "E8 ? ? ? ? 8A 8B 65 0F 00 00 8A D1 80 E2 01 3A C2"
                    : "E8 ? ? ? ? 8A 96 15 0F 00 00 8A F2 8A E0 80 E6 01 3A E6");
                CVehicle__GetVehicleLightsStatus = (decltype(CVehicle__GetVehicleLightsStatus))injector::GetBranchDestination(status.get_first()).as_int();
                static auto afterVisibility = uintptr_t(visibility.get_first(9));
                static auto VehicleLightVisibilityHook = safetyhook::create_mid(visibility.get_first(3), [](SafetyHookContext& regs)
                {
                    constexpr uint32_t FLAG_ZF = 1u << 6;
                    if ((regs.eflags & FLAG_ZF) && !EntityLights::gatheringShadows && ShouldProcess(EntityLights::legacy ? regs.ebx : regs.esi))
                        regs.eip = afterVisibility;
                });
            }

            // The game releases the gamepad auto aim lock-on when the targeted ped dies only in TBoGT. Use the setting in every episode.
            {
                auto pattern = find_pattern("75 ? 83 7F ? ? 8B 46", "75 ? 83 7B ? ? 8B 4E");
                static auto ReleaseLockOnHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    static auto release = FusionFixSettings.GetRef("PREF_RELEASELOCKON");
                    constexpr uint32_t FLAG_ZF = 1u << 6;
                    regs.eflags = release->get() ? regs.eflags | FLAG_ZF : regs.eflags & ~FLAG_ZF;
                });
            }
        };
    }
} Fixes;
