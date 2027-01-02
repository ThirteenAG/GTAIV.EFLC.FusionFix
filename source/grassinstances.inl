// Batch rigid gta_default grass in the G-buffer pass after native culling.
// Legacy collects indexed draws. CE can also skip repeated entity and shader setup.
namespace GrassInstances
{
    using Microsoft::WRL::ComPtr;
    using Device = IDirect3DDevice9;
    using Execute = void(__thiscall*)(uint8_t*);
    Execute executeEntity = nullptr;
    constexpr unsigned Limit = 32;
    constexpr unsigned Window = 16;
    constexpr unsigned AuditInterval = 256;

    bool fault = false;
    unsigned collections = 0;
    thread_local bool recordingState;
    void __fastcall ExecuteNative(uint8_t* command, void*);

    bool IsRigidPlant(uint16_t model)
    {
        if (model >= plantKinds.size() || plantKinds[model] == PlantKind::None || !EntityLights::pModelInfos)
            return false;

        auto info = EntityLights::pModelInfos[model];
        return info && !*reinterpret_cast<uintptr_t*>(info + 8);
    }

    bool IsGrass(uint16_t model)
    {
        return IsRigidPlant(model) && plantKinds[model] == PlantKind::Grass;
    }

    bool UsesCameraMotion(void* entity)
    {
        // A scripted copy of the same model can move and needs its own history.
        return entity && IsGrass(PlantFade::Read<uint16_t>(entity, 0x2E)) &&
            IsStaticProcBuilding(entity) && ProcObjectSlot(reinterpret_cast<uintptr_t>(entity)).extendRange;
    }

    DWORD renderThread = 0;

    // The game builds the list ahead of playback. Send the same parameters to
    // every clump, including ones which were culled on the preceding frame.
    struct VehicleContact
    {
        float x, y, ground, radius;
        float dx, dy, dz, inverseLengthSq;
    };

    struct MotionFrame
    {
        float player[4]{};
        float wind[4]{};
        VehicleContact vehicles[4]{};
    };
    static_assert(sizeof(MotionFrame) == 10 * 4 * sizeof(float));
    constexpr UINT MotionStart = 180;
    constexpr UINT MotionCount = 23; // Two frames, Flutter, Shape and the PC+ normal target.
    MotionFrame motion[2]{};
    bool moving = false, previousMotion = false;
    const float* g_wind = nullptr;

    struct GrassMotionDC : CBaseDC
    {
        MotionFrame frame;

        void DrawCommand() override
        {
            motion[0] = frame;
            if (!previousMotion)
                motion[1] = frame;
            moving = true;
        }

        int32_t GetSize() override { return sizeof(GrassMotionDC); }
    };

    void PrepareVehicles(MotionFrame& frame, const rage::Vector4& origin)
    {
        auto pool = CVehicle::GetVehiclePool();
        if (!pool || !CTimer::ms_bScriptPause || *CTimer::ms_bScriptPause)
            return;

        static const auto dimensions = NativeInvoke::GetNativeHandler(std::to_underlying(Natives::NativeHashes::GET_MODEL_DIMENSIONS));
        if (!dimensions)
            return;

        // Keep the four closest grounded vehicles within 25 metres.
        float distances[4] = { 625, 625, 625, 625 };
        for (int i = 0; i < pool->GetSize(); ++i)
        {
            auto vehicle = pool->GetSlot(i);
            if (!vehicle)
                continue;
            auto m = PlantFade::Read<const rage::Matrix44*>(vehicle, 0x20);
            if (!m || !(m->at.z > 0.5f))
                continue;
            const auto delta = m->pos - origin;
            const float distance = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
            if (!(distance < distances[3]))
                continue;

            const auto handle = pool->GetIndex(vehicle);
            uint32_t model = 0;
            Natives::GetCarModel(handle, &model);
            if (!model || (!Natives::IsThisModelACar(model) && !Natives::IsThisModelABike(model)) ||
                Natives::IsCarInAirProper(handle))
                continue;

            Vector3 low{}, high{};
            // GET_MODEL_DIMENSIONS writes temporary vectors. The void native
            // wrapper skips the copy back to the two output arguments.
            NativeContext context;
            context.Push(model);
            context.Push(&low);
            context.Push(&high);
            dimensions(&context);
            context.scrNativeCallContext::GetResult<uint32_t>(0);
            const float radius = (high.fX - low.fX) * 0.5f;
            const float length = high.fY - low.fY;
            if (!(radius > 0 && length > 0) || !std::isfinite(radius + length + low.fZ))
                continue;

            // The model floor follows pitch on slopes. The capsule ends sit
            // just inside the bumpers, independent of doors and steering.
            const float x = (low.fX + high.fX) * 0.5f;
            const float inset = std::min(1.05f * radius, length * 0.5f);
            const auto start = m->pos + m->right * x + m->up * (low.fY + inset) + m->at * low.fZ;
            const auto axis = m->up * (length - 2 * inset);
            const float lengthSq = axis.x * axis.x + axis.y * axis.y;
            int slot = 3;
            while (slot > 0 && distance < distances[slot - 1])
            {
                distances[slot] = distances[slot - 1];
                frame.vehicles[slot] = frame.vehicles[slot - 1];
                --slot;
            }
            distances[slot] = distance;
            frame.vehicles[slot] = { start.x, start.y, start.z, radius,
                axis.x, axis.y, axis.z, lengthSq > 0 ? 1.0f / lengthSq : 0.0f };
        }

        // Bound all four footprints around the player so distant clumps skip contact.
        for (const auto& cap : frame.vehicles)
        {
            if (!cap.radius)
                break;
            const float x = cap.x - origin.x, y = cap.y - origin.y;
            const float reach = std::max(std::hypot(x, y), std::hypot(x + cap.dx, y + cap.dy)) + cap.radius;
            frame.wind[3] = std::max(frame.wind[3], reach * reach);
        }
    }

    // Resolve the current drawable once per model during list construction.
    // Only a single LOD, model and geometry can inherit sway for the whole draw.
    bool HasTreeSway(uint16_t model)
    {
        if (!IsRigidPlant(model))
            return false;
        auto info = EntityLights::pModelInfos[model];
        auto ref = *reinterpret_cast<const uintptr_t* const*>(info + 12);
        auto drawable = ref ? *ref : 0;
        if (!drawable || *reinterpret_cast<const uintptr_t*>(drawable + 0x44) ||
            *reinterpret_cast<const uintptr_t*>(drawable + 0x48) || *reinterpret_cast<const uintptr_t*>(drawable + 0x4C))
            return false;
        auto lod = *reinterpret_cast<const void* const*>(drawable + 0x40);
        if (!lod || PlantFade::Read<uint16_t>(lod, 4) != 1)
            return false;
        auto models = PlantFade::Read<const void* const*>(lod, 0);
        if (!models || !*models || PlantFade::Read<uint16_t>(*models, 0x1A) != 1)
            return false;
        auto meshes = PlantFade::Read<const void* const*>(*models, 4);
        return meshes && *meshes && GrassLighting::HasTreeSway(PlantFade::Read<uintptr_t>(*meshes, 0xC));
    }

    void PrepareMotion()
    {
        // Restored tree sway is independent of the optional grass animation.
        for (auto model : swayCandidates)
        {
            auto& kind = plantKinds[model];
            const auto current = kind.load(std::memory_order_relaxed);
            if (current != PlantKind::Vegetation && current != PlantKind::Tree)
                continue;
            const auto next = HasTreeSway(model) ? PlantKind::Tree : PlantKind::Vegetation;
            if (current != next)
                kind.store(next, std::memory_order_relaxed);
        }

        static auto setting = FusionFixSettings.GetRef("PREF_GRASS_MOTION");
        if (!setting || !setting->get())
            return;

        auto command = new GrassMotionDC();
        if (!command)
            return;

        auto& frame = command->frame;
        frame.wind[3] = 1.0f; // Squared contact range, zero when motion is off.
        if (auto ped = CPlayer::getLocalPlayerPed())
        {
            if (auto matrix = PlantFade::Read<const rage::Matrix44*>(reinterpret_cast<void*>(ped), 0x20))
            {
                PrepareVehicles(frame, matrix->pos);
                frame.player[0] = matrix->pos.x;
                frame.player[1] = matrix->pos.y;
                frame.player[2] = matrix->pos.z - 0.4f; // Lower the contact sphere to shin height.
                frame.player[3] = FindPlayerVehicle(0) ? 0.0f : 0.5f * (180.0f / 255.0f);
            }
        }

        // CWind::UpdateTask stores direction times wind speed (normally 0..5).
        // Every flutter frequency completes a whole number of cycles in 40 s.
        const float cycle = (*CTimer::m_snTimeInMilliseconds % 40000) / 40000.0f;
        if (g_wind)
        {
            const float x = g_wind[0], y = g_wind[1];
            const float speed = std::hypot(x, y);
            if (std::isfinite(speed))
            {
                const float scale = 0.005f / std::max(5.0f, speed);
                frame.wind[0] = x * scale;
                frame.wind[1] = y * scale;
            }
        }
        frame.wind[2] = cycle;
        command->Append();
    }

