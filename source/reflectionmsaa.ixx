module;

#include <common.hxx>
#include <d3dx9tex.h>

export module reflectionmsaa;

import common;
import comvars;
import d3dx9_43;
import settings;
import shaders;

#ifndef SAFE_RELEASE
#define SAFE_RELEASE(p) { if (p) { (p)->Release(); (p)=NULL; } }
#endif

#define IDR_RefMipBlur_VS 130
#define IDR_RefMipBlur_PS 131
#define IDR_RefMipBlurBlend_PS 132

bool bDrawReflections = false;

bool* g_bRenderInteriorReflection = nullptr;

class ReflectionMSAA
{
private:
    struct VertexFormat
    {
        float Pos[3];
        float TexCoord[2];
    };

    static inline IDirect3DVertexBuffer9* mQuadVertexBuffer;
    static inline IDirect3DVertexDeclaration9* mQuadVertexDecl;

    // Game render targets
    static inline rage::grcRenderTargetPC* ReflectionMapColourRT = nullptr;

    // Shaders
    static inline IDirect3DVertexShader9* RefMipBlur_VS = nullptr;
    static inline IDirect3DPixelShader9* RefMipBlur_PS = nullptr;
    static inline IDirect3DPixelShader9* RefMipBlurBlend_PS = nullptr;

    static void __fastcall OnDeviceLost()
    {
        ReflectionMapColourRT = nullptr;
        exterior = nullptr;
        ReleaseExteriorTarget();

        if (mQuadVertexBuffer)
        {
            mQuadVertexBuffer->Release();
            mQuadVertexBuffer = nullptr;
        }

        if (mQuadVertexDecl)
        {
            mQuadVertexDecl->Release();
            mQuadVertexDecl = nullptr;
        }
    }

