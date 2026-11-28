    float colorPhase[2]{}, nativeX{}; int refs{},secondarySamples{}, frontSamples{}; bool nativeDrawn{};
    RECT InkRect(){
        return {std::max(0L,LONG(minX)-6),std::max(0L,LONG(minY)-6),std::min(LONG(widthPx),LONG(std::ceil(maxX))+6),std::min(LONG(heightPx),LONG(std::ceil(maxY))+6)};
    }
    HRESULT RecordColor(IDirect3DDevice9*d, const char* name,int sample,bool front=false){
        auto rect=InkRect(); if(rect.right<=rect.left||rect.bottom<=rect.top)return E_INVALIDARG;
        ComPtr<IDirect3DSurface9> bb,sys;
        HRESULT hr=d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&bb);if(FAILED(hr))return hr;
        D3DSURFACE_DESC desc{};bb->GetDesc(&desc);
        if(front){D3DDISPLAYMODE mode{};if(FAILED(hr=d->GetDisplayMode(0,&mode)))return hr;desc.Width=mode.Width;desc.Height=mode.Height;desc.Format=D3DFMT_A8R8G8B8;}
        if(desc.Format!=D3DFMT_A8R8G8B8 && desc.Format!=D3DFMT_X8R8G8B8)return E_NOTIMPL;
        if(FAILED(hr=d->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&sys,nullptr)))return hr;
        if(FAILED(hr=front?d->GetFrontBufferData(0,sys.Get()):d->GetRenderTargetData(bb.Get(),sys.Get())))return hr;
        D3DLOCKED_RECT lr{};if(FAILED(hr=sys->LockRect(&lr,&rect,D3DLOCK_READONLY)))return hr;
        wchar_t dir[1024]{};GetEnvironmentVariableW(L"IV_DRIVE_OUTPUT",dir,1024);
        std::ofstream file(std::filesystem::path(dir)/std::format("color-{}-{}.bgrx",name,sample),std::ios::binary);
        for(LONG y=0;y<rect.bottom-rect.top;y++)file.write((char*)lr.pBits+size_t(y)*lr.Pitch,4*(rect.right-rect.left));
        sys->UnlockRect();return file?S_OK:E_FAIL;
    }
    void NativeColor(){
        if(!checkColors || startup!=Startup::Preparing || !nativeDrawn || refs>=2 || passes.size()!=5)return;
        bool dark=nativeX+width<minX || nativeX>maxX;
        if(nativeX<=0 || nativeX>=widthPx || (refs==0?!dark:(nativeX<minX+80||nativeX>minX+200)))return;
        DeviceChange::FrameWork work;
        if(!work || stop)return;
        colorPhase[refs]=nativeX;
        auto hr=RecordColor(game,"native",refs);auto front=RecordColor(game,"native-front",refs,true);
        Diagnostics::Trace("caption_native_color",std::format("sample={} x={} hr={:08x} front={:08x}",refs,nativeX,DWORD(hr),DWORD(front)),true);
        ++refs;
    }
    void FrontColor(){
        if(checkColors && startup==Startup::Preparing && showing && frontSamples<3){
            DeviceChange::FrameWork work;
            if(!work || stop)return;
            auto hr=RecordColor(game,"overlay-front",frontSamples,true);
            Diagnostics::Trace("caption_front_color",std::format("sample={} hr={:08x}",frontSamples++,DWORD(hr)),true);
        }
    }
