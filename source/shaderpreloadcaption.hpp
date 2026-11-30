// Replay the native caption on a windowed device while the game device prepares draws.
#pragma once

namespace Caption
{
    using Microsoft::WRL::ComPtr;

    struct Vertex
    {
        float x, y, z, nx, ny, nz;
        DWORD color;
        float u, v;
    };
    struct Texture
    {
        UINT w{}, h{};
        D3DFORMAT fmt{};
        std::vector<std::vector<BYTE>> levels;
    };
    struct Pass
    {
        D3DPRIMITIVETYPE top{};
        UINT n{};
        std::vector<Vertex> vertices;
        std::vector<D3DVERTEXELEMENT9> decl;
        std::vector<DWORD> vs, ps;
        std::array<float, 256 * 4> vc{};
        std::array<float, 224 * 4> pc{};
        std::vector<std::pair<D3DRENDERSTATETYPE, DWORD>> states;
        std::array<int, 4> tex{-1, -1, -1, -1};
        DWORD sampler[4][14]{}, stage[4][33]{};
        RECT scissor{};
        D3DVIEWPORT9 view{};
        D3DMATRIX world{}, viewMatrix{}, proj{};
    };
    std::vector<Texture> textures;
    std::map<IDirect3DBaseTexture9*, int> texIds;
    std::vector<Pass> passes;
    IDirect3DDevice9* game{};
    SafetyHookInline dp;
    D3DDEVICE_CREATION_PARAMETERS cp{};
    std::atomic<bool> showing{}, stop{}, failed{};
    bool startedWorker{}, collect{}, sealed{};
    int drawInFrame{}, frame{};
    float width{}, reset{}, speed{};
    int64_t startTick{};
    uint64_t firstFrameMs{};
    float minX = 1e8f, maxX{}, minY = 1e8f, maxY{};
    UINT widthPx{}, heightPx{};
    RECT crop{};
    HWND owner{};
    double Seconds(int64_t ticks)
    {
        return double(ticks) / Diagnostics::frequency.QuadPart;
    }
    void Fail(const char* step, HRESULT hr)
    {
        Diagnostics::Trace("caption_device_failure", std::format("step={} hr={:08X}", step, DWORD(hr)), true);
        failed = true;
    }
    UINT Pitch(D3DFORMAT f, UINT w)
    {
        if (f == D3DFMT_DXT1)
            return ((w + 3) / 4) * 8;
        if (f == D3DFMT_DXT3 || f == D3DFMT_DXT5)
            return ((w + 3) / 4) * 16;
        if (f == D3DFMT_A8R8G8B8 || f == D3DFMT_X8R8G8B8)
            return w * 4;
        if (f == D3DFMT_A8 || f == D3DFMT_L8)
            return w;
        return 0;
    }
    bool Blocks(D3DFORMAT f)
    {
        return f == D3DFMT_DXT1 || f == D3DFMT_DXT3 || f == D3DFMT_DXT5;
    }
    HRESULT CopyAtlas(IDirect3DTexture9* t, Texture& tx)
    {
        SavedState restore(game);
        if (!restore.Block)
            return E_FAIL;
        const UINT w = tx.w, h = tx.h;
        ComPtr<IDirect3DSurface9> target, sys;
        HRESULT hr = game->CreateRenderTarget(w, h, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr);
        if (FAILED(hr))
            return hr;
        if (FAILED(hr = game->CreateOffscreenPlainSurface(w, h, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr)))
            return hr;
        game->SetDepthStencilSurface(nullptr);
        for (DWORD i = 1; i < 4; i++)
            game->SetRenderTarget(i, nullptr);
        if (FAILED(hr = game->SetRenderTarget(0, target.Get())))
            return hr;
        D3DVIEWPORT9 vp{0, 0, w, h, 0, 1};
        game->SetViewport(&vp);
        game->SetVertexShader(nullptr);
        game->SetPixelShader(nullptr);
        game->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        game->SetStreamSourceFreq(0, 1);
        game->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        for (auto id : {D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_ZENABLE, D3DRS_STENCILENABLE,
                        D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE, D3DRS_FOGENABLE, D3DRS_LIGHTING})
            game->SetRenderState(id, 0);
        game->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
        game->SetTexture(0, t);
        for (auto id : {D3DTSS_COLOROP, D3DTSS_ALPHAOP})
            game->SetTextureStageState(0, id, D3DTOP_SELECTARG1);
        for (auto id : {D3DTSS_COLORARG1, D3DTSS_ALPHAARG1})
            game->SetTextureStageState(0, id, D3DTA_TEXTURE);
        game->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        game->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        game->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        game->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        game->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        game->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        game->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        game->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0);
        game->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
        float quad[][6] = {{-.5f, -.5f, 0, 1, 0, 0},
                           {float(w) - .5f, -.5f, 0, 1, 1, 0},
                           {-.5f, float(h) - .5f, 0, 1, 0, 1},
                           {float(w) - .5f, float(h) - .5f, 0, 1, 1, 1}};
        if (FAILED(hr = game->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]))))
            return hr;
        if (FAILED(hr = game->GetRenderTargetData(target.Get(), sys.Get())))
            return hr;
        D3DLOCKED_RECT lr{};
        if (FAILED(hr = sys->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
            return hr;
        tx.fmt = D3DFMT_A8R8G8B8;
        tx.levels.clear();
        auto& bytes = tx.levels.emplace_back(size_t(w) * h * 4);
        for (UINT y = 0; y < h; y++)
            memcpy(bytes.data() + size_t(y) * w * 4, (BYTE*)lr.pBits + y * lr.Pitch, w * 4);
        sys->UnlockRect();
        return S_OK;
    }
    bool ReadTexture(IDirect3DTexture9* t, int& id)
    {
        if (auto it = texIds.find(t); it != texIds.end())
        {
            id = it->second;
            return true;
        }
        D3DSURFACE_DESC base{};
        t->GetLevelDesc(0, &base);
        Texture tx{base.Width, base.Height, base.Format};
        for (UINT l = 0; l < t->GetLevelCount(); l++)
        {
            D3DSURFACE_DESC desc{};
            t->GetLevelDesc(l, &desc);
            auto pitch = Pitch(desc.Format, desc.Width);
            auto rows = Blocks(desc.Format) ? (desc.Height + 3) / 4 : desc.Height;
            if (!pitch)
            {
                Diagnostics::Trace("caption_texture_format", std::format("{}x{} fmt={}", desc.Width, desc.Height, DWORD(desc.Format)),
                                   true);
                auto copy = CopyAtlas(t, tx);
                if (FAILED(copy))
                    return false;
                break;
            }
            D3DLOCKED_RECT lr{};
            HRESULT hr = t->LockRect(l, &lr, nullptr, D3DLOCK_READONLY);
            if (FAILED(hr))
            {
                auto copy = CopyAtlas(t, tx);
                Diagnostics::Trace("caption_atlas_copy",
                                   std::format("w={} h={} source={} hr={:08X}", base.Width, base.Height, DWORD(base.Format), DWORD(copy)),
                                   true);
                if (FAILED(copy))
                    return false;
                break;
            }
            auto& bytes = tx.levels.emplace_back(pitch * rows);
            for (UINT y = 0; y < rows; y++)
                memcpy(bytes.data() + y * pitch, (BYTE*)lr.pBits + y * lr.Pitch, pitch);
            t->UnlockRect(l);
        }
        id = (int)textures.size();
        texIds[t] = id;
        textures.push_back(std::move(tx));
        return true;
    }
    template <class S> std::vector<DWORD> ShaderCode(S* shader)
    {
        UINT size{};
        if (!shader || FAILED(shader->GetFunction(nullptr, &size)))
            return {};
        std::vector<DWORD> code((size + 3) / 4);
        if (FAILED(shader->GetFunction(code.data(), &size)))
            return {};
        return code;
    }
    bool GetPass(IDirect3DDevice9* d, Pass& p)
    {
        ComPtr<IDirect3DVertexDeclaration9> decl;
        D3DVERTEXELEMENT9 el[65]{};
        UINT n = 65;
        if (FAILED(d->GetVertexDeclaration(&decl)) || !decl || FAILED(decl->GetDeclaration(el, &n)))
            return false;
        p.decl.assign(el, el + n);
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DPixelShader9> ps;
        if (FAILED(d->GetVertexShader(&vs)) || FAILED(d->GetPixelShader(&ps)))
            return false;
        p.vs = ShaderCode(vs.Get());
        p.ps = ShaderCode(ps.Get());
        if ((vs && p.vs.empty()) || (ps && p.ps.empty()) || FAILED(d->GetVertexShaderConstantF(0, p.vc.data(), 256)) ||
            FAILED(d->GetPixelShaderConstantF(0, p.pc.data(), 224)) || FAILED(d->GetViewport(&p.view)) ||
            FAILED(d->GetScissorRect(&p.scissor)))
            return false;
        d->GetTransform(D3DTS_WORLD, &p.world);
        d->GetTransform(D3DTS_VIEW, &p.viewMatrix);
        d->GetTransform(D3DTS_PROJECTION, &p.proj);
        for (auto state : {D3DRS_CULLMODE, D3DRS_FILLMODE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP,
                           D3DRS_BLENDFACTOR, D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA,
                           D3DRS_ALPHATESTENABLE, D3DRS_ALPHAFUNC, D3DRS_ALPHAREF, D3DRS_COLORWRITEENABLE, D3DRS_SCISSORTESTENABLE,
                           D3DRS_SRGBWRITEENABLE, D3DRS_LIGHTING, D3DRS_TEXTUREFACTOR})
        {
            DWORD v{};
            if (SUCCEEDED(d->GetRenderState(state, &v)))
                p.states.emplace_back(state, v);
        }
        for (UINT i = 0; i < 4; i++)
        {
            ComPtr<IDirect3DBaseTexture9> t;
            d->GetTexture(i, &t);
            if (t && t->GetType() == D3DRTYPE_TEXTURE)
            {
                auto tx = static_cast<IDirect3DTexture9*>(t.Get());
                D3DSURFACE_DESC desc{};
                tx->GetLevelDesc(0, &desc);
                if ((desc.Width == 1024 && desc.Height == 1024) || (desc.Width == 128 && desc.Height == 8))
                {
                    if (!ReadTexture(tx, p.tex[i]))
                        return false;
                }
            }
            for (int j = 1; j <= 13; j++)
                d->GetSamplerState(i, (D3DSAMPLERSTATETYPE)j, &p.sampler[i][j]);
            for (auto j : {1, 2, 3, 4, 5, 6, 11, 24, 26, 27, 28, 32})
                d->GetTextureStageState(i, (D3DTEXTURESTAGESTATETYPE)j, &p.stage[i][j]);
        }
        return true;
    }
    bool modeChecked{}, nativeOnly{};
    int gammaMode{};
    bool UseNative(IDirect3DDevice9* d)
    {
        if (!modeChecked)
        {
            ComPtr<IDirect3DSwapChain9> chain;
            D3DPRESENT_PARAMETERS p{};
            // A device reset during the logos can change the presentation mode before the caption appears.
            nativeOnly = FAILED(d->GetCreationParameters(&cp)) || FAILED(d->GetSwapChain(0, &chain)) ||
                         FAILED(chain->GetPresentParameters(&p)) || !p.Windowed || !p.BackBufferWidth || !p.BackBufferHeight;
            owner = p.hDeviceWindow ? p.hDeviceWindow : cp.hFocusWindow;
            widthPx = p.BackBufferWidth;
            heightPx = p.BackBufferHeight;
            gammaMode = FusionFixSettings.Get("PREF_CONSOLE_GAMMA");
            Diagnostics::Trace(
                "caption_game_mode",
                std::format("windowed={} native_only={} gamma={}", p.Windowed, nativeOnly, gammaMode), true);
            modeChecked = true;
        }
        return nativeOnly;
    }
    RECT InkRect()
    {
        return {std::max(0L, LONG(minX) - 6), std::max(0L, LONG(minY) - 6), std::min(LONG(widthPx), LONG(std::ceil(maxX)) + 6),
                std::min(LONG(heightPx), LONG(std::ceil(maxY)) + 6)};
    }
    struct CaptionGamma
    {
        ComPtr<ID3DXEffect> effect;
        ComPtr<IDirect3DTexture9> image;
        ComPtr<IDirect3DSurface9> target, output;

        HRESULT Init(IDirect3DDevice9* d, int mode)
        {
            if (!mode)
                return S_OK;
            HMODULE module{};
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&widthPx), &module);
            auto res = FindResourceW(module, MAKEINTRESOURCEW(134), RT_RCDATA);
            if (!res)
                return E_FAIL;
            auto data = LockResource(LoadResource(module, res));
            if (!data)
                return E_FAIL;
            HRESULT hr = D3DXCreateEffect(d, data, SizeofResource(module, res), nullptr, nullptr, 0, nullptr, &effect, nullptr);
            if (FAILED(hr))
                return hr;
            if (FAILED(hr = effect->SetTechnique(mode == 1 ? "BlitXenonGamma" : "BlitCellGamma")))
                return hr;
            D3DXVECTOR4 dims(float(widthPx), float(heightPx), 1.f / widthPx, 1.f / heightPx);
            if (FAILED(hr = effect->SetVector("globalScreenSize", &dims)))
                return hr;
            if (FAILED(hr = d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &output)))
                return hr;
            if (FAILED(
                    hr = d->CreateTexture(widthPx, heightPx, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &image, nullptr)))
                return hr;
            if (FAILED(hr = image->GetSurfaceLevel(0, &target)))
                return hr;
            return effect->SetTexture("InputTex2D", image.Get());
        }
        HRESULT Prepare(IDirect3DDevice9* d)
        {
            if (!effect)
                return S_OK;
            d->SetTexture(0, nullptr);
            return d->SetRenderTarget(0, target.Get());
        }
        HRESULT Apply(IDirect3DDevice9* d)
        {
            if (!effect)
                return S_OK;
            HRESULT hr = d->SetRenderTarget(0, output.Get());
            if (FAILED(hr))
                return hr;
            d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
            float w = float(widthPx) - .5f, h = float(heightPx) - .5f;
            float quad[][6] = {{-.5f, -.5f, 0, 1, 0, 0}, {-.5f, h, 0, 1, 0, 1}, {w, -.5f, 0, 1, 1, 0}, {w, h, 0, 1, 1, 1}};
            UINT count{};
            if (FAILED(hr = effect->Begin(&count, 0)))
                return hr;
            if (SUCCEEDED(hr = effect->BeginPass(0)))
            {
                hr = d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
                effect->EndPass();
            }
            effect->End();
            return hr;
        }
    };
    void CaptionFrame()
    {
        if (!frame)
            firstFrameMs = GetTickCount64();
        drawInFrame = 0;
        ++frame;
        collect = true;
    }
    bool HandleCaptionDraw(IDirect3DDevice9* d, D3DPRIMITIVETYPE top, UINT start, UINT n)
    {
        // The atlas copy can allocate a game render target before the guarded EndScene callback.
        DeviceChange::FrameWork work;
        if (!work || stop || UseNative(d))
            return false;
        // The native caption draws two glyph triangle lists followed by three highlight strips.
        int k = drawInFrame++;
        bool expected = (k == 0 && top == D3DPT_TRIANGLELIST && n == 340) || (k == 1 && top == D3DPT_TRIANGLELIST && n == 56) ||
                        (k >= 2 && k <= 4 && top == D3DPT_TRIANGLESTRIP && n == 2);
        if (!expected)
            return false;
        if (showing.load())
            return true;
        if (!sealed && (frame == 2 || (frame > 2 && k == 3)))
        {
            ComPtr<IDirect3DVertexBuffer9> vb;
            UINT off{}, stride{};
            void* data{};
            UINT nv = top == D3DPT_TRIANGLELIST ? 3 * n : n + 2;
            if (FAILED(d->GetStreamSource(0, &vb, &off, &stride)) || stride != sizeof(Vertex) || !vb ||
                FAILED(vb->Lock(off + start * stride, nv * stride, &data, D3DLOCK_READONLY)))
            {
                Fail("vertices", E_FAIL);
                return false;
            }
            auto v = static_cast<Vertex*>(data);
            float left = v[0].x;
            if (frame == 2)
            {
                Pass p;
                p.top = top;
                p.n = n;
                p.vertices.assign(v, v + nv);
                vb->Unlock();
                if (!GetPass(d, p))
                {
                    Diagnostics::Trace("caption_pass_error", std::format("k={}", k), true);
                    Fail("native-state", E_FAIL);
                    return false;
                }
                if (k < 2)
                    for (auto& a : p.vertices)
                    {
                        minX = std::min(minX, a.x);
                        maxX = std::max(maxX, a.x);
                        minY = std::min(minY, a.y);
                        maxY = std::max(maxY, a.y);
                    }
                if (k == 3)
                    width = p.vertices[2].x - left;
                passes.push_back(std::move(p));
            }
            else
                vb->Unlock();
            if (!sealed && k == 3 && frame > 2 && passes.size() == 5)
            {
                auto q = Diagnostics::Tick();
                if (left >= 0 && left < widthPx && width > 0)
                {
                    speed = widthPx * (1000.f / 30.f) * .005f;
                    reset = left;
                    startTick = q;
                    sealed = true;
                }
            }
        }
        return false;
    }
    HRESULT WINAPI Draw(IDirect3DDevice9* d, D3DPRIMITIVETYPE top, UINT start, UINT n)
    {
        if (d == game && startup == Startup::Preparing && collect && !failed && HandleCaptionDraw(d, top, start, n))
            return D3D_OK;
        return dp.unsafe_stdcall<HRESULT>(d, top, start, n);
    }
    struct Local
    {
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DPixelShader9> ps;
        ComPtr<IDirect3DVertexDeclaration9> layout;
        std::vector<Vertex> verts;
    };
    // The window thread owns the atlas and passes until its caption device closes.
    struct WorkerInputs
    {
        ComPtr<IDirect3D9> parent;
        std::vector<Texture> atlases;
        std::vector<Pass> draws;
    };
    DWORD WINAPI Worker(void* data)
    {
        std::unique_ptr<WorkerInputs> inputs(static_cast<WorkerInputs*>(data));
        if (stop)
            return 0;
        const auto& draws = inputs->draws;
        const auto& atlases = inputs->atlases;

        RECT rect{};
        POINT pos{0, 0};
        if (!GetClientRect(owner, &rect) || IsRectEmpty(&rect) || !ClientToScreen(owner, &pos))
        {
            Fail("game-window", E_FAIL);
            return 1;
        }
        const float sx = float(rect.right) / widthPx, sy = float(rect.bottom) / heightPx;
        // Paint the exposed client area black until the first visible Present.
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = L"FusionFixPreloadCaption";
        if (!RegisterClassW(&wc))
        {
            Fail("window-class", HRESULT_FROM_WIN32(GetLastError()));
            return 1;
        }
        auto wnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, nullptr, WS_POPUP, pos.x + int(crop.left * sx),
                                   pos.y + int(crop.top * sy), std::max(1, int((crop.right - crop.left) * sx)),
                                   std::max(1, int((crop.bottom - crop.top) * sy)), owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!wnd)
        {
            Fail("window", HRESULT_FROM_WIN32(GetLastError()));
            UnregisterClassW(wc.lpszClassName, wc.hInstance);
            return 1;
        }
        auto run = [&]() -> HRESULT
        {
            ComPtr<IDirect3DDevice9> dev;
            D3DPRESENT_PARAMETERS pp{};
            pp.Windowed = TRUE;
            pp.SwapEffect = D3DSWAPEFFECT_COPY;
            pp.BackBufferWidth = widthPx;
            pp.BackBufferHeight = heightPx;
            pp.BackBufferFormat = D3DFMT_UNKNOWN;
            pp.hDeviceWindow = wnd;
            pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
            auto hr =
                inputs->parent->CreateDevice(cp.AdapterOrdinal, cp.DeviceType, wnd,
                                             (cp.BehaviorFlags & (D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING |
                                                                  D3DCREATE_SOFTWARE_VERTEXPROCESSING)) |
                                                 D3DCREATE_NOWINDOWCHANGES | D3DCREATE_FPU_PRESERVE,
                                             &pp, &dev);
            Diagnostics::Trace("caption_worker_create", std::format("hr={:08x}", DWORD(hr)), true);
            if (FAILED(hr))
                return hr;
            std::vector<ComPtr<IDirect3DTexture9>> tx(atlases.size());
            for (size_t i = 0; i < tx.size(); i++)
            {
                auto& src = atlases[i];
                if (FAILED(hr = dev->CreateTexture(src.w, src.h, (UINT)src.levels.size(), 0, src.fmt, D3DPOOL_MANAGED, &tx[i], nullptr)))
                    return hr;
                for (UINT l = 0; l < src.levels.size(); l++)
                {
                    D3DLOCKED_RECT lr{};
                    if (FAILED(hr = tx[i]->LockRect(l, &lr, nullptr, 0)))
                        return hr;
                    auto pitch = Pitch(src.fmt, std::max(1u, src.w >> l));
                    auto rows = src.levels[l].size() / pitch;
                    for (size_t y = 0; y < rows; y++)
                        memcpy((BYTE*)lr.pBits + y * lr.Pitch, src.levels[l].data() + y * pitch, pitch);
                    tx[i]->UnlockRect(l);
                }
            }
            CaptionGamma gamma;
            if (FAILED(hr = gamma.Init(dev.Get(), gammaMode)))
            {
                Fail("gamma-init", hr);
                return hr;
            }
            std::vector<Local> native(draws.size());
            for (size_t k = 0; k < draws.size(); k++)
            {
                auto& p = draws[k];
                auto& a = native[k];
                a.verts = p.vertices;
                if (FAILED(hr = dev->CreateVertexDeclaration(p.decl.data(), &a.layout)))
                    return hr;
                if (!p.vs.empty() && FAILED(hr = dev->CreateVertexShader(p.vs.data(), &a.vs)))
                    return hr;
                if (!p.ps.empty() && FAILED(hr = dev->CreatePixelShader(p.ps.data(), &a.ps)))
                    return hr;
            }
            dev->SetRenderState(D3DRS_ZENABLE, FALSE);
            dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            size_t presented = 0;
            auto dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            auto flush = dwm ? reinterpret_cast<HRESULT(WINAPI*)()>(GetProcAddress(dwm, "DwmFlush")) : nullptr;
            Diagnostics::Trace("caption_device_begin",
                               std::format("passes={} font_tris={} textures={} band={} speed={} reset={} crop={},{},{},{}", draws.size(),
                                           draws[0].n + draws[1].n, atlases.size(), width, speed, reset, crop.left, crop.top, crop.right,
                                           crop.bottom),
                               true);
            while (!stop.load())
            {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                auto q = Diagnostics::Tick();
                float x = reset + float(std::fmod(std::max(0., speed * Seconds(q - startTick)), double(widthPx - reset)));
                if (FAILED(hr = gamma.Prepare(dev.Get())))
                    break;
                if (FAILED(hr = dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff000000, 1, 0)))
                    break;
                if (FAILED(hr = dev->BeginScene()))
                    break;
                for (size_t k = 0; k < draws.size(); k++)
                {
                    auto& p = draws[k];
                    auto& a = native[k];
                    if (k >= 2)
                        for (size_t j = 0; j < a.verts.size(); j++)
                        {
                            bool edge = k == 3 || (k == 2 && j >= 2) || (k == 4 && j < 2);
                            if (edge)
                                a.verts[j].x = x + ((k == 3 && j >= 2) || k == 4 ? width : 0);
                        }
                    dev->SetViewport(&p.view);
                    dev->SetScissorRect(&p.scissor);
                    dev->SetVertexDeclaration(a.layout.Get());
                    dev->SetVertexShader(a.vs.Get());
                    dev->SetPixelShader(a.ps.Get());
                    dev->SetVertexShaderConstantF(0, p.vc.data(), 256);
                    dev->SetPixelShaderConstantF(0, p.pc.data(), 224);
                    if (!a.vs)
                    {
                        dev->SetTransform(D3DTS_WORLD, &p.world);
                        dev->SetTransform(D3DTS_VIEW, &p.viewMatrix);
                        dev->SetTransform(D3DTS_PROJECTION, &p.proj);
                    }
                    for (auto [state, value] : p.states)
                        dev->SetRenderState(state, value);
                    for (UINT i = 0; i < 4; i++)
                    {
                        dev->SetTexture(i, p.tex[i] < 0 ? nullptr : tx[p.tex[i]].Get());
                        for (int j = 1; j <= 13; j++)
                            dev->SetSamplerState(i, (D3DSAMPLERSTATETYPE)j, p.sampler[i][j]);
                        if (!a.ps)
                            for (auto j : {1, 2, 3, 4, 5, 6, 11, 24, 26, 27, 28, 32})
                                dev->SetTextureStageState(i, (D3DTEXTURESTAGESTATETYPE)j, p.stage[i][j]);
                    }
                    if (FAILED(hr = dev->DrawPrimitiveUP(p.top, p.n, a.verts.data(), sizeof(Vertex))))
                        break;
                }
                if (SUCCEEDED(hr))
                    hr = gamma.Apply(dev.Get());
                auto end = dev->EndScene();
                if (FAILED(hr) || FAILED(end))
                {
                    if (SUCCEEDED(hr))
                        hr = end;
                    break;
                }
                if (FAILED(hr = dev->Present(&crop, nullptr, wnd, nullptr)))
                    break;
                if (!showing)
                {
                    if (stop.load())
                        break;
                    ShowWindow(wnd, SW_SHOWNOACTIVATE);
                    UpdateWindow(wnd);
                    // A hidden window can be clipped. Present the completed frame again after showing it.
                    if (FAILED(hr = dev->Present(&crop, nullptr, wnd, nullptr)))
                        break;
                }
                showing = true;
                ++presented;
                if (!flush || FAILED(flush()))
                    Sleep(8);
            }
            ShowWindow(wnd, SW_HIDE);
            showing = false;
            Diagnostics::Trace("caption_device_end", std::format("frames={} hr={:08x}", presented, DWORD(hr)), true);
            if (dwm)
                FreeLibrary(dwm);
            return hr;
        };
        auto result = run();
        if (FAILED(result))
            Fail("worker", result);
        DestroyWindow(wnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 0;
    }
    void Update(IDirect3DDevice9* d)
    {
        if (stop || UseNative(d) || failed || showing)
            return;
        // EndScene runs after the native caption draws, so capture starts on the second caption frame.
        if (!dp)
        {
            game = d;
            auto methods = *reinterpret_cast<void***>(d);
            dp = safetyhook::create_inline(methods[81], Draw);
            if (!dp)
            {
                Fail("draw-hook", E_FAIL);
                return;
            }
        }
        if (GetTickCount64() - firstFrameMs > 4000)
        {
            Fail("timeout", E_ABORT);
            stop = true;
            return;
        }
        if (!sealed || startedWorker)
            return;
        crop = InkRect();
        if (IsRectEmpty(&crop))
        {
            Fail("caption-bounds", E_INVALIDARG);
            return;
        }
        auto inputs = std::make_unique<WorkerInputs>();
        auto result = d->GetDirect3D(&inputs->parent);
        if (FAILED(result))
        {
            Fail("parent-device", result);
            return;
        }
        inputs->draws.swap(passes);
        inputs->atlases.swap(textures);
        texIds.clear();
        auto* workerData = inputs.release();
        auto h = CreateThread(nullptr, 0, Worker, workerData, 0, nullptr);
        if (!h)
        {
            const auto error = GetLastError();
            delete workerData;
            Fail("thread", HRESULT_FROM_WIN32(error));
            return;
        }
        CloseHandle(h);
        startedWorker = true;
    }
    void Stop()
    {
        stop = true;
        collect = false;
        passes.clear();
        textures.clear();
        texIds.clear();
    }
}
