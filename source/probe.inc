    namespace Probe {
        using Microsoft::WRL::ComPtr;
        constexpr std::string_view name = "gta_spec.fxc:draw:0";
        const IntroProfiles::Profile& Profile() {
            for(auto& p: IntroProfiles::Draws) if(p.Pass==name)return p;
            std::terminate();
        }
        template<class S> std::vector<DWORD> Code(S* s) {
            UINT size{}; if(!s || FAILED(s->GetFunction(nullptr,&size)))return {};
            std::vector<DWORD> buf((size+3)/4);
            if(FAILED(s->GetFunction(buf.data(),&size)))return {};
            return buf;
        }
        struct Recipe { size_t vs,ps; Pair pass; };
        std::vector<Recipe> recipes;
        std::map<void*,size_t> ids;
        std::vector<std::vector<DWORD>> programs;
        std::vector<Pair> replays;
        size_t cursor{};
        uint64_t submitted{},succeeded{},failed{};
        HRESULT lastError{};
        template<class S> size_t CopyProgram(S* shader) {
            auto [it,added]=ids.emplace(shader,programs.size());
            if(added) programs.push_back(Code(shader));
            return it->second;
        }
        bool WorkerNext(Pair& pair){
            if(cursor==replays.size())return false;
            pair=std::move(replays[cursor++]); return true;
        }
        struct Job {
            std::vector<DWORD> vs,ps;
            D3DDEVICE_CREATION_PARAMETERS cp{};
            bool ex{}, draw{};
            HRESULT hr{E_PENDING};
            uint64_t ticks[7]{};
            bool cleanup{};
        } job;
        std::atomic<bool> done{};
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

    HRESULT ReplayBatch(IDirect3DDevice9* device, bool firstGame,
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
            IntroDraws introDraws;
            for (uint32_t i = 0; (firstGame || i < nFramePairs) && WorkerNext(pair); i++)
            {
                auto pass = std::string_view(pair.Name);
                pass.remove_prefix(pass.find_last_of('/') + 1);
                HRESULT draw;
                if (pass.starts_with("FusionFix.") || (startup == Startup::Preparing &&
                    !std::binary_search(std::begin(IntroProfiles::GenericPasses), std::end(IntroProfiles::GenericPasses), pass)))
                {
                    draw = device->SetVertexShader(pair.pVertexShader);
                    if (SUCCEEDED(draw)) draw = device->SetPixelShader(pair.pPixelShader);
                }
                else draw = Probe::DrawPair(device, pair, targets, hdr);
                if (SUCCEEDED(draw))
                {
                    for (const auto& profile : IntroProfiles::Draws)
                    {
                        if (profile.Pass != pass) continue;
                        if (profile.Targets.ReflectionMSAA && reflectionSamples.load() == D3DMULTISAMPLE_NONE) continue;
                        auto variant = introDraws.Draw(device, profile, targets, hdr, depth);
                        if (variant == S_FALSE)
                        {
                            Diagnostics::Trace("intro_variant_skipped", std::format("pass={} reason=unsupported-targets", pass));
                            continue;
                        }
                        if (SUCCEEDED(variant)) succeeded++;
                        else { failed++; lastError = variant; }
                        Diagnostics::Trace("intro_variant", std::format("pass={} hr={:08X}", pass, static_cast<uint32_t>(variant)));
                    }
                }
                submitted++;
                if (FAILED(draw))
                {
                    failed++; lastError = draw;
                    if (failed <= 16) Diagnostics::Trace("preparation_failed", std::format("pass={} hr={:08X}", pair.Name, static_cast<uint32_t>(draw)));
                }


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
        bool early{};
        std::atomic<bool> go{};
        HANDLE workerReady{};
        DWORD workerTid{};
        ComPtr<IDirect3D9> parent;
        HRESULT Work(HWND hwnd) {
            ComPtr<IDirect3DDevice9> dev;
            D3DPRESENT_PARAMETERS pp{};
            pp.Windowed=TRUE; pp.hDeviceWindow=hwnd; pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
            pp.BackBufferWidth=4;pp.BackBufferHeight=4;pp.BackBufferFormat=D3DFMT_UNKNOWN;
            pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
            DWORD flags=(job.cp.BehaviorFlags & (D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_MIXED_VERTEXPROCESSING|D3DCREATE_SOFTWARE_VERTEXPROCESSING|D3DCREATE_MULTITHREADED|D3DCREATE_FPU_PRESERVE)) | D3DCREATE_NOWINDOWCHANGES;
            HRESULT hr;
            if(!parent)return E_UNEXPECTED;
            if(job.ex){
                ComPtr<IDirect3D9Ex> ex;
                ComPtr<IDirect3DDevice9Ex> created;
                if(FAILED(hr=parent.As(&ex)))return hr;
                if(FAILED(hr=ex->CreateDeviceEx(job.cp.AdapterOrdinal,job.cp.DeviceType,hwnd,flags,&pp,nullptr,&created)))return hr;
                dev=created;
            }else if(FAILED(hr=parent->CreateDevice(job.cp.AdapterOrdinal,job.cp.DeviceType,hwnd,flags,&pp,&dev)))return hr;
            job.ticks[1]=Diagnostics::Tick();
            Diagnostics::Trace("owner_device",std::format("early={} qpc={} tid={} flags={:08x}",early,job.ticks[1],GetCurrentThreadId(),flags),true);
            // Submit to initialize driver caches that are opened lazily.
            if(early) {
                if(FAILED(hr=dev->Clear(0,nullptr,D3DCLEAR_TARGET,0,1.f,0)) || FAILED(hr=dev->Present(nullptr,nullptr,nullptr,nullptr)))return hr;
                SetEvent(workerReady);
                auto limit=GetTickCount64()+180000;
                while(!go.load(std::memory_order_acquire) && GetTickCount64()<limit){
                    MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
                    Sleep(2);
                }
                if(!go.load())return E_ABORT;
            }
            std::map<size_t,ComPtr<IDirect3DVertexShader9>> vertices;
            std::map<size_t,ComPtr<IDirect3DPixelShader9>> pixels;
            for(auto& r:recipes){
                if(programs[r.vs].empty()||programs[r.ps].empty())return E_FAIL;
                auto& v=vertices[r.vs];auto& f=pixels[r.ps];
                if(!v && FAILED(hr=dev->CreateVertexShader(programs[r.vs].data(),&v)))return hr;
                if(!f && FAILED(hr=dev->CreatePixelShader(programs[r.ps].data(),&f)))return hr;
                r.pass.pVertexShader=v.Get();r.pass.pPixelShader=f.Get();
                replays.push_back(std::move(r.pass));
            }
            ComPtr<IDirect3DQuery9> fence;
            if(FAILED(hr=dev->CreateQuery(D3DQUERYTYPE_EVENT,&fence)))return hr;
            job.ticks[2]=Diagnostics::Tick();
            while(cursor<replays.size()){
                if(FAILED(hr=dev->BeginScene()))return hr;
                auto draw=ReplayBatch(dev.Get(),false);
                if(FAILED(hr=dev->EndScene()))return hr;
                if(FAILED(draw))return draw;
                if(FAILED(hr=dev->Present(nullptr,nullptr,nullptr,nullptr)))return hr;
            }
            job.ticks[3]=Diagnostics::Tick();
            if(FAILED(hr=fence->Issue(D3DISSUE_END)))return hr;
            job.ticks[4]=Diagnostics::Tick();
            auto end=GetTickCount64()+5000;
            while((hr=fence->GetData(nullptr,0,D3DGETDATA_FLUSH))==S_FALSE && GetTickCount64()<end)Sleep(1);
            job.ticks[5]=Diagnostics::Tick();
            return hr==S_FALSE ? HRESULT_FROM_WIN32(WAIT_TIMEOUT) : failed ? E_FAIL : hr;
        }
        DWORD WINAPI Worker(void*) {
            workerTid=GetCurrentThreadId();job.ticks[0]=Diagnostics::Tick();
            HWND hwnd=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,0,0,8,8,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            job.hr=hwnd?Work(hwnd):E_FAIL;
            if(hwnd)DestroyWindow(hwnd);
            job.ticks[6]=Diagnostics::Tick(); done=true; return 0;
        }
        bool Mode(const wchar_t* marker) {
            wchar_t out[1024]{};
            GetEnvironmentVariableW(L"IV_DRIVE_OUTPUT",out,1024);
            return std::wstring_view(out).find(marker)!=std::wstring_view::npos;
        }
        void Early() {
            early=Mode(L"-first");
            if(!early)return;
            // This test is pinned to adapter zero, HAL and native D3D9 in FFtest.
            job.cp.AdapterOrdinal=0; job.cp.DeviceType=D3DDEVTYPE_HAL;
            job.cp.BehaviorFlags=D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_MULTITHREADED|D3DCREATE_FPU_PRESERVE;
            workerReady=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            auto thread=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);
            if(thread)CloseHandle(thread);else {job.hr=E_FAIL;done=true;}
        }
        bool Step(IDirect3DDevice9* d) {
            static bool launched{},reported{};
            if(!launched) {
                static bool ao{};
                if(!ao){ if(auto fn=prepareAmbientOcclusion.load())fn(); ao=true; }
                Pair p; auto until=GetTickCount64()+3;
                while(Next(p)){
                    if(std::string_view(p.Name).ends_with("rage_postfx.fxc:GTACompositePostFx:27")){
                        if(auto fn=preparePostFxDraws.exchange(nullptr))fn(d,p.pVertexShader);
                        if(auto fn=prepareReflectionDraw.exchange(nullptr))fn(d);
                    }
                    auto v=CopyProgram(p.pVertexShader),f=CopyProgram(p.pPixelShader);
                    p.pVertexShader->Release();p.pPixelShader->Release();
                    p.pVertexShader=nullptr;p.pPixelShader=nullptr;
                    recipes.push_back({v,f,std::move(p)});
                    if(GetTickCount64()>=until)return false;
                }
                if(recipes.empty())return false;
                Diagnostics::Trace("offscreen_manifest",std::format("pairs={} programs={}",recipes.size(),programs.size()),true);
                job.draw=true;
                D3DDEVICE_CREATION_PARAMETERS actual{}; d->GetCreationParameters(&actual);
                ComPtr<IDirect3DDevice9Ex> ex;bool gameEx=SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&ex)));
                Diagnostics::Trace("game_device",std::format("tid={} flags={:08x} adapter={} ex={} worker_first={}",GetCurrentThreadId(),actual.BehaviorFlags,actual.AdapterOrdinal,gameEx,early),true);
                if(early){
                    if(actual.AdapterOrdinal!=job.cp.AdapterOrdinal || actual.DeviceType!=job.cp.DeviceType || gameEx!=job.ex){job.hr=E_FAIL;return true;}
                    go.store(true,std::memory_order_release);
                } else {
                    job.cp=actual;job.ex=gameEx;
                    if(FAILED(job.hr=d->GetDirect3D(&parent))){done=true;launched=true;return true;}
                    auto h=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);
                    if(h)CloseHandle(h);else {job.hr=E_FAIL;done=true;}
                }
                launched=true;
            }
            if(!done)return false;
            if(!reported){
                Diagnostics::Trace("offscreen_worker",std::format("draw={} ex={} adapter={} hr={:08x} start={} device={} draw_begin={} draw_end={} present={} fence={} end={}",job.draw,job.ex,job.cp.AdapterOrdinal,(uint32_t)job.hr,job.ticks[0],job.ticks[1],job.ticks[2],job.ticks[3],job.ticks[4],job.ticks[5],job.ticks[6]),true);
                Diagnostics::Trace("offscreen_counts",std::format("pairs={} draws={} failures={} pending_game_effects={} pending_pairs={} first={}",submitted,succeeded,failed, []{std::lock_guard guard(Lock);return Effects.size();}(),Pairs.size(),First.size()),true);
                reported=true;
            }
            return true;
        }
        IDirect3DDevice9* main{};
        SafetyHookInline dipHook,vsHook,psHook;
        bool matchingVS{},matchingPS{},hit{};
        std::unordered_map<void*,bool> vSeen,pSeen;
        template<class S> bool ShaderMatch(S* s,std::unordered_map<void*,bool>& m,uint64_t target){
            if(!s)return false;
            if(auto it=m.find(s);it!=m.end())return it->second;
            auto b=Code(s);uint64_t hash=14695981039346656037ull;
            for(auto byte: std::as_bytes(std::span(b)))hash=(hash^static_cast<uint8_t>(byte))*1099511628211ull;
            s->AddRef();return m[s]=hash==target;
        }
        HRESULT WINAPI VS(IDirect3DDevice9*d,IDirect3DVertexShader9*s){
            auto hr=vsHook.unsafe_stdcall<HRESULT>(d,s);
            if(d==main && !hit && SUCCEEDED(hr))matchingVS=ShaderMatch(s,vSeen,0x09d637d3faed1c27ull);
            return hr;
        }
        HRESULT WINAPI PS(IDirect3DDevice9*d,IDirect3DPixelShader9*s){
            auto hr=psHook.unsafe_stdcall<HRESULT>(d,s);
            if(d==main && !hit && SUCCEEDED(hr))matchingPS=ShaderMatch(s,pSeen,0x09a8cc477b106ec4ull);
            return hr;
        }
        bool Match(IDirect3DDevice9*d) {
            const auto& p=Profile();
            ComPtr<IDirect3DVertexDeclaration9> decl; D3DVERTEXELEMENT9 elems[65]{};UINT n=65;
            if(FAILED(d->GetVertexDeclaration(&decl)) || !decl || FAILED(decl->GetDeclaration(elems,&n)))return false;
            UINT expect=0;while(p.Layout[expect].Stream!=0xff)++expect;
            if(n!=expect+1 || memcmp(elems,p.Layout,n*sizeof(*elems)))return false;
            ComPtr<IDirect3DSurface9> rt;D3DSURFACE_DESC desc{};
            if(FAILED(d->GetRenderTarget(0,&rt)) || FAILED(rt->GetDesc(&desc)) || desc.Format!=p.Targets.Color[0])return false;
            for(auto [id,v]:p.States){DWORD actual{};if(FAILED(d->GetRenderState(id,&actual))||actual!=v)return false;}
            for(auto& t:p.Samples){
                ComPtr<IDirect3DBaseTexture9> base;
                if(FAILED(d->GetTexture(t.Stage,&base))||!base||base->GetType()!=D3DRTYPE_TEXTURE)return false;
                auto tex=static_cast<IDirect3DTexture9*>(base.Get());
                if(FAILED(tex->GetLevelDesc(0,&desc))||desc.Format!=t.Format)return false;
            }
            return true;
        }
        HRESULT WINAPI DIP(IDirect3DDevice9*d,D3DPRIMITIVETYPE t,INT b,UINT m,UINT v,UINT s,UINT n){
            if(d!=main || startup!=Startup::Complete || hit || !matchingVS || !matchingPS || t!=Profile().Topology || !Match(d))
                return dipHook.unsafe_stdcall<HRESULT>(d,t,b,m,v,s,n);
            hit=true;
            auto q=Diagnostics::Tick();
            auto hr=dipHook.unsafe_stdcall<HRESULT>(d,t,b,m,v,s,n);
            auto e=Diagnostics::Tick();
            Diagnostics::Trace("first_live_profile",std::format("start={} end={} game={} prims={} hr={:08x}",q,e,*reinterpret_cast<const uint32_t*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))+0xd735b4),n,(uint32_t)hr),true);
            return hr;
        }
        void Bind(IDirect3DDevice9*d){
            main=d;auto vt=*reinterpret_cast<void***>(d);
            dipHook=safetyhook::create_inline(vt[82],DIP);vsHook=safetyhook::create_inline(vt[92],VS);psHook=safetyhook::create_inline(vt[107],PS);
            Diagnostics::Trace("live_hooks",std::format("dip={} vs={} ps={}",bool(dipHook),bool(vsHook),bool(psHook)),true);
        }
    }