    // World xyz, world-view-projection and previous clip transform. The three
    // unused world w components carry the fade and both lighting scalars.
    struct Instance
    {
        float world[16], clip[16], previous[16];
    };

    struct Variants
    {
        static constexpr UINT StreamBytes = 4096 * sizeof(Instance);
        UINT streamOffset = 0;
        ComPtr<IDirect3DVertexShader9> vs, originalVS;
        ComPtr<IDirect3DVertexShader9> motionVS, treeMotionVS, instancedMotionVS, mixedVS;
        bool motionUnavailable = false;
        ComPtr<IDirect3DPixelShader9> ps, originalPS;
        ComPtr<IDirect3DVertexDeclaration9> decl, originalDecl;
        ComPtr<IDirect3DVertexBuffer9> stream;
    };
    Variants variants;

    bool LoadMotionShaders(Device* d)
    {
        HMODULE module{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadMotionShaders), &module);
        auto load = [&](int id, ComPtr<IDirect3DVertexShader9>& shader)
        {
            auto resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
            auto data = resource ? LoadResource(module, resource) : nullptr;
            auto code = data ? LockResource(data) : nullptr;
            return code && SUCCEEDED(d->CreateVertexShader(static_cast<const DWORD*>(code), &shader));
        };
        return load(135, variants.motionVS) && load(137, variants.treeMotionVS) &&
            load(136, variants.instancedMotionVS) && load(138, variants.mixedVS);
    }

    // The ordinary and instanced paths use the same local drawable bounds.
    // They include model replacements, whereas the IDE box can describe an older mesh.
    bool SetPlantMotion(Device* d, unsigned model)
    {
        auto info = EntityLights::pModelInfos[model];
        auto ref = info ? *reinterpret_cast<const uintptr_t* const*>(info + 12) : nullptr;
        auto drawable = ref ? *ref : 0;
        if (!drawable)
            return false;
        const auto* low = reinterpret_cast<const float*>(drawable + 0x20);
        const auto* high = reinterpret_cast<const float*>(drawable + 0x30);
        const float height = high[2];
        const float width = std::max(high[0] - low[0], high[1] - low[1]);
        if (!(height > 0 && width > 0) || !std::isfinite(height + width))
            return false;

        // Per-axis travel in metres, then horizontal and vertical cycles per 40 s.
        // Shape holds inverse height, fixed base fraction, tip weighting and contact.
        const float amplitude = std::min(0.042f, height * 0.065f);
        std::array<float, 4> flutter = { amplitude, amplitude * 0.38f, 13, 10 };
        std::array<float, 4> shape = { 1.0f / height, 0, 0, 1 };
        if (height > 1.5f && width > 1.5f)
        {
            // Large shrubs keep their woody lower branches fixed.
            flutter = { 0.010f, 0.002f, 8, 6 };
            shape = { 1.0f / height, 0.4f, 0, 0 };
        }
        else if (plantKinds[model] == PlantKind::Grass)
        {
            // Upright blades carry most of their area high on the stem.
            if (height > width)
            {
                flutter[0] = std::min(0.032f, amplitude);
                flutter[2] = 16;
                flutter[3] = 12;
                shape[2] = 1;
            }
            else
            {
                flutter[0] = std::min(width > 3 * height ? 0.029f : 0.036f, 0.013f + 0.035f * height);
                flutter[1] = width > 2 ? 0.012f : 0.017f;
                flutter[2] = width > 2 ? 12.f : 13.f;
            }
        }
        else if (plantKinds[model] == PlantKind::Brush && height <= 1.2f && width <= 2 * height)
        {
            flutter = { std::min(0.016f, amplitude), 0.007f, 12, 8 };
        }
        else if (height > 1.25f && height < 1.5f * width)
            shape[2] = 0.5f;

        if (plantKinds[model] == PlantKind::Mixed)
        {
            // Aim normals above the foliage, preserving the section's baked colours.
            const float target[] = { (low[0] + high[0]) * 0.5f, (low[1] + high[1]) * 0.5f, height + width * 0.75f, 0 };
            if (FAILED(d->SetVertexShaderConstantF(MotionStart + 22, target, 1)))
                return false;
            if (!moving)
                flutter = {};
        }
        return SUCCEEDED(d->SetVertexShaderConstantF(MotionStart + 20, flutter.data(), 1)) &&
               SUCCEEDED(d->SetVertexShaderConstantF(MotionStart + 21, shape.data(), 1));
    }

    // Ignore the optional CTAB comment, but require the complete instruction
    // sequence, including all fade, Definition and log-depth constants.
    template<class Shader>
    std::vector<DWORD> Code(Shader* shader)
    {
        UINT size = 0;
        if (!shader || FAILED(shader->GetFunction(nullptr, &size)) || size < 8 || size > 4096 || size % 4)
            return {};
        std::vector<DWORD> code(size / 4);
        if (FAILED(shader->GetFunction(code.data(), &size)))
            return {};
        if ((code[1] & 0xffff) == D3DSIO_COMMENT)
        {
            auto end = 2 + (code[1] >> 16);
            if (end >= code.size())
                return {};
            code.erase(code.begin() + 1, code.begin() + end);
        }
        return code;
    }

    DWORD Hash(const std::vector<DWORD>& code)
    {
        DWORD hash = 2166136261u;
        for (size_t i = 1; i < code.size(); ++i)
            hash = (hash ^ code[i]) * 16777619u;
        return hash;
    }

    bool DefaultVertexShader(const std::vector<DWORD>& code)
    {
        if (code.size() != 186)
            return false;
        const auto hash = Hash(code);
        return hash == 0xa1d95f0a || hash == 0x48f3bdbd;
    }

    bool PlantLayout(IDirect3DVertexDeclaration9* decl, D3DVERTEXELEMENT9* elements)
    {
        constexpr D3DVERTEXELEMENT9 layout[] = {
            { 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            { 0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
            { 0, 24, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
            { 0, 28, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
            D3DDECL_END()
        };
        UINT count = MAXD3DDECLLENGTH + 1;
        return decl && SUCCEEDED(decl->GetDeclaration(elements, &count)) && count == std::size(layout) &&
            !std::memcmp(elements, layout, sizeof(layout));
    }

    bool BeginMotion(Device* d, float* saved)
    {
        auto& v = variants;
        if (v.motionUnavailable)
            return false;
        if (!v.instancedMotionVS && !LoadMotionShaders(d))
        {
            v.motionUnavailable = true;
            return false;
        }
        static constexpr float noContact[80]{};
        return SUCCEEDED(d->GetVertexShaderConstantF(MotionStart, saved, MotionCount)) &&
            SUCCEEDED(d->SetVertexShaderConstantF(MotionStart, moving ? motion[0].player : noContact, 20));
    }

    bool Prepare(Device* d, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, IDirect3DVertexDeclaration9* decl)
    {
        auto& v = variants;
        if (!vs || !ps || !decl)
            return false;
        if (ps != v.originalPS.Get())
        {
            auto code = Code(ps);
            if (code.size() != 214 || Hash(code) != 0x5eac03a3)
                return false;
            // gta_defaultPS3: mul r1.x, r0.w, c39.x -> v4.x (TEXCOORD7).
            code[89] = 0x90000004;
            code.insert(code.begin() + 64, { 0x0200001f, 0x80070005, 0x90010004 });
            ComPtr<IDirect3DPixelShader9> shader;
            if (FAILED(d->CreatePixelShader(code.data(), &shader)))
                return false;
            v.originalPS = ps;
            v.ps = shader;
        }
        if (vs != v.originalVS.Get())
        {
            auto code = Code(vs);
            if (!DefaultVertexShader(code))
                return false;

            // gta_defaultVS4/5: c0..3, c8..11, c240..243 -> v4..15.
            for (size_t i = 46; i < code.size(); ++i)
            {
                auto& word = code[i];
                // vs_3_0 reads one input register per instruction. Stage
                // position and normal before multiplying by stream 1.
                if ((word & 0xf00007ff) == 0x90000000 || (word & 0xf00007ff) == 0x90000003)
                    word = (word & 0xff0000) | (word & 3 ? 0x80000002 : 0x80000001);
                if ((word & 0xf0000000) != 0xa0000000)
                    continue;
                auto reg = word & 0x7ff;
                if (reg < 4 || (reg >= 8 && reg < 12) || (reg >= 240 && reg < 244))
                    word = 0x90000000 | (word & 0xff0000) | (reg < 4 ? reg + 4 : reg < 12 ? reg : reg - 228);
                else if (reg == 39 || reg == 40)
                    word = reg == 39 ? 0x90ff0005 : 0x90ff0006;
            }
            std::vector<DWORD> inputs;
            for (DWORD i = 0; i < 12; ++i)
                inputs.insert(inputs.end(), { 0x0200001f, 0x80000005 | ((i + 1) << 16), 0x900f0004 + i });
            code.insert(code.begin() + 46, { 0x0200001f, 0x80070005, 0xe0010007, 0x02000001, 0xe0010007, 0x90ff0004,
                0x02000001, 0x800f0001, 0x90e40000, 0x02000001, 0x800f0002, 0x90e40003 });
            code.insert(code.begin() + 25, inputs.begin(), inputs.end());
            ComPtr<IDirect3DVertexShader9> shader;
            if (FAILED(d->CreateVertexShader(code.data(), &shader)))
                return false;
            v.originalVS = vs;
            v.vs = shader;
        }
        if (decl != v.originalDecl.Get())
        {
            D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1]{};
            if (!PlantLayout(decl, elements))
                return false;
            for (unsigned i = 0; i < 12; ++i)
                elements[4 + i] = { 1, WORD(i * 16), D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, BYTE(i + 1) };
            elements[16] = D3DDECL_END();
            ComPtr<IDirect3DVertexDeclaration9> format;
            if (FAILED(d->CreateVertexDeclaration(elements, &format)))
                return false;
            v.originalDecl = decl;
            v.decl = format;
        }
        return v.stream || SUCCEEDED(d->CreateVertexBuffer(Variants::StreamBytes,
            D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &v.stream, nullptr));
    }

    struct Mesh
    {
        IDirect3DVertexBuffer9* vb;
        IDirect3DIndexBuffer9* ib;
        IDirect3DBaseTexture9* texture;
        UINT vertices, triangles;
        DWORD cull;
        bool operator==(const Mesh&) const = default;
    };

    // Only bind the inputs used by gta_default. Replaying D3DSBT_ALL here
    // also replays unrelated device state behind the renderer's state cache.
    struct Bindings
    {
        ComPtr<IDirect3DVertexBuffer9> vertices, extra;
        ComPtr<IDirect3DIndexBuffer9> indices;
        ComPtr<IDirect3DBaseTexture9> diffuse;
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DPixelShader9> ps;
        ComPtr<IDirect3DVertexDeclaration9> decl;
        UINT offset{}, stride{}, extraOffset{}, extraStride{}, freq0{}, freq1{};
        DWORD cull{}, blend{}, depthWrite{};

        bool Save(Device* d)
        {
            return SUCCEEDED(d->GetStreamSource(0, &vertices, &offset, &stride)) &&
                SUCCEEDED(d->GetStreamSource(1, &extra, &extraOffset, &extraStride)) &&
                SUCCEEDED(d->GetStreamSourceFreq(0, &freq0)) && SUCCEEDED(d->GetStreamSourceFreq(1, &freq1)) &&
                SUCCEEDED(d->GetIndices(&indices)) && SUCCEEDED(d->GetTexture(0, &diffuse)) &&
                SUCCEEDED(d->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) &&
                SUCCEEDED(d->GetRenderState(D3DRS_ZWRITEENABLE, &depthWrite)) &&
                SUCCEEDED(d->GetRenderState(D3DRS_CULLMODE, &cull)) && SUCCEEDED(d->GetVertexShader(&vs)) &&
                SUCCEEDED(d->GetPixelShader(&ps)) && SUCCEEDED(d->GetVertexDeclaration(&decl));
        }

        bool Restore(Device* d) const
        {
            bool ok = SUCCEEDED(d->SetStreamSourceFreq(0, freq0));
            ok &= SUCCEEDED(d->SetStreamSourceFreq(1, freq1));
            ok &= SUCCEEDED(d->SetStreamSource(1, extra.Get(), extraOffset, extraStride));
            ok &= SUCCEEDED(d->SetStreamSource(0, vertices.Get(), offset, stride));
            ok &= SUCCEEDED(d->SetIndices(indices.Get()));
            ok &= SUCCEEDED(d->SetTexture(0, diffuse.Get()));
            if (blend)
                ok &= SUCCEEDED(d->SetRenderState(D3DRS_ALPHABLENDENABLE, blend));
            if (!depthWrite)
                ok &= SUCCEEDED(d->SetRenderState(D3DRS_ZWRITEENABLE, depthWrite));
            ok &= SUCCEEDED(d->SetRenderState(D3DRS_CULLMODE, cull));
            ok &= SUCCEEDED(d->SetVertexDeclaration(decl.Get()));
            ok &= SUCCEEDED(d->SetVertexShader(vs.Get()));
            ok &= SUCCEEDED(d->SetPixelShader(ps.Get()));
            return ok;
        }
    };

    struct Constants
    {
        Instance transform;
        float globals[8], alpha[4];

        bool Save(Device* d, bool haveMatrices = false, bool haveFade = false)
        {
            if (!haveMatrices && (FAILED(d->GetVertexShaderConstantF(0, transform.world, 4)) ||
                FAILED(d->GetVertexShaderConstantF(8, transform.clip, 4))))
                return false;
            return SUCCEEDED(d->GetVertexShaderConstantF(240, transform.previous, 4)) &&
                SUCCEEDED(d->GetVertexShaderConstantF(39, globals, 2)) &&
                (haveFade || SUCCEEDED(d->GetPixelShaderConstantF(39, alpha, 1)));
        }

        bool Restore(Device* d) const
        {
            bool ok = SUCCEEDED(d->SetVertexShaderConstantF(0, transform.world, 4));
            ok &= SUCCEEDED(d->SetVertexShaderConstantF(8, transform.clip, 4));
            ok &= SUCCEEDED(d->SetVertexShaderConstantF(240, transform.previous, 4));
            ok &= SUCCEEDED(d->SetVertexShaderConstantF(39, globals, 2));
            ok &= SUCCEEDED(d->SetPixelShaderConstantF(39, alpha, 1));
            return ok;
        }
    };

    // Key for the direct grmModel::Draw call after native per-section culling.
    struct ShaderSection
    {
        const void* model = nullptr;
        unsigned index = 0, subset = 0;
        bool restore = false;
        bool operator==(const ShaderSection&) const = default;
    };

    struct Section
    {
        Mesh mesh;
        ComPtr<IDirect3DVertexBuffer9> vb;
        ComPtr<IDirect3DIndexBuffer9> ib;
        ComPtr<IDirect3DBaseTexture9> diffuse;
        unsigned count;
        unsigned drawIndex;
        void* geometry;
        const void* shader;
        ShaderSection direct;
        unsigned model, lastRun;
        Constants instances[Limit];
    };
    // Collect flushes through Draw when a window runs out of section slots.
    Section sections[40]{};
    unsigned currentModel = 0, currentRun = 0;
    bool grouping = false, repeatsInWindow = false;

    unsigned sectionCount = 0;
    bool collecting = false, grass = false;
    bool cacheDisabled = false, lastEntity = false;
    unsigned entityDraw = 0;
    Device* device = nullptr;
    const float* globalScalars = nullptr;
    const float* globalScalars2 = nullptr;
    const void* grmGeometryQB__Draw = nullptr;
    bool disableEarlyShader = false;

    // SetWorldMtx supplies c0..15 before shader submission. Keep this copy
    // local to the current rigid command. Other constants depend on the pass.
    struct EarlyInstance
    {
        Device* source;
        float world[16], clip[16];
        float fade;
        void* geometry = nullptr;
        const void* shader = nullptr;
        Section* hint = nullptr;
        ShaderSection direct;
        const uint8_t* activeCommand;
        const uint8_t* deferredEntity = nullptr;
        float ambient;
        bool nativeStarted = false, singlePass = false;
        unsigned skipped = 0;
        float previous[16];
    };
    thread_local EarlyInstance* preparing = nullptr;
    bool disableMatrices = false, disableFade = false, disableGeometry = false;

    Section* CurrentSection()
    {
        if (!grouping)
            return entityDraw < sectionCount ? &sections[entityDraw] : nullptr;
        for (unsigned i = 0; i < sectionCount; ++i)
            if (sections[i].model == currentModel && sections[i].drawIndex == entityDraw)
                return &sections[i];
        return nullptr;
    }

    // Existing grmShader::Draw dispatch, before the geometry binds its buffers.
    // Native identities are only compared within the current submission.
    void PrepareGeometry(void* geometry, const void* shader, bool singlePass = false)
    {
        auto* e = preparing;
        if (!e)
            return;
        e->geometry = geometry;
        e->shader = shader;
        e->singlePass = singlePass;
        e->hint = nullptr;
        if (!geometry || !shader || !collecting || disableGeometry || cacheDisabled || entityDraw >= sectionCount)
            return;
        auto* part = CurrentSection();
        if (part && part->drawIndex == entityDraw && part->geometry == geometry && part->shader == shader)
        {
            e->hint = part;
        }
    }

    void CaptureMatrices(Device* d, const float* data)
    {
        if (auto* e = preparing)
        {
            e->source = d;
            memcpy(e->world, data, sizeof(e->world));
            memcpy(e->clip, data + 32, sizeof(e->clip));
        }
    }

    // Only the CE static buffer path issues exactly one indexed draw without
    // selecting another buffer or binding an extra vertex stream.
    bool StaticGeometry(const void* geometry)
    {
        return geometry && grmGeometryQB__Draw &&
            PlantFade::Read<const void* const*>(geometry, 0)[2] == grmGeometryQB__Draw &&
            !PlantFade::Read<uint32_t>(geometry, 0x44) && !PlantFade::Read<uint32_t>(geometry, 0x48);
    }

    // Only bypass a prefix of each clump. Once a native pass starts it owns
    // the remaining binds and the final restore, even if visibility changes.
    bool SkipShader(const void* shader, const void* model, unsigned index, unsigned subset,
        bool restore)
    {
        if (GetCurrentThreadId() != renderThread || !grass)
            return false;
        auto* e = preparing;
        if (!e || !collecting || !globalScalars || disableEarlyShader || cacheDisabled ||
            disableMatrices || disableFade || disableGeometry)
            return false;

        const bool started = std::exchange(e->nativeStarted, true);
        e->direct = { model, index, subset, restore };
        if (started || !sectionCount)
            return false;
        if (lastEntity || (collections + 1) % AuditInterval == 0)
        {
            return false;
        }
        if (!e->source || e->source != device)
        {
            return false;
        }

        auto* part = CurrentSection();
        if (!part || !model || part->direct != e->direct || part->shader != shader ||
            part->drawIndex != entityDraw || !part->count || part->count >= Limit ||
            index >= PlantFade::Read<uint16_t>(model, 0x1a) ||
            PlantFade::Read<void* const*>(model, 4)[index] != part->geometry || !StaticGeometry(part->geometry))
        {
            return false;
        }

        // The previous clip registers are not written by the world upload.
        // Keep them for ordinary replay if the instanced draw fails.
        if (!e->skipped && FAILED(device->GetVertexShaderConstantF(240, e->previous, 4)))
            return false;
        auto& instance = part->instances[part->count++];
        memcpy(instance.transform.world, e->world, sizeof(instance.transform.world));
        memcpy(instance.transform.clip, e->clip, sizeof(instance.transform.clip));
        memcpy(instance.transform.previous, e->previous, sizeof(e->previous));
        // A pre-bind device read would still contain the previous entity's
        // fade and ambient. Use the vectors already updated by CShaderLib.
        memcpy(instance.globals, globalScalars, 4 * sizeof(float));
        memcpy(instance.globals + 4, globalScalars2, 4 * sizeof(float));
        memcpy(instance.alpha, globalScalars, sizeof(instance.alpha));
        if (e->deferredEntity)
        {
            instance.alpha[0] = instance.globals[0] = e->fade;
            instance.alpha[2] = instance.globals[2] = e->ambient;
        }
        part->lastRun = currentRun;
        ++e->skipped;
        e->nativeStarted = false;
        ++entityDraw;
        ++collections;
        return true;
    }

    void Submit()
    {
        collecting = false;
        if (!sectionCount)
            return;

        auto d = device;
        auto& v = variants;
        Bindings saved;
        Constants previous;
        if (!saved.Save(d) || !previous.Save(d))
        {
            fault = true;
            while (sectionCount)
                sections[--sectionCount] = {};
            return;
        }

        static_assert(std::size(sections) * Limit * sizeof(Instance) <= Variants::StreamBytes);
        UINT offsets[std::size(sections)]{};
        UINT bytes = 0;
        for (unsigned i = 0; i < sectionCount; ++i)
        {
            offsets[i] = bytes;
            if (sections[i].count >= 3)
                bytes += sections[i].count * sizeof(Instance);
        }

        // Append across draws and frames. Discard on first use and wrap so
        // the driver can retire the previous storage after queued draws finish.
        UINT base = v.streamOffset + bytes <= Variants::StreamBytes ? v.streamOffset : 0;
        void* data = nullptr;
        bool ready = false;
        if (bytes)
        {
            ready = SUCCEEDED(v.stream->Lock(base, bytes, &data, base ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD));
        }
        if (ready)
        {
            for (unsigned i = 0; i < sectionCount; ++i)
            {
                auto& part = sections[i];
                if (part.count < 3)
                    continue;
                auto instances = reinterpret_cast<Instance*>(static_cast<uint8_t*>(data) + offsets[i]);
                for (unsigned j = 0; j < part.count; ++j)
                {
                    auto& src = part.instances[j];
                    auto& dst = instances[j];
                    dst = src.transform;
                    // The instanced vertex shader reads v12..15 instead of the
                    // single previous transform that the temporal draw hook sets.
                    TemporalAA::ReprojectGrass(dst.clip, dst.previous);
                    dst.world[3] = src.alpha[0];
                    dst.world[7] = src.globals[2];
                    dst.world[11] = src.globals[6];
                }
            }
            ready = SUCCEEDED(v.stream->Unlock());
        }
        if (bytes)
        {
            v.streamOffset = ready ? base + bytes : 0;
        }

        // An incompatible draw can trigger this flush after binding its own material.
        // All queued sections passed the opaque and depth-write checks in Compatible.
        const bool opaque = (!saved.blend || SUCCEEDED(d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE))) &&
            (saved.depthWrite || SUCCEEDED(d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE)));
        float savedMotion[MotionCount * 4];
        const bool animate = moving && BeginMotion(d, savedMotion);
        unsigned boundModel = UINT_MAX;
        bool changedConstants = false;
        for (unsigned i = 0; i < sectionCount; ++i)
        {
            auto& part = sections[i];
            auto& mesh = part.mesh;
            if (animate && boundModel != part.model)
                boundModel = SetPlantMotion(d, part.model) ? part.model : UINT_MAX;
            auto instancedVS = boundModel == part.model ? v.instancedMotionVS.Get() : v.vs.Get();
            auto ordinaryVS = boundModel == part.model ? v.motionVS.Get() : v.originalVS.Get();
            auto draw = [&] { return d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, mesh.vertices, 0, mesh.triangles); };
            bool bound = opaque && SUCCEEDED(d->SetStreamSource(0, mesh.vb, 0, 36)) &&
                SUCCEEDED(d->SetIndices(mesh.ib)) && SUCCEEDED(d->SetTexture(0, mesh.texture)) &&
                SUCCEEDED(d->SetRenderState(D3DRS_CULLMODE, mesh.cull));
            bool drawn = false;
            if (bound && ready && part.count >= 3)
            {
                drawn = SUCCEEDED(d->SetVertexDeclaration(v.decl.Get())) &&
                    SUCCEEDED(d->SetVertexShader(instancedVS)) && SUCCEEDED(d->SetPixelShader(v.ps.Get())) &&
                    SUCCEEDED(d->SetStreamSource(1, v.stream.Get(), base + offsets[i], sizeof(Instance))) &&
                    SUCCEEDED(d->SetStreamSourceFreq(0, D3DSTREAMSOURCE_INDEXEDDATA | part.count)) &&
                    SUCCEEDED(d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1));
                drawn = drawn && SUCCEEDED(draw());
            }
            if (!drawn)
            {
                changedConstants = true;
                bool ordinary = bound && SUCCEEDED(d->SetStreamSourceFreq(0, 1)) &&
                    SUCCEEDED(d->SetStreamSourceFreq(1, 1)) && SUCCEEDED(d->SetStreamSource(1, nullptr, 0, 0)) &&
                    SUCCEEDED(d->SetVertexDeclaration(v.originalDecl.Get())) &&
                    SUCCEEDED(d->SetVertexShader(ordinaryVS)) && SUCCEEDED(d->SetPixelShader(v.originalPS.Get()));
                for (unsigned j = 0; j < part.count; ++j)
                    if (!ordinary || !part.instances[j].Restore(d) || FAILED(draw()))
                        fault = true;
            }
            part.vb.Reset();
            part.ib.Reset();
            part.diffuse.Reset();
            part.count = 0;
        }
        bool restored = saved.Restore(d);
        if (animate)
            restored &= SUCCEEDED(d->SetVertexShaderConstantF(MotionStart, savedMotion, MotionCount));
        if (changedConstants)
            restored &= previous.Restore(d);
        if (!restored)
        {
            fault = true;
        }
        sectionCount = 0;
    }

    bool Compatible(Device* d)
    {
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DPixelShader9> ps;
        ComPtr<IDirect3DVertexDeclaration9> decl;
        if (FAILED(d->GetPixelShader(&ps)) || FAILED(d->GetVertexShader(&vs)) || FAILED(d->GetVertexDeclaration(&decl)))
            return false;
        if (sectionCount && (device != d || vs.Get() != variants.originalVS.Get() ||
            ps.Get() != variants.originalPS.Get() || decl.Get() != variants.originalDecl.Get()))
            return false;
        if (!sectionCount && !Prepare(d, vs.Get(), ps.Get(), decl.Get()))
        {
            return false;
        }
        UINT freq0, freq1;
        DWORD blend, write;
        if (FAILED(d->GetStreamSourceFreq(0, &freq0)) || freq0 != 1 ||
            FAILED(d->GetStreamSourceFreq(1, &freq1)) || freq1 != 1 ||
            FAILED(d->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) || blend ||
            FAILED(d->GetRenderState(D3DRS_ZWRITEENABLE, &write)) || !write)
        {
            return false;
        }
        device = d;
        return true;
    }

    bool Collect(Device* d, UINT vertices, UINT triangles)
    {
        ++collections;
        auto drawIndex = entityDraw++;
        ComPtr<IDirect3DVertexBuffer9> vb;
        ComPtr<IDirect3DIndexBuffer9> ib;
        ComPtr<IDirect3DBaseTexture9> texture;
        auto* early = preparing;
        auto* hint = early ? std::exchange(early->hint, nullptr) : nullptr;
        if (early && (!early->singlePass || !StaticGeometry(early->geometry)))
            return false;
        DWORD cull;
        if (FAILED(d->GetTexture(0, &texture)) || !texture || FAILED(d->GetRenderState(D3DRS_CULLMODE, &cull)))
        {
            return false;
        }

        const bool audit = lastEntity || collections % AuditInterval == 0;
        Mesh mesh{};
        unsigned i = 0;
        const bool matches = hint && device == d && hint->mesh.vertices == vertices &&
            hint->mesh.triangles == triangles && hint->mesh.texture == texture.Get() && hint->mesh.cull == cull;
        // Reuse only a verified static single-pass section until its final run in this window.
        const bool windowReuse = grouping && lastEntity && repeatsInWindow && matches &&
            hint->direct.model && hint->direct == early->direct && collections % AuditInterval != 0;
        if (matches && (!audit || windowReuse))
        {
            i = unsigned(hint - sections);
            mesh = hint->mesh;
        }
        else
        {
            UINT offset, stride;
            if (FAILED(d->GetStreamSource(0, &vb, &offset, &stride)) || !vb || offset || stride != 36 ||
                FAILED(d->GetIndices(&ib)) || !ib)
            {
                return false;
            }
            mesh = { vb.Get(), ib.Get(), texture.Get(), vertices, triangles, cull };
            if (hint && !(hint->mesh == mesh))
                disableGeometry = true;
            while (i < sectionCount && (sections[i].model != currentModel || !(sections[i].mesh == mesh)))
                ++i;
        }
        if (i == std::size(sections))
            return false;
        auto& part = sections[i];
        if (part.count == Limit)
            return false;

        // Submit releases all section references before the next window.
        bool cached = !cacheDisabled && i < sectionCount && device == d && part.drawIndex == drawIndex;
        if ((!early || !cached || (audit && !windowReuse)) && !Compatible(d))
        {
            if (cached)
                cacheDisabled = true;
            return false;
        }
        auto& instance = part.instances[part.count];
        const bool valid = early && early->source == d && !disableMatrices;
        const bool reuse = valid && cached && !lastEntity && collections % AuditInterval != 0;
        if (reuse)
        {
            memcpy(instance.transform.world, early->world, sizeof(early->world));
            memcpy(instance.transform.clip, early->clip, sizeof(early->clip));
        }
        // Verified gta_defaultPS3 reads only c39.x. Preserve the other
        // components from this section for an ordinary fallback draw.
        const bool direct = early && !disableFade && cached && !audit;
        if (direct)
        {
            memcpy(instance.alpha, part.instances[0].alpha, sizeof(instance.alpha));
            instance.alpha[0] = early->fade;
        }
        if (!instance.Save(d, reuse, direct))
            return false;
        if (valid && !reuse)
        {
            if (memcmp(instance.transform.world, early->world, sizeof(early->world)) ||
                memcmp(instance.transform.clip, early->clip, sizeof(early->clip)))
            {
                disableMatrices = true;
            }
        }
        if (early && !direct)
        {
            if (std::abs(instance.alpha[0] - early->fade) > 0.00001f)
            {
                disableFade = true;
            }
        }
        if (!part.count)
        {
            part.vb = vb;
            part.ib = ib;
            part.diffuse = texture;
            part.mesh = mesh;
            part.model = currentModel;
            part.drawIndex = drawIndex;
            part.geometry = early ? early->geometry : nullptr;
            part.shader = early ? early->shader : nullptr;
            part.direct = {};
            ++sectionCount;
        }
        if (valid && early->direct.model && globalScalars && !disableEarlyShader &&
            (!cached || audit) && part.geometry == early->geometry && part.shader == early->shader)
        {
            if (instance.alpha[0] != globalScalars[0] || instance.globals[2] != globalScalars[2] ||
                instance.globals[6] != globalScalars2[2])
            {
                disableEarlyShader = true;
            }
            else if (!part.count)
                part.direct = early->direct;
        }
        part.lastRun = currentRun;
        ++part.count;
        return true;
    }

    unsigned ordinaryPlant = UINT_MAX;

    HRESULT WINAPI Draw(Device* d, D3DPRIMITIVETYPE type, INT base, UINT low, UINT vertices, UINT start, UINT triangles)
    {
        auto draw = [&] { return d->DrawIndexedPrimitive(type, base, low, vertices, start, triangles); };
        if (GetCurrentThreadId() != renderThread || (!grass && ordinaryPlant == UINT_MAX))
            return draw();
        if (grass && collecting)
        {
            if (type == D3DPT_TRIANGLELIST && !base && !low && !start && Collect(d, vertices, triangles))
                return D3D_OK;
            Submit();
        }

        // Preserve native pixel shaders, temporal entity markers and draw order for
        // non-batched vegetation, including opaque stems and alpha-clipped leaves.
        const auto model = grass ? currentModel : ordinaryPlant;
        const bool tree = plantKinds[model] == PlantKind::Tree;
        static auto lighting = FusionFixSettings.GetRef("PREF_GRASS_LIGHTING");
        const bool brighten = plantKinds[model] == PlantKind::Mixed && lighting && lighting->get() == 1;
        if ((!moving && !tree && !brighten) || recordingState || fault || variants.motionUnavailable || type != D3DPT_TRIANGLELIST)
            return draw();
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DVertexDeclaration9> decl;
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1];
        float saved[MotionCount * 4];
        if (FAILED(d->GetVertexShader(&vs)) || !vs ||
            (vs.Get() != variants.originalVS.Get() && !DefaultVertexShader(Code(vs.Get()))) ||
            FAILED(d->GetVertexDeclaration(&decl)) || !decl ||
            (decl.Get() != variants.originalDecl.Get() && !PlantLayout(decl.Get(), elements)) || !BeginMotion(d, saved))
            return draw();
        auto shader = brighten ? variants.mixedVS.Get() : tree ? variants.treeMotionVS.Get() : variants.motionVS.Get();
        const bool bound = SetPlantMotion(d, model) && SUCCEEDED(d->SetVertexShader(shader));
        const auto result = draw();
        if (bound && FAILED(d->SetVertexShader(vs.Get())))
            fault = true;
        if (FAILED(d->SetVertexShaderConstantF(MotionStart, saved, MotionCount)))
            fault = true;
        return result;
    }

    struct Pending
    {
        uint8_t* command;
        uint32_t material;
        float fade;
        unsigned model = 0;
    };
    Pending pending[Limit]{};
    unsigned count = 0;

    void FlushWorld();

    struct Run
    {
        unsigned first, end, model, total;
    };

    void Play(const Run* runs, unsigned length)
    {
        const unsigned end = runs[length - 1].end;
        grouping = length > 1;
        grass = true;
        // Singles and pairs use the ordinary motion shader with the same validation.
        collecting = (end - runs->first >= 3 || (moving && !variants.motionUnavailable)) && !fault;
        unsigned r = 0;
        for (unsigned i = runs->first; i < end; ++i)
        {
            if (i == runs[r].end)
                ++r;
            const auto& run = runs[r];
            if (i == run.first)
            {
                currentRun = i;
                currentModel = run.model;
            }
            entityDraw = 0;
            lastEntity = i + 1 == run.end;
            repeatsInWindow = false;
            if (grouping && lastEntity)
                for (unsigned j = r + 1; j < length; ++j)
                    if (runs[j].model == currentModel)
                    {
                        repeatsInWindow = true;
                        break;
                    }
            EarlyInstance instance;
            instance.activeCommand = pending[i].command;
            instance.source = nullptr;
            instance.fade = pending[i].fade;
            preparing = collecting && globalScalars ? &instance : nullptr;
            ExecuteNative(pending[i].command, nullptr);
            preparing = nullptr;
        }
        FlushWorld();
        grass = false;
        Submit();
        grouping = false;
    }

    // Keep native commands in order. Extend a submission only through the last
    // matching run that can bring a single or pair over the three-instance threshold.
    void DrainPrefix(unsigned n)
    {
        Run runs[Window];
        unsigned size = 0;
        for (unsigned i = 0; i < n;)
        {
            const auto first = i;
            const auto model = pending[i].model;
            while (++i < n && pending[i].model == model) {}
            runs[size++] = { first, i, model, i - first };
        }
        unsigned begin = size, end = 0;
        if (size > 1 && !fault && !cacheDisabled)
        {
            for (unsigned i = 0; i < size; ++i)
            {
                auto& run = runs[i];
                if (run.total >= 3)
                    continue;
                unsigned lo = i, hi = i;
                for (unsigned j = 0; j < size; ++j)
                {
                    if (i == j || runs[j].model != run.model)
                        continue;
                    run.total += runs[j].end - runs[j].first;
                    lo = (std::min)(lo, j);
                    hi = (std::max)(hi, j);
                }
                if (run.total >= 3)
                {
                    begin = (std::min)(begin, lo);
                    end = (std::max)(end, hi + 1);
                }
            }
        }
        for (unsigned i = 0; i < size;)
        {
            unsigned length = i == begin && !fault && !cacheDisabled ? end - begin : 1;
            Play(runs + i, length);
            i += length;
        }
        count -= n;
        if (count)
            memmove(pending, pending + n, count * sizeof(Pending));
    }

    void Drain()
    {
        if (count)
            DrainPrefix(count);
    }

    // ExecuteListAtAddr owns the commands through the end of the list. Drain
    // before any other command, including CEndDrawListDC, or an early list exit.
    void __fastcall Dispatch(uint8_t* command, void*)
    {
        auto execute = (*reinterpret_cast<Execute**>(command))[1];
        if (GetCurrentThreadId() != renderThread || grass || ordinaryPlant != UINT_MAX)
            return ExecuteNative(command, nullptr);
        if (!fault && !recordingState && execute == executeEntity && ((PlantFade::Read<unsigned>(command, 4) >> 14) & 0x7ff) == 4 &&
            !(command[54] & 3))
        {
            auto model = PlantFade::Read<uint16_t>(command, 48);
            if (IsGrass(model) && !TemporalAA::IsTrackingEntity())
            {
                uint32_t material = PlantFade::Read<uint32_t>(command, 52) & 0xffffff;
                if (count)
                {
                    const auto& prev = pending[count - 1];
                    if (count == Limit || prev.command + 64 != command || prev.material != material ||
                        (prev.model != model && (count >= Window || fault || cacheDisabled)))
                        Drain();
                    else if (count == Window)
                    {
                        // Preserve a growing consecutive run up to the original 32.
                        unsigned first = count - 1;
                        while (first && pending[first - 1].model == model)
                            --first;
                        if (first)
                            DrainPrefix(first);
                    }
                }
                pending[count++] = { command, material, command[50] / 255.f, model };
                return;
            }
            // CDrawEntityDC selects a material bucket at +0x35. In mixed groups
            // only cutout sections (3) can bend. Opaque wood and stones stay native.
            const auto kind = model < plantKinds.size() ? plantKinds[model].load(std::memory_order_relaxed) : PlantKind::None;
            if ((kind == PlantKind::Mixed ? command[53] == 3 : moving || kind == PlantKind::Tree) && IsRigidPlant(model))
            {
                Drain();
                ordinaryPlant = model;
                ExecuteNative(command, nullptr);
                ordinaryPlant = UINT_MAX;
                return;
            }
        }
        Drain();
        ExecuteNative(command, nullptr);
    }

    SafetyHookMid listExit;

    void** shaderSorter;
    void** shaderOverride;
    const uint32_t** technique;
    const uint32_t** pass;
    void (__thiscall* grmShader__Draw)(void*, const void*, unsigned, unsigned, unsigned);

    void (__thiscall* rmcDrawable__Draw)(void*, const float*, unsigned, unsigned, void*);
    void (__thiscall* Matrix34__FromQuaternion)(float*, const float*);
    void (__cdecl* CShaderLib__SetGlobalAlpha)(float);
    void (__cdecl* CShaderLib__SetGlobalAmbientScale)(float);
    void (__cdecl* CShaderLib__SetGlobalDeferredMaterial)(unsigned);
    const float* alphaMultiplier;
    bool disableEntity = false;

    // CDrawEntityDC::ExecuteCommand stores the normalized quaternion back into
    // the command. Preserve its summation order and let IV expand the rotation.
    bool DrawRepeated(uint8_t* command, EarlyInstance& e)
    {
        if (lastEntity || command == pending[currentRun].command || recordingState ||
            disableEntity || disableEarlyShader || disableMatrices || disableGeometry ||
            disableFade || cacheDisabled || *shaderSorter || *shaderOverride ||
            *alphaMultiplier != 1.f || (collections + 1) % AuditInterval == 0)
            return false;
        auto part = CurrentSection();
        if (!part || !part->count || part->model != currentModel || !part->direct.model ||
            (grouping && part->lastRun != currentRun) || !EntityLights::pModelInfos)
            return false;
        auto info = EntityLights::pModelInfos[currentModel];
        if (!info || *reinterpret_cast<uintptr_t*>(info + 8))
            return false;
        auto ref = *reinterpret_cast<void***>(info + 12);
        auto drawable = ref ? *ref : nullptr;
        if (!drawable || (*reinterpret_cast<decltype(rmcDrawable__Draw)**>(drawable))[8] != rmcDrawable__Draw)
            return false;

        alignas(16) float q[4];
        memcpy(q, command + 16, sizeof(q));
        const float length2 = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
        if (!(length2 > 0.f) || !std::isfinite(length2))
            return false;
        const float scale = 1.f / std::sqrt(length2);
        for (auto& component : q)
            component *= scale;
        memcpy(command + 16, q, sizeof(q));
        alignas(16) float world[16];
        Matrix34__FromQuaternion(world, q);
        memcpy(world + 12, command + 32, 16);

        // The next run boundary always executes natively. No device material
        // change is needed if every visible section is collected as an instance.
        e.fade = command[50] * (1.f / 255.f);
        e.ambient = command[51] * (1.f / 255.f);
        e.deferredEntity = command;
        rmcDrawable__Draw(drawable, world, command[53], 0, nullptr);
        if (!e.deferredEntity)
        {
            CShaderLib__SetGlobalDeferredMaterial(0);
        }
        return true;
    }

    void __fastcall ExecuteNative(uint8_t* command, void*)
    {
        auto e = preparing;
        if (e && e->activeCommand != command)
            e = nullptr;
        if (e && DrawRepeated(command, *e))
            return;
        (*reinterpret_cast<Execute**>(command))[1](command);
        if (e && e->nativeStarted && !disableEntity && *alphaMultiplier == 1.f)
        {
            if (globalScalars[0] != command[50] * (1.f / 255.f) ||
                globalScalars[2] != command[51] * (1.f / 255.f))
            {
                disableEntity = true;
            }
        }
    }

    HRESULT WINAPI BeginState(Device* d)
    {
        const auto result = d->BeginStateBlock();
        if (SUCCEEDED(result))
            recordingState = true;
        return result;
    }

    HRESULT WINAPI EndState(Device* d, IDirect3DStateBlock9** block)
    {
        const auto result = d->EndStateBlock(block);
        if (SUCCEEDED(result))
            recordingState = false;
        return result;
    }

    void (__thiscall* grcViewport__SetWorldMtx)(void*, const float*);
    thread_local bool directWorld;
    thread_local Device* pendingWorld;
    alignas(16) thread_local float worldRegisters[64];

    // Hook the rigid world updates in rmcLodGroup::DrawSingle and rmcLodGroup::DrawMulti.
    // Preserve the viewport update and all CPU visibility tests.
    void __fastcall SetGrassWorld(void* viewport, void*, const float* matrix)
    {
        const bool previous = directWorld;
        directWorld = preparing && !recordingState && !*shaderSorter && !*shaderOverride;
        grcViewport__SetWorldMtx(viewport, matrix);
        directWorld = previous;
    }

    HRESULT WriteWorld(Device* d, const float* data)
    {
        const auto vs = d->SetVertexShaderConstantF(0, data, 16);
        const auto ps = d->SetPixelShaderConstantF(0, data, 16);
        if (FAILED(vs) || FAILED(ps))
        {
            if (preparing || pendingWorld)
            {
                disableMatrices = true;
                if (preparing)
                    preparing->source = nullptr;
            }
        }
        return ps;
    }

    void FlushWorld()
    {
        if (pendingWorld)
        {
            WriteWorld(pendingWorld, worldRegisters);
            pendingWorld = nullptr;
        }
    }

    // RegenerateDevice writes c0..15 to both stages. A later complete pair
    // supersedes the pending pair only if no native section needed it.
    HRESULT WINAPI UploadWorld(Device* d, UINT, const float* data, UINT)
    {
        if (pendingWorld)
        {
            if (pendingWorld != d || recordingState || !preparing)
                FlushWorld();
            else
            {
                pendingWorld = nullptr;
            }
        }
        if (preparing)
        {
            preparing->source = nullptr;
            if (!recordingState)
            {
                CaptureMatrices(d, data);
                if (directWorld && d == device && collecting && !lastEntity &&
                    !preparing->nativeStarted && !disableEarlyShader && !cacheDisabled &&
                    !disableMatrices && !disableGeometry && !disableFade &&
                    (collections + 1) % AuditInterval != 0 && CurrentSection())
                {
                    memcpy(worldRegisters, data, sizeof(worldRegisters));
                    pendingWorld = d;
                    return D3D_OK;
                }
            }
        }
        return WriteWorld(d, data);
    }

    // grmModel::Draw already tested visibility. Only skip direct sections
    // with a matching world upload from this command.
    void __fastcall DrawSection(void* shader, void*, const void* model, unsigned index, unsigned subset, unsigned restore)
    {
        if (GetCurrentThreadId() == renderThread && grass)
        {
            if (SkipShader(shader, !recordingState && !*shaderSorter && !*shaderOverride ? model : nullptr,
                index, subset, uint8_t(restore) != 0))
                return;
        }
        if (auto e = preparing; e && e->deferredEntity)
        {
            CShaderLib__SetGlobalAlpha(e->fade);
            CShaderLib__SetGlobalAmbientScale(e->ambient);
            CShaderLib__SetGlobalDeferredMaterial(e->deferredEntity[52]);
            e->deferredEntity = nullptr;
        }
        FlushWorld();
        grmShader__Draw(shader, model, index, subset, restore);
    }

    void __fastcall DrawGeometry(void* geometry, const uint8_t* shader)
    {
        if (preparing)
        {
            auto t = *technique;
            PrepareGeometry(geometry, shader, t && (t[3] & 0xffff) == 1 && t[2] == uintptr_t(*pass));
        }
        using DrawMesh = void(__thiscall*)(void*);
        (*reinterpret_cast<DrawMesh**>(geometry))[2](geometry);
        if (preparing)
            PrepareGeometry(nullptr, nullptr);
    }

    // grmShader::Draw passes the geometry in ECX and retains the shader in EBX.
    __declspec(naked) void GeometryCall()
    {
        __asm
        {
            mov edx, ebx
            jmp DrawGeometry
        }
    }

    void FindShaderInputs(uintptr_t execute)
    {
        // CDrawEntityDC::ExecuteCommand calls SetGlobalAlpha and SetGlobalAmbientScale
        // in order. The alpha setter applies the current global multiplier.
        auto calls = hook::range_pattern(execute, execute + 0x11C, "E8 ? ? ? ? F3 0F 10 44 24 10 F3 0F 11 04 24 E8 ? ? ? ? 0F B6 46 34 50");
        auto geometry = hook::pattern("57 8B F9 8B 57 04 85 D2 0F 84 ? ? ? ? 53 33 DB 39 5F 48 55 8B 6F 44");
        if (calls.size() != 1 || geometry.size() != 1)
            return;
        auto alpha = injector::GetBranchDestination(calls.get_first(0)).as_int();
        auto ambient = injector::GetBranchDestination(calls.get_first(16)).as_int();
        if (ambient != alpha + 0xC0)
            return;
        auto scale = hook::range_pattern(alpha, alpha + 0x40, "F3 0F 10 0D ? ? ? ? F3 0F 59 4C 24 04 F3 0F 10 05 ? ? ? ? 0F 2E C1 9F F6 C4 44 7B 1F 6A 05 6A 01 68 ? ? ? ? FF 35 ? ? ? ? F3 0F 11 0D ? ? ? ? E8");
        if (scale.size() != 1)
            return;
        auto first = *scale.get_first<const float*>(0x12);
        if (!first || *scale.get_first<const float*>(0x24) != first || *scale.get_first<const float*>(0x32) != first)
            return;
        // CE places SetGlobalAmbientOcclusionEffect between those setters.
        // Verify both component loads/stores against the respective vector uploads.
        auto vector = [](uintptr_t setter) -> const float*
        {
            auto match = hook::range_pattern(setter, setter + 0x38, "F3 0F 10 05 ? ? ? ? F3 0F 10 4C 24 04 0F 2E C1 9F F6 C4 44 7B 1F 6A 05 6A 01 68 ? ? ? ? FF 35 ? ? ? ? F3 0F 11 0D ? ? ? ? E8");
            if (match.size() != 1)
                return nullptr;
            auto data = *match.get_first<const float*>(0x1C);
            return data && *match.get_first<const float*>(4) == data + 2 &&
                *match.get_first<const float*>(0x2A) == data + 2 ? data : nullptr;
        };
        auto second = vector(alpha + 0x40);
        if (vector(ambient) != first || second != first + 4)
            return;
        grmGeometryQB__Draw = geometry.get_first();
        CShaderLib__SetGlobalAlpha = reinterpret_cast<decltype(CShaderLib__SetGlobalAlpha)>(alpha);
        CShaderLib__SetGlobalAmbientScale = reinterpret_cast<decltype(CShaderLib__SetGlobalAmbientScale)>(ambient);
        alphaMultiplier = *scale.get_first<const float*>(4);
        globalScalars = first;
        globalScalars2 = second;
    }

    bool HookListAndState(void* exit, uint8_t* begin, uint8_t* end)
    {
        listExit = safetyhook::create_mid(exit, [](SafetyHookContext&)
        {
            if (GetCurrentThreadId() == renderThread && !grass)
                Drain();
        });
        if (!listExit)
            return false;
        injector::MakeJMP(begin, BeginState, true);
        injector::MakeNOP(begin + 5, 1, true);
        injector::MakeJMP(end, EndState, true);
        injector::MakeNOP(end + 5, 1, true);
        return true;
    }

    bool InstallLegacy()
    {
        // Legacy executes each CDrawEntityDC normally. Collect the actual shader
        // constants and validate every draw at grcDevice::DrawIndexedPrimitive.
        auto loop = hook::pattern("89 4F 18 83 05 ? ? ? ? 01 8B 16 8B 42 04 8B CE FF D0");
        auto exit = hook::pattern("B9 ? ? ? ? E8 ? ? ? ? 8B 57 10 80 7C 17 08 00 5F 5E 0F 94 C0 5B C2 0C 00");
        auto entity = hook::pattern("55 8B EC 83 E4 F0 83 EC 54 53 56 8B F1 0F B7 46 30 8B 04 85 ? ? ? ? 85 C0 57 0F 84 90 01 00 00 8B 48 08 85 C9 74 08 8B 99 B4 00 00 00");
        auto indexed = hook::pattern("50 0F B7 46 04 6A 00 50 8B 04 AD ? ? ? ? 6A 00 6A 00 50 51 8B 8A 48 01 00 00 FF D1 80 3D");
        auto state = hook::pattern("8B 08 89 44 24 04 8B 91 F0 00 00 00 FF E2");
        if (loop.size() != 1 || exit.size() != 1 || entity.size() != 1 || indexed.size() != 1 || state.size() != 1 ||
            loop.get_first<uint8_t>(32) != exit.get_first<uint8_t>())
            return false;
        auto begin = state.get_first<uint8_t>(6);
        auto end = begin + 0x20;
        if (memcmp(end, "\x8B\x81\xF4\x00\x00\x00\xFF\xE0", 8) || !HookListAndState(exit.get_first(), begin, end))
            return false;
        executeEntity = reinterpret_cast<Execute>(entity.get_first());
        // mov ecx, esi. Leave DrawListEnd's branch immediately after the call intact.
        injector::WriteMemory<uint16_t>(loop.get_first(10), 0xCE8B, true);
        injector::MakeNOP(loop.get_first(12), 7, true);
        injector::MakeCALL(loop.get_first(12), Dispatch, true);
        injector::MakeNOP(indexed.get_first(21), 8, true);
        injector::MakeCALL(indexed.get_first(21), Draw, true);
        return true;
    }

    bool InstallCE()
    {
        auto loop = hook::pattern("C1 E8 0E 25 FF 07 00 00 C1 E0 04 01 46 18 FF 05 ? ? ? ? 8B 07 FF 50 04");
        auto exit = hook::pattern("B9 ? ? ? ? E8 ? ? ? ? 8B 46 10 5F 80 7C 06 08 00 5E 0F 94 C0 5B C2 0C 00");
        auto entity = hook::pattern("55 8B EC 83 E4 F0 83 EC 44 53 56 8B F1 57 ? ? ? ? ? ? ? ? ? ? ? 85 C0 0F 84 ? ? ? ? 8B 78 08 85 FF 74 08 8B BF B4 00 00 00");
        auto indexed = hook::pattern("6A 00 50 6A 00 6A 00 FF 34 AD ? ? ? ? 51 FF 92 48 01 00 00 A1 ? ? ? ? 33 C9 38 0D");
        if (loop.size() != 1 || exit.size() != 1 || indexed.size() != 1 || entity.size() != 1 ||
            loop.get_first<uint8_t>(37) != exit.get_first<uint8_t>())
            return false;
        auto rigid = hook::pattern("89 5C 24 14 E8 ? ? ? ? 8B 44 24 1C BA 01 00 00 00 8B 74 83 40");
        auto single = hook::pattern("8B 6C B9 30 8B 0D ? ? ? ? E8 ? ? ? ? 33 C0 33 F6 66 3B 45 04");
        auto model = hook::pattern("8B 0D ? ? ? ? 8D 44 24 60 50 E8 ? ? ? ? FF 75 18 8B CE FF 75 14 FF 75 08");
        if (single.size() != 1 || model.size() != 1 || rigid.size() != 1 ||
            *single.get_first<void**>(6) != *model.get_first<void**>(2))
            return false;
        auto world = injector::GetBranchDestination(rigid.get_first(4)).as_int();
        if (injector::GetBranchDestination(single.get_first(10)).as_int() != world ||
            injector::GetBranchDestination(model.get_first(11)).as_int() != world)
            return false;
        grcViewport__SetWorldMtx = reinterpret_cast<decltype(grcViewport__SetWorldMtx)>(world);
        auto draw = hook::pattern("8B CA FF 75 10 56 57 E8 ? ? ? ? 0F B7 4F 1A 83 44 24 14 10 8B 15 ? ? ? ?");
        auto sorter = hook::pattern("A1 ? ? ? ? 56 57 8B F9 89 44 24 24 8B 47 0C 85 C0 74 2B");
        auto upload = hook::pattern("6A 10 8B 01 83 EE 80 56 6A 00 51 FF 90 78 01 00 00 A1 ? ? ? ? 6A 10 8B 08 56 6A 00 50 FF 91 B4 01 00 00 5E C3");
        auto state = hook::pattern("39 3C B5 ? ? ? ? 75 07 5F 33 C0 5E C2 0C 00 89 3C B5 ? ? ? ? 8B 82 AC 11 00 00 57 8B 08 56 50 FF 91 E4 00 00 00");

        if (draw.size() != 1 || sorter.size() != 1 || upload.size() != 1 || state.size() != 1 ||
            *state.get_first<DWORD*>(3) != *state.get_first<DWORD*>(19))
            return false;
        auto begin = state.get_first<uint8_t>(34 + 0x64);
        auto end = state.get_first<uint8_t>(34 + 0x84);
        if (memcmp(begin, "\xFF\xA1\xF0\x00\x00\x00", 6) || memcmp(end, "\xFF\xA1\xF4\x00\x00\x00", 6))
            return false;
        auto shader = injector::GetBranchDestination(draw.get_first(7)).as_int();
        auto submit = hook::range_pattern(shader, shader + 0xB8, "89 0D ? ? ? ? E8 ? ? ? ? 8B 4C 24 14 8B 41 04 8B 4C 24 20 8B 0C 01 8B 01 FF 50 08 80 3D ? ? ? ? 00");
        if (submit.size() != 1 || uintptr_t(submit.get_first(0)) != shader + 0x85 ||
            memcmp(submit.get_first(-0x40), "\x89\x0D", 2))
            return false;
        grmShader__Draw = reinterpret_cast<decltype(grmShader__Draw)>(shader);
        shaderSorter = *sorter.get_first<void**>(1);
        shaderOverride = *draw.get_first<void**>(23);
        technique = *submit.get_first<const uint32_t**>(-0x3E);
        pass = *submit.get_first<const uint32_t**>(2);
        auto drawable = hook::pattern("FF 74 24 10 83 C1 10 FF 74 24 10 FF 74 24 10 FF 74 24 10 FF 71 F8 E8 ? ? ? ? C2 10 00");
        auto entry = uintptr_t(entity.get_first());
        auto setup = hook::range_pattern(entry, entry + 0x120, "0F B6 46 34 50 E8 ? ? ? ? 83 C4 08 8D 4C 24 10 53 E8 ? ? ? ? F6 46 36 03");
        auto finish = hook::range_pattern(entry, entry + 0x180, "8D 44 24 1C 50 8B CF FF 52 20 6A 00 E8 ? ? ? ? 83 C4 04");
        if (drawable.size() != 1 || setup.size() != 1 || finish.size() != 1 ||
            injector::GetBranchDestination(drawable.get_first(22)).as_int() != uintptr_t(single.get_first(-11)) ||
            uintptr_t(setup.get_first()) != entry + 0x105 || uintptr_t(finish.get_first()) != entry + 0x160 ||
            memcmp(entity.get_first(0x4F), "\xF3\x0F\x59\x0D", 4) ||
            memcmp(entity.get_first(0x57), "\xF3\x0F\x59\x1D", 4) ||
            *entity.get_first<float*>(0x53) != *entity.get_first<float*>(0x5B) ||
            **entity.get_first<float*>(0x53) != 1.f / 255.f)
            return false;
        auto material = injector::GetBranchDestination(setup.get_first(5)).as_int();
        if (injector::GetBranchDestination(finish.get_first(12)).as_int() != material)
            return false;
        rmcDrawable__Draw = reinterpret_cast<decltype(rmcDrawable__Draw)>(drawable.get_first());
        Matrix34__FromQuaternion = reinterpret_cast<decltype(Matrix34__FromQuaternion)>(
            injector::GetBranchDestination(setup.get_first(18)).as_int());
        CShaderLib__SetGlobalDeferredMaterial = reinterpret_cast<decltype(CShaderLib__SetGlobalDeferredMaterial)>(material);
        executeEntity = reinterpret_cast<Execute>(entity.get_first());
        FindShaderInputs(uintptr_t(entity.get_first()));
        if (!globalScalars || !globalScalars2 || !alphaMultiplier || !grmGeometryQB__Draw)
            return false;
        if (!HookListAndState(exit.get_first(), begin, end))
            return false;
        injector::MakeCALL(upload.get_first(11), UploadWorld, true);
        injector::MakeJMP(upload.get_first(16), upload.get_first(36), true);
        injector::MakeCALL(single.get_first(10), SetGrassWorld, true);
        injector::MakeCALL(model.get_first(11), SetGrassWorld, true);
        injector::MakeCALL(draw.get_first(7), DrawSection, true);
        injector::MakeCALL(submit.get_first(25), GeometryCall, true);
        injector::MakeCALL(loop.get_first(20), Dispatch, true);
        // Preserve the separate DrawListEnd patch immediately after the virtual call.
        injector::MakeNOP(indexed.get_first(15), 6, true);
        injector::MakeCALL(indexed.get_first(15), Draw, true);

        return true;
    }

    bool Install()
    {
        if (!InstallCE() && !InstallLegacy())
            return false;
        TemporalAA::UsesCameraMotion = UsesCameraMotion;
        // CVisualEffects::Update passes g_wind to CWind::Update after CWeather::Update.
        auto wind = hook::pattern("24 E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ?");
        if (wind.size() == 1)
            g_wind = *wind.get_first<const float*>(7);
        CRenderPhaseDeferredLighting_SceneToGBuffer::OnBuildRenderList() += PrepareMotion;
        FusionFix::onEndScene() += []
        {
            renderThread = GetCurrentThreadId();
            collections = 0;
            motion[1] = motion[0];
            previousMotion = moving;
            moving = false;
        };
        FusionFix::onBeforeReset() += []
        {
            disableMatrices = disableFade = disableGeometry = false;
            disableEntity = disableEarlyShader = false;
            variants = {};
            previousMotion = moving = false;
            fault = cacheDisabled = false;
            renderThread = 0;
            device = nullptr;
        };
        return true;
    }
}
