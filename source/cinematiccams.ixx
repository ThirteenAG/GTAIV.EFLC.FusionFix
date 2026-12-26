module;

#include <common.hxx>

export module cinematiccams;

import common;
import settings;

namespace CIntermezzoEventVaultWall
{
    SafetyHookInline shDetectTrigger = {};
    bool __fastcall DetectTrigger(void* _this, void* edx)
    {
        static auto ActionCam = FusionFixSettings.GetRef("PREF_ACTIONCAM");
        if (!ActionCam->get())
        {
            return false;
        }

        return shDetectTrigger.unsafe_fastcall<bool>(_this, edx);
    }
}

namespace CIntermezzoEventPlayerJackVehicle
{
    SafetyHookInline shDetectTrigger = {};
    bool __fastcall DetectTrigger(void* _this, void* edx)
    {
        static auto ActionCam = FusionFixSettings.GetRef("PREF_ACTIONCAM");
        if (!ActionCam->get())
        {
            return false;
        }

        return shDetectTrigger.unsafe_fastcall<bool>(_this, edx);
    }
}

class CinematicCams
{
public:
    CinematicCams()
    {
        FusionFix::onInitEventAsync() += []()
        {
            auto pattern = find_pattern("55 8B EC 83 E4 ? 83 EC ? 56 57 8B F1 E8 ? ? ? ? 84 C0 0F 85", "55 8B EC 83 E4 ? 83 EC ? 56 57 8B F9 E8 ? ? ? ? 84 C0 0F 85 ? ? ? ? E8 ? ? ? ? 8B F0 85 F6 0F 84 ? ? ? ? F7 46");
            CIntermezzoEventVaultWall::shDetectTrigger = safetyhook::create_inline(pattern.get_first(0), CIntermezzoEventVaultWall::DetectTrigger);

            pattern = find_pattern("55 8B EC 83 E4 ? 83 EC ? 56 57 8B F1 E8 ? ? ? ? 84 C0 75", "55 8B EC 83 E4 ? 83 EC ? 56 57 8B F9 E8 ? ? ? ? 84 C0 0F 85 ? ? ? ? E8 ? ? ? ? 8B F0 85 F6 0F 84 ? ? ? ? 8B 8E");
            CIntermezzoEventPlayerJackVehicle::shDetectTrigger = safetyhook::create_inline(pattern.get_first(0), CIntermezzoEventPlayerJackVehicle::DetectTrigger);

            // DetectTrigger has already updated ms_timeLastInVehicle. Let the 10-second cooldown reject the shot.
            pattern = hook::pattern("3D 10 27 00 00 0F 82 ? ? ? ? 8B 47 24 A9 00 00 00 08");
            static const bool legacy = pattern.empty();
            if (legacy)
                pattern = hook::pattern("81 F9 10 27 00 00 0F 82 ? ? ? ? 8B 4F 24 F7 C1 00 00 00 08");

            if (pattern.size() == 1)
            {
                static auto CIntermezzoEventFalling__DetectTriggerHook = safetyhook::create_mid(pattern.get_first(), [](SafetyHookContext& regs)
                {
                    static auto FallingCamera = FusionFixSettings.GetRef("PREF_FALLINGCAMERA");
                    if (!FallingCamera->get())
                        (legacy ? regs.ecx : regs.eax) = 0; // Elapsed time since leaving the vehicle
                });
            }

            // Skip CCamInterface::TriggerStuntJump and the slow motion that goes with it
            pattern = hook::pattern("8D 46 ? 50 B9 ? ? ? ? E8 ? ? ? ? E8");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                static auto loc_CF4008 = resolve_next_displacement(pattern.get_first(21)).value();
                static auto CStuntJumpManager__Update_Hook = safetyhook::create_mid(pattern.get_first(3), [](SafetyHookContext& regs)
                {
                    static auto StuntJumpCam = FusionFixSettings.GetRef("PREF_STUNTJUMPCAM");
                    if (!StuntJumpCam->get())
                    {
                        return_to(loc_CF4008);
                    }
                });
            }
            else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            {
                pattern = hook::pattern("8B 0D ? ? ? ? 83 C1 ? 51 B9");
                static auto loc_CC3F66 = resolve_next_displacement(pattern.get_first(27)).value();
                static auto CStuntJumpManager__Update_Hook = safetyhook::create_mid(pattern.get_first(9), [](SafetyHookContext& regs)
                {
                    static auto StuntJumpCam = FusionFixSettings.GetRef("PREF_STUNTJUMPCAM");
                    if (!StuntJumpCam->get())
                    {
                        return_to(loc_CC3F66);
                    }
                });
            }
        };
    }
} CinematicCams;