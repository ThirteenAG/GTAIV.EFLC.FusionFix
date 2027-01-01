// Called under CProcObjectMan's list lock, after native removals and before
// additions. Keep the original placement data so retries don't reroll clumps.
namespace PlantQueue
{
    struct Rule
    {
        uint32_t material, model;
        uint8_t placement[48];
        CList list;
    };
    static_assert(sizeof(Rule) == 68);

    struct Request
    {
        float x, y, z;
        Rule* rule;
        float normal[3];
        void* triangle;
    };
    static_assert(sizeof(Request) == 32);

    struct Candidate
    {
        Request request;
        uintptr_t owner;
    };

    struct Resident
    {
        Candidate placement;
        void* entity;
        unsigned lastSeen;
    };

    struct Priority
    {
        unsigned index;
        float score;
    };

    // A triangle may produce several requests. Leave overflow in the native queue.
    constexpr unsigned MaxWaiting = PlantTriangleCapacity * 4;
    Candidate waiting[MaxWaiting];
    Priority order[MaxWaiting];
    Resident residents[ProcObjectCapacity];
    unsigned count, frame, burst, lead, rear;
    float eye[3], lastYaw, edgeYaw;
    bool lookingBehind, reclaimed;
    Rule* rules;
    const unsigned* ruleCount;
    void(__thiscall* CProcObjectMan__RemoveObject)(void*, CEntityItem*, CList*);
    SafetyHookMid prepareHook, addedHook;

    void Reset()
    {
        count = frame = burst = lead = rear = 0;
        lookingBehind = reclaimed = false;
        lastYaw = edgeYaw = effectMultiplier = 0;
        std::memset(residents, 0, sizeof residents);
    }

    Resident* Record(uintptr_t manager, const CEntityItem* item)
    {
        auto offset = reinterpret_cast<uintptr_t>(item) - (manager + 8);
        if (offset < NativeProcObjectCapacity * sizeof(CEntityItem))
            return &residents[offset / sizeof(CEntityItem)];
        offset = reinterpret_cast<uintptr_t>(item) - reinterpret_cast<uintptr_t>(extraProcObjects.data());
        if (offset < sizeof extraProcObjects)
            return &residents[NativeProcObjectCapacity + offset / sizeof(CEntityItem)];
        return nullptr;
    }

    uintptr_t Owner(const Request& r)
    {
        return r.triangle ? PlantFade::Read<uintptr_t>(r.triangle, 0x50) : 0;
    }

    uintptr_t RequestModel(const Request& r)
    {
        return r.rule && r.rule->model < 0x8000 && EntityLights::pModelInfos ? EntityLights::pModelInfos[r.rule->model] : 0;
    }

    bool IsPlant(uintptr_t info)
    {
        return info && IsSurfacePlant(*reinterpret_cast<const uint32_t*>(info + 0x3C));
    }

    template<bool Legacy> void Added(SafetyHookContext& regs)
    {
        // AddObject returns the list item in EAX. The loop retains a byte offset
        // into the pending array in EBX on CE and EBP on older executables.
        if (!regs.eax)
            return;
        auto* item = reinterpret_cast<CEntityItem*>(regs.eax);
        auto* record = Record(regs.esi, item);
        if (!record)
            return;
        record->entity = nullptr;
        const auto& queue = *reinterpret_cast<PendingProcObjects*>(regs.esi + PendingProcObjectsOffset);
        auto offset = Legacy ? regs.ebp : regs.ebx;
        if (offset >= queue.count * sizeof(Request))
            return;
        const auto& request = static_cast<Request*>(queue.entries)[offset / sizeof(Request)];
        if (IsPlant(RequestModel(request)))
            *record = {{request, Owner(request)}, item->entity, frame};
    }

    float DistanceSquared(const Request& r)
    {
        float x = r.x - eye[0], y = r.y - eye[1], z = r.z - eye[2];
        return x * x + y * y + z * z;
    }

    float Margin(const float* planes, const Request& r)
    {
        float m = FLT_MAX;
        for (int i = 0; i < 24; i += 4)
            m = std::min(m, planes[i] * r.x + planes[i + 1] * r.y + planes[i + 2] * r.z + planes[i + 3]);
        return m;
    }

    float Reach(const Request& r)
    {
        const auto info = RequestModel(r);
        if (!info)
            return 0;
        return *reinterpret_cast<const float*>(info + 0x2C) * effectMultiplier +
            PlantFade::FixedFadeWidth + (IsPlant(info) ? visibilityExtension : 0.0f);
    }

