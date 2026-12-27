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

    static void __fastcall OnDeviceReset()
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

            VertexData[0] = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f };
            VertexData[1] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
            VertexData[2] = { 1.0f, 1.0f, 0.0f, 1.0f, 0.0f };
            VertexData[3] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
            VertexData[4] = { 1.0f, 0.0f, 0.0f, 1.0f, 1.0f };
            VertexData[5] = { 1.0f, 1.0f, 0.0f, 1.0f, 0.0f };

            mQuadVertexBuffer->Unlock();
        }
    }

    static void OnBeforeGBuffer()
    {
        auto pDevice = rage::grcDevice::GetD3DDevice();
        if (!pDevice)
            return;

        if (!ReflectionMapColourRT || !ReflectionMapColourRT->mD3DTexture || !RefMipBlur_VS || !RefMipBlur_PS || !RefMipBlurBlend_PS || !mQuadVertexDecl || !mQuadVertexBuffer)
            return;

        static auto ReflectionResolution = FusionFixSettings.GetRef("PREF_REFLECTION_RESOLUTION");
        const bool interior = g_bRenderInteriorReflection && *g_bRenderInteriorReflection;
        if (!interior && !(ReflectionResolution && ReflectionResolution->get() && bDrawReflections))
            return;

        D3DVIEWPORT9 prevViewport{};
        float prevOffsetConstant[4]{}, prevBlurConstant[4]{};
        IDirect3DBaseTexture9* prevTex = nullptr;
        if (FAILED(pDevice->GetViewport(&prevViewport)) ||
            FAILED(pDevice->GetVertexShaderConstantF(238, prevOffsetConstant, 1)) ||
            FAILED(pDevice->GetPixelShaderConstantF(206, prevBlurConstant, 1)) ||
            FAILED(pDevice->GetTexture(0, &prevTex)))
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
        IDirect3DSurface9* prevDepthStencilSurface = nullptr;

        IDirect3DVertexDeclaration9* prevVertexDecl = nullptr;
        IDirect3DVertexBuffer9* prevVertexBuffer = nullptr;
        UINT prevOffset = 0;
        UINT prevStride = 0;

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

        pDevice->GetRenderTarget(0, &prevSurface);
        pDevice->GetDepthStencilSurface(&prevDepthStencilSurface);

        pDevice->GetVertexShader(&prevVS);
        pDevice->GetPixelShader(&prevPS);

        // Render the reflection mip chain.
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

            for (uint32_t levels = 1; levels < ReflectionMapColourRT->mLevels; levels++)
            {
                ReflectionMapColourRT->mD3DTexture->GetSurfaceLevel(levels, &ReflectionMapColourSurface);

                if (ReflectionMapColourSurface)
                {
                    pDevice->SetRenderTarget(0, ReflectionMapColourSurface);
                    pDevice->SetDepthStencilSurface(nullptr);

                    if (interior)
                    {
                        pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
                        pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
                        pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                        pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                        pDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);

                        PixelOffset.x = (0.5f / (float)(ReflectionMapColourRT->mWidth >> levels));
                        PixelOffset.y = (0.5f / (float)(ReflectionMapColourRT->mHeight >> levels));
                        RefMipBlurParams.z = 0.0f;

                        float blend = 1.0f;
                        if ((1.0f - *TimeCycle::m_InteriorBlendStrength) >= 0.0f)
                        {
                            if ((1.0f - *TimeCycle::m_InteriorBlendStrength) <= 1.0f)
                                blend = 1.0f - *TimeCycle::m_InteriorBlendStrength;
                            else
                                blend = 1.0f;
                        }
                        else
                        {
                            blend = 0.0f;
                        }
                        RefMipBlurParams.w = blend;

                        pDevice->SetVertexShaderConstantF(238, &PixelOffset.x, 1);
                        pDevice->SetPixelShaderConstantF(206, &RefMipBlurParams.x, 1);

                        pDevice->SetTexture(0, ReflectionMapColourRT->mD3DTexture);

                        pDevice->SetPixelShader(RefMipBlurBlend_PS);

                        pDevice->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2);
                    }

                    pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                    pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);

                    PixelOffset.x = (0.5f / (float)(ReflectionMapColourRT->mWidth >> levels));
                    PixelOffset.y = (0.5f / (float)(ReflectionMapColourRT->mHeight >> levels));
                    RefMipBlurParams.z = ((float)levels - 1.0f);
                    RefMipBlurParams.w = (1.0f / ((float)levels + 1.0f));
                    pDevice->SetVertexShaderConstantF(238, &PixelOffset.x, 1);
                    pDevice->SetPixelShaderConstantF(206, &RefMipBlurParams.x, 1);

                    pDevice->SetTexture(0, ReflectionMapColourRT->mD3DTexture);

                    pDevice->SetPixelShader(RefMipBlur_PS);

                    pDevice->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2);

                    SAFE_RELEASE(ReflectionMapColourSurface);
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

        pDevice->SetRenderTarget(0, prevSurface);
        pDevice->SetDepthStencilSurface(prevDepthStencilSurface);
        pDevice->SetViewport(&prevViewport);
        pDevice->SetVertexShaderConstantF(238, prevOffsetConstant, 1);
        pDevice->SetPixelShaderConstantF(206, prevBlurConstant, 1);

        pDevice->SetVertexDeclaration(prevVertexDecl);
        pDevice->SetStreamSource(0, prevVertexBuffer, prevOffset, prevStride);

        pDevice->SetTexture(0, prevTex);

        pDevice->SetVertexShader(prevVS);
        pDevice->SetPixelShader(prevPS);

        // Release
        SAFE_RELEASE(prevSurface);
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
        OnDeviceReset();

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

            if (nReflectionMSAAQuality > 0 && nReflectionMSAAQuality != 6 && nReflectionMSAAQuality % 2 == 0)
            {
                if (GetD3DX9_43DLL())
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

                    pattern = find_pattern("80 3D ? ? ? ? ? 57 8B F9 75 ? 80 3D", "80 3D ? ? ? ? ? 55 8B E9 75 ? 80 3D");
                    static auto CRenderPhaseReflection_BuildDrawList_Hook1 = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
                    {
                        bDrawReflections = false;
                    });

                    pattern = find_pattern("C3 53 55 56 6A", "C3 56 57 6A ? 6A ? 89 2D");
                    static auto CRenderPhaseReflection_BuildDrawList_Hook2 = safetyhook::create_mid(pattern.get_first(1), [](SafetyHookContext& regs)
                    {
                        bDrawReflections = true;
                    });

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
            }
        };
    }
} ReflectionMSAA;