    static void CreateResources()
    {
        auto pDevice = rage::grcDevice::GetD3DDevice();
        if (!pDevice)
            return;

        ReflectionMapColourRT = rage::grcTextureFactoryPC::GetRTByName("REFLECTION_MAP_COLOUR");

        // Create vertex declaration
        if (!mQuadVertexDecl)
        {
            D3DVERTEXELEMENT9 VertexDeclElements[] =
            {
                {0, 0,  D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                {0, 12, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
                D3DDECL_END()
            };

            if (FAILED(pDevice->CreateVertexDeclaration(VertexDeclElements, &mQuadVertexDecl)))
            {
                mQuadVertexDecl = nullptr;
                return;
            }
        }

        // Create and fill the fullscreen-quad VB
        if (!mQuadVertexBuffer)
        {
            if (FAILED(pDevice->CreateVertexBuffer(6 * sizeof(VertexFormat), 0, 0, D3DPOOL_DEFAULT, &mQuadVertexBuffer, nullptr)) || !mQuadVertexBuffer)
            {
                mQuadVertexBuffer = nullptr;
                return;
            }

            VertexFormat* VertexData = nullptr;
            if (FAILED(mQuadVertexBuffer->Lock(0, 0, reinterpret_cast<void**>(&VertexData), 0)) || !VertexData)
            {
                mQuadVertexBuffer->Release();
                mQuadVertexBuffer = nullptr;
                return;
            }

            // Cover every MSAA sample on the top and left edges. Extend UVs equally
            // so the shader's half-texel offset still addresses the same pixels.
            const float edge = ShaderWarmUp::reflectionSamples.load() != D3DMULTISAMPLE_NONE ? -0.5f : 0.0f;
            const float top = 1.0f - edge;
            VertexData[0] = { edge, top, 0.0f, edge, edge };
            VertexData[1] = { edge, 0.0f, 0.0f, edge, 1.0f };
            VertexData[2] = { 1.0f, top, 0.0f, 1.0f, edge };
            VertexData[3] = VertexData[1];
            VertexData[4] = { 1.0f, 0.0f, 0.0f, 1.0f, 1.0f };
            VertexData[5] = VertexData[2];

            mQuadVertexBuffer->Unlock();
        }
    }

    static inline SafetyHookInline shCRenderPhaseInteriorReflection_AddToDrawList;
    static inline float* interiorOverride;
    static inline rage::grcRenderTargetPC* exteriorRT;
    static inline IDirect3DTexture9* exterior;

    static void ReleaseExteriorTarget()
    {
        if (exteriorRT)
        {
            exteriorRT->Destroy();
            exteriorRT = nullptr;
        }
    }

    // Locking another target inside the reflection pass would overwrite IV's saved viewport.
    static void PrepareExteriorCopy()
    {
        auto target = ReflectionMapColourRT;
        if (!target || !target->mWidth || !target->mHeight || target->mFormat == rage::GRCFMT_UNKNOWN)
            return;

        if (exteriorRT)
        {
            if (exteriorRT->mWidth == target->mWidth && exteriorRT->mHeight == target->mHeight &&
                exteriorRT->mFormat == target->mFormat && exteriorRT->mD3DTexture)
                return;
            ReleaseExteriorTarget();
        }

        rage::grcRenderTargetDesc desc{};
        desc.field_0 = 1;
        desc.field_12 = 1;
        desc.field_24 = false;
        desc.mFormat = target->mFormat;
        const auto bits = rage::getD3DTextureFormat(desc.mFormat) == D3DFMT_A16B16G16R16F ? 64 : 32;
        auto factory = rage::grcTextureFactory::GetInstance();
        exteriorRT = factory->CreateRenderTarget("ReflectionExteriorCopy", 3, target->mWidth, target->mHeight, bits, &desc);
        if (!exteriorRT)
            return;

        rage::grcDevice::grcResolveFlags flags{};
        factory->LockRenderTarget(0, exteriorRT, nullptr);
        factory->UnlockRenderTarget(0, &flags);
        if (!exteriorRT->mD3DTexture)
            ReleaseExteriorTarget();
    }

    // The exterior resolve stays readable until the interior target is unlocked.
    // Without MSAA the two phases write to the same texture, so save level zero.
    static void SaveExterior()
    {
        exterior = nullptr;
        auto device = rage::grcDevice::GetD3DDevice();
        auto target = ReflectionMapColourRT;
        if (!device || !target || !target->mD3DTexture)
            return;

        IDirect3DSurface9* surface = nullptr;
        if (FAILED(device->GetRenderTarget(0, &surface)))
            return;

        D3DSURFACE_DESC desc{};
        if (SUCCEEDED(surface->GetDesc(&desc)) && desc.Width == target->mWidth && desc.Height == target->mHeight)
        {
            if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
            {
                exterior = target->mD3DTexture;
            }
            else if (exteriorRT && exteriorRT->mD3DTexture && exteriorRT->mWidth == desc.Width && exteriorRT->mHeight == desc.Height)
            {
                IDirect3DSurface9* copy = nullptr;
                if (SUCCEEDED(exteriorRT->mD3DTexture->GetSurfaceLevel(0, &copy)))
                {
                    if (SUCCEEDED(device->StretchRect(surface, nullptr, copy, nullptr, D3DTEXF_NONE)))
                        exterior = exteriorRT->mD3DTexture;
                    copy->Release();
                }
            }
        }
        surface->Release();
    }

    class BlendExteriorDC : public CBaseDC
    {
    public:
        float weight;

        explicit BlendExteriorDC(float value) : weight(value) {}
        int32_t GetSize() override { return sizeof(BlendExteriorDC); }
        void DrawCommand() override
        {
            if (exterior)
                DrawReflection(exterior, weight);
            exterior = nullptr;
        }
    };

    static void __fastcall InteriorAddToDrawListHook(void* phase, void*)
    {
        // Capture the same weight as the native mip commands while building the list.
        const float strength = *interiorOverride > 0.0f ? *interiorOverride : *TimeCycle::m_InteriorBlendStrength;
        if (!bDrawReflections || !(strength < 1.0f))
            return shCRenderPhaseInteriorReflection_AddToDrawList.thiscall<void>(phase);

        Init();
        auto save = new T_CB_Generic_NoArgs(SaveExterior);
        if (save)
            save->Append();

        shCRenderPhaseInteriorReflection_AddToDrawList.thiscall<void>(phase);

        if (save)
        {
            auto blend = new BlendExteriorDC(std::clamp(1.0f - strength, 0.0f, 1.0f));
            if (blend)
                blend->Append();
        }
    }

    static void OnBeforeGBuffer()
    {
        DrawReflection(nullptr, 0.0f);
    }

    static void DrawReflection(IDirect3DTexture9* source, float weight)
    {
        auto pDevice = rage::grcDevice::GetD3DDevice();
        if (!pDevice)
            return;

        if (!ReflectionMapColourRT || !RefMipBlur_VS || !RefMipBlur_PS || !RefMipBlurBlend_PS || !mQuadVertexDecl || !mQuadVertexBuffer)
            return;

        static auto ReflectionResolution = FusionFixSettings.GetRef("PREF_REFLECTION_RESOLUTION");
        if (!source && !(ReflectionResolution && ReflectionResolution->get() && bDrawReflections)
            && !(g_bRenderInteriorReflection && *g_bRenderInteriorReflection))
            return;

        DWORD prevAddressV = 0;
        DWORD prevAddressU = 0;
        DWORD prevAddressW = 0;
        DWORD prevMinFilter = 0;
        DWORD prevMagFilter = 0;
        DWORD prevMipFilter = 0;

        DWORD prevCullMode = 0;
        DWORD prevZEnable = 0;
        DWORD prevZWriteEnable = 0;
        DWORD prevAlphaBlendEnable = 0;
        DWORD prevAlphaTestEnable = 0;
        DWORD prevSrcBlend = 0;
        DWORD prevDestBlend = 0;
        DWORD prevBlendOp = 0;

        // Previous surfaces, depth/stencil, textures, shaders
        IDirect3DSurface9* prevSurface = nullptr;
        IDirect3DSurface9* prevGBufferSurfaces[3] = {};
        IDirect3DSurface9* prevDepthStencilSurface = nullptr;

        IDirect3DVertexDeclaration9* prevVertexDecl = nullptr;
        IDirect3DVertexBuffer9* prevVertexBuffer = nullptr;
        UINT prevOffset = 0;
        UINT prevStride = 0;

        IDirect3DBaseTexture9* prevTex = nullptr;

        IDirect3DVertexShader9* prevVS = nullptr;
        IDirect3DPixelShader9* prevPS = nullptr;

        IDirect3DSurface9* ReflectionMapColourSurface = nullptr;

        // Store previous sampler states, renderstates, surfaces, textures, shaders
        pDevice->GetRenderState(D3DRS_CULLMODE, &prevCullMode);
        pDevice->GetRenderState(D3DRS_ZENABLE, &prevZEnable);
        pDevice->GetRenderState(D3DRS_ZWRITEENABLE, &prevZWriteEnable);
        pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE, &prevAlphaBlendEnable);
        pDevice->GetRenderState(D3DRS_ALPHATESTENABLE, &prevAlphaTestEnable);
        pDevice->GetRenderState(D3DRS_SRCBLEND, &prevSrcBlend);
        pDevice->GetRenderState(D3DRS_DESTBLEND, &prevDestBlend);
        pDevice->GetRenderState(D3DRS_BLENDOP, &prevBlendOp);

        pDevice->GetSamplerState(0, D3DSAMP_ADDRESSU, &prevAddressU);
        pDevice->GetSamplerState(0, D3DSAMP_ADDRESSV, &prevAddressV);
        pDevice->GetSamplerState(0, D3DSAMP_ADDRESSW, &prevAddressW);
        pDevice->GetSamplerState(0, D3DSAMP_MINFILTER, &prevMinFilter);
        pDevice->GetSamplerState(0, D3DSAMP_MAGFILTER, &prevMagFilter);
        pDevice->GetSamplerState(0, D3DSAMP_MIPFILTER, &prevMipFilter);

        pDevice->GetVertexDeclaration(&prevVertexDecl);
        pDevice->GetStreamSource(0, &prevVertexBuffer, &prevOffset, &prevStride);

        if (!source)
        {
            pDevice->GetRenderTarget(0, &prevSurface);
            for (DWORD i = 0; i < std::size(prevGBufferSurfaces); i++)
                pDevice->GetRenderTarget(i + 1, &prevGBufferSurfaces[i]);
            pDevice->GetDepthStencilSurface(&prevDepthStencilSurface);
        }

        pDevice->GetVertexShader(&prevVS);
        pDevice->GetPixelShader(&prevPS);

        D3DVIEWPORT9 viewport{};
        RECT scissor{};
        DWORD scissorEnabled = 0, colorWrite = 0;
        rage::Vector4 prevOffsetVS{}, prevParamsPS{};
        pDevice->GetViewport(&viewport);
        if (!source)
            pDevice->GetScissorRect(&scissor);
        pDevice->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissorEnabled);
        pDevice->GetRenderState(D3DRS_COLORWRITEENABLE, &colorWrite);
        pDevice->GetVertexShaderConstantF(238, &prevOffsetVS.x, 1);
        pDevice->GetPixelShaderConstantF(206, &prevParamsPS.x, 1);
        pDevice->GetTexture(0, &prevTex);
        pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        pDevice->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        {
            pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            pDevice->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
            pDevice->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);

            pDevice->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            pDevice->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            pDevice->SetSamplerState(0, D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP);
            pDevice->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
            pDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            pDevice->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);

