module;

#include <common.hxx>
#include <concepts>
#include <mutex>
#include <set>
#include <unordered_set>
#include <unordered_map>
#include <fstream>
#include <atomic>
#include <tuple>
#include <chrono>
#include <D3DX9Shader.h>
#include <d3dx9tex.h>
#include <format>

export module shaders;

import common;
import comvars;
import d3dx9_43;
import hdr;
import memory;
import natives;
import seasonal;
import settings;
import shadows;
import timecycext;

template<typename T, typename ... U>
concept IsAnyOf = (std::same_as<T, U> || ...);

template<typename T>
using remove_cvref_t = std::remove_cvref_t<std::remove_pointer_t<std::decay_t<T>>>;

export template <typename T> requires IsAnyOf<remove_cvref_t<T>, IDirect3DPixelShader9, IDirect3DVertexShader9>
int GetFusionShaderID(T pShader)
{
    if (pShader)
    {
        UINT len = 0;
        pShader->GetFunction(nullptr, &len);
        std::vector<uint8_t> pbFunc(len + len % 4);
        pShader->GetFunction(pbFunc.data(), &len);
        static auto sFusionShader = to_bytes("FusionShader");
        auto s = pattern_str(sFusionShader);
        while (s.back() == ' ' || s.back() == '0') s.pop_back();
        auto pattern = hook::range_pattern((uintptr_t)pbFunc.data(), (uintptr_t)pbFunc.data() + pbFunc.size(), s);
        if (!pattern.empty()) {
            auto id = *pattern.get_first<int>(sFusionShader.size() - 1);
            if constexpr (IsAnyOf<remove_cvref_t<T>, IDirect3DVertexShader9>)
                if(id >= 0)
                    id -= 2000;
            return id;
        }
    }
    return -1;
}

// Prepare the shared effect library after the logos, while CApp::UpdateLoop still pumps the native loading loop.
// D3D9 needs draws to warm the driver. These representative layouts and targets do not cover every model layout
// or graphics-setting combination; effects loaded later retain the normal loading-screen warm-up.
namespace ShaderWarmUp
{
    constexpr uint32_t nFramePairs = 24;
    constexpr uint32_t nLoadingScreenPairs = 600;
    constexpr double fLoadingScreenMs = 1500.0;

    struct Pair
    {
        IDirect3DVertexShader9* pVertexShader{};
        IDirect3DPixelShader9* pPixelShader{};
        std::vector<std::pair<D3DRENDERSTATETYPE, DWORD>> States;
        std::string Name;
    };

    std::mutex Lock;
    std::vector<uintptr_t> Effects, UsedEffects;
    std::unordered_set<uintptr_t> Used;
    std::set<std::tuple<IDirect3DVertexShader9*, IDirect3DPixelShader9*, std::vector<std::pair<D3DRENDERSTATETYPE, DWORD>>>> Known;
    std::unordered_map<uintptr_t, std::vector<Pair>> Pairs;
    std::vector<Pair> First;
    const int32_t* RenderStates{};
    const DWORD* DefaultRenderStates{};

    enum class Startup { Waiting, Preparing, Complete };
    std::atomic<Startup> startup{ Startup::Waiting };
    bool startupEnabled{};
    IDirect3DQuery9* completion{};
    uint64_t started{}, submitted{}, succeeded{}, failed{}, collected{};
    HRESULT lastError{};
    std::ofstream log;

    void(__cdecl* CFont__InitPerFrame)(){};
    void(__cdecl* CFont__SetScale)(float, float){};
    void(__cdecl* CFont__SetColor)(uint32_t){};
    void(__cdecl* CFont__SetOrientation)(int32_t){};
    void(__cdecl* CFont__SetFontStyle)(int32_t){};
    decltype(CSettings::GetFontPrintString()) CFont__PrintString{};
    void(__cdecl* CFont__RenderFontBuffer)(){};
    decltype(D3DXGetShaderInputSemantics)* GetInputSemantics{};
    decltype(D3DXGetShaderOutputSemantics)* GetOutputSemantics{};

    namespace Diagnostics
    {
        LARGE_INTEGER frequency{}, origin{};
        std::mutex logLock, framesLock;
        std::filesystem::path framesPath;
        bool captureStartupFrames{};
        std::atomic<bool> startupReleased{};
        std::atomic<uint64_t> effectLoads{}, effectFailures{}, firstEffectTick{}, lastEffectTick{}, gameUpdates{};
        std::atomic<bool> appActive{ true };
        IDirect3DQuery9* fence{};
        uint64_t fenceSerial{}, completedSerial{};
        bool fencePending{}, fenceUnavailable{}, deviceLogged{}, inLoading{}, menuSeen{}, worldActive{}, measuring{};
        uint32_t segment{};
        uint64_t updateBaseline{}, lastTick{}, segmentTick{};
        double activeMs{};
        struct Sample
        {
            uint32_t Segment;
            int32_t Episode;
            double SinceStart, Wall, Active, Interval;
            uint64_t Effects, Collected, Submitted, Completed, Failures;
        };
        std::vector<Sample> frames;
        bool frameHeader{}, sampleLimitLogged{};

