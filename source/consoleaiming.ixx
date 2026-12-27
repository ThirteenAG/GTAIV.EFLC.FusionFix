module;

#include <common.hxx>
#include <atomic>
#include <numbers>
#include <optional>

export module consoleaiming;

import common;
import comvars;
import settings;

static bool legacy = false;

// PC updates the gun pose again at the end of CCamAimWeapon::Process. Keep those updates for
// aiming and collision, but draw the upper body and equipped rifle one console frame behind.
namespace UpperBody
{
    using rage::Matrix44;
    using rage::Vector3;
    using rage::Vector4;

    bool Near(Vector3 a, Vector3 b, float radius)
    {
        return (a - b).Magnitude() < radius;
    }

    struct YawHistory
    {
        struct Sample
        {
            float yaw, dt;
        };

        Sample samples[64];
        unsigned head = 0, count = 0;

        std::optional<float> Update(float yaw, float dt)
        {
            constexpr float turn = 2.0f * std::numbers::pi_v<float>;
            constexpr float limit = turn / 12.0f;
            if (!std::isfinite(yaw) || !(dt > 0.0f && dt <= 0.08f))
            {
                count = 0;
                return {};
            }

            if (count && fabsf(remainderf(yaw - samples[head].yaw, turn)) > limit)
                count = 0;

            head = (head + 1) % std::size(samples);
            samples[head] = { yaw, dt };
            if (count < std::size(samples))
                ++count;

            // Interpolate across the yaw wrap, using scaled game time even in slow motion.
            double remaining = 1.0 / 30.0;
            for (unsigned i = 1, index = head; i < count; ++i)
            {
                const auto& newer = samples[index];
                index = (index + std::size(samples) - 1) % std::size(samples);
                if (remaining <= newer.dt)
                {
                    const float arc = remainderf(samples[index].yaw - newer.yaw, turn);
                    const float delta = remainderf(newer.yaw - yaw + arc * static_cast<float>(remaining / newer.dt), turn);
                    if (fabsf(delta) <= limit)
                        return delta;

                    count = 0;
                    break;
                }
                remaining -= newer.dt;
            }
            return {};
        }
    };

    struct Pose
    {
        Vector3 spine, hand;
        float c, s;

        void Rotate(float& x, float& y) const
        {
            const float oldX = x;
            x = c * x - s * y;
            y = s * oldX + c * y;
        }

        Vector3 RotatePoint(Vector3 point) const
        {
            point -= spine;
            Rotate(point.x, point.y);
            return point + spine;
        }

        bool RotateBones(uint8_t* dest, const uint8_t* src, unsigned size, bool rifle) const
        {
            // grmMatrixSet::Update stores three transposed float4 rows per bone relative
            // to a shared origin. ComputeSize can include a further 32 bytes at the end.
            const auto count = *(const unsigned*)src;
            if (rifle ? (count != 6 && count != 7) : count != 90)
                return false;

            const auto bytes = 32 + count * 48;
            auto pivot = spine - *(const Vector3*)(src + 16);
            if ((size != bytes && size != bytes + 32) || !(pivot.Magnitude() < (rifle ? 3.0f : 2.5f)))
                return false;

            memcpy(dest, src, size);
            for (unsigned i = rifle ? 0 : 13; i < count; ++i)
            {
                auto rows = (float*)(dest + 32 + i * 48);
                for (int j = 0; j < 12; ++j)
                {
                    if (!(fabsf(rows[j]) <= 32.0f))
                        return false;
                }

                rows[3] -= pivot.x;
                rows[7] -= pivot.y;
                for (int j = 0; j < 4; ++j)
                    Rotate(rows[j], rows[j + 4]);
                rows[3] += pivot.x;
                rows[7] += pivot.y;
            }
            return true;
        }
    };

    struct Command
    {
        uintptr_t address;
        unsigned id, size, mode, model;
        bool drawn;

        bool operator==(const Command&) const = default;
    };

    struct DrawPair
    {
        Command player, rifle;
        Pose pose;
        bool rejected;
        alignas(16) uint8_t bodyBones[64 + 90 * 48];
        alignas(16) uint8_t weaponBones[64 + 7 * 48];
    };