            rage::Vector4 RefMipBlurParams{ 1.0f, 1.0f, 0.0f, 0.0f};
            rage::Vector4 PixelOffset{};

            pDevice->SetVertexDeclaration(mQuadVertexDecl);
            pDevice->SetStreamSource(0, mQuadVertexBuffer, 0, sizeof(VertexFormat));

            pDevice->SetVertexShader(RefMipBlur_VS);

            pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            if (source)
            {
                pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                pDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
                pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);

                PixelOffset.x = 0.5f / ReflectionMapColourRT->mWidth;
                PixelOffset.y = 0.5f / ReflectionMapColourRT->mHeight;
                RefMipBlurParams.w = weight;
                pDevice->SetVertexShaderConstantF(238, &PixelOffset.x, 1);
                pDevice->SetPixelShaderConstantF(206, &RefMipBlurParams.x, 1);
                pDevice->SetTexture(0, source);
                pDevice->SetPixelShader(RefMipBlurBlend_PS);
                // The scene viewport can round down by a pixel at some display resolutions.
                const D3DVIEWPORT9 full{ 0, 0, ReflectionMapColourRT->mWidth, ReflectionMapColourRT->mHeight, 0.0f, 1.0f };
                const bool resize = viewport.X || viewport.Y || viewport.Width != full.Width || viewport.Height != full.Height;
                if (resize)
                    pDevice->SetViewport(&full);
                pDevice->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2);
                if (resize)
                    pDevice->SetViewport(&viewport);
            }
            else
            {
                pDevice->SetDepthStencilSurface(nullptr);
                // The G-buffer is bound already, and nothing is drawn while render targets of different sizes are bound
                for (DWORD i = 0; i < std::size(prevGBufferSurfaces); i++)
                    pDevice->SetRenderTarget(i + 1, nullptr);
                pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                pDevice->SetPixelShader(RefMipBlur_PS);
                pDevice->SetTexture(0, ReflectionMapColourRT->mD3DTexture);
                for (uint32_t level = 1; level < ReflectionMapColourRT->mLevels; level++)
                {
                    if (FAILED(ReflectionMapColourRT->mD3DTexture->GetSurfaceLevel(level, &ReflectionMapColourSurface)))
                        continue;
                    auto hr = pDevice->SetRenderTarget(0, ReflectionMapColourSurface);
                    SAFE_RELEASE(ReflectionMapColourSurface);
                    if (FAILED(hr))
                        continue;

                    PixelOffset.x = 0.5f / (ReflectionMapColourRT->mWidth >> level);
                    PixelOffset.y = 0.5f / (ReflectionMapColourRT->mHeight >> level);
                    RefMipBlurParams.z = float(level - 1);
                    RefMipBlurParams.w = 1.0f / float(level + 1);
                    pDevice->SetVertexShaderConstantF(238, &PixelOffset.x, 1);
                    pDevice->SetPixelShaderConstantF(206, &RefMipBlurParams.x, 1);
                    pDevice->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2);
                }
            }
        }

        pDevice->SetRenderState(D3DRS_CULLMODE, prevCullMode);
        pDevice->SetRenderState(D3DRS_ZENABLE, prevZEnable);
        pDevice->SetRenderState(D3DRS_ZWRITEENABLE, prevZWriteEnable);
        pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, prevAlphaBlendEnable);
        pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, prevAlphaTestEnable);
        pDevice->SetRenderState(D3DRS_SRCBLEND, prevSrcBlend);
        pDevice->SetRenderState(D3DRS_DESTBLEND, prevDestBlend);
        pDevice->SetRenderState(D3DRS_BLENDOP, prevBlendOp);

        pDevice->SetSamplerState(0, D3DSAMP_ADDRESSU, prevAddressU);
        pDevice->SetSamplerState(0, D3DSAMP_ADDRESSV, prevAddressV);
        pDevice->SetSamplerState(0, D3DSAMP_ADDRESSW, prevAddressW);
        pDevice->SetSamplerState(0, D3DSAMP_MINFILTER, prevMinFilter);
        pDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, prevMagFilter);
        pDevice->SetSamplerState(0, D3DSAMP_MIPFILTER, prevMipFilter);

        if (!source)
        {
            pDevice->SetRenderTarget(0, prevSurface);
            for (DWORD i = 0; i < std::size(prevGBufferSurfaces); i++)
                pDevice->SetRenderTarget(i + 1, prevGBufferSurfaces[i]);
            pDevice->SetDepthStencilSurface(prevDepthStencilSurface);
            pDevice->SetViewport(&viewport);
            pDevice->SetScissorRect(&scissor);
        }
        pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE, scissorEnabled);
        pDevice->SetRenderState(D3DRS_COLORWRITEENABLE, colorWrite);
        pDevice->SetVertexShaderConstantF(238, &prevOffsetVS.x, 1);
        pDevice->SetPixelShaderConstantF(206, &prevParamsPS.x, 1);

        pDevice->SetVertexDeclaration(prevVertexDecl);
        pDevice->SetStreamSource(0, prevVertexBuffer, prevOffset, prevStride);

        pDevice->SetTexture(0, prevTex);

        pDevice->SetVertexShader(prevVS);
        pDevice->SetPixelShader(prevPS);

        // Release
        SAFE_RELEASE(prevSurface);
        for (auto& surface : prevGBufferSurfaces)
            SAFE_RELEASE(surface);
        SAFE_RELEASE(prevDepthStencilSurface);
        SAFE_RELEASE(prevVertexDecl);
        SAFE_RELEASE(prevVertexBuffer);
        SAFE_RELEASE(prevTex);
        SAFE_RELEASE(prevVS);
        SAFE_RELEASE(prevPS);
    }

    static void LoadBlurShaders(IDirect3DDevice9* pDevice)
    {
        HMODULE hm = NULL;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&LoadBlurShaders, &hm);

        ID3DXBuffer* bf1 = nullptr;
        ID3DXBuffer* bf2 = nullptr;

        // Shader ASM
        if (!RefMipBlur_VS)
        {
            if (D3DXAssembleShaderFromResourceW(hm, MAKEINTRESOURCEW(IDR_RefMipBlur_VS), NULL, NULL, 0, &bf1, &bf2) == S_OK)
            {
                if (pDevice->CreateVertexShader((DWORD*)bf1->GetBufferPointer(), &RefMipBlur_VS) != S_OK || !RefMipBlur_VS)
                    SAFE_RELEASE(RefMipBlur_VS);
                SAFE_RELEASE(bf1);
                SAFE_RELEASE(bf2);
            }
        }

        if (!RefMipBlur_PS)
        {
            if (D3DXAssembleShaderFromResourceW(hm, MAKEINTRESOURCEW(IDR_RefMipBlur_PS), NULL, NULL, 0, &bf1, &bf2) == S_OK)
            {
                if (pDevice->CreatePixelShader((DWORD*)bf1->GetBufferPointer(), &RefMipBlur_PS) != S_OK || !RefMipBlur_PS)
                    SAFE_RELEASE(RefMipBlur_PS);
                SAFE_RELEASE(bf1);
                SAFE_RELEASE(bf2);
            }
        }

        if (!RefMipBlurBlend_PS)
        {
            if (D3DXAssembleShaderFromResourceW(hm, MAKEINTRESOURCEW(IDR_RefMipBlurBlend_PS), NULL, NULL, 0, &bf1, &bf2) == S_OK)
            {
                if (pDevice->CreatePixelShader((DWORD*)bf1->GetBufferPointer(), &RefMipBlurBlend_PS) != S_OK || !RefMipBlurBlend_PS)
                    SAFE_RELEASE(RefMipBlurBlend_PS);
                SAFE_RELEASE(bf1);
                SAFE_RELEASE(bf2);
            }
        }
    }

    static void __fastcall OnDeviceReset()
    {
        CreateResources();
        if (shCRenderPhaseInteriorReflection_AddToDrawList && ShaderWarmUp::reflectionSamples.load() == D3DMULTISAMPLE_NONE)
            PrepareExteriorCopy();
    }

    static void Init()
    {
        static bool bInitialized = false;
        if (bInitialized)
            return;

        auto pDevice = rage::grcDevice::GetD3DDevice();
        if (!pDevice)
            return;

        auto OnLostCB = rage::grcDevice::Functor0(NULL, OnDeviceLost, NULL, 0);
        auto OnResetCB = rage::grcDevice::Functor0(NULL, OnDeviceReset, NULL, 0);
        rage::grcDevice::RegisterDeviceCallbacks(OnLostCB, OnResetCB);

        LoadBlurShaders(pDevice);
        CreateResources();

        bInitialized = true;
    }

    // The blur passes and multisampled reflection targets are prepared with the shared effects at startup
    static void ConfigurePreload()
    {
        SettingsReader reader;
        int nQuality = std::clamp(reader.ReadInteger("EXPERIMENTAL", "ReflectionMSAAQuality", 0), 0, 8);
        if (nQuality > 0 && nQuality != 6 && nQuality % 2 == 0 && GetD3DX9_43DLL())
        {
            ShaderWarmUp::reflectionSamples = static_cast<D3DMULTISAMPLE_TYPE>(nQuality);
            ShaderWarmUp::prepareReflectionDraw = [](IDirect3DDevice9* device)
            {
                LoadBlurShaders(device);
                ShaderWarmUp::QueueScreenPass("FusionFix.ReflectionMipBlur", RefMipBlur_VS, RefMipBlur_PS);
                ShaderWarmUp::QueueScreenPass("FusionFix.ReflectionMipBlurBlend", RefMipBlur_VS, RefMipBlurBlend_PS);
            };
        }
    }