        uint64_t Tick()
        {
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            return tick.QuadPart;
        }
        double Milliseconds(uint64_t ticks)
        {
            return 1000.0 * static_cast<double>(ticks) / static_cast<double>(frequency.QuadPart);
        }
        void Trace(std::string_view event, std::string_view details = {}, bool flush = false)
        {
            if (!frequency.QuadPart) return;
            auto time = Milliseconds(Tick() - origin.QuadPart);
            std::lock_guard lock(logLock);
            log << std::fixed << std::setprecision(3) << time << '\t' << event << '\t' << details << '\n';
            if (flush) log.flush();
        }
        void Counters(std::string_view event, bool flush = false)
        {
            Trace(event, std::format("effects={} effect_failures={} collected={} submitted={} successful_draws={} failed={} completed_serial={}",
                effectLoads.load(), effectFailures.load(), collected, submitted, succeeded, failed, completedSerial), flush);
        }
        void SaveFrames()
        {
            // Export outside the measured gameplay interval, including on a normal exit.
            std::lock_guard lock(framesLock);
            if (frames.empty() || framesPath.empty()) return;
            std::ofstream out(framesPath, std::ios::app);
            if (!out) return;
            if (!frameHeader)
            {
                out << "segment,episode,since_start_ms,world_wall_ms,world_active_ms,frame_ms,effect_loads,collected_passes,submitted_passes,gpu_completed_serial,failures\n";
                frameHeader = true;
            }
            out << std::fixed << std::setprecision(4);
            for (auto& frame : frames)
                out << frame.Segment << ',' << frame.Episode << ',' << frame.SinceStart << ',' << frame.Wall << ',' << frame.Active << ',' << frame.Interval
                    << ',' << frame.Effects << ',' << frame.Collected << ',' << frame.Submitted << ',' << frame.Completed << ',' << frame.Failures << '\n';
            frames.clear();
        }
        void DescribeDevice(IDirect3DDevice9* device, const char* event)
        {
            D3DDEVICE_CREATION_PARAMETERS creation{};
            D3DADAPTER_IDENTIFIER9 adapter{};
            D3DPRESENT_PARAMETERS present{};
            IDirect3D9* d3d = nullptr;
            if (SUCCEEDED(device->GetCreationParameters(&creation)) && SUCCEEDED(device->GetDirect3D(&d3d)))
            {
                d3d->GetAdapterIdentifier(creation.AdapterOrdinal, 0, &adapter);
                d3d->Release();
            }
            IDirect3DSwapChain9* swap = nullptr;
            if (SUCCEEDED(device->GetSwapChain(0, &swap)))
            {
                swap->GetPresentParameters(&present);
                swap->Release();
            }
            Trace(event, std::format("gpu={} vendor={:X} device={:X} driver={:X} width={} height={} format={} samples={} interval={}",
                adapter.Description, adapter.VendorId, adapter.DeviceId, adapter.DriverVersion.QuadPart,
                present.BackBufferWidth, present.BackBufferHeight, static_cast<int>(present.BackBufferFormat),
                static_cast<int>(present.MultiSampleType), present.PresentationInterval));
        }
        void PollFence(IDirect3DDevice9* device)
        {
            if (fenceUnavailable) return;
            if (fencePending)
            {
                // Diagnostics never flush or wait for GPU completion during gameplay.
                auto result = fence->GetData(nullptr, 0, 0);
                if (result == S_FALSE) return;
                fencePending = false;
                if (FAILED(result))
                {
                    Trace("gpu_fence_error", std::format("hr={:08X}", static_cast<uint32_t>(result)));
                    fence->Release(); fence = nullptr;
                    fenceUnavailable = true;
                    return;
                }
                completedSerial = fenceSerial;
                Counters("gpu_fence_passed");
            }
            if (submitted == completedSerial) return;
            if (!fence)
            {
                auto result = device->CreateQuery(D3DQUERYTYPE_EVENT, &fence);
                if (FAILED(result))
                {
                    fenceUnavailable = true;
                    Trace("gpu_fence_unavailable", std::format("hr={:08X}", static_cast<uint32_t>(result)));
                    return;
                }
            }
            if (SUCCEEDED(fence->Issue(D3DISSUE_END)))
            {
                fencePending = true;
                fenceSerial = submitted;
                Trace("gpu_fence_issued", std::format("submitted_serial={}", fenceSerial));
            }
        }
        void ObserveFrame(IDirect3DDevice9* device, bool loading, bool menu)
        {
            auto tick = Tick();
            if (!deviceLogged) { DescribeDevice(device, "device"); deviceLogged = true; }
            PollFence(device);
            if (loading != inLoading)
            {
                Counters(loading ? "loading_begin" : "loading_end");
                if (loading)
                {
                    SaveFrames();
                    worldActive = false;
                    updateBaseline = gameUpdates;
                }
                inLoading = loading;
            }
            if (menu && !menuSeen) { Counters("frontend_seen", true); menuSeen = true; }
            auto paused = (CTimer::ms_bUserPause && *CTimer::ms_bUserPause) || (CTimer::ms_bScriptPause && *CTimer::ms_bScriptPause);
            if (loading || menu || paused || !appActive || startup == Startup::Preparing || gameUpdates == updateBaseline)
            {
                lastTick = 0;
                return;
            }
            if (!worldActive)
            {
                segment++; worldActive = true; measuring = true; activeMs = 0.0; segmentTick = tick;
                DescribeDevice(device, "world_device");
                Counters("world_begin");
                Trace("measurement_begin", std::format("segment={} episode={} window_active_ms=120000", segment, _dwCurrentEpisode ? *_dwCurrentEpisode : -1));
            }
            if (measuring && lastTick)
            {
                auto interval = Milliseconds(tick - lastTick);
                activeMs += interval;
                {
                    std::lock_guard lock(framesLock);
                    if (frames.size() < 500000)
                        frames.push_back({ segment, _dwCurrentEpisode ? *_dwCurrentEpisode : -1, Milliseconds(tick - origin.QuadPart),
                            Milliseconds(tick - segmentTick), activeMs, interval, effectLoads.load(), collected, submitted, completedSerial, failed });
                    else if (!sampleLimitLogged) { Trace("sample_limit", "frame_limit=500000"); sampleLimitLogged = true; }
                }
                if (activeMs >= 120000.0)
                {
                    measuring = false;
                    Trace("measurement_complete", std::format("segment={} active_ms={:.3f}", segment, activeMs));
                    SaveFrames();
                }
            }
            lastTick = tick;
        }
        void Reset()
        {
            if (fence) { fence->Release(); fence = nullptr; }
            fencePending = false;
            fenceUnavailable = false;
            Trace("device_reset", std::format("submitted_serial={} completed_serial={}", submitted, completedSerial));
            lastTick = 0;
        }
        void Init()
        {
            QueryPerformanceFrequency(&frequency);
            QueryPerformanceCounter(&origin);
            if (SettingsPlugin().CfgPath().empty()) return;
            auto folder = SettingsPlugin().CfgPath().parent_path() / L"ShaderPreparationLogs";
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            if (error) return;
            SYSTEMTIME time{};
            GetSystemTime(&time);
            auto name = std::format("{:04}{:02}{:02}-{:02}{:02}{:02}-{}", time.wYear, time.wMonth, time.wDay,
                time.wHour, time.wMinute, time.wSecond, GetCurrentProcessId());
            log.open(folder / (name + ".log"), std::ios::trunc);
            framesPath = folder / (name + ".frames.csv");
            frames.reserve(20000);
            captureStartupFrames = std::filesystem::is_regular_file(folder / L"capture-startup.txt", error);
            Trace("run", std::format("prototype=6 build={} mode_requested={} capture={} driver_cache_state=unknown", rsc_GitSHA1, SettingsPlugin().Get("MAIN.ShaderPrecompile"), captureStartupFrames));
            auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            auto header = reinterpret_cast<IMAGE_NT_HEADERS*>(image + reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew);
            Trace("game_image", std::format("timestamp={:X} image_size={:X}", header->FileHeader.TimeDateStamp, header->OptionalHeader.SizeOfImage));
            HMODULE module = nullptr;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Init), &module))
            {
                image = reinterpret_cast<uintptr_t>(module);
                header = reinterpret_cast<IMAGE_NT_HEADERS*>(image + reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew);
                Trace("plugin_image", std::format("timestamp={:X} image_size={:X}", header->FileHeader.TimeDateStamp, header->OptionalHeader.SizeOfImage));
            }
            uint64_t hash = 14695981039346656037ull;
            for (auto& setting : SettingsPlugin().GetDescription().settings)
            {
                if (setting.id == "MAIN.ShaderPrecompile") continue;
                auto text = setting.id + "=" + SettingsPlugin().Get(setting.id);
                for (auto byte : text) { hash ^= static_cast<uint8_t>(byte); hash *= 1099511628211ull; }
                hash ^= '\n'; hash *= 1099511628211ull;
                Trace("setting", text);
            }
            Trace("settings_fingerprint", std::format("fnv64={:016X} excludes=MAIN.ShaderPrecompile", hash));
            FusionFix::onGameProcessEvent() += []() { gameUpdates++; };
            FusionFix::onActivateApp() += [](bool active)
            {
                appActive = active;
                Trace("application_active", active ? "active=1" : "active=0");
            };
            FusionFix::onExitEvent() += []()
            {
                SaveFrames();
                Trace("normal_exit");
                std::lock_guard lock(logLock);
                log.flush();
            };
        }
    }

    // Opt-in pixel diagnostics. Read the loading target directly after the text, then the swap-chain
    // back buffer at the end of the frame, so a later pass replacing the image is visible.
    void CaptureStartupSurface(IDirect3DDevice9* device, const char* label, bool backBuffer)
    {
        static auto save = reinterpret_cast<decltype(&D3DXSaveSurfaceToFileW)>(GetProcAddress(GetD3DX9_43DLL(), "D3DXSaveSurfaceToFileW"));
        IDirect3DSurface9* surface{};
        auto hr = backBuffer ? device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &surface) : device->GetRenderTarget(0, &surface);
        D3DSURFACE_DESC desc{};
        if (SUCCEEDED(hr))
        {
            surface->GetDesc(&desc);
            auto file = Diagnostics::framesPath;
            file.replace_extension(); // remove both .csv and .frames to share the run's basename
            file.replace_extension(std::string(label) + ".png");
            hr = save ? save(file.c_str(), D3DXIFF_PNG, surface, nullptr, nullptr) : E_NOINTERFACE;
            surface->Release();
        }
        Diagnostics::Trace("startup_capture", std::format("stage={} width={} height={} format={} hr={:08X}",
            label, desc.Width, desc.Height, static_cast<int>(desc.Format), static_cast<uint32_t>(hr)), true);
    }

    bool messageCapturePending{};
    void CaptureStartupFrame()
    {
        static bool firstMenu{}, done{};
        static uint64_t firstMenuTick{};
        if (done || Diagnostics::worldActive) { done = true; return; }
        auto device = RageDirect3DDevice9::m_pRealDevice ? *RageDirect3DDevice9::m_pRealDevice : nullptr;
        if (!device) return;
        if (messageCapturePending)
        {
            messageCapturePending = false;
            CaptureStartupSurface(device, "loading-backbuffer", true);
        }
        if (!Diagnostics::startupReleased || !(CMenuManager::m_MenuActive && *CMenuManager::m_MenuActive)) return;
        if (!firstMenu)
        {
            firstMenu = true;
            CaptureStartupSurface(device, "menu-first", true);
            firstMenuTick = GetTickCount64();
        }
        else if (GetTickCount64() - firstMenuTick >= 1000)
        {
            done = true;
            CaptureStartupSurface(device, "menu-settled", true);
        }
    }

    SafetyHookInline shInitEffect, shLoadShader;
    bool __fastcall InitEffect(uintptr_t effect, void* edx, const char* name, int32_t path)
    {
        auto ret = shInitEffect.unsafe_fastcall<bool>(effect, edx, name, path);
        if (ret)
        {
            auto tick = Diagnostics::Tick();
            uint64_t empty = 0;
            Diagnostics::firstEffectTick.compare_exchange_strong(empty, tick);
            Diagnostics::lastEffectTick = tick;
            Diagnostics::effectLoads++;
            std::lock_guard lock(Lock);
            Effects.push_back(effect);
        }
        else Diagnostics::effectFailures++;
        return ret;
    }

    // rage::grmShaderFx::grmShaderFx(datResource&): InstanceData's effect at +0x18.
    uintptr_t __fastcall LoadShader(uintptr_t shader, void* edx, void* resource)
    {
        auto ret = shLoadShader.unsafe_fastcall<uintptr_t>(shader, edx, resource);
        if (auto effect = *reinterpret_cast<uintptr_t*>(shader + 0x18))
        {
            std::lock_guard lock(Lock);
            if (Used.insert(effect).second)
                UsedEffects.push_back(effect);
        }
        return ret;
    }

    template<typename T>
    T* Shader(uintptr_t programs, uint32_t index)
    {
        if (index >= *reinterpret_cast<uint16_t*>(programs + 4))
            return nullptr;
        return *reinterpret_cast<T**>(*reinterpret_cast<uintptr_t*>(programs) + index * 12 + 8);
    }

    void Collect()
    {
        std::vector<uintptr_t> effects, used;
        {
            std::lock_guard lock(Lock);
            effects.swap(Effects);
            used.swap(UsedEffects);
        }
        for (auto effect : effects)
        {
            auto& pairs = Pairs[effect];
            auto techniques = *reinterpret_cast<uintptr_t*>(effect);
            auto techniqueCount = *reinterpret_cast<uint16_t*>(effect + 4);
            for (uint32_t t = 0; t < techniqueCount; t++)
            {
                auto passes = *reinterpret_cast<uintptr_t*>(techniques + t * 16 + 8);
                auto passCount = *reinterpret_cast<uint16_t*>(techniques + t * 16 + 12);
                for (uint32_t p = 0; p < passCount; p++)
                {
                    auto pass = reinterpret_cast<uint32_t*>(passes + p * 32);
                    Pair pair{ Shader<IDirect3DVertexShader9>(effect + 16, pass[0]), Shader<IDirect3DPixelShader9>(effect + 24, pass[3]) };
                    if (!pair.pVertexShader || !pair.pPixelShader)
                        continue;
                    // rage::grcEffect::Technique::Pass::Bind translates the authored states through this PC table.
                    auto states = reinterpret_cast<uint32_t*>(pass[6]);
                    auto count = *reinterpret_cast<uint16_t*>(reinterpret_cast<uintptr_t>(pass) + 28);
                    for (uint32_t s = 0; RenderStates && s < count; s++)
                        if (states[s * 2] < 43 && RenderStates[states[s * 2]] != -1)
                            pair.States.emplace_back(static_cast<D3DRENDERSTATETYPE>(RenderStates[states[s * 2]]), states[s * 2 + 1]);
                    if (!Known.emplace(pair.pVertexShader, pair.pPixelShader, pair.States).second)
                        continue;
                    auto name = *reinterpret_cast<const char**>(effect + 32);
                    auto technique = *reinterpret_cast<const char**>(techniques + t * 16 + 4);
                    pair.Name = std::string(name ? name : "?") + ":" + (technique ? technique : "?") + ":" + std::to_string(p);
                    pair.pVertexShader->AddRef();
                    pair.pPixelShader->AddRef();
                    pairs.push_back(std::move(pair));
                    collected++;
                }
            }
        }
        for (auto effect : used)
            if (auto it = Pairs.find(effect); it != Pairs.end())
            {
                First.insert(First.end(), std::make_move_iterator(it->second.begin()), std::make_move_iterator(it->second.end()));
                Pairs.erase(it);
            }
        if (!effects.empty())
        {
            Diagnostics::Counters("effects_collected");
            Diagnostics::Trace("effect_load_span", std::format("first_ms={:.3f} last_ms={:.3f}",
                Diagnostics::Milliseconds(Diagnostics::firstEffectTick - Diagnostics::origin.QuadPart),
                Diagnostics::Milliseconds(Diagnostics::lastEffectTick - Diagnostics::origin.QuadPart)));
        }
    }

    bool Next(Pair& pair)
    {
        if (First.empty())
        {
            while (!Pairs.empty() && Pairs.begin()->second.empty())
                Pairs.erase(Pairs.begin());
            if (Pairs.empty())
                return false;
            First.swap(Pairs.begin()->second);
            Pairs.erase(Pairs.begin());
        }
        pair = std::move(First.back());
        First.pop_back();
        return true;
    }

    // D3DSBT_ALL covers shader, texture and stream bindings. Targets and shader constants are saved explicitly.
    struct SavedState
    {
        IDirect3DDevice9* Device;
        IDirect3DStateBlock9* Block{};
        IDirect3DSurface9* Targets[4]{};
        IDirect3DSurface9* Depth{};
        D3DVIEWPORT9 Viewport{};
        std::array<float, 256 * 4> vertexConstants{};
        std::array<float, 224 * 4> pixelConstants{};
        explicit SavedState(IDirect3DDevice9* device) : Device(device)
        {
            Device->CreateStateBlock(D3DSBT_ALL, &Block);
            if (!Block)
                return;
            // The warm-up replaces the full SM3 constant banks. Preserve them across the
            // state-block apply as well; the front end can reuse constants set before loading.
            if (FAILED(Device->GetVertexShaderConstantF(0, vertexConstants.data(), 256)) ||
                FAILED(Device->GetPixelShaderConstantF(0, pixelConstants.data(), 224)))
            {
                Block->Release();
                Block = nullptr;
                return;
            }
            for (DWORD i = 0; i < 4; i++)
                Device->GetRenderTarget(i, &Targets[i]);
            Device->GetDepthStencilSurface(&Depth);
            Device->GetViewport(&Viewport);
        }
        ~SavedState()
        {
            if (!Block)
                return;
            Device->SetDepthStencilSurface(nullptr);
            for (DWORD i = 1; i < 4; i++)
                Device->SetRenderTarget(i, nullptr);
            for (DWORD i = 0; i < 4; i++)
            {
                Device->SetRenderTarget(i, Targets[i]);
                if (Targets[i]) Targets[i]->Release();
            }
            Device->SetDepthStencilSurface(Depth);
            Block->Apply();
            Device->SetVertexShaderConstantF(0, vertexConstants.data(), 256);
            Device->SetPixelShaderConstantF(0, pixelConstants.data(), 224);
            Device->SetViewport(&Viewport);
            if (Depth) Depth->Release();
            Block->Release();
        }
    };

    // A declaration matching every declared vertex input, rather than the loading screen's XYZ declaration.
    HRESULT DrawPair(IDirect3DDevice9* device, const Pair& pair, IDirect3DSurface9** targets, IDirect3DSurface9* hdr)
    {
        UINT size = 0;
        auto result = pair.pVertexShader->GetFunction(nullptr, &size);
        if (FAILED(result)) return result;
        std::vector<DWORD> code((size + 3) / 4);
        result = pair.pVertexShader->GetFunction(code.data(), &size);
        if (FAILED(result)) return result;
        D3DXSEMANTIC semantics[32]{};
        UINT count = 32;
        result = GetInputSemantics(code.data(), semantics, &count);
        if (FAILED(result) || !count || count > 16) return D3DERR_INVALIDCALL;
        std::vector<D3DVERTEXELEMENT9> elements;
        for (UINT i = 0; i < count; i++)
            elements.push_back({ 0, static_cast<WORD>(i * 16), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT,
                static_cast<BYTE>(semantics[i].Usage), static_cast<BYTE>(semantics[i].UsageIndex) });
        elements.push_back(D3DDECL_END());
        IDirect3DVertexDeclaration9* declaration = nullptr;
        result = device->CreateVertexDeclaration(elements.data(), &declaration);
        if (FAILED(result)) return result;
        result = device->SetVertexDeclaration(declaration);
        declaration->Release();
        if (FAILED(result)) return result;

        std::array<float, 3 * 16 * 4> vertices{};
        for (UINT v = 0; v < 3; v++)
            for (UINT i = 0; i < count; i++)
            {
                auto data = &vertices[(v * count + i) * 4];
                data[3] = 1.0f;
                if (semantics[i].Usage == D3DDECLUSAGE_POSITION)
                {
                    data[0] = v == 1 ? 0.5f : -0.5f;
                    data[1] = v == 2 ? 0.5f : -0.5f;
                    data[2] = 0.5f;
                }
            }
        size = 0;
        result = pair.pPixelShader->GetFunction(nullptr, &size);
        if (FAILED(result)) return result;
        code.resize((size + 3) / 4);
        result = pair.pPixelShader->GetFunction(code.data(), &size);
        if (FAILED(result)) return result;
        D3DXSEMANTIC outputs[16]{};
        UINT outputCount = 16, targetCount = 1;
        result = GetOutputSemantics(code.data(), outputs, &outputCount);
        if (FAILED(result) || outputCount > 16) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < outputCount; i++)
            if (outputs[i].Usage == D3DDECLUSAGE_COLOR)
                targetCount = std::max(targetCount, outputs[i].UsageIndex + 1);
        if (targetCount > 4) return D3DERR_INVALIDCALL;
        for (DWORD i = 1; i < 4; i++)
            if (FAILED(result = device->SetRenderTarget(i, i < targetCount ? targets[i] : nullptr))) return result;
        if (FAILED(result = device->SetRenderTarget(0, targets[0]))) return result;
        D3DVIEWPORT9 viewport{ 0, 0, 4, 4, 0.0f, 1.0f };
        device->SetViewport(&viewport);
        if (FAILED(result = device->SetVertexShader(pair.pVertexShader))) return result;
        if (FAILED(result = device->SetPixelShader(pair.pPixelShader))) return result;
        for (uint32_t s = 0; s < 43; s++)
            if (RenderStates[s] != -1)
                if (FAILED(result = device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(RenderStates[s]), DefaultRenderStates[s]))) return result;
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
        for (auto [state, value] : pair.States)
            if (FAILED(result = device->SetRenderState(state, value))) return result;
        result = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, vertices.data(), count * 16);
        if (SUCCEEDED(result)) succeeded++;
        else
        {
            failed++; lastError = result;
            if (failed <= 16) Diagnostics::Trace("draw_failed", std::format("target=A8R8G8B8 pass={} hr={:08X}", pair.Name, static_cast<uint32_t>(result)));
        }
        // Single-target effects also run against the HDR scene format. MRT effects use the G-buffer profile.
        if (targetCount == 1 && hdr && SUCCEEDED(device->SetRenderTarget(0, hdr)))
        {
            device->SetViewport(&viewport);
            result = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, vertices.data(), count * 16);
            if (SUCCEEDED(result)) succeeded++;
            else
            {
                failed++; lastError = result;
                if (failed <= 16) Diagnostics::Trace("draw_failed", std::format("target=HDR pass={} hr={:08X}", pair.Name, static_cast<uint32_t>(result)));
            }
        }
        return S_OK;
    }

    HRESULT Batch(IDirect3DDevice9* device, bool firstGame,
        std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max())
    {
        SavedState saved(device);
        if (!saved.Block) return E_FAIL;
        IDirect3DSurface9* targets[4]{};
        IDirect3DSurface9* depth = nullptr;
        IDirect3DSurface9* hdr = nullptr;
        auto result = device->CreateDepthStencilSurface(4, 4, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &depth, nullptr);
        for (auto& target : targets)
            if (SUCCEEDED(result))
                result = device->CreateRenderTarget(4, 4, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr);
        device->CreateRenderTarget(4, 4, D3DFMT_A16B16G16R16F, D3DMULTISAMPLE_NONE, 0, FALSE, &hdr, nullptr);
        if (SUCCEEDED(result))
        {
            device->SetDepthStencilSurface(nullptr);
            for (DWORD i = 1; i < 4; i++) device->SetRenderTarget(i, nullptr);
            for (DWORD i = 0; i < 4; i++)
                if (FAILED(result = device->SetRenderTarget(i, targets[i]))) break;
            if (SUCCEEDED(result)) result = device->SetDepthStencilSurface(depth);
        }
        if (SUCCEEDED(result))
        {
            D3DVIEWPORT9 viewport{ 0, 0, 4, 4, 0.0f, 1.0f };
            device->SetViewport(&viewport);
            device->SetStreamSourceFreq(0, 1);
            device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            device->SetRenderState(D3DRS_ZENABLE, TRUE);
            device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
            device->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
            std::array<float, 256 * 4> constants{};
            for (UINT i = 0; i < 256; i++) constants[i * 4 + i % 4] = 1.0f;
            device->SetVertexShaderConstantF(0, constants.data(), 256);
            device->SetPixelShaderConstantF(0, constants.data(), 224);
            Pair pair;
            for (uint32_t i = 0; (firstGame || i < nFramePairs) && Next(pair); i++)
            {
                auto draw = DrawPair(device, pair, targets, hdr);
                submitted++;
                if (FAILED(draw))
                {
                    failed++; lastError = draw;
                    if (failed <= 16) Diagnostics::Trace("preparation_failed", std::format("pass={} hr={:08X}", pair.Name, static_cast<uint32_t>(draw)));
                }
                pair.pVertexShader->Release();
                pair.pPixelShader->Release();
                if (FAILED(draw) && draw != D3DERR_INVALIDCALL)
                {
                    result = draw;
                    break;
                }
                if (deadline != std::chrono::steady_clock::time_point::max() && std::chrono::steady_clock::now() >= deadline)
                    break;
            }
        }
        device->SetDepthStencilSurface(nullptr);
        for (DWORD i = 1; i < 4; i++) device->SetRenderTarget(i, nullptr);
        for (auto target : targets) if (target) target->Release();
        if (depth) depth->Release();
        if (hdr) hdr->Release();
        return result;
    }

    void Finish(const char* reason)
    {
        if (completion) { completion->Release(); completion = nullptr; }
        Diagnostics::Trace("startup_finished", std::format("reason={} elapsed_ms={} last_error={:08X}", reason,
            GetTickCount64() - started, static_cast<uint32_t>(lastError)), true);
        Diagnostics::Counters("startup_counters");
        startup = Startup::Complete;
    }

    void DrawMessage(SafetyHookContext&)
    {
        if (startup != Startup::Preparing || !rage::pCurrentViewport || !rage::GetCurrentViewport())
            return;
        auto device = RageDirect3DDevice9::m_pRealDevice ? *RageDirect3DDevice9::m_pRealDevice : nullptr;
        if (!device) return;
        device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 0), 1.0f, 0);
        CFont__InitPerFrame();
        CFont__SetFontStyle(0);
        CFont__SetScale(0.3f, 0.4f);
        CFont__SetColor(0xFFAAAAAA);
        CFont__SetOrientation(2);
        CFont__PrintString(0.96f, 0.91f, L"COMPILING SHADERS...", -1, -1);
        CFont__RenderFontBuffer();
        static bool drawn = false;
        if (!drawn)
        {
            Diagnostics::Trace("startup_message_submitted", "pass=CLoadingScreens::Render", true);
            drawn = true;
            if (Diagnostics::captureStartupFrames)
            {
                CaptureStartupSurface(device, "loading-target", false);
                messageCapturePending = true;
            }
        }
    }

    int64_t nTicksLeft{}, nLastFrame{};
    uint32_t nPairsLeft{}, nLoadedBefore{};
    bool bLoading{}, bDrewLastFrame{}, bFirstGame = true;

    void Draw()
    {
        auto device = RageDirect3DDevice9::m_pRealDevice ? *RageDirect3DDevice9::m_pRealDevice : nullptr;
        if (!device) return;
        LARGE_INTEGER now{}, frequency{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        auto loading = (CMenuManager::bLoadscreenShown && *CMenuManager::bLoadscreenShown) || bLoadingShown;
        Diagnostics::ObserveFrame(device, loading, CMenuManager::m_MenuActive && *CMenuManager::m_MenuActive);
        if (loading && !bLoading)
        {
            nTicksLeft = static_cast<int64_t>(fLoadingScreenMs * frequency.QuadPart / 1000.0);
            nPairsLeft = nLoadingScreenPairs;
            nLoadedBefore = LoadingScreenWork::nResourcesLoaded;
        }
        else if (loading && bDrewLastFrame) nTicksLeft -= now.QuadPart - nLastFrame;
        else if (!loading && bLoading && LoadingScreenWork::nResourcesLoaded - nLoadedBefore >= LoadingScreenWork::nGameResources)
            bFirstGame = false;
        bLoading = loading;
        nLastFrame = now.QuadPart;
        bDrewLastFrame = false;
        Collect();
        if (startup == Startup::Waiting) return;

        if (startup == Startup::Preparing)
        {
            if (!started)
            {
                started = GetTickCount64();
                Diagnostics::Counters("startup_prepare_begin");
            }
            if (GetTickCount64() - started > 120000) { Finish("aborted-timeout"); return; }
            if (completion)
            {
                auto result = completion->GetData(nullptr, 0, D3DGETDATA_FLUSH);
                if (result == S_FALSE) return;
                if (FAILED(result)) { lastError = result; Finish("aborted-query"); return; }
                // Check effects published while the previous batch was in flight.
                completion->Release(); completion = nullptr;
                if (First.empty() && Pairs.empty())
                {
                    std::lock_guard lock(Lock);
                    if (Effects.empty()) { Finish(failed ? "complete-with-errors" : "complete"); return; }
                }
            }
            auto before = submitted;
            auto batchTick = Diagnostics::Tick();
            // Yield to the loading loop between passes when a cold driver takes longer to compile them.
            auto result = Batch(device, false, std::chrono::steady_clock::now() + std::chrono::milliseconds(4));
            Diagnostics::Trace("warmup_batch", std::format("phase=startup passes={} cpu_ms={:.3f}", submitted - before,
                Diagnostics::Milliseconds(Diagnostics::Tick() - batchTick)));
            Diagnostics::PollFence(device);
            if (FAILED(result)) { lastError = result; Finish("aborted-device"); return; }
            while (!Pairs.empty() && Pairs.begin()->second.empty()) Pairs.erase(Pairs.begin());
            if (First.empty() && Pairs.empty())
            {
                result = device->CreateQuery(D3DQUERYTYPE_EVENT, &completion);
                if (SUCCEEDED(result)) result = completion->Issue(D3DISSUE_END);
                if (FAILED(result)) { lastError = result; Finish("aborted-query"); }
            }
            return;
        }

        if (!loading || LoadingScreenWork::nResourcesLoaded - nLoadedBefore < LoadingScreenWork::nGameResources)
            return;
        if (!bFirstGame && (nTicksLeft <= 0 || !nPairsLeft)) return;
        if (First.empty() && Pairs.empty()) return;
        auto before = submitted;
        auto batchTick = Diagnostics::Tick();
        auto result = Batch(device, bFirstGame);
        Diagnostics::Trace("warmup_batch", std::format("phase=loading passes={} cpu_ms={:.3f}", submitted - before,
            Diagnostics::Milliseconds(Diagnostics::Tick() - batchTick)));
        Diagnostics::PollFence(device);
        if (FAILED(result)) lastError = result;
        nPairsLeft -= static_cast<uint32_t>(std::min<uint64_t>(nPairsLeft, submitted - before));
        bDrewLastFrame = submitted != before;
    }

    void Install()
    {
        Diagnostics::Init();
        auto effect = hook::pattern("81 EC 04 01 00 00 53 55 56 57 8B F9 E8 ? ? ? ? 8B 9C 24 18 01 00 00 85 DB 0F 84");
        auto shader = hook::pattern("81 EC 04 04 00 00 53 56 57 8B F1 E8 ? ? ? ? 8B 9C 24 14 04 00 00 53 8D 4E 14 C7 06");
        if (effect.size() != 1 || shader.size() != 1) return; // Complete Edition; legacy warm-up is unchanged.
        auto dll = GetD3DX9_43DLL();
        GetInputSemantics = reinterpret_cast<decltype(GetInputSemantics)>(GetProcAddress(dll, "D3DXGetShaderInputSemantics"));
        GetOutputSemantics = reinterpret_cast<decltype(GetOutputSemantics)>(GetProcAddress(dll, "D3DXGetShaderOutputSemantics"));
        if (!GetInputSemantics || !GetOutputSemantics) return;

        auto states = hook::pattern("53 55 8B E9 56 0F B7 5D 1C 33 F6 57 85 DB 7E ? 8B 45 18 8D 14 F0 8B 02 8B 3C 85");
        auto defaults = hook::pattern("8B 44 24 04 8B 54 24 08 56 8B 34 85 ? ? ? ? 89 14 85 ? ? ? ? 83 FE FF 74 ? A1");
        if (states.size() != 1 || defaults.size() != 1) return;
        RenderStates = *states.get_first<const int32_t*>(27);
        DefaultRenderStates = *defaults.get_first<const DWORD*>(19);
        shInitEffect = safetyhook::create_inline(effect.get_first(), InitEffect);
        shLoadShader = safetyhook::create_inline(shader.get_first(), LoadShader);
        if (!shInitEffect || !shLoadShader)
        {
            shInitEffect = {}; shLoadShader = {};
            Diagnostics::Trace("installation_failed", "effect_or_material_hook");
            return;
        }
        SettingsReader reader;
        startupEnabled = reader.ReadInteger("MAIN", "ShaderPrecompile", 1) != 0;
        auto wait = hook::pattern("80 3D ? ? ? ? 00 74 ? 80 3D ? ? ? ? 00 74 ? E8 ? ? ? ? 0F B6 05 ? ? ? ? 80 3D");
        auto font = hook::pattern("83 EC 08 C7 44 24 04 00 00 80 3F C7 04 24 00 00 80 3F E8 ? ? ? ? 68 FF FF FF 00 E8 ? ? ? ? 6A 01 E8");
        auto style = hook::pattern("53 56 E8 ? ? ? ? 8B 5C 24 0C 53 8D 34 C0 E8 ? ? ? ? 88 04 F5 ? ? ? ? 8D 43 FC");
        CFont__PrintString = CSettings::GetFontPrintString();
        auto buffer = hook::pattern("56 57 E8 ? ? ? ? 8B F0 8B CE 8B 14 B5 ? ? ? ? C1 E1 0B 8D B9 ? ? ? ? 3B D7");
        auto releaseViewport = hook::pattern("6A 01 6A 00 E8 ? ? ? ? 83 C4 08 E8 ? ? ? ? 5F 5E 5D 5B 8B E5 5D C3");
        if (font.size() == 1 && style.size() == 1 && CFont__PrintString && buffer.size() == 1)
        {
            CFont__InitPerFrame = reinterpret_cast<decltype(CFont__InitPerFrame)>(font.get_first());
            CFont__SetScale = reinterpret_cast<decltype(CFont__SetScale)>(injector::GetBranchDestination(font.get_first(18)).as_int());
            CFont__SetColor = reinterpret_cast<decltype(CFont__SetColor)>(injector::GetBranchDestination(font.get_first(28)).as_int());
            CFont__SetOrientation = reinterpret_cast<decltype(CFont__SetOrientation)>(injector::GetBranchDestination(font.get_first(35)).as_int());
            CFont__SetFontStyle = reinterpret_cast<decltype(CFont__SetFontStyle)>(style.get_first());
            CFont__RenderFontBuffer = reinterpret_cast<decltype(CFont__RenderFontBuffer)>(buffer.get_first());
        }
        else startupEnabled = false;
        // CLoadingScreens::Render releases its viewport before EndRender. CFont still needs its window here.
        static SafetyHookMid messageHook;
        if (startupEnabled && releaseViewport.size() == 1 && rage::pCurrentViewport)
            messageHook = safetyhook::create_mid(releaseViewport.get_first(), DrawMessage);
        if (!messageHook) startupEnabled = false;
        if (wait.size() == 1)
        {
            // CApp::UpdateLoop: retain the post-logo wait while the render thread finishes the shared library.
            // The cmp has executed; leave bDisplayingIntroScreens itself alone and only extend the loop branch.
            static auto StartupWaitHook = safetyhook::create_mid(wait.get_first(16), [](SafetyHookContext& regs)
            {
                static bool entered = false, logosDone = false;
                if (!entered) { Diagnostics::Trace("startup_loop_enter"); entered = true; }
                if ((regs.eflags & 0x40) && !logosDone) { Diagnostics::Trace("logos_complete"); logosDone = true; }
                if ((regs.eflags & 0x40) && startup == Startup::Waiting) startup = Startup::Preparing;
                if (startup == Startup::Preparing) regs.eflags &= ~0x40;
                else if ((regs.eflags & 0x40) && !Diagnostics::startupReleased)
                {
                    Diagnostics::Trace("startup_loop_released", {}, true);
                    Diagnostics::startupReleased = true;
                }
            });
            if (!StartupWaitHook) startupEnabled = false;
        }
        else startupEnabled = false;
        if (!startupEnabled) startup = Startup::Complete;
        Diagnostics::Trace("installed", std::format("startup={} wait={} font={} style={} print={} buffer={} message_hook={} print_source=settings profiles=representative layout=FLOAT4",
            startupEnabled, wait.size(), font.size(), style.size(), int(CFont__PrintString != nullptr), buffer.size(), bool(messageHook)), true);
        FusionFix::onEndScene() += Draw;
        if (Diagnostics::captureStartupFrames)
            FusionFix::onAfterEndScene() += CaptureStartupFrame;
        FusionFix::onBeforeReset() += []()
        {
            if (completion) { completion->Release(); completion = nullptr; }
            Diagnostics::Reset();
        };
    }
}