    // Draw commands are deferred and their storage is recycled. Keep the private
    // palettes alive beyond the frames searched by the render thread.
    struct Frame
    {
        uintptr_t ped, object, weapon;
        DWORD time;
        unsigned number;
        float c, s;
        unsigned count;
        DrawPair pairs[16];
    };

    Frame frames[12];
    unsigned current;
    std::mutex drawMutex;
    std::atomic<uintptr_t> localPed, localObject;
    std::atomic<DWORD> lastSubmit;
    YawHistory history;

    struct Effect
    {
        uintptr_t ped, object;
        DWORD time;
        Pose pose;
    } effect;

    thread_local uintptr_t camera, aimingPed;

    void BeginCamera(SafetyHookContext& regs)
    {
        camera = regs.ecx;
        aimingPed = 0;
        localPed = localObject = 0;
    }

    void CheckFreeAim(SafetyHookContext& regs)
    {
        static auto animation = FusionFixSettings.GetRef("PREF_CONSOLEAIMANIMATION");
        if (!animation || !animation->get())
            return;

        // CCamAimWeapon::Process passes control, vehicle and ped to AimFree.
        // The cover result is at ESP+0x98 on legacy builds and ESP+0xF4 on CE.
        const auto control = *(uintptr_t*)regs.esp;
        const auto ped = *(uintptr_t*)(regs.esp + 8);
        if (regs.ecx != camera || !control || !ped || ped != CPlayer::getLocalPlayerPed()
            || *(uintptr_t*)(regs.esp + 4) || *(uint8_t*)(regs.esp + (legacy ? 0x98 : 0xF4))
            || (*(uint8_t*)(ped + 0x26C) & 4) || *(uintptr_t*)(ped + (legacy ? 0x3A8 : 0x398))
            || *(uint8_t*)(control + 0x3289) || *(uint8_t*)(control + 0x328D))
            return;

        aimingPed = ped;
    }

    void SampleCamera(SafetyHookContext& regs)
    {
        // Read the final camera direction once, whichever PointGunAtPosition call runs first.
        const auto ped = aimingPed;
        if (!ped || (legacy ? regs.ebx : regs.esi) != ped || (legacy ? regs.esi : regs.edi) != camera
            || regs.ecx != ped + (legacy ? 0xBC0 : 0xBB0))
            return;

        aimingPed = 0;

        // CPedWeaponMgr::GetWeaponUsable checks the weapon against the current slot.
        const auto manager = ped + 0x2B0;
        const auto object = *(uintptr_t*)(manager + (legacy ? 0x2C : 0x14));
        if (!object || *(unsigned*)(manager + (legacy ? 0x18 : 0)) >= 12 || *(uintptr_t*)(object + 0x1BC) != ped
            || (*(uint8_t*)(object + 0x1E2) & 0xF) != 11)
            return;

        const auto weapon = CWeaponData::getWeaponData(manager, 0);
        if (!weapon || weapon != *(uintptr_t*)(object + 0x25C))
            return;

        const auto type = *(unsigned*)(weapon + 0x18);
        if (type != 14 && type != 15) // AK-47 and M4
            return;

        const auto yaw = ((Vector3*)(camera + 0x20))->Heading();
        const auto now = GetTickCount();
        const auto number = *CTimer::m_frameCount;
        std::lock_guard lock(drawMutex);
        const auto& prev = frames[current];
        if (prev.ped != ped || prev.object != object || prev.weapon != weapon || number != prev.number + 1 || now - prev.time > 80)
            history.count = 0;

        const auto delta = history.Update(yaw, *CTimer::fTimeStep);
        current = (current + 1) % std::size(frames);
        auto& frame = frames[current];
        frame.count = 0;
        frame.number = number;
        frame.time = now;
        frame.ped = ped;
        frame.object = object;
        frame.weapon = weapon;
        if (!delta)
        {
            effect = {};
            return;
        }

        frame.c = cosf(*delta);
        frame.s = sinf(*delta);
        localPed = ped;
        localObject = object;
    }

    thread_local const Matrix44* playerBones;