    // Removal entries survive until the end of this drain. A triangle slot
    // may already have been reused, even by the same collision owner.
    struct Removals
    {
        void** entries;
        uint16_t count;
    };

    void Retire(const Removals& removed)
    {
        static void* gone[PlantTriangleCapacity * 2];
        static unsigned stamps[PlantTriangleCapacity * 2];
        auto slot = [](void* t) { return ((reinterpret_cast<uintptr_t>(t) >> 3) * 2654435761u) >> 19; };
        auto find = [&](void* t)
        {
            auto i = slot(t);
            while (stamps[i] == frame && gone[i] != t)
                i = (i + 1) % std::size(gone);
            return i;
        };
        if (frame == 1)
            std::memset(stamps, 0, sizeof stamps);
        for (unsigned i = 0; i < removed.count; ++i)
        {
            auto t = removed.entries[2 * i];
            auto j = find(t);
            stamps[j] = frame;
            gone[j] = t;
        }
        unsigned kept = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            auto& w = waiting[i];
            if (stamps[find(w.request.triangle)] != frame && Owner(w.request) == w.owner)
                waiting[kept++] = w;
        }
        count = kept;
    }

    void Prepare(SafetyHookContext& regs)
    {
        const auto manager = regs.esi;
        auto& queue = *reinterpret_cast<PendingProcObjects*>(manager + PendingProcObjectsOffset);
        auto& free = *reinterpret_cast<CList*>(manager + ProcObjectFreeListOffset);
        auto& removed = *reinterpret_cast<const Removals*>(manager + 0x522C);
        if (!queue.entries || queue.capacity != ProcObjectCapacity || queue.count > queue.capacity ||
            free.count > ProcObjectCapacity || removed.count > PlantTriangleCapacity || (removed.count && !removed.entries))
        {
            Reset();
            return;
        }
        if (++frame == 0)
            frame = 1;
        Retire(removed);
        auto* entries = static_cast<Request*>(queue.entries);
        auto* viewport = static_cast<const uint8_t*>(*gameViewport);
        if (!viewport || !effectMultiplier || !EntityLights::pModelInfos)
        {
            while (count && queue.count < queue.capacity && queue.count < free.count)
                entries[queue.count++] = waiting[--count].request;
            return;
        }

        // The viewport manager's cached frustum drives ordinary prediction.
        // During look-behind its direction can lag the game viewport by one update.
        const auto* planes = reinterpret_cast<const float*>(static_cast<const uint8_t*>(gVpMan) + 0x360);
        const auto* live = reinterpret_cast<const float*>(viewport + 0x310);
        const auto* camera = reinterpret_cast<const float*>(viewport + 0x50);
        const float yaw = std::atan2(planes[1], planes[0]);
        const float turn = std::remainder(yaw - lastYaw, 6.2831853f);
        lastYaw = yaw;
        bool behind = CutsceneCuts::IsLookingBehind();
        const bool edge = behind != lookingBehind;
        lookingBehind = behind;
        if (edge)
        {
            edgeYaw = yaw;
            lead = 2;
            rear = 3;
        }
        else if (rear)
            --rear;
        if (lead && std::abs(std::remainder(yaw - edgeYaw, 6.2831853f)) > 1.1f)
            lead = 0;
        const bool mirror = lead != 0;
        if (lead)
            --lead;
        if (edge || std::abs(turn) > 1.1f)
            burst = 5;
        else if (burst)
            --burst;
        const bool sweep = !burst && std::abs(turn) > .025f && std::abs(turn) < .35f;
        const unsigned limit = burst ? 1280 : sweep ? 448 : 256;

        unsigned keep = 0;
        for (unsigned i = 0; i < queue.count; ++i)
        {
            const auto& r = entries[i];
            const auto owner = Owner(r);
            if (owner && count < MaxWaiting && Reach(r) > 0)
                waiting[count++] = {r, owner};
            else
                entries[keep++] = r;
        }
        if (!count)
            return;

        float delta = 0, dot = 0, liveDot = 0;
        for (int i = 0; i < 3; ++i)
        {
            float d = camera[12 + i] - eye[i];
            delta += d * d;
            dot -= camera[8 + i] * planes[i];
            liveDot -= camera[8 + i] * live[i];
        }
        const bool aligned = delta < .0001f && (dot > .99f || (mirror && dot < -.5f)) && (!mirror || liveDot > .99f);
        ShadowCuts::ScopedPlantView view(aligned ? viewport : nullptr);
        auto blocked = [&](const Request& r)
        {
            const auto info = RequestModel(r);
            if (!info)
                return false;
            // Enclose all orientations and up to double scale around the placement point.
            auto b = reinterpret_cast<const float*>(info + 16);
            float radius = 2 * (b[3] + std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2])) + .25f;
            return radius > 0 && radius < 12 && view.IsOccluded(&r, radius);
        };
        const float cs = std::cos(2 * turn), sn = std::sin(2 * turn);
        const float c = std::cos(turn), s = std::sin(turn);
        auto projected = [&](Request r, float cosine, float sine)
        {
            float x = r.x - eye[0], y = r.y - eye[1];
            r.x = eye[0] + cosine * x + sine * y;
            r.y = eye[1] - sine * x + cosine * y;
            return Margin(planes, r);
        };
        auto focus = [&](const Request& r) { return mirror ? projected(r, -1, 0) : Margin(planes, r); };
        auto canHide = [&](const Request& r)
        {
            return (!mirror || (aligned && dot < -.5f && Margin(live, r) >= 0)) && blocked(r);
        };

        // Rank current and incoming clumps before speculative work. Never use
        // outgoing occluders to veto a predicted rear-view request.
        unsigned ready = 0, important = 0, close = 0, rotatingDemand = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            auto& w = waiting[i];
            auto& r = w.request;
            float d = DistanceSquared(r);
            float reach = Reach(r);
            if (d > (reach + PlantFade::MinimumMargin) * (reach + PlantFade::MinimumMargin))
                continue;
            float m = Margin(planes, r);
            if (d > 144 && m < -18 && !(std::abs(turn) < .4f && projected(r, cs, sn) >= -18) &&
                !(rear && projected(r, -1, 0) >= -26))
                continue;
            float edgeDistance = mirror ? focus(r) : m;
            bool nearView = edgeDistance >= -3 && d < reach * reach;
            if (burst && !nearView && edgeDistance < -12 && d > 144)
                continue;
            float next = sweep ? projected(r, c, s) : m;
            bool incoming = sweep && next >= 0 && m < 0 && d < reach * reach;
            if ((nearView || incoming) && d > 900 && canHide(r))
                continue;
            important += nearView || incoming;
            close += (nearView || incoming) && d < 1600;
            float score = d;
            if (sweep)
            {
                if (!(m >= 0 && nearView) && !incoming)
                    score += nearView ? 6000 : 20000;
                if (incoming)
                    score += 800;
                if (next < 0 && m > 0 && d > 1600)
                    score += 1200;
            }
            else
            {
                if (!nearView)
                    score += 20000;
                if (d > 1600)
                    score += 6000;
                if (edgeDistance < 0)
                    score += 3500;
                if (d > 3600)
                    score += 1500;
                if (!burst && m >= -3 && d <= reach * reach && !(d > 1600 && m < 0 && projected(r, cs, sn) < m))
                    ++rotatingDemand;
            }
            order[ready++] = {i, score};
        }

        // Recycle distant clumps first. Use the second pass only for immediate
        // demand, and never remove a plant within 12 units of the camera.
        unsigned target = keep + (!burst && !sweep && std::abs(turn) > .025f ? rotatingDemand : important);
        unsigned released = 0;
        auto needSpace = [&] { return free.count < target && released < limit && count < MaxWaiting; };
        for (unsigned pass = 0; pass < 2 && needSpace(); ++pass)
        {
            if (pass && !sweep && free.count >= keep + close)
                break;
            unsigned visited = 0;
            for (unsigned i = 0; i < *ruleCount && visited < ProcObjectCapacity && needSpace(); ++i)
            {
                auto& list = rules[i].list;
                for (auto* link = list.head; link && visited < ProcObjectCapacity && needSpace();)
                {
                    ++visited;
                    auto* item = reinterpret_cast<CEntityItem*>(link);
                    link = link->next;
                    if (!item->entity || !item->triangle || item->sourceEntity)
                        continue;
                    auto* state = Record(manager, item);
                    if (!state || state->entity != item->entity)
                        continue;
                    const auto& placement = state->placement;
                    const auto& r = placement.request;
                    if (r.rule != rules + i || r.triangle != item->triangle || !placement.owner || Owner(r) != placement.owner)
                        continue;
                    auto* e = item->entity;
                    if ((PlantFade::Read<uint32_t>(e, 40) & 0x3C0) != 64 || PlantFade::Read<uintptr_t>(e, 76) ||
                        PlantFade::Read<uint8_t>(e, 97) || !(PlantFade::Read<uint32_t>(e, 36) & 0x200000))
                        continue;
                    float m = focus(r), d = DistanceSquared(r);
                    if (m >= -3)
                        state->lastSeen = frame;
                    if (d < 144 || (pass == 0) != (d >= 900))
                        continue;
                    if (mirror && aligned && Margin(live, r) >= -3 && (d <= 900 || !blocked(r)))
                        continue;
                    // Native requests and clumps inside 40 units take precedence even over visible plants beyond 50.
                    if (!(keep + close > free.count && d > 2500))
                    {
                        if (m >= (sweep ? -2.5f : -3.f))
                        {
                            if (d <= 900 || !canHide(r))
                                continue;
                        }
                        else if (sweep)
                        {
                            float next = projected(r, c, s);
                            if (next > m && next > -8)
                                continue;
                        }
                        else if (!burst && frame - state->lastSeen < 4 && keep + close <= free.count)
                            continue;
                    }
                    waiting[count++] = placement;
                    state->entity = nullptr;
                    // Match ProcessTriangleRemoved before returning the node to its pool.
                    item->triangle = nullptr;
                    CProcObjectMan__RemoveObject(reinterpret_cast<void*>(manager), item, &list);
                    ++released;
                }
            }
        }
        reclaimed = released != 0;

        // Reserve space for effect children and newly arriving visible clumps.
        constexpr unsigned Reserve = 150;
        const auto available = std::min<unsigned>(queue.capacity, free.count);
        unsigned room = available > keep ? available - keep : 0;
        unsigned take = std::min({ready, room, std::max(important, room > Reserve ? room - Reserve : 0u)});
        if (take && take < ready)
            std::nth_element(order, order + take, order + ready,
                [](const Priority& a, const Priority& b) { return a.score < b.score; });
        for (unsigned i = 0; i < take; ++i)
        {
            auto& w = waiting[order[i].index];
            entries[keep++] = w.request;
            w.owner = 0;
        }
        unsigned out = 0;
        for (unsigned i = 0; i < count; ++i)
            if (waiting[i].owner)
                waiting[out++] = waiting[i];
        count = out;
        queue.count = static_cast<uint16_t>(keep);
    }

    const uint8_t* specialPass;
    const uint8_t* capture;
    const uint32_t* shadowMask;
    void(__cdecl* CRenderer__AddEntityToPVS)(uintptr_t, float);

    bool SkipPlant(uintptr_t entity)
    {
        const auto* e = reinterpret_cast<const void*>(entity);
        auto flags = PlantFade::Read<uint32_t>(e, 36);
        if (!(flags & 0x200000) || (flags & 0x8800000))
            return false;
        auto bits = PlantFade::Read<uint32_t>(e, 8);
        auto mask = bits & ~PlantFade::Read<uint32_t>(e, 12);
        if (mask && (!(flags & 0x10000) || (mask & ~*shadowMask)))
            return false;
        if ((bits & 0xFF000000) || specialPass[0] || specialPass[1] || *capture || !ProcObjectSlot(entity).extendRange)
            return false;
        auto kind = PlantFade::Read<uint32_t>(e, 40);
        if ((kind & 0x83D0) != 64 || PlantFade::Read<uintptr_t>(e, 76) || PlantFade::Read<uint8_t>(e, 97) ||
            PlantFade::Read<uint8_t>(e, 65) != 2 || !PlantFade::Read<uintptr_t>(e, 52) ||
            ((PlantFade::Read<uint32_t>(e, 84) | PlantFade::Read<uint32_t>(e, 88)) & 0xFFFFFF))
            return false;
        auto model = EntityLights::ModelInfo(entity);
        return model && (*reinterpret_cast<const uint32_t*>(model + 64) & 8);
    }

    void __cdecl AddVisibleEntity(uintptr_t entity, float distance)
    {
        // ScanSectorList has completed clipping and occlusion. Only discard
        // plants with no surviving phase after the native no-shadow mask.
        if (!SkipPlant(entity))
            CRenderer__AddEntityToPVS(entity, distance);
    }

    template<bool Legacy> bool Install()
    {
        hook::pattern drain(Legacy ?
            "66 39 AE 28 52 00 00 89 6C 24 0C 76 5B 53" :
            "33 C0 33 FF 66 3B 86 28 52 00 00 73 49 53 55");
        hook::pattern added(Legacy ?
            "85 C0 74 03 89 58 0C 8B 44 24 10 0F B7 8E 28 52 00 00" :
            "85 C0 74 03 89 68 0C 0F B7 86 28 52 00 00 47 83 C3 20");
        hook::pattern removed(Legacy ?
            "39 8E ? ? ? ? 75 55 57 3B 1D ? ? ? ? 7D 4B 8B 86 ? ? ? ? 85 C0 74 2B" :
            "39 86 ? ? ? ? 75 60 55 8B 6C 24 18 57 3B 1D ? ? ? ? 7D 50 8B 86 ? ? ? ? 85 C0 74 2B");
        hook::pattern scan(Legacy ?
            "E8 ? ? ? ? D9 44 24 44 83 C4 18 D9 1C 24 56 E8 ? ? ? ? 8B 7C 24 24" :
            "E8 ? ? ? ? F3 0F 10 44 24 44 83 C4 18 F3 0F 11 04 24 56 E8 ? ? ? ? 83");
        hook::pattern alphaPass(Legacy ?
            "8B 15 ? ? ? ? F7 D2 23 FA 89 7D 08 A9 00 00 00 08" :
            "A1 ? ? ? ? F7 D0 23 C8 8B 46 24 89 4C 24 28 A9 00 00 00 08");
        hook::pattern finish(Legacy ?
            "80 3D ? ? ? ? 00 75 51 B9 ? ? ? ? E8 ? ? ? ? 8B 15 ? ? ? ? 52 E8" :
            "80 3D ? ? ? ? 00 75 4E B9 ? ? ? ? E8 ? ? ? ? FF 35 ? ? ? ? E8");
        if (drain.size() != 1 || added.size() != 1 || removed.size() != 1 || scan.size() != 1 ||
            alphaPass.size() != 1 || finish.size() != 1)
            return false;

        auto* after = added.get_first<uint8_t>();
        if (after != drain.get_first<uint8_t>(Legacy ? 0x45 : 0x3E) || after[-5] != 0xE8)
            return false;
        // ProcessTriangleRemoved walks the per-rule lists and calls RemoveObject.
        rules = *removed.get_first<Rule*>(2);
        ruleCount = *removed.get_first<const unsigned*>(Legacy ? 11 : 16);
        auto* remove = removed.get_first<uint8_t>(Legacy ? 0x37 : 0x3C);
        if (*remove != 0xE8 || reinterpret_cast<const void*>(ruleCount + 1) != rules ||
            *removed.get_first<CListItem**>(Legacy ? 19 : 24) != &rules->list.head)
            return false;
        CProcObjectMan__RemoveObject = reinterpret_cast<decltype(CProcObjectMan__RemoveObject)>(
            injector::GetBranchDestination(remove).as_int());

        auto* call = scan.get_first<uint8_t>(Legacy ? 16 : 20);
        auto* target = reinterpret_cast<uint8_t*>(injector::GetBranchDestination(call).as_int());
        auto* test = target + 0x23;
        specialPass = *finish.get_first<const uint8_t*>(2);
        auto* second = finish.get_first<uint8_t>() - (Legacy ? 0x2E : 0x2D);
        if (std::memcmp(test, "\x80\x3D", 2) || std::memcmp(test + 6, "\x00\x74\x18", 3) ||
            std::memcmp(second, "\x80\x3D", 2) || *reinterpret_cast<const uint8_t**>(second + 2) != specialPass + 1)
            return false;
        capture = *reinterpret_cast<const uint8_t**>(test + 2);
        shadowMask = *alphaPass.get_first<const uint32_t*>(Legacy ? 2 : 1);
        CRenderer__AddEntityToPVS = reinterpret_cast<decltype(CRenderer__AddEntityToPVS)>(target);

        addedHook = safetyhook::create_mid(after, Added<Legacy>);
        if (!addedHook)
            return false;
        prepareHook = safetyhook::create_mid(drain.get_first(), Prepare);
        if (!prepareHook)
        {
            addedHook.reset();
            return false;
        }
        injector::MakeCALL(call, AddVisibleEntity, true);
        return true;
    }
}