class Shaders
{
    static void OnBeforeLighting()
    {
        auto pDevice = rage::grcDevice::GetD3DDevice();

        {
            static auto AzimuthColorIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "AzimuthColor");
            static auto AzimuthHeightIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "AzimuthHeight");
            auto& AzimuthColor = rage::grmShaderInfo::getShaderParamData(AzimuthColorIdx);
            auto& AzimuthHeight = rage::grmShaderInfo::getShaderParamData(AzimuthHeightIdx);

            static float arr[4];
            arr[0] = AzimuthColor[0];
            arr[1] = AzimuthColor[1];
            arr[2] = AzimuthColor[2];
            arr[3] = AzimuthHeight[0];

            pDevice->SetPixelShaderConstantF(212, &arr[0], 1);
            pDevice->SetVertexShaderConstantF(228, &arr[0], 1);
        }

        {
            static auto AzimuthColorEastIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "AzimuthColorEast");
            static auto AzimuthStrengthIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "AzimuthStrength");
            auto& AzimuthColorEast = rage::grmShaderInfo::getShaderParamData(AzimuthColorEastIdx);
            auto& AzimuthStrength = rage::grmShaderInfo::getShaderParamData(AzimuthStrengthIdx);

            static float arr[4];
            arr[0] = AzimuthColorEast[0];
            arr[1] = AzimuthColorEast[1];
            arr[2] = AzimuthColorEast[2];
            arr[3] = AzimuthStrength[0];

            pDevice->SetPixelShaderConstantF(213, &arr[0], 1);
            pDevice->SetVertexShaderConstantF(229, &arr[0], 1);
        }

        {
            static auto SkyColorIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "SkyColor");
            static auto HDRExposureIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "HDRExposure");
            auto& SkyColor = rage::grmShaderInfo::getShaderParamData(SkyColorIdx);
            auto& HDRExposure = rage::grmShaderInfo::getShaderParamData(HDRExposureIdx);

            static float arr[4];
            arr[0] = SkyColor[0];
            arr[1] = SkyColor[1];
            arr[2] = SkyColor[2];
            arr[3] = HDRExposure[0];

            pDevice->SetPixelShaderConstantF(214, &arr[0], 1);
            pDevice->SetVertexShaderConstantF(234, &arr[0], 1);
        }

        {
            static auto SunColorIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "SunColor");
            static auto HDRSunExposureIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "HDRSunExposure");
            auto& SunColor = rage::grmShaderInfo::getShaderParamData(SunColorIdx);
            auto& HDRSunExposure = rage::grmShaderInfo::getShaderParamData(HDRSunExposureIdx);

            static float arr[4];
            arr[0] = SunColor[0];
            arr[1] = SunColor[1];
            arr[2] = SunColor[2];
            arr[3] = HDRSunExposure[0];

            pDevice->SetPixelShaderConstantF(215, &arr[0], 1);
            pDevice->SetVertexShaderConstantF(231, &arr[0], 1);
        }

        {
            static auto SunDirectionIdx = rage::grmShaderInfo::registerShaderParam("gta_atmoscatt_clouds.fxc", "SunDirection");
            auto& SunDirection = rage::grmShaderInfo::getShaderParamData(SunDirectionIdx);

            static float arr[4];
            arr[0] = SunDirection[0];
            arr[1] = (-1.0f * SunDirection[2]);
            arr[2] = SunDirection[1];
            arr[3] = 0.0f;

            pDevice->SetPixelShaderConstantF(216, &arr[0], 1);
            pDevice->SetVertexShaderConstantF(232, &arr[0], 1);
        }
    }