    void GetPlayerBones(SafetyHookContext& regs)
    {
        // CDrawPlayerDC's third argument is the live skeleton. Check the stock layout
        // before treating all bones from Spine1 (13) onward as the upper body.
        playerBones = nullptr;
        const auto ped = legacy ? regs.esi : regs.ebx;
        if (!ped || ped != localPed)
            return;

        const auto skeleton = *(uintptr_t*)(regs.esp + 8);
        if (!skeleton || *(unsigned*)(skeleton + 0x10) != 90)
            return;

        const auto data = *(uintptr_t*)(skeleton + 4);
        if (!data || *(uint16_t*)(data + 0x14) != 90)
            return;

        const auto bones = *(uintptr_t*)data;
        const auto matches = [bones](unsigned index, uint16_t tag)
        {
            const auto bone = bones + index * 0xE0;
            return *(uint16_t*)(bone + 0x14) == index && *(uint16_t*)(bone + 0x16) == tag;
        };
        if (bones && matches(12, 0x4B2) && matches(13, 0x4B3) && matches(15, 0x36A1)
            && matches(47, 0x4C3) && matches(71, 0x4D0) && matches(89, 0x3E01))
            playerBones = *(Matrix44**)(skeleton + 0x14);
    }

    bool ReadCommand(uintptr_t address, bool rifle, Command& cmd)
    {
        const auto size = *(unsigned*)(address + (rifle ? 0x14 : 0x398));
        if (rifle ? (size != 320 && size != 352 && size != 368 && size != 400) : (size != 4352 && size != 4384))
            return false;

        // CBaseDC::Init changes the high bits of the command ordinal after submission.
        cmd = { address, *(unsigned*)(address + 4) & 0x3FFF, size, *(unsigned*)(address + (rifle ? 0x1C : 0x3A0)), *(uint16_t*)(address + 8) };
        return true;
    }

    void Submit(uintptr_t address, uintptr_t entity, bool rifle)
    {
        if (!address || !entity || entity != (rifle ? localObject.load() : localPed.load()))
            return;

        // On legacy builds the fragment and skinned command paths join before CBaseDC::Init.
        if (legacy && rifle && (*(unsigned*)(entity + 0x24) & 0x04000000))
            return;

        Command cmd;
        if (!ReadCommand(address, rifle, cmd) || cmd.model != *(uint16_t*)(entity + 0x2E))
            return;

        std::lock_guard lock(drawMutex);
        auto& frame = frames[current];
        if (entity != (rifle ? frame.object : frame.ped) || GetTickCount() - frame.time > 100)
            return;

        Pose pose;
        if (!rifle)
        {
            if (!playerBones)
                return;

            pose = { playerBones[13].pos, playerBones[71].pos, frame.c, frame.s };
            if (!Near(playerBones[0].pos, {}, 100000.0f) || !Near(pose.spine, playerBones[0].pos, 2.5f)
                || !Near(pose.hand, pose.spine, 2.5f) || !Near(playerBones[47].pos, pose.spine, 2.5f))
                return;
        }

        // Multiple views can use the same mode. Pair them in submission order.
        for (unsigned i = 0; i <= frame.count && i < std::size(frame.pairs); ++i)
        {
            auto& pair = frame.pairs[i];
            if (i == frame.count)
            {
                ++frame.count;
                pair.player = pair.rifle = {};
                pair.rejected = false;
            }

            auto& slot = rifle ? pair.rifle : pair.player;
            auto& other = rifle ? pair.player : pair.rifle;
            if (pair.rejected || slot.address || (other.address && other.mode != cmd.mode))
                continue;

            lastSubmit = frame.time;
            slot = cmd;
            if (!rifle)
                pair.pose = pose;
            return;
        }
    }

    void Draw(SafetyHookContext& regs, uintptr_t address, bool rifle)
    {
        const auto submitted = lastSubmit.load();
        if (!submitted || !regs.eax)
            return;

        const auto now = GetTickCount();
        Command cmd;
        if (now - submitted > 150 || !ReadCommand(address, rifle, cmd))
            return;

        std::lock_guard lock(drawMutex);
        for (unsigned age = 0; age < std::size(frames) / 2; ++age)
        {
            auto& frame = frames[(current + std::size(frames) - age) % std::size(frames)];
            if (now - frame.time > 150)
                continue;

            for (unsigned i = 0; i < frame.count; ++i)
            {
                auto& pair = frame.pairs[i];
                auto& slot = rifle ? pair.rifle : pair.player;
                auto& other = rifle ? pair.player : pair.rifle;
                if (slot.address != address || slot.id != cmd.id)
                    continue;
                if (pair.rejected || slot.drawn)
                    return;

                // Redirect only the result of InitSkelWithData. CopyOffMatrixSet can
                // share its source with other views and with the command stream.
                auto dest = rifle ? pair.weaponBones : pair.bodyBones;
                const bool rotate = pair.pose.s != 0.0f;
                if (!other.address || slot != cmd || (rotate && !pair.pose.RotateBones(dest, (const uint8_t*)regs.eax, cmd.size, rifle)))
                {
                    pair.rejected = true;
                    return;
                }

                if (rotate)
                    regs.eax = (uintptr_t)dest;
                slot.drawn = true;
                if (other.drawn)
                    effect = { frame.ped, frame.object, frame.time, pair.pose };
                return;
            }
        }
    }

