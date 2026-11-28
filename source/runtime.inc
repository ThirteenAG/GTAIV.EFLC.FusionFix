namespace Caption {
    using Microsoft::WRL::ComPtr;
    using Time=std::chrono::steady_clock;
    struct Vertex {float x,y,z,nx,ny,nz; DWORD color;float u,v;};
    struct Texture {UINT w{},h{};D3DFORMAT fmt{};std::vector<std::vector<BYTE>> levels;};
    struct Pass {
        D3DPRIMITIVETYPE top{};UINT n{};std::vector<Vertex> vertices;
        std::vector<D3DVERTEXELEMENT9> decl;std::vector<DWORD> vs,ps;
        std::array<float,256*4> vc{};std::array<float,224*4> pc{};
        std::vector<std::pair<D3DRENDERSTATETYPE,DWORD>> states;
        std::array<int,4> tex{-1,-1,-1,-1};
        DWORD sampler[4][14]{}, stage[4][33]{};
        RECT scissor{};D3DVIEWPORT9 view{};
        D3DMATRIX world{},viewMatrix{},proj{};
    };
    std::vector<Texture> textures;std::map<IDirect3DBaseTexture9*,int> texIds;
    std::vector<Pass> passes;IDirect3DDevice9* game{}; SafetyHookInline dp;
    ComPtr<IDirect3D9> parent;D3DDEVICE_CREATION_PARAMETERS cp{};
    std::atomic<bool> showing{},stop{},failed{};
    bool startedWorker{},finished{},collect{},tracking{},sealed{};
    int drawInFrame{},frame{};float x0{},width{},reset{},speed{};int64_t startTick{};uint64_t firstFrameMs{};float firstX{},minX=1e8f,maxX{},minY=1e8f,maxY{};
    UINT widthPx{},heightPx{};RECT crop{};HWND owner{};
    struct Event{int64_t qpc;float x;DWORD visible;};
    double Seconds(int64_t ticks){return double(ticks)/Diagnostics::frequency.QuadPart;}
    void Fail(const char* step,HRESULT hr){Diagnostics::Trace("caption_device_failure",std::format("step={} hr={:08X}",step,DWORD(hr)),true);failed=true;}
    UINT Pitch(D3DFORMAT f,UINT w){if(f==D3DFMT_DXT1)return ((w+3)/4)*8;if(f==D3DFMT_DXT3||f==D3DFMT_DXT5)return ((w+3)/4)*16;if(f==D3DFMT_A8R8G8B8||f==D3DFMT_X8R8G8B8)return w*4;if(f==D3DFMT_A8||f==D3DFMT_L8)return w;return 0;}
    bool Blocks(D3DFORMAT f){return f==D3DFMT_DXT1||f==D3DFMT_DXT3||f==D3DFMT_DXT5;}
#include "atlas.inc"
    bool ReadTexture(IDirect3DTexture9*t,int& id){
        if(auto it=texIds.find(t);it!=texIds.end()){id=it->second;return true;}
        D3DSURFACE_DESC base{};t->GetLevelDesc(0,&base);
        Texture tx{base.Width,base.Height,base.Format};
        for(UINT l=0;l<t->GetLevelCount();l++){
            D3DSURFACE_DESC desc{};t->GetLevelDesc(l,&desc);auto pitch=Pitch(desc.Format,desc.Width);auto rows=Blocks(desc.Format)?(desc.Height+3)/4:desc.Height;
            if(!pitch){Diagnostics::Trace("caption_texture_format",std::format("{}x{} fmt={}",desc.Width,desc.Height,DWORD(desc.Format)),true);auto copy=CopyAtlas(t,tx);if(FAILED(copy))return false;break;}
            D3DLOCKED_RECT lr{};ComPtr<IDirect3DSurface9> system,src;
            HRESULT hr=t->LockRect(l,&lr,nullptr,D3DLOCK_READONLY);
            if(FAILED(hr)){
                auto copy=CopyAtlas(t,tx);
                Diagnostics::Trace("caption_atlas_copy",std::format("w={} h={} source={} hr={:08X}",base.Width,base.Height,DWORD(base.Format),DWORD(copy)),true);
                if(FAILED(copy))return false;
                break;
            }
            auto& bytes=tx.levels.emplace_back(pitch*rows);
            for(UINT y=0;y<rows;y++)memcpy(bytes.data()+y*pitch,(BYTE*)lr.pBits+y*lr.Pitch,pitch);
            if(system)system->UnlockRect();else t->UnlockRect(l);
        }
        id=(int)textures.size();texIds[t]=id;textures.push_back(std::move(tx));return true;
    }
    bool GetPass(IDirect3DDevice9*d,Pass& p){
        ComPtr<IDirect3DVertexDeclaration9> decl;D3DVERTEXELEMENT9 el[65]{};UINT n=65;
        if(FAILED(d->GetVertexDeclaration(&decl))||!decl||FAILED(decl->GetDeclaration(el,&n)))return false;
        p.decl.assign(el,el+n);ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;
        d->GetVertexShader(&vs);d->GetPixelShader(&ps);p.vs=Probe::Code(vs.Get());p.ps=Probe::Code(ps.Get());
        d->GetVertexShaderConstantF(0,p.vc.data(),256);d->GetPixelShaderConstantF(0,p.pc.data(),224);
        d->GetViewport(&p.view);d->GetScissorRect(&p.scissor);
        d->GetTransform(D3DTS_WORLD,&p.world);d->GetTransform(D3DTS_VIEW,&p.viewMatrix);d->GetTransform(D3DTS_PROJECTION,&p.proj);
        for(auto state:{D3DRS_CULLMODE,D3DRS_FILLMODE,D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,D3DRS_DESTBLEND,D3DRS_BLENDOP,D3DRS_BLENDFACTOR,D3DRS_SEPARATEALPHABLENDENABLE,D3DRS_SRCBLENDALPHA,D3DRS_DESTBLENDALPHA,D3DRS_BLENDOPALPHA,D3DRS_ALPHATESTENABLE,D3DRS_ALPHAFUNC,D3DRS_ALPHAREF,D3DRS_COLORWRITEENABLE,D3DRS_SCISSORTESTENABLE,D3DRS_SRGBWRITEENABLE,D3DRS_LIGHTING,D3DRS_TEXTUREFACTOR}){
            DWORD v{};if(SUCCEEDED(d->GetRenderState(state,&v)))p.states.emplace_back(state,v);
        }
        for(UINT i=0;i<4;i++){
            ComPtr<IDirect3DBaseTexture9> t;d->GetTexture(i,&t);
            if(t && t->GetType()==D3DRTYPE_TEXTURE){
                auto tx=static_cast<IDirect3DTexture9*>(t.Get());D3DSURFACE_DESC desc{};tx->GetLevelDesc(0,&desc);
                if((desc.Width==1024&&desc.Height==1024)||(desc.Width==128&&desc.Height==8)){
                    if(!ReadTexture(tx,p.tex[i]))return false;
                }
            }
            for(int j=1;j<=13;j++)d->GetSamplerState(i,(D3DSAMPLERSTATETYPE)j,&p.sampler[i][j]);
            for(auto j:{1,2,3,4,5,6,11,24,26,27,28,32})d->GetTextureStageState(i,(D3DTEXTURESTAGESTATETYPE)j,&p.stage[i][j]);
        }
        return true;
    }
    bool modeChecked{}, nativeOnly{}, checkColors{};
    int gammaMode{};
    bool UseNative(IDirect3DDevice9*d) {
        if(!modeChecked){
            ComPtr<IDirect3DSwapChain9> chain;
            D3DPRESENT_PARAMETERS p{};
            nativeOnly=FAILED(d->GetSwapChain(0,&chain)) || FAILED(chain->GetPresentParameters(&p)) || !p.Windowed;
            gammaMode=FusionFixSettings.Get("PREF_CONSOLE_GAMMA");
            wchar_t flag[4]{};
            checkColors=GetEnvironmentVariableW(L"FFTEST_COMPARE_CAPTION_RGB",flag,4) && flag[0]==L'1';
            Diagnostics::Trace("caption_game_mode",std::format("windowed={} native_only={} gamma={} color_test={}",p.Windowed,nativeOnly,gammaMode,checkColors),true);
            modeChecked=true;
        }
        return nativeOnly;
    }
#include "color.inc"
#include "gamma.inc"
    void CaptionFrame(){
        if (!frame) firstFrameMs = GetTickCount64();
        nativeDrawn=false;drawInFrame=0;++frame;collect=true;
    }
    bool HandleCaptionDraw(IDirect3DDevice9*d,D3DPRIMITIVETYPE top,UINT start,UINT n){
        // The atlas copy can allocate a game render target before the guarded EndScene callback.
        DeviceChange::FrameWork work;
        if(!work || stop || UseNative(d))return false;
        int k=drawInFrame++;
        bool expected=(k==0&&top==D3DPT_TRIANGLELIST&&n==340)||(k==1&&top==D3DPT_TRIANGLELIST&&n==56)||(k>=2&&k<=4&&top==D3DPT_TRIANGLESTRIP&&n==2);
        if(!expected)return false;
        if(showing.load())return true;
        if((!sealed && frame==2) || (k==3&&frame>2&&(!sealed||(checkColors&&refs<2)))){
            ComPtr<IDirect3DVertexBuffer9> vb;UINT off{},stride{};void* data{};UINT nv=top==D3DPT_TRIANGLELIST?3*n:n+2;
            if(FAILED(d->GetStreamSource(0,&vb,&off,&stride))||stride!=sizeof(Vertex)||!vb||FAILED(vb->Lock(off+start*stride,nv*stride,&data,D3DLOCK_READONLY))){Fail("vertices",E_FAIL);return false;}
            auto v=static_cast<Vertex*>(data);float left=v[0].x;if(k==3){nativeX=left;nativeDrawn=true;}
            if(frame==2){
                Pass p;p.top=top;p.n=n;p.vertices.assign(v,v+nv);vb->Unlock();
                if(!GetPass(d,p)){Diagnostics::Trace("caption_pass_error",std::format("k={}",k),true);Fail("native-state",E_FAIL);}
                if(k<2)for(auto& a:p.vertices){minX=std::min(minX,a.x);maxX=std::max(maxX,a.x);minY=std::min(minY,a.y);maxY=std::max(maxY,a.y);}
                if(k==3){x0=left;width=p.vertices[2].x-left;}
                passes.push_back(std::move(p));
            }else vb->Unlock();
            if(!sealed && k==3 && frame>2 && passes.size()==5){
                auto q=Diagnostics::Tick();
                if(left>=0 && left<widthPx && width>0){speed=widthPx*(1000.f/30.f)*.005f;reset=left;startTick=q;firstX=left;sealed=true;}
            }
        }
        return false;
    }
    HRESULT WINAPI Draw(IDirect3DDevice9*d,D3DPRIMITIVETYPE top,UINT start,UINT n){
        if(d==game && startup==Startup::Preparing && collect && !failed && HandleCaptionDraw(d,top,start,n))return D3D_OK;
        return dp.unsafe_stdcall<HRESULT>(d,top,start,n);
    }
    struct Local {ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;ComPtr<IDirect3DVertexDeclaration9> layout;std::vector<Vertex> verts;};
    DWORD WINAPI Worker(void*){
        RECT rect{};GetClientRect(owner,&rect);POINT pos{0,0};ClientToScreen(owner,&pos);
        const float sx=float(rect.right)/widthPx,sy=float(rect.bottom)/heightPx;
        // A STATIC control paints its own background and text before the first visible Present.
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = L"FusionFixPreloadCaption";
        if(!RegisterClassW(&wc)){Fail("window-class",HRESULT_FROM_WIN32(GetLastError()));return 1;}
        auto wnd=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,wc.lpszClassName,nullptr,WS_POPUP,pos.x+int(crop.left*sx),pos.y+int(crop.top*sy),std::max(1,int((crop.right-crop.left)*sx)),std::max(1,int((crop.bottom-crop.top)*sy)),owner,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!wnd){Fail("window",HRESULT_FROM_WIN32(GetLastError()));UnregisterClassW(wc.lpszClassName,wc.hInstance);return 1;}
        auto run=[&]()->HRESULT{
            ComPtr<IDirect3DDevice9> dev;D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_COPY;pp.BackBufferWidth=widthPx;pp.BackBufferHeight=heightPx;pp.BackBufferFormat=D3DFMT_UNKNOWN;pp.hDeviceWindow=wnd;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
            auto hr=parent->CreateDevice(cp.AdapterOrdinal,cp.DeviceType,wnd,(cp.BehaviorFlags&(D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_MIXED_VERTEXPROCESSING|D3DCREATE_SOFTWARE_VERTEXPROCESSING))|D3DCREATE_NOWINDOWCHANGES|D3DCREATE_FPU_PRESERVE,&pp,&dev);
            Diagnostics::Trace("caption_worker_create",std::format("hr={:08x}",DWORD(hr)),true);if(FAILED(hr))return hr;
            std::vector<ComPtr<IDirect3DTexture9>> tx(textures.size());
            for(size_t i=0;i<tx.size();i++){
                auto& src=textures[i];if(FAILED(hr=dev->CreateTexture(src.w,src.h,(UINT)src.levels.size(),0,src.fmt,D3DPOOL_MANAGED,&tx[i],nullptr)))return hr;
                for(UINT l=0;l<src.levels.size();l++){D3DLOCKED_RECT lr{};if(FAILED(hr=tx[i]->LockRect(l,&lr,nullptr,0)))return hr;auto pitch=Pitch(src.fmt,std::max(1u,src.w>>l));auto rows=src.levels[l].size()/pitch;for(size_t y=0;y<rows;y++)memcpy((BYTE*)lr.pBits+y*lr.Pitch,src.levels[l].data()+y*pitch,pitch);tx[i]->UnlockRect(l);}
            }
            CaptionGamma gamma;if(FAILED(hr=gamma.Init(dev.Get(),gammaMode))){Fail("gamma-init",hr);return hr;} std::vector<Local> native(passes.size());
            for(size_t k=0;k<passes.size();k++){auto& p=passes[k];auto& a=native[k];a.verts=p.vertices;
                if(FAILED(hr=dev->CreateVertexDeclaration(p.decl.data(),&a.layout)))return hr;
                if(!p.vs.empty()&&FAILED(hr=dev->CreateVertexShader(p.vs.data(),&a.vs)))return hr;
                if(!p.ps.empty()&&FAILED(hr=dev->CreatePixelShader(p.ps.data(),&a.ps)))return hr;
            }
            dev->SetRenderState(D3DRS_ZENABLE,FALSE);dev->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
            std::vector<Event> events;events.reserve(12000);
            auto dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);auto flush=dwm?reinterpret_cast<HRESULT(WINAPI*)()>(GetProcAddress(dwm,"DwmFlush")):nullptr;
            Diagnostics::Trace("caption_device_begin",std::format("passes={} font_tris={} textures={} band={} speed={} reset={} crop={},{},{},{}",passes.size(),passes[0].n+passes[1].n,textures.size(),width,speed,reset,crop.left,crop.top,crop.right,crop.bottom),true);
            while(!stop.load()){
                MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
                auto q=Diagnostics::Tick();float x=reset+float(std::fmod(std::max(0.,double(firstX-reset)+speed*Seconds(q-startTick)),double(widthPx-reset)));
                if(checkColors&&secondarySamples<2)x=colorPhase[secondarySamples]; if(FAILED(hr=gamma.Prepare(dev.Get())))break;
                if(FAILED(hr=dev->Clear(0,nullptr,D3DCLEAR_TARGET,0xff000000,1,0)))break;
                if(FAILED(hr=dev->BeginScene()))break;
                for(size_t k=0;k<passes.size();k++){
                    auto& p=passes[k];auto& a=native[k];if(k>=2)for(size_t j=0;j<a.verts.size();j++){
                        bool edge=k==3||(k==2&&j>=2)||(k==4&&j<2);
                        if(edge)a.verts[j].x=x+((k==3&&j>=2)||k==4?width:0);
                    }
                    dev->SetViewport(&p.view);dev->SetScissorRect(&p.scissor);dev->SetVertexDeclaration(a.layout.Get());dev->SetVertexShader(a.vs.Get());dev->SetPixelShader(a.ps.Get());
                    dev->SetVertexShaderConstantF(0,p.vc.data(),256);dev->SetPixelShaderConstantF(0,p.pc.data(),224);
                    if(!a.vs){dev->SetTransform(D3DTS_WORLD,&p.world);dev->SetTransform(D3DTS_VIEW,&p.viewMatrix);dev->SetTransform(D3DTS_PROJECTION,&p.proj);}
                    for(auto [state,value]:p.states)dev->SetRenderState(state,value);
                    for(UINT i=0;i<4;i++){
                        dev->SetTexture(i,p.tex[i]<0?nullptr:tx[p.tex[i]].Get());
                        for(int j=1;j<=13;j++)dev->SetSamplerState(i,(D3DSAMPLERSTATETYPE)j,p.sampler[i][j]);
                        if(!a.ps)for(auto j:{1,2,3,4,5,6,11,24,26,27,28,32})dev->SetTextureStageState(i,(D3DTEXTURESTAGESTATETYPE)j,p.stage[i][j]);
                    }
                    if(FAILED(hr=dev->DrawPrimitiveUP(p.top,p.n,a.verts.data(),sizeof(Vertex))))break;
                }
                if(SUCCEEDED(hr))hr=gamma.Apply(dev.Get());auto end=dev->EndScene();if(FAILED(hr)||FAILED(end)){if(SUCCEEDED(hr))hr=end;break;}
                if(checkColors&&secondarySamples<2){auto sample=secondarySamples++;auto chk=RecordColor(dev.Get(),"worker",sample);Diagnostics::Trace("caption_worker_color",std::format("sample={} x={} hr={:08x}",sample,x,DWORD(chk)),true);}
                if(FAILED(hr=dev->Present(&crop,nullptr,wnd,nullptr)))break;
                if(events.empty()){
                    if(stop.load())break;
                    ShowWindow(wnd,SW_SHOWNOACTIVATE);
                    UpdateWindow(wnd);
                    // A hidden window can be clipped; present the same finished frame once visible.
                    if(FAILED(hr=dev->Present(&crop,nullptr,wnd,nullptr)))break;
                }
                showing=true;events.push_back({static_cast<int64_t>(Diagnostics::Tick()),x,DWORD(IsWindowVisible(wnd)&&!IsIconic(owner))});
                if(!flush||FAILED(flush()))Sleep(8);
            }
            ShowWindow(wnd,SW_HIDE);showing=false;
            wchar_t path[1024];if(GetEnvironmentVariableW(L"IV_DRIVE_OUTPUT",path,1024)){std::ofstream file(std::filesystem::path(path)/"caption-present.bin",std::ios::binary);file.write((const char*)events.data(),events.size()*sizeof(Event));}
            Diagnostics::Trace("caption_device_end",std::format("frames={} hr={:08x}",events.size(),DWORD(hr)),true);
            if(dwm)FreeLibrary(dwm);return hr;
        };auto result=run();if(FAILED(result))Fail("worker",result);DestroyWindow(wnd);UnregisterClassW(wc.lpszClassName,wc.hInstance);finished=true;return 0;
    }
    void Update(IDirect3DDevice9*d){
        if(stop||UseNative(d)||failed||showing)return;
        if(GetTickCount64()-firstFrameMs>4000){Fail("timeout",E_ABORT);stop=true;return;}
        if(!sealed||(checkColors&&refs<2)||startedWorker)return;
        crop={std::max(0L,LONG(minX)-6),std::max(0L,LONG(minY)-6),std::min(LONG(widthPx),LONG(std::ceil(maxX))+6),std::min(LONG(heightPx),LONG(std::ceil(maxY))+6)};
        ComPtr<IDirect3DSwapChain9> current; D3DPRESENT_PARAMETERS mode{}; if(SUCCEEDED(d->GetSwapChain(0,&current)) && SUCCEEDED(current->GetPresentParameters(&mode)))Diagnostics::Trace("caption_game_mode",std::format("windowed={} refresh={} size={}x{} format={} swap={}",mode.Windowed,mode.FullScreen_RefreshRateInHz,mode.BackBufferWidth,mode.BackBufferHeight,DWORD(mode.BackBufferFormat),DWORD(mode.SwapEffect)),true); auto h=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);if(h)CloseHandle(h);else Fail("thread",E_FAIL);startedWorker=true;
    }
    void Bind(IDirect3DDevice9*d){
        game=d;Probe::main=d;auto v=*reinterpret_cast<void***>(d);d->GetCreationParameters(&cp);owner=cp.hFocusWindow;d->GetDirect3D(&parent);
        ComPtr<IDirect3DSwapChain9> chain;D3DPRESENT_PARAMETERS pp{};if(SUCCEEDED(d->GetSwapChain(0,&chain)))chain->GetPresentParameters(&pp);if(pp.hDeviceWindow)owner=pp.hDeviceWindow;widthPx=pp.BackBufferWidth;heightPx=pp.BackBufferHeight;
        dp=safetyhook::create_inline(v[81],Draw);
    }
    void Stop(){stop=true;collect=false;}
}


