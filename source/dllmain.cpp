#include <common.hxx>

// Frame stages for the dev-only automation plugin (setting previews): postfx fires beforeUI,
// the EndScene hook below afterUI. Does nothing unless that plugin registers.
#include <automation/asi_automation_frames.h>
ASI_AUTOMATION_FRAMES_EXPORT()
#include "OverlayInput.hpp"

import common;
import comvars;
import compat;
import graphicsapi;

std::vector<std::future<void>> initializationFutures;

// The game recovers a lost device and changes the display mode on its update thread, also while the render thread
// draws a loading screen. Fusion Fix's end-of-frame work makes Direct3D resources (the shader warm-up and its query,
// textures and buffers made ahead of their first draw, its own targets and fonts): one made after the game released
// its resources for the Reset makes the Reset fail ("D3D reset failed", DD3D80). That work is skipped from the game's
// lost-device callbacks, once the frame's work in progress has finished, until its reset callbacks.
namespace DeviceChange
{
    std::atomic<bool> bChanging = false;
    std::atomic<int32_t> nFrameWork = 0;
    std::mutex frameWorkMutex;

    // Update thread, the game's lost-device callbacks: before it releases its resources
    void __fastcall OnLost()
    {
        bChanging = true;
        while (nFrameWork.load())
            SwitchToThread();
    }

    // After a successful Reset
    void __fastcall OnReset()
    {
        bChanging = false;
    }

    // Update thread: the game binds the scene's depth buffer once, when it creates it, and every frame relies on that binding.
    // End-of-frame work saves the bound depth buffer and restores it afterwards, so a bind in between would be undone: the sky
    // and the mission markers would then be drawn with the depth buffer of some other target.
    injector::hook_back<void(__cdecl*)(IDirect3DSurface9*)> hbBindSceneDepth;
    void __cdecl BindSceneDepth(IDirect3DSurface9* surface)
    {
        std::lock_guard lock(frameWorkMutex);
        hbBindSceneDepth.fun(surface);
    }

    // Render thread, at the game's last EndScene of a frame
    void EndScene(LPDIRECT3DDEVICE9 device)
    {
        std::lock_guard lock(frameWorkMutex);
        nFrameWork++;
        if (!bChanging)
        {
            FusionFix::onEndScene().executeAll();
            FusionFix::onAfterEndScene().executeAll();
            // The final image, HUD and menus included, for the dev-only automation plugin
            asi_automation_frames::Fire(ASI_AUTOMATION_STAGE_AFTER_UI, device);
            // The in-game settings overlay on top of everything, after the automation grab (clean previews)
            GTAIVOverlay::Present(device);
        }
        nFrameWork--;
    }
}

injector::hook_back<void(*)()> hbCGameProcess;
void CGameProcessHook()
{
    if (CTimer::ms_bUserPause && CTimer::ms_bScriptPause)
    {
        if (!*CTimer::ms_bUserPause && !*CTimer::ms_bScriptPause)
        {
            static std::once_flag of;
            std::call_once(of, []() {
                for (auto& future : initializationFutures)
                    future.wait();
                initializationFutures.clear();
                FusionFix::onGameInitEvent().executeAll();
            });

            FusionFix::onGameProcessEvent().executeAll();
        }

        static bool oldMenuState = false;
        bool curMenuState = CMenuManager::m_MenuActive && *CMenuManager::m_MenuActive;
        if (curMenuState != oldMenuState)
        {
            if (curMenuState)
                FusionFix::onMenuEnterEvent().executeAll();
            else
                FusionFix::onMenuExitEvent().executeAll();
        }
        oldMenuState = curMenuState;
        if (curMenuState)
            FusionFix::onMenuDrawingEvent().executeAll();
    }

    return hbCGameProcess.fun();
}