public:
    ReflectionMSAA()
    {
        FusionFix::onInitEvent() += ConfigurePreload;
        FusionFix::onInitEventAsync() += []()
        {
            SettingsReader reader;

            // [EXPERIMENTAL]
            static int nReflectionMSAAQuality = std::clamp(reader.ReadInteger("EXPERIMENTAL", "ReflectionMSAAQuality", 0), 0, 8);

            const bool msaa = nReflectionMSAAQuality > 0 && nReflectionMSAAQuality != 6 && nReflectionMSAAQuality % 2 == 0;
            if (!GetD3DX9_43DLL())
                return;

            // CRenderPhaseInteriorReflection::BuildDrawList calls AddToDrawList with the target locked.
            auto interior = hook::pattern("51 56 8B F1 83 BE 38 09 00 00 FF 0F 84 ? ? ? ? 57 83 EC 10 8D BE B0 00 00 00");
            auto strength = hook::pattern("F3 0F 10 05 ? ? ? ? F3 0F 11 44 24 14 F3 0F 10 05 ? ? ? ? 0F 57 C9 0F 2F C1 76 06");
            if (interior.empty() && strength.empty()) // Patch 7, Patch 8 and standalone EFLC
            {
                interior = hook::pattern("51 57 8B F9 83 BF 38 09 00 00 FF 0F 84 ? ? ? ? D9 05 ? ? ? ? 53 56 83 EC 10");
                strength = hook::pattern("F3 0F 10 05 ? ? ? ? F3 0F 11 44 24 10 F3 0F 10 05 ? ? ? ? 0F 2F 05 ? ? ? ? 76 06");
            }
            auto mip = hook::pattern("0F 8E ? ? ? ? C7 44 24 18 02 00 00 00 6A 00 6A 18");
            if (interior.size() == 1 && strength.size() == 1 && mip.size() == 1)
            {
                interiorOverride = *strength.get_first<float*>(18);
                shCRenderPhaseInteriorReflection_AddToDrawList = safetyhook::create_inline(interior.get_first(), InteriorAddToDrawListHook);
                // PC moved the blend to the lower mips. Use the ordinary blur there once level zero is combined.
                if (shCRenderPhaseInteriorReflection_AddToDrawList && !msaa)
                    injector::WriteMemory<uint32_t>(mip.get_first(10), 0, true);
            }

            if (!msaa && shCRenderPhaseInteriorReflection_AddToDrawList)
            {
                FusionFix::onEndScene() += PrepareExteriorCopy;
                FusionFix::onBeforeRenderTargetReset() += ReleaseExteriorTarget;
                FusionFix::onBeforeReset() += ReleaseExteriorTarget;
            }

            if (msaa || shCRenderPhaseInteriorReflection_AddToDrawList)
            {
                auto pattern = find_pattern("80 3D ? ? ? ? ? 57 8B F9 75 ? 80 3D", "80 3D ? ? ? ? ? 55 8B E9 75 ? 80 3D");
                static auto CRenderPhaseReflection_BuildDrawList_Hook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                {
                    bDrawReflections = false;
                });

                pattern = find_pattern("C3 53 55 56 6A", "C3 56 57 6A ? 6A ? 89 2D");
                static auto CRenderPhaseReflection_BuildDrawList_Hook2 = safetyhook::create_mid(pattern.get_first(1), [](SafetyHookContext& regs)
                {
                    bDrawReflections = true;
                });
            }

            if (msaa)
            {
                // Mirrors
                auto pattern = hook::pattern("C7 44 24 ? ? ? ? ? BF ? ? ? ? C7 44 24 ? ? ? ? ? E8 ? ? ? ? 8B 4C 24");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory(pattern.count(2).get(0).get<void*>(4), nReflectionMSAAQuality, true);
                    injector::WriteMemory(pattern.count(2).get(1).get<void*>(4), nReflectionMSAAQuality, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("C7 44 24 ? ? ? ? ? BF ? ? ? ? C7 44 24 ? ? ? ? ? E8 ? ? ? ? 83 C4 ? 84 C0 74");
                    injector::WriteMemory(pattern.get_first(4), nReflectionMSAAQuality, true);

                    pattern = hook::pattern("89 5C 24 ? BF ? ? ? ? C7 44 24");
                    injector::MakeNOP(pattern.get_first(0), 4, true);
                    static auto CMirrors_Init_Hook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(int*)(regs.esp + 0x54 - 0x2C) = nReflectionMSAAQuality;
                    });
                }

                // Water
                pattern = hook::pattern("C7 44 24 ? ? ? ? ? C7 44 24 ? ? ? ? ? 8B 01 6A ? 68 ? ? ? ? FF 50 ? 8B 0D ? ? ? ? 89 44 24");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory(pattern.get_first(4), nReflectionMSAAQuality, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("89 5C 24 ? C7 44 24 ? ? ? ? ? 8B 11 8B 52 ? 6A ? 68 ? ? ? ? FF D2 8B 0D ? ? ? ? 8D 54 24");
                    injector::MakeNOP(pattern.get_first(0), 4, true);
                    static auto CViewport3DScene_CreateRenderPhases_Hook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(int*)(regs.esp + 0xB8 - 0x80) = nReflectionMSAAQuality;
                    });
                }

                // Paraboloid
                pattern = hook::pattern("C7 44 24 ? ? ? ? ? 78 ? D3 E6 EB ? BE");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    injector::WriteMemory(pattern.get_first(4), nReflectionMSAAQuality, true);
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("89 5C 24 ? 7C ? BE");
                    injector::MakeNOP(pattern.get_first(0), 4, true);
                    static auto CViewport3DScene_CreateRenderPhases_Hook2 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        *(int*)(regs.esp + 0xA8 - 0x80) = nReflectionMSAAQuality;
                    });
                }

                pattern = find_pattern("C6 05 ? ? ? ? ? 8B 97", "C6 05 ? ? ? ? ? 8B 8E ? ? ? ? 85 C9");
                g_bRenderInteriorReflection = *pattern.get_first<bool*>(2);

                // Skip game's reflection mip and blur pass (Exterior & interior)
                pattern = find_pattern("0F 8E ? ? ? ? 8D 49 ? 6A ? 6A", "0F 8E ? ? ? ? EB ? 8D 49 ? 6A ? 6A");
                injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true);

                pattern = hook::pattern("0F 8E ? ? ? ? C7 44 24 ? ? ? ? ? 6A");
                injector::WriteMemory<uint16_t>(pattern.get_first(0), 0xE990, true);

                // Our custom reflection mip and blur pass to work around MSAA/mip problem
                CRenderPhaseDeferredLighting_SceneToGBuffer::OnBuildRenderList() += []()
                {
                    Init();

                    auto mBeforeGBufferCB = new T_CB_Generic_NoArgs(OnBeforeGBuffer);
                    if (mBeforeGBufferCB)
                        mBeforeGBufferCB->Append();
                };
            }
        };
    }
} ReflectionMSAA;