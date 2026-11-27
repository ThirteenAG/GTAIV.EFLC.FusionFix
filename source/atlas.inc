    HRESULT CopyAtlas(IDirect3DTexture9* t,Texture& tx){
        SavedState restore(game);if(!restore.Block)return E_FAIL;
        const UINT w=tx.w,h=tx.h;ComPtr<IDirect3DSurface9> target,sys;
        HRESULT hr=game->CreateRenderTarget(w,h,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr);if(FAILED(hr))return hr;
        if(FAILED(hr=game->CreateOffscreenPlainSurface(w,h,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&sys,nullptr)))return hr;
        game->SetDepthStencilSurface(nullptr);for(DWORD i=1;i<4;i++)game->SetRenderTarget(i,nullptr);
        if(FAILED(hr=game->SetRenderTarget(0,target.Get())))return hr;
        D3DVIEWPORT9 vp{0,0,w,h,0,1};game->SetViewport(&vp);
        game->SetVertexShader(nullptr);game->SetPixelShader(nullptr);game->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
        game->SetStreamSourceFreq(0,1);game->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
        for(auto id:{D3DRS_ALPHATESTENABLE,D3DRS_ALPHABLENDENABLE,D3DRS_SEPARATEALPHABLENDENABLE,D3DRS_ZENABLE,D3DRS_STENCILENABLE,D3DRS_SCISSORTESTENABLE,D3DRS_SRGBWRITEENABLE,D3DRS_CLIPPLANEENABLE,D3DRS_FOGENABLE,D3DRS_LIGHTING})game->SetRenderState(id,0);
        game->SetRenderState(D3DRS_COLORWRITEENABLE,15);game->SetTexture(0,t);
        for(auto id:{D3DTSS_COLOROP,D3DTSS_ALPHAOP})game->SetTextureStageState(0,id,D3DTOP_SELECTARG1);
        for(auto id:{D3DTSS_COLORARG1,D3DTSS_ALPHAARG1})game->SetTextureStageState(0,id,D3DTA_TEXTURE);
        game->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);game->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);game->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);game->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
        game->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_POINT);game->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_POINT);game->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);game->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,0);game->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,0);
        float quad[][6]={{-.5f,-.5f,0,1,0,0},{float(w)-.5f,-.5f,0,1,1,0},{-.5f,float(h)-.5f,0,1,0,1},{float(w)-.5f,float(h)-.5f,0,1,1,1}};
        if(FAILED(hr=game->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(quad[0]))))return hr;
        if(FAILED(hr=game->GetRenderTargetData(target.Get(),sys.Get())))return hr;
        D3DLOCKED_RECT lr{};if(FAILED(hr=sys->LockRect(&lr,nullptr,D3DLOCK_READONLY)))return hr;
        tx.fmt=D3DFMT_A8R8G8B8;tx.levels.clear();auto& bytes=tx.levels.emplace_back(size_t(w)*h*4);
        for(UINT y=0;y<h;y++)memcpy(bytes.data()+size_t(y)*w*4,(BYTE*)lr.pBits+y*lr.Pitch,w*4);
        sys->UnlockRect();return S_OK;
    }