    // Use the most recently drawn pair for weapon effects. Leave the live attachment,
    // clip recording data and the original shot vectors alone.
    bool GetEffect(uintptr_t ped, uintptr_t object, Pose& pose)
    {
        if (!localPed)
            return false;

        std::lock_guard lock(drawMutex);
        if (effect.pose.s == 0.0f || (ped && ped != effect.ped) || (object && object != effect.object)
            || localPed != effect.ped || localObject != effect.object || GetTickCount() - effect.time >= 80)
            return false;

        pose = effect.pose;
        return true;
    }

    alignas(16) thread_local Matrix44 flash, shell;
    thread_local uintptr_t flashObject;

    void MuzzleFlash(SafetyHookContext& regs)
    {
        flashObject = 0;
        Pose pose;
        const auto ped = *(uintptr_t*)(regs.ebp + 0x10);
        if (!ped || !regs.edi || !GetEffect(ped, regs.edi, pose))
            return;

        // The particle keeps its owner's matrix pointer. Rotate the local offset
        // in world space and project it back onto the same weapon axes.
        const auto owner = legacy ? (const Matrix44*)regs.ebx : *(const Matrix44**)(regs.esp + 0x20);
        if (!owner || owner != *(Matrix44**)(regs.edi + 0x20) || !Near(owner->pos, pose.hand, 2.0f))
            return;

        auto& matrix = *(Matrix44**)regs.esp;
        flash = *matrix;
        for (auto row : { &flash.right, &flash.up, &flash.at, &flash.pos })
        {
            Vector3 world = owner->right * row->x + owner->up * row->y + owner->at * row->z;
            if (row == &flash.pos)
                world = pose.RotatePoint(world + owner->pos) - Vector3(owner->pos);
            else
                pose.Rotate(world.x, world.y);

            const auto dot = [world](const Vector4& axis)
            {
                return world.x * axis.x + world.y * axis.y + world.z * axis.z;
            };
            row->x = dot(owner->right);
            row->y = dot(owner->up);
            row->z = dot(owner->at);
            if (!(fabsf(row->x) < 4.0f && fabsf(row->y) < 4.0f && fabsf(row->z) < 4.0f))
                return;
        }
        matrix = &flash;
        flashObject = regs.edi;
    }

    void MuzzleLight(SafetyHookContext& regs)
    {
        if (flashObject && flashObject == regs.edi)
            *(Matrix44**)regs.esp = &flash;
        flashObject = 0;
    }

    void Gunshell(SafetyHookContext& regs)
    {
        Pose pose;
        const auto object = *(uintptr_t*)(regs.ebp + 0xC);
        if (!object || !GetEffect(0, object, pose))
            return;

        auto& matrix = *(Matrix44**)regs.esp;
        shell = *matrix;
        if (!Near(shell.pos, pose.hand, 2.0f))
            return;

        for (auto row : { &shell.right, &shell.up, &shell.at })
            pose.Rotate(row->x, row->y);
        const auto pos = pose.RotatePoint(shell.pos);
        shell.pos.x = pos.x;
        shell.pos.y = pos.y;
        matrix = &shell;
    }

    alignas(16) thread_local Vector4 traceStart, traceDirection;
    thread_local float traceLength;