void Init()
{
    // The graphics API first: before the game creates its window and its Direct3D object (graphicsapi.ixx)
    InstallGraphicsApi();

    // With the game's lost-device and reset callbacks
    rage::grcDevice::RegisterDeviceCallbacks(rage::grcDevice::Functor0(NULL, DeviceChange::OnLost, NULL, 0), rage::grcDevice::Functor0(NULL, DeviceChange::OnReset, NULL, 0));

    auto pattern = hook::pattern("E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? B9");
    hbCGameProcess.fun = injector::MakeCALL(pattern.get_first(0), CGameProcessHook, true).get();

    pattern = find_pattern("A1 ? ? ? ? 50 8B 08 FF 51 40", "A1 ? ? ? ? 68 ? ? ? ? 8B 08 50 FF 51 40 8B F8");
    if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
    {
        static auto Direct3DDevice = *pattern.get_first<LPDIRECT3DDEVICE9*>(1);
        struct AuxBeforeResetHook
        {
            void operator()(injector::reg_pack& regs)
            {
                FusionFix::onBeforeReset().executeAll();
                *(LPDIRECT3DDEVICE9*)&regs.eax = *Direct3DDevice;
            }
        };
        
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));
        pattern = hook::pattern("A1 ? ? ? ? C7 05 ? ? ? ? ? ? ? ? 8B 08 68");
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));
        pattern = hook::pattern("A1 ? ? ? ? 68 ? ? ? ? 8B 08 50 FF 51 40 A1");
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));

        pattern = hook::pattern("A1 ? ? ? ? 50 8B 08 FF 91 ? ? ? ? 8B 3D");
        struct AuxEndSceneHook
        {
            void operator()(injector::reg_pack& regs)
            {
                *(LPDIRECT3DDEVICE9*)&regs.eax = *Direct3DDevice;
                DeviceChange::EndScene(*Direct3DDevice);
            }
        }; injector::MakeInline<AuxEndSceneHook>(pattern.get_first(0));
    }
    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
    {
        auto renderTargetReset = hook::pattern("51 8B 0D ? ? ? ? 8B 01 8B 50 4C 56 57 FF D2 33 FF 39 3D");
        if (!renderTargetReset.empty()) // 1.0.7.0, 1.1.2.0
        {
            // The factory has unbound its targets but has not started iterating them yet.
            // Destroy owned targets now: onBeforeReset runs after native texture release on these builds.
            static auto BeforeRenderTargetResetHook = safetyhook::create_mid(renderTargetReset.get_first(16), [](SafetyHookContext&)
            {
                FusionFix::onBeforeRenderTargetReset().executeAll();
            });
        }

        pattern = hook::pattern("8B 08 8B 51 40 68 ? ? ? ? 50 FF D2 8B");
        struct AuxBeforeResetHook
        {
            void operator()(injector::reg_pack& regs)
            {
                FusionFix::onBeforeReset().executeAll();
                regs.ecx = *(uint32_t*)regs.eax;
                regs.edx = *(uint32_t*)(regs.ecx + 0x40);
            }
        };
        
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));
        pattern = hook::pattern("8B 08 8B 51 40 68 ? ? ? ? 50 FF D2 85 C0");
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));
        pattern = hook::pattern("8B 08 8B 51 40 68 ? ? ? ? 50 FF D2 A1 ? ? ? ? 8B 0D");
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));
        pattern = hook::pattern("8B 08 8B 51 40 68 ? ? ? ? 50 FF D2 A1 ? ? ? ? 85 C0");
        injector::MakeInline<AuxBeforeResetHook>(pattern.get_first(0));

        pattern = hook::pattern("A1 ? ? ? ? 8B 10 50");
        static auto Direct3DDevice = *pattern.get_first<LPDIRECT3DDEVICE9*>(1);
        struct AuxEndSceneHook
        {
            void operator()(injector::reg_pack& regs)
            {
                *(LPDIRECT3DDEVICE9*)&regs.eax = *Direct3DDevice;
                DeviceChange::EndScene(*Direct3DDevice);
            }
        }; injector::MakeInline<AuxEndSceneHook>(pattern.get_first(0));
    }

    // The end of CDeferredLightingHelper::CreateGBufferTargets
    pattern = find_pattern("FF 35 ? ? ? ? E8 ? ? ? ? 83 C4 04 E8 ? ? ? ? 5F 83 C4 38 C3", "A1 ? ? ? ? 50 E8 ? ? ? ? 83 C4 04 E8 ? ? ? ? 5E 5B 5F 83 C4 38 C3");
    DeviceChange::hbBindSceneDepth.fun = injector::MakeCALL(pattern.get_first(6), DeviceChange::BindSceneDepth, true).get();

    pattern = find_pattern("C6 05 ? ? ? ? ? 85 C0 74 02 FF D0 E8", "C6 05 ? ? ? ? ? 74 02 FF D0 E8");
    static auto ActivateAppHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
    {
        FusionFix::onActivateApp().executeAll(true);
    });

    pattern = find_pattern("C6 05 ? ? ? ? ? 85 C0 74 02 FF D0 80 3D", "C6 05 ? ? ? ? ? 74 02 FF D0 8B 54 24 10", "C6 05 ? ? ? ? ? 74 02 FF D0 80 3D");
    static auto DeactivateAppHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
    {
        FusionFix::onActivateApp().executeAll(false);
    });

    pattern = find_pattern("81 EC ? ? ? ? A1 ? ? ? ? 33 C4 89 84 24 ? ? ? ? 8B 84 24 ? ? ? ? 53 56 68", "81 EC ? ? ? ? A1 ? ? ? ? 33 C4 89 84 24 ? ? ? ? 8B 84 24 ? ? ? ? 53 55 56 68 ? ? ? ? 50 E8");
    static auto ReadGameConfigHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
    {
        FusionFix::onReadGameConfig().executeAll();
    });

    initializationFutures = FusionFix::onInitEventAsync().executeAllAsync();

    FusionFix::onInitEvent().executeAll();
}

extern "C"
{
    void __declspec(dllexport) InitializeASI()
    {
        std::call_once(CallbackHandler::flag, []()
        {
            CompatibilityWarnings();
            CallbackHandler::RegisterCallback(Init, hook::pattern("F3 0F 10 44 24 ? F3 0F 59 05 ? ? ? ? EB ? E8"));
        });
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        if (!IsUALPresent()) { InitializeASI(); }
    }
    if (reason == DLL_PROCESS_DETACH)
    {
        FusionFix::onShutdownEvent().executeAll();
    }
    return TRUE;
}