public:
    Shaders()
    {
        FusionFix::onInitEvent() += []()
        {
            ShaderWarmUp::Install();
        };

        static rage::grcRenderTargetPC* pHDRTexQuarter = nullptr;
        static float fOverrideTreeAlpha = 0.0f;

        static float fSHADOWFILTERSHARPShadowSoftness = 1.5f;
        static float fSHADOWFILTERSHARPShadowBias = 5.0f;

        static float fSHADOWFILTERSOFTShadowSoftness = 3.0f;
        static float fSHADOWFILTERSOFTShadowBias = 8.0f;

        static float fSHADOWFILTERCHSSShadowSoftness = 1.5f;
        static float fSHADOWFILTERCHSSShadowBias = 5.0f;
        static float fSHADOWFILTERCHSSMaxSoftness = 10.0f;

        static float fSSDensity = 0.9f;
        static float fSSDecay = 0.95f;

        static float fCascadeBlendSize = 0.1f;

        static float fMaxPQValue = 100.0f;

        static int nForceShadowFilter = 0;

        static bool bSmoothShorelines = true;

        static bool bSmoothLightVolumes = true;

        static bool bNoBloomColorShift = true;

        static auto bNoWindSway = false;

        FusionFix::onInitEvent() += []()
        {
            SettingsReader reader;
            fOverrideTreeAlpha = std::clamp(reader.ReadFloat("MISC", "OverrideTreeAlpha", 0.0f), 0.0f, 255.0f);
            fSHADOWFILTERSHARPShadowSoftness = reader.ReadFloat("SHADOWFILTERSHARP", "ShadowSoftness", 1.5f);
            fSHADOWFILTERSHARPShadowBias = reader.ReadFloat("SHADOWFILTERSHARP", "ShadowBias", 5.0f);
            fSHADOWFILTERSOFTShadowSoftness = reader.ReadFloat("SHADOWFILTERSOFT", "ShadowSoftness", 3.0f);
            fSHADOWFILTERSOFTShadowBias = reader.ReadFloat("SHADOWFILTERSOFT", "ShadowBias", 8.0f);

            fSHADOWFILTERCHSSShadowSoftness = reader.ReadFloat("SHADOWFILTERCHSS", "ShadowSoftness", 1.5f);
            fSHADOWFILTERCHSSShadowBias = reader.ReadFloat("SHADOWFILTERCHSS", "ShadowBias", 5.0f);
            fSHADOWFILTERCHSSMaxSoftness = reader.ReadFloat("SHADOWFILTERCHSS", "MaxSoftness", 10.0f);

            fSSDensity = std::clamp(reader.ReadFloat("SUNSHAFTS", "SunShaftsDensity", 0.9f), 0.0f, 1.0f);
            fSSDecay = std::clamp(reader.ReadFloat("SUNSHAFTS", "SunShaftsDecay", 0.95f), 0.0f, 1.0f);

            fCascadeBlendSize = std::clamp(reader.ReadFloat("SHADOWS", "CascadeBlendSize", 0.1f), 0.0f, 1.0f);
            nForceShadowFilter = std::clamp(reader.ReadInteger("SHADOWS", "ForceShadowFilter", 0), 0, 2);
            bool bConsoleCarReflectionsAndDirt = reader.ReadInteger("MISC", "ConsoleCarReflectionsAndDirt", 1) != 0;
            bSmoothShorelines = reader.ReadInteger("MISC", "SmoothShorelines", 1) != 0;
            bSmoothLightVolumes = reader.ReadInteger("MISC", "SmoothLightVolumes", 1) != 0;

            bNoBloomColorShift = reader.ReadInteger("MISC", "NoBloomColorShift", 1) != 0;
            fMaxPQValue = std::max(reader.ReadFloat("MISC", "MaxPQValue", 100.0f), 0.0000001f);

            // Redirect path to one unified folder
            auto pattern = hook::pattern("8B 04 8D ? ? ? ? A3 ? ? ? ? 8B 44 24 04");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                static auto off_1045520 = *pattern.get_first<const char**>(3);
                struct ShaderPathHook
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        regs.ecx = 0;
                        *(const char**)&regs.eax = *off_1045520;
                    }
                }; injector::MakeInline<ShaderPathHook>(pattern.get_first(0), pattern.get_first(7));
            }
            else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            {
                pattern = hook::pattern("8B 14 85 ? ? ? ? A3 ? ? ? ? 8B 44 24 04");
                static auto off_1045520 = *pattern.get_first<const char**>(3);
                struct ShaderPathHook
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        regs.eax = 0;
                        *(const char**)&regs.edx = *off_1045520;
                    }
                }; injector::MakeInline<ShaderPathHook>(pattern.get_first(0), pattern.get_first(7));
            }

            // Redirect common\shaders\win32_30\rage_perlinnoise.fxc
            {
                std::ifstream is(GetModulePath(GetModuleHandleW(NULL)).parent_path() / "common" / "shaders" / "win32_30" / "rage_perlinnoise.fxc", std::ios::binary);
                if (is)
                {
                    static std::string rage_perlinnoise((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());

                    // Each embedded shader registers a static { name, data } entry; the entries and their names are
                    // in the exe's image, other stored values are not
                    auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(NULL));
                    auto imageEnd = image + reinterpret_cast<IMAGE_NT_HEADERS*>(image + reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew)->OptionalHeader.SizeOfImage;
                    auto inImage = [&](const void* p) { return reinterpret_cast<uintptr_t>(p) >= image && reinterpret_cast<uintptr_t>(p) < imageEnd; };
                    static constexpr char name[] = "win32_30/rage_perlinnoise.fxc";
                    void** entry = nullptr;
                    auto pattern = hook::pattern("A1 ? ? ? ? A3 ? ? ? ? C7 05 ? ? ? ? ? ? ? ? C3");
                    for (size_t i = 0; i < pattern.size() && !entry; ++i)
                    {
                        auto candidate = *pattern.get(i).get<void**>(16);
                        if (inImage(candidate) && inImage(candidate[0]) && std::strncmp(static_cast<const char*>(candidate[0]), name, sizeof(name)) == 0)
                            entry = candidate;
                    }
                    injector::WriteMemory(&entry[1], rage_perlinnoise.data(), true);
                }
            }

            // Actually read the rain lighting settings in the visualsettings.dat
            {
                auto pattern = hook::pattern("8D 44 24 2C 50 FF 33 F3 0F 11 44 24 ? 56 E8");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory<uint8_t>(pattern.get_first(3), 0x34, true);
                    pattern = hook::pattern("8D 44 24 2C 50 FF 73 04 F3 0F 11 44 24 ? 56 E8");
                    injector::WriteMemory<uint8_t>(pattern.get_first(3), 0x30, true);
                    pattern = hook::pattern("8D 44 24 2C 50 FF 73 08 F3 0F 11 44 24 ? 56 E8");
                    injector::WriteMemory<uint8_t>(pattern.get_first(3), 0x38, true);
                    pattern = hook::pattern("8D 44 24 2C 50 FF 73 0C F3 0F 11 44 24 ? 56 E8");
                    injector::WriteMemory<uint8_t>(pattern.get_first(3), 0x3C, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("F3 0F 10 05 ? ? ? ? 53 56 57 8B 7C 24 10 6A 05");
                    injector::MakeNOP(pattern.get_first(0), 8, true);
                    pattern = hook::pattern("F3 0F 11 44 24 ? F3 0F 10 05 ? ? ? ? 68 ? ? ? ? F3 0F 11 44 24 ? F3 0F 10 05 ? ? ? ? 50");
                    injector::MakeNOP(pattern.get_first(0), 14, true);
                    pattern = hook::pattern("F3 0F 11 44 24 ? F3 0F 10 05 ? ? ? ? 50 F3 0F 11 44 24 ? F3 0F 10 05 ? ? ? ? 8D 5F 14");
                    injector::MakeNOP(pattern.get_first(0), 14, true);
                    pattern = hook::pattern("F3 0F 11 44 24 ? F3 0F 10 05 ? ? ? ? 8D 5F 14 53 F3 0F 11 44 24");
                    injector::MakeNOP(pattern.get_first(0), 14, true);
                    pattern = hook::pattern("F3 0F 11 44 24 ? E8 ? ? ? ? 8B 0D ? ? ? ? 8B 56 10");
                    injector::MakeNOP(pattern.get_first(0), 6, true);
                }
            }

            // Override reflection multiplier that resulted in weaker reflections on PC, a fix/workaround used to be in place on the shader side, move it in here instead.
            {
                static float dw103F984 = 1.0f; // 0.6f -> 1.0f
                auto pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 59 C1 51 F3 0F 11 04 24 E8", "F3 0F 10 0D ? ? ? ? 51 F3 0F 59 C8 F3 0F 11 0C 24 E8");
                injector::WriteMemory(pattern.get_first(4), &dw103F984, true);
            }

            // Restore console car reflections and dirt level settings. Any car on console could have dirt when they would spawn while on PC some cars _always_ spawn fully cleaned.
            if (bConsoleCarReflectionsAndDirt)
            {
                auto pattern = find_pattern("75 0C C7 87 ? ? ? ? ? ? ? ? EB 20 66 0F 6E C2 F3 0F E6 C0 C1 EA 1F F2 0F 58 04 D5", "75 0D 0F 57 C0 F3 0F 11 86 ? ? ? ? EB 18 85 D2 89 54 24 10 DB 44 24 10 7D 06 D8 05");
                injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);
                pattern = find_pattern("75 37 C7 47 ? ? ? ? ? C7 87 ? ? ? ? ? ? ? ? C7 87", "75 3A F3 0F 10 05 ? ? ? ? F3 0F 11 46 ? F3 0F 11 86");
                injector::MakeNOP(pattern.get_first(0), 2, true);
            }

            // Adjust mirror plane offset, fixes stuff like the graffiti decals not appearing on the mirror in the Middle Park public toilet.
            {
                static float dwMirrorOffset = 0.0125f; // 0.035 (PC) -> 0.0125 (Xbox)
                auto pattern = find_pattern("F3 0F 10 15 ? ? ? ? 0F 28 CC F3 0F 59 CB", "F3 0F 10 0D ? ? ? ? 8B 0D ? ? ? ? 0F 28 D0 F3 0F 59 D3");
                injector::WriteMemory(pattern.get_first(4), &dwMirrorOffset, true);
            }

            // Contrast slider ticks 0 and 1 are the same visually on the Xbox 360 version. This is not proper behavior, so it's a bug, but it was never fixed for that version,
            // so we need to enforce this behavior to have faithful Xbox 360 gamma. On PC and PS3, all ticks on the slider correctly change the contrast/gamma.
            {
                auto pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 59 C6 F3 0F 11 4C 24", "F3 0F 10 05 ? ? ? ? F3 0F 59 C6 F3 0F 11 44 24 ? F3 0F 10 05");
                static auto rage__CPostFX__sm_contrastFrontEnd = *pattern.get_first<float*>(4);
                injector::MakeNOP(pattern.get_first(0), 12, true);
                static auto rage__CPostFX__ProcessPostProcess_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    regs.xmm0.f32[0] = *rage__CPostFX__sm_contrastFrontEnd;

                    static auto ConsoleGamma = FusionFixSettings.GetRef("PREF_CONSOLE_GAMMA");
                    if (ConsoleGamma->get() == 1 && regs.xmm0.f32[0] < 1.3f)
                        regs.xmm0.f32[0] += 0.06f;

                    regs.xmm0.f32[0] *= regs.xmm6.f32[0];
                });
            }

            // Force the water surface render target resolution to always be 256x256. This matches the water tiling on the console versions.
            {
                static uint32_t dwWaterQuality = 1; // MO_MED?

                auto pattern = find_pattern("8B 0D ? ? ? ? 53 BB ? ? ? ? D3 E3 85 D2 0F 85", "8B 0D ? ? ? ? BF ? ? ? ? D3 E7 85 C0 0F 85");
                injector::WriteMemory(pattern.get_first(2), &dwWaterQuality, true); // MO_LOW?

                pattern = find_pattern("8B 0D ? ? ? ? F3 0F 10 0D ? ? ? ? B8 ? ? ? ? D3 E0 8B 0D", "8B 0D ? ? ? ? F3 0F 10 05 ? ? ? ? 6A 02 6A 01 BA");
                injector::WriteMemory(pattern.get_first(2), &dwWaterQuality, true); // MO_HIGH?

                pattern = find_pattern("8B 0D ? ? ? ? BE ? ? ? ? D3 E6 83 3D", "8B 0D ? ? ? ? F3 0F 11 0D ? ? ? ? F3 0F 10 0D");
                injector::WriteMemory(pattern.get_first(2), &dwWaterQuality, true); // MO_VHIGH?
            }

            // z-fighting fix helpers
            {
                auto pattern = find_pattern("39 35 ? ? ? ? 75 ? 8B CE E8 ? ? ? ? 5E 8B E5 5D C3", "? 39 35 ? ? ? ? 75 ? 56 E8 ? ? ? ? 8B E5");
                static auto grcViewPortUpdateTransformHook = safetyhook::create_mid(pattern.get_first(10), [](SafetyHookContext& regs)
                {
                    auto pDevice = rage::grcDevice::GetD3DDevice();

                    if (pDevice)
                    {
                        auto viewport = rage::GetCurrentViewport();
                        if (viewport)
                        {
                            static float arr[4];
                            static float cachedNearClip = 0.0f;
                            static float cachedFarClip = 0.0f;
                            static float cachedLog2Value = 0.0f;

                            arr[0] = 1.0f / viewport->mNearClip;

                            // Only recalculate log2 if clip planes have changed
                            if (viewport->mNearClip != cachedNearClip || viewport->mFarClip != cachedFarClip)
                            {
                                cachedNearClip = viewport->mNearClip;
                                cachedFarClip = viewport->mFarClip;
                                cachedLog2Value = 1.0f / log2(viewport->mFarClip / viewport->mNearClip);
                            }

                            arr[1] = cachedLog2Value;
                            arr[2] = viewport->mFarClip / viewport->mNearClip;
                            arr[3] = viewport->mNearClip;

                            pDevice->SetVertexShaderConstantF(227, &arr[0], 1);
                            pDevice->SetPixelShaderConstantF(209, &arr[0], 1);
                        }
                    }
                });
            }
        };

        // Installed before the render thread starts (it runs BeginDraw), active once the game has initialized
        static std::atomic<bool> bGameInitialized{ false };
        FusionFix::onGameInitEvent() += []()
        {
            bGameInitialized = true;
        };

        FusionFix::onInitEvent() += []()
        {
            static auto dw103E49C = *find_pattern("8B 0D ? ? ? ? 8B 01 FF 50 ? B9 ? ? ? ? E9", "8B 0D ? ? ? ? 8B 11 8B 42 ? FF D0 B9").get_first<void**>(2);
            auto pattern = find_pattern("80 7C 24 ? ? 74 ? 80 BE ? ? ? ? ? 74 ? 8B 0D", "80 7C 24 ? ? 74 ? 80 BE ? ? ? ? ? 74 ? A1");
            static auto grcSetup_BeginDraw_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
            {
                if (!bGameInitialized)
                    return;

                auto pDevice = rage::grcDevice::GetD3DDevice();

                // Setup variables for shaders
                auto bLoadscreenActive = (CMenuManager::bLoadscreenShown && *CMenuManager::bLoadscreenShown) || bLoadingShown;

                if (*dw103E49C && !bLoadscreenActive)
                {
                    // DynamicShadowsForTrees wind sway
                    {
                        static float arr2[4];

                        arr2[0] = (Natives::IsInteriorScene() || bNoWindSway) ? 0.0f : *CTreeImposters::ms_windAng;
                        arr2[1] = SeasonalManager::GetCurrent() == SeasonalType::Snow ? 0.005f : std::clamp(*CTimer::m_fTimeScale * 0.015f, 0.0015f, 0.015f);
                        arr2[2] = 0.0f;
                        arr2[3] = 0.0f;

                        pDevice->SetVertexShaderConstantF(233, &arr2[0], 1);
                    }

                    // Shadow Ini Settings
                    {
                        static float arr7[4];
                        static float arr9[4];
                        static auto shadowFilter = FusionFixSettings.GetRef("PREF_SHADOWFILTER");

                        if (shadowFilter->get() == FusionFixSettings.ShadowFilterText.eSoft)
                        {
                            arr7[0] = fSHADOWFILTERSOFTShadowSoftness;
                            arr7[1] = fSHADOWFILTERSOFTShadowBias;
                        }
                        else if (shadowFilter->get() == FusionFixSettings.ShadowFilterText.eSharp)
                        {
                            arr7[0] = fSHADOWFILTERSHARPShadowSoftness;
                            arr7[1] = fSHADOWFILTERSHARPShadowBias;
                        }
                        else //eCHSS
                        {
                            arr7[0] = fSHADOWFILTERCHSSShadowSoftness;
                            arr7[1] = fSHADOWFILTERCHSSShadowBias;
                        }

                        static auto sq = FusionFixSettings.GetRef("PREF_SHADOW_QUALITY");
                        if (sq->get() >= 4) // Very High
                            arr7[2] = shadowFilter->get() == FusionFixSettings.ShadowFilterText.eCHSS ? 1.0f : 0.0f;
                        else
                            arr7[2] = 0.0f;

                        arr7[3] = fCascadeBlendSize;

                        pDevice->SetPixelShaderConstantF(218, &arr7[0], 1);

                        arr9[0] = bHighResolutionShadows ? fSHADOWFILTERCHSSMaxSoftness * 2.0f : fSHADOWFILTERCHSSMaxSoftness;
                        arr9[1] = bHighResolutionShadows ? CTimeCycleExt::GetCHSSLightSize() * 2.0f : CTimeCycleExt::GetCHSSLightSize();

                        // SDR tone mapping would clip the highlights HDR output keeps
                        static auto tm = FusionFixSettings.GetRef("PREF_TONEMAPPING");
                        arr9[2] = HDROutput::IsActive() ? 0.0f : static_cast<float>(tm->get());

                        arr9[3] = bNoBloomColorShift && tm->get() ? 1.0f : 0.0f;



                        pDevice->SetPixelShaderConstantF(217, &arr9[0], 1);
                    }

                    // Water reflection half-pixel offset
                    {
                        static float arr[4];
                        static auto wq = FusionFixSettings.GetRef("PREF_WATER_QUALITY");
                        switch (wq->get())
                        {
                            case 0:
                                arr[0] = (0.5f / 160.0f);
                                arr[1] = (0.5f / 64.0f);
                                break;
                            case 1:
                                arr[0] = (0.5f / 320.0f);
                                arr[1] = (0.5f / 128.0f);
                                break;
                            case 2:
                                arr[0] = (0.5f / 640);
                                arr[1] = (0.5f / 256.0f);
                                break;
                            case 3:
                            default:
                                arr[0] = (0.5f / 1280.0f);
                                arr[1] = (0.5f / 512.0f);
                                break;
                        }

                        static auto unclamplighting = FusionFixSettings.GetRef("PREF_UNCLAMPLIGHTING");

                        arr[2] = unclamplighting->get() ? 1.0f : 4.0f / 3.0f;
                        arr[3] = unclamplighting->get() ? 0.0f : -1.0f / 3.0f;

                        pDevice->SetPixelShaderConstantF(220, &arr[0], 1);
                    }

                    // Current Settings
                    {
                        static float arr5[4];
                        static auto treealpha = FusionFixSettings.GetRef("PREF_TREEALPHA");

                        if (nForceShadowFilter == 0)
                        {
                            static auto definition = FusionFixSettings.GetRef("PREF_DEFINITION");
                            arr5[0] = static_cast<float>(definition->get());
                        }
                        else if (nForceShadowFilter == 1)
                        {
                            arr5[0] = 0.0f;
                        }
                        else if (nForceShadowFilter == 2)
                        {
                            arr5[0] = 1.0f;
                        }

                        arr5[1] = SeasonalManager::GetCurrent() == SeasonalType::Snow ? 1.0f : 0.0f;
                        arr5[2] = fMenuBlur;

                        static float alphamul = 4.0f;
                        if (fOverrideTreeAlpha == 0.0f)
                        {
                            switch (treealpha->get())
                            {
                            case FusionFixSettings.TreeFxText.ePC: alphamul = 0.625f; break;
                            case FusionFixSettings.TreeFxText.ePCPlus: alphamul = 1.0f; break;
                            case FusionFixSettings.TreeFxText.eConsole: alphamul = 4.0f; break;
                            }
                        }
                        else
                            alphamul = fOverrideTreeAlpha;

                        arr5[3] = alphamul;
                        pDevice->SetPixelShaderConstantF(221, &arr5[0], 1);
                    }

                    // FXAA, Gamma
                    {
                        //static auto gamma = FusionFixSettings.GetRef("PREF_CONSOLE_GAMMA");
                        static auto mblur = FusionFixSettings.GetRef("PREF_MOTIONBLUR");
                        static auto ae = FusionFixSettings.GetRef("PREF_AUTOEXPOSURE");
                        static float arr3[4];
                        arr3[0] = (ae->get() ? 1.0f / 9.0f : 1.0f / 16.0f);
                        arr3[1] = (bSmoothShorelines ? 1.0f : 0.0f);
                        //arr3[2] = static_cast<float>(gamma->get());
                        static float mblurscale = 1.0f;
                        switch(mblur->get())
                        {
                            case 0: mblurscale = 0.0f; break;
                            case 1: mblurscale = 0.125f; break;
                            case 2: mblurscale = 0.25f; break;
                            case 3: mblurscale = 0.5f; break;
                            case 4: mblurscale = 1.0f; break;
                            default: mblurscale = 1.0f; break;
                        }
                        arr3[3] = mblurscale / (30.0f * Natives::Timestep());
                        pDevice->SetPixelShaderConstantF(222, &arr3[0], 1);
                    }

                    // Cascaded Shadow Map Res, Time of Day, Tree Translucency
                    {
                        static Cam cam = 0;
                        Natives::GetRootCam(&cam);
                        if (cam)
                        {
                            float fov = 0.0f;
                            uint32_t hour = -1;
                            uint32_t minute = -1;
                            Natives::GetTimeOfDay(&hour, &minute);
                            Natives::GetCamFov(cam, &fov);
                            static auto tree_lighting = FusionFixSettings.GetRef("PREF_TREE_LIGHTING");
                            static auto shadowFilter = FusionFixSettings.GetRef("PREF_SHADOW_FILTER");
                            static auto definition = FusionFixSettings.GetRef("PREF_DEFINITION");
                            static float arr4[4];
                            arr4[0] = static_cast<float>(tree_lighting->get() - FusionFixSettings.TreeFxText.ePC);
                            arr4[1] = (fov > 45.0f) ? pow((fov / 45.0f), 1.25f) : 1.0f;
                            arr4[2] = static_cast<float>(definition->get());
                            arr4[3] = (((hour == 6 && minute >= 45) || (hour > 6)) && ((hour == 19 && minute < 15) || (hour < 19))) ? 0.0f : 1.0f;
                            pDevice->SetPixelShaderConstantF(223, &arr4[0], 1);
                        }
                    }

                    {
                        static auto fog = FusionFixSettings.GetRef("PREF_VOLUMETRICFOG");

                        static float arr10[4];
                        arr10[0] = std::max(CTimeCycleExt::GetVolFogDensity(), 0.0f);
                        arr10[1] = std::max(CTimeCycleExt::GetVolFogHeightFalloff(), 0.0000001f);
                        arr10[2] = std::max(CTimeCycleExt::GetVolFogPower(), 0.0f);
                        arr10[3] = std::clamp(CTimeCycleExt::GetVolFogAltitudeTweak(), 0.0f, 1.0f);
                        pDevice->SetPixelShaderConstantF(211, &arr10[0], 1);
                        pDevice->SetVertexShaderConstantF(235, &arr10[0], 1);

                        static float arr11[4];
                        arr11[0] = 1.0f / fMaxPQValue;
                        arr11[1] = static_cast<float>(fog->get());
                        arr11[2] = bSmoothLightVolumes ? 1.0f : 0.0f;
                        arr11[3] = 0.0f;

                        if (bIsQUB3D)
                            arr11[1] = 0.0f;

                        static float arr12[4];
                        arr12[0] = CTimeCycleExt::GetDirLightColorR();
                        arr12[1] = CTimeCycleExt::GetDirLightColorG();
                        arr12[2] = CTimeCycleExt::GetDirLightColorB();
                        arr12[3] = CTimeCycleExt::GetDirLightMultiplier();

                        pDevice->SetPixelShaderConstantF(210, &arr11[0], 1);
                        pDevice->SetVertexShaderConstantF(236, &arr11[0], 1);
                        pDevice->SetVertexShaderConstantF(237, &arr12[0], 1);

                        static float arr13[4];
                        arr13[0] = std::max(CTimeCycleExt::GetSSIntensity(), 0.0f);
                        arr13[1] = fSSDensity;
                        arr13[2] = fSSDecay;
                        arr13[3] = 0.0f;

                        pDevice->SetPixelShaderConstantF(208, &arr13[0], 1);
                    }
                }
            });
        };

        FusionFix::onInitEventAsync() += []()
        {
            // Skip SetRenderState D3DRS_ADAPTIVETESS_* entirely (silences warnings in DXVK logs)
            auto pattern = find_pattern("74 24 F3 0F 10 44 24 ? 51 8D 44 24 44", "74 1C D9 44 24 14 51 8D 4C 24 44");
            injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);

            pattern = find_pattern("74 0A 6A 00 E8 ? ? ? ? 83 C4 04 8B 7C 24 1C 83 EF 80", "74 0A 6A 00 E8 ? ? ? ? 83 C4 04 8B 5C 24 20 81 C6");
            injector::WriteMemory<uint8_t>(pattern.get_first(0), 0xEB, true);

            //rain drop refraction fix
            pattern = find_pattern("E8 ? ? ? ? 8B 5E 74 8B 46 0C", "E8 ? ? ? ? 8B 4D 50 85 C9 5F 5E");
            static auto grcEffect__SetTexture = static_cast<void(__thiscall*)(uintptr_t, uintptr_t, uint32_t, rage::grcTexturePC*)>(injector::GetBranchDestination(pattern.get_first(0)).get());

            pattern = find_pattern("55 8B EC 83 E4 F8 83 EC 18 56 57 8B F9 83 7F 04 00", "55 8B EC 83 E4 F8 83 EC 10 56 8B F0");
            static auto stackSize = *pattern.get_first<uint8_t>(8);
            static auto SetCommonParticleVarsHook = safetyhook::create_mid(pattern.get_first(), [](SafetyHookContext& regs)
            {
                if (!pHDRTexQuarter)
                {
                    pHDRTexQuarter = rage::grcTextureFactoryPC::GetRTByName("FullScreenTex_temp1");
                }

                uintptr_t thisPtr;
                if (stackSize == 0x10)
                {
                    thisPtr = regs.eax;
                }
                else
                {
                    thisPtr = regs.ecx;
                }

                uint32_t frameMapVar = *(uint32_t*)(thisPtr + 0xA0);
                uintptr_t shaderFx = *(uintptr_t*)(thisPtr + 0x4);
                uintptr_t instanceData = shaderFx + 0x14;
                uintptr_t effect = *(uintptr_t*)(instanceData + 0x4);

                if (frameMapVar)
                {
                    grcEffect__SetTexture(effect, instanceData, frameMapVar, reinterpret_cast<rage::grcTexturePC*>(pHDRTexQuarter));
                }
            });

            FusionFix::onGameInitEvent() += []()
            {
                if (CText::hasViceCityStrings())
                {
                    bNoWindSway = true;
                }
            };

            FusionFix::onBeforeReset() += []()
            {
                pHDRTexQuarter = nullptr;
            };

            if (GetD3DX9_43DLL())
            {
                CRenderPhaseDeferredLighting_LightsToScreen::OnBuildRenderList() += []()
                {
                    auto mBeforeLightingCB = new T_CB_Generic_NoArgs(OnBeforeLighting);
                    if (mBeforeLightingCB)
                        mBeforeLightingCB->Append();
                };
            }
        };
    };
} Shaders;