    void BulletTrace(SafetyHookContext& regs)
    {
        traceLength = 0.0f;
        Pose pose;
        const auto ped = *(uintptr_t*)(regs.ebp + 0x10);
        if (!ped || !GetEffect(ped, 0, pose))
            return;

        // TriggerFxBulletTrace has already created the particle. Redirect only
        // CreateMatFromVecZ's start and direction, retaining the original endpoint.
        const auto start = *(const Vector3**)(regs.esp + 4);
        const auto end = *(const Vector3**)(regs.ebp + 0xC);
        if (!Near(*start, pose.hand, 3.0f))
            return;

        const auto origin = pose.RotatePoint(*start);
        auto direction = *end - origin;
        const float length = direction.Magnitude();
        if (!(length > 0.1f && length < 5000.0f))
            return;

        traceStart = origin;
        traceDirection = direction / length;
        traceLength = length;
        *(Vector4**)(regs.esp + 4) = &traceStart;
        *(Vector4**)(regs.esp + 8) = &traceDirection;
    }

    void SetTraceLength(SafetyHookContext& regs)
    {
        if (traceLength)
            *(float*)regs.esp = traceLength;
        traceLength = 0.0f;
    }

    void Install()
    {
        struct Hook
        {
            safetyhook::MidHookFn callback;
            const char* pattern;
            int offset;
            const char* legacyPattern;
            int legacyOffset;
        };

        constexpr auto player = "FF B3 98 0E 00 00 56 E8 ? ? ? ? 50";
        constexpr auto legacyPlayer = "8B 86 A8 0E 00 00 50 57 8B CB E8 ? ? ? ? E9";
        const Hook hooks[] =
        {
            // CPed and CDynamicEntity::AddToDrawListBuckets
            { GetPlayerBones, player, 7, legacyPlayer, 10 },
            { [](SafetyHookContext& regs) { Submit(regs.eax, legacy ? regs.esi : regs.ebx, false); }, player, 12, legacyPlayer, 15 },
            { [](SafetyHookContext& regs) { Submit(legacy ? regs.edi : regs.eax, regs.esi, true); },
              "50 E8 ? ? ? ? 83 C4 04 8B F8 8B 4E 34", 0, "50 57 8B CB E8 ? ? ? ? 8B F8 EB 02 33 FF 8B CF E8", 15 },
            // CDrawPlayerDC and CDrawSkinnedEntityDC::ExecuteCommand
            { [](SafetyHookContext& regs) { Draw(regs, regs.esi, false); },
              "FF 76 14 8D 4E 20 FF B6 A0 03 00 00", 0, "8B 4E 14 8B 96 A0 03 00 00 51 8B 8E 90 03 00 00", 0 },
            { [](SafetyHookContext& regs) { Draw(regs, legacy ? regs.esi : regs.edi, true); },
              "8B D8 8B 47 1C 8B C8 D1 E9 83 C4 18 F6 C1 01", 0, "8B 4E 1C 8B D1 D1 EA 83 C4 18 F6 C2 01 8B 17", 0 },
            // CWeaponFx::TriggerFxMuzzleFlash, TriggerFxGunshell and TriggerFxBulletTrace
            { MuzzleFlash, "E8 ? ? ? ? 6A 00 57 FF 74 24 18", 0, "8D 54 24 50 52 8B CE E8 ? ? ? ? 6A 00 57 56", 7 },
            { MuzzleLight, "E8 ? ? ? ? F3 0F 10 44 24 18 6A 00 6A 00", 0, "E8 ? ? ? ? D9 EE A1 ? ? ? ? 6A 00 0F 57 C0 6A 00", 0 },
            { Gunshell, "E8 ? ? ? ? 8B 75 10 8B 4C 24 0C 8B 06", 0, "E8 ? ? ? ? 8B 7D 10 D9 07 8B CE", 0 },
            { BulletTrace, "FF 75 08 8D 44 24 2C 50 E8 ? ? ? ? 83 C4 10", 8, "51 8D 54 24 28 53 52 E8 ? ? ? ? 83 C4 10 8D 44 24 20 50 8B CE", 7 },
            { SetTraceLength, "E8 ? ? ? ? 80 7D 14 00 51 8B CE", 0, "E8 ? ? ? ? 8B 5D 14 84 DB 51 8B CE", 0 },
            // CCamAimWeapon::Process
            { SampleCamera, "E8 ? ? ? ? F3 0F 10 84 24 3C 01 00 00 E8 ? ? ? ?", 0,
              "52 8D 8B C0 0B 00 00 E8 ? ? ? ? F3 0F 5A 84 24 EC 00 00 00", 7 },
            { SampleCamera, "E8 ? ? ? ? 80 7C 24 6C 00 74 ? F3 0F 10 05 ? ? ? ?", 0,
              "50 8D 8B C0 0B 00 00 E8 ? ? ? ? 80 7C 24 50 00 74 ?", 7 },
            { CheckFreeAim, "56 53 FF B4 24 EC 00 00 00 E8 ? ? ? ? F3 0F 10 87 1C 02 00 00", 9,
              "53 51 52 8B CE E8 ? ? ? ? D9 86 1C 02 00 00 80 A6 A8 01 00 00 F3", 5 },
            { BeginCamera, "55 8B EC 83 E4 F0 81 EC A4 01 00 00 53 56 57 8B F9 C6 87 C4 02 00 00 00", 0,
              "55 8B EC 83 E4 F0 81 EC 44 01 00 00 53 56 8B F1 C6 86 C4 02 00 00 00", 0 },
        };

        // Only start sampling once the entire draw and effects path is available.
        std::array<SafetyHookMid, std::size(hooks)> pending;
        for (size_t i = 0; i < pending.size(); ++i)
        {
            const auto& hook = hooks[i];
            auto pattern = find_pattern<2>(legacy ? hook.legacyPattern : hook.pattern);
            if (pattern.size() != 1)
                return;

            auto address = pattern.get_first(legacy ? hook.legacyOffset : hook.offset);
            pending[i] = safetyhook::create_mid(address, hook.callback, SafetyHookMid::StartDisabled);
            if (!pending[i])
                return;
        }
        for (auto& hook : pending)
        {
            if (!hook.enable())
                return;
        }
        static auto installed = std::move(pending);
    }
}

