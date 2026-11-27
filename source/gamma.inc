    struct CaptionGamma {
        ComPtr<ID3DXEffect> effect;
        ComPtr<IDirect3DTexture9> image;
        ComPtr<IDirect3DSurface9> target, output;

        HRESULT Init(IDirect3DDevice9* d, int mode) {
            if (!mode) return S_OK;
            HMODULE module{};
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&widthPx), &module);
            auto res=FindResourceW(module,MAKEINTRESOURCEW(134),RT_RCDATA);
            if(!res)return E_FAIL;
            auto data=LockResource(LoadResource(module,res));
            if(!data)return E_FAIL;
            HRESULT hr=D3DXCreateEffect(d,data,SizeofResource(module,res),nullptr,nullptr,0,nullptr,&effect,nullptr);
            if(FAILED(hr))return hr;
            if(FAILED(hr=effect->SetTechnique(mode==1?"BlitXenonGamma":"BlitCellGamma")))return hr;
            D3DXVECTOR4 dims(float(widthPx),float(heightPx),1.f/widthPx,1.f/heightPx);
            if(FAILED(hr=effect->SetVector("globalScreenSize",&dims)))return hr;
            if(FAILED(hr=d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&output)))return hr;
            if(FAILED(hr=d->CreateTexture(widthPx,heightPx,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&image,nullptr)))return hr;
            if(FAILED(hr=image->GetSurfaceLevel(0,&target)))return hr;
            return effect->SetTexture("InputTex2D",image.Get());
        }
        HRESULT Prepare(IDirect3DDevice9* d) {
            if(!effect)return S_OK;
            d->SetTexture(0,nullptr);
            return d->SetRenderTarget(0,target.Get());
        }
        HRESULT Apply(IDirect3DDevice9* d) {
            if(!effect)return S_OK;
            HRESULT hr=d->SetRenderTarget(0,output.Get());
            if(FAILED(hr))return hr;
            d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
            float w=float(widthPx)-.5f,h=float(heightPx)-.5f;
            float quad[][6]={{-.5f,-.5f,0,1,0,0},{-.5f,h,0,1,0,1},{w,-.5f,0,1,1,0},{w,h,0,1,1,1}};
            UINT count{};
            if(FAILED(hr=effect->Begin(&count,0)))return hr;
            if(SUCCEEDED(hr=effect->BeginPass(0))){
                hr=d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(quad[0]));
                effect->EndPass();
            }
            effect->End();
            return hr;
        }
    };