// The PC version of CCamAimWeapon::AimFree lost the console's stick response curve and rate smoothing for controller
// free aim. The camera still has the rate fields (+0x220, +0x224), they're just never written there.
class ConsoleAiming
{
public:
    ConsoleAiming()
    {
        FusionFix::onInitEventAsync() += []()
        {
            auto pattern = hook::pattern("F3 0F 11 54 24 18 F3 0F 11 54 24 1C F3 0F 11 4C 24 10 84 C0");
            if (pattern.empty()) // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            {
                legacy = true;
                pattern = hook::pattern("F3 0F 11 4C 24 14 F3 0F 11 44 24 10 74");
            }
            static auto CCamAimWeapon__AimFree_SmoothHook = safetyhook::create_mid(pattern.get_first(), [](SafetyHookContext& regs)
            {
                auto& pitchRate = *(float*)(regs.esi + 0x220);
                auto& yawRate = *(float*)(regs.esi + 0x224);
                // CControl: mouse input
                if (*(uint8_t*)(regs.edi + 0x3289))
                {
                    pitchRate = yawRate = 0.0f;
                    return;
                }

                auto& yaw = legacy ? regs.xmm1.f32[0] : regs.xmm2.f32[0];
                auto& pitch = legacy ? regs.xmm0.f32[0] : regs.xmm1.f32[0];
                // The rate keeps 30% per 1/50 s of game time
                const float retention = powf(0.3f, 50.0f * *CTimer::fTimeStep);
                const float response = 1.0f - retention;
                yaw = yawRate = yawRate * retention + yaw * response;
                pitch = pitchRate = pitchRate * retention + pitch * response;
            });

            pattern = hook::pattern("80 BF 8D 32 00 00 00 A1");
            static auto CCamAimWeapon__AimFree_ShapeHook = safetyhook::create_mid(pattern.get_first(), [](SafetyHookContext& regs)
            {
                if (*(uint8_t*)(regs.edi + 0x3289))
                    return;

                // Stick curve after the deadzone and inversion; the native boost check still uses the original magnitude
                const float magnitude = legacy ? regs.xmm0.f32[0] : regs.xmm1.f32[0];
                const float scale = sqrtf(magnitude);
                *(float*)(regs.esp + 0x14) *= scale;
                *(float*)(regs.esp + (legacy ? 0x10 : 0xC)) *= scale;
            });

            UpperBody::Install();
        };
    }
} ConsoleAiming;
