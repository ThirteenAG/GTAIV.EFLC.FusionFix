module;

#include <common.hxx>
#include <optional>

export module consoleaiming;

import common;
import comvars;
import settings;

static bool legacy = false;

// PC adds two gun pose updates at the end of CCamAimWeapon::Process. Delay their
// target by one 30 FPS frame without changing the aim and fire tasks.
namespace UpperBody
{
    using rage::Vector3;

    struct AimHistory
    {
        struct Sample
        {
            Vector3 offset;
            float dt;
        };

        Sample samples[64];
        unsigned head, count;
        uintptr_t ped, weaponObject;
        uint32_t frame;
        DWORD time;
        Vector3 origin;
        std::optional<Vector3> target;

        static bool IsValidOffset(const Vector3& offset)
        {
            const float lengthSq = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
            return lengthSq > 0.01f && lengthSq < 1.0e7f;
        }

        std::optional<Vector3> SampleTarget(const Vector3& offset, float dt)
        {
            head = (head + 1) % std::size(samples);
            samples[head] = { offset, dt };
            if (count < std::size(samples))
                ++count;

            // Interpolate in game time and relative to the ped so strafing stays immediate.
            double remaining = 1.0 / 30.0;
            for (unsigned i = 1, index = head; i < count; ++i)
            {
                const auto& newer = samples[index];
                index = (index + std::size(samples) - 1) % std::size(samples);
                if (remaining <= newer.dt)
                {
                    const auto& older = samples[index].offset;
                    const auto t = static_cast<float>(1.0 - remaining / newer.dt);
                    const auto delayed = older + (newer.offset - older) * t;
                    if (IsValidOffset(delayed))
                        return origin + delayed;

                    count = 0;
                    break;
                }

                remaining -= newer.dt;
            }
            return {};
        }
    };

    thread_local AimHistory history;
    thread_local uintptr_t camera, aimingPed;

    void BeginCamera(SafetyHookContext& regs)
    {
        if (camera != regs.ecx || !aimingPed)
            history.count = 0;

        camera = regs.ecx;
        aimingPed = 0;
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

    void DelayPose(SafetyHookContext& regs)
    {
        const auto ped = aimingPed;
        if (!ped || (legacy ? regs.ebx : regs.esi) != ped || (legacy ? regs.esi : regs.edi) != camera
            || regs.ecx != ped + (legacy ? 0xBC0 : 0xBB0))
            return;

        // Both CIkManager::PointGunAtPosition calls pass a local Vector3 by reference.
        // The native camera has already checked the weapon and calculated its aim point.
        auto& point = *(rage::Vector4**)regs.esp;
        const auto matrix = *(rage::Matrix44**)(ped + 0x20);
        const auto weaponObject = *(uintptr_t*)(ped + (legacy ? 0x2DC : 0x2C4));
        const auto dt = *CTimer::fTimeStep;
        if ((uintptr_t)point != regs.esp + (legacy ? 0x28 : 0x58) || !matrix || !weaponObject
            || !(dt > 0.0f && dt <= 0.08f))
        {
            history.count = 0;
            return;
        }

        const Vector3 origin = matrix->pos;
        const auto offset = Vector3(*point) - origin;
        if (!AimHistory::IsValidOffset(offset))
        {
            history.count = 0;
            return;
        }

        const auto frame = *CTimer::m_frameCount;
        const auto now = GetTickCount();
        // Discard stale samples after a weapon switch, interruption or teleport.
        if (history.ped != ped || history.weaponObject != weaponObject || frame - history.frame > 1
            || now - history.time > 80 || (origin - history.origin).Magnitude() > 1.0f)
            history.count = 0;

        // Either call can run alone. When both run, advance time only once.
        if (!history.count || history.frame != frame)
        {
            history.ped = ped;
            history.weaponObject = weaponObject;
            history.frame = frame;
            history.time = now;
            history.origin = origin;
            history.target = history.SampleTarget(offset, dt);
        }

        if (history.target)
        {
            // The game copies all 16 bytes. Keep the fourth word and the original camera local intact.
            alignas(16) static thread_local rage::Vector4 delayed;
            const auto& target = *history.target;
            delayed = { target.x, target.y, target.z, point->w };
            point = &delayed;
        }
    }

    void Install()
    {
        auto process = find_pattern<2>(legacy
            ? "55 8B EC 83 E4 F0 81 EC 44 01 00 00 53 56 8B F1 C6 86 C4 02 00 00 00"
            : "55 8B EC 83 E4 F0 81 EC A4 01 00 00 53 56 57 8B F9 C6 87 C4 02 00 00 00");
        auto aimFree = find_pattern<2>(legacy
            ? "53 51 52 8B CE E8 ? ? ? ? D9 86 1C 02 00 00 80 A6 A8 01 00 00 F3"
            : "56 53 FF B4 24 EC 00 00 00 E8 ? ? ? ? F3 0F 10 87 1C 02 00 00");
        auto pointGun = find_pattern<3>(legacy
            ? "D9 E8 51 8D ? 24 24 D9 1C 24 ? 8D 8B C0 0B 00 00 E8"
            : "8D 8E B0 0B 00 00 51 8D 44 24 54 C7 04 24 00 00 80 3F 50 E8");
        if (process.size() != 1 || aimFree.size() != 1 || pointGun.size() != 2)
            return;

        auto first = pointGun.get(0).get<void>(legacy ? 17 : 19);
        auto second = pointGun.get(1).get<void>(legacy ? 17 : 19);
        if (injector::GetBranchDestination(first).as_int() != injector::GetBranchDestination(second).as_int())
            return;

        // Enable the free-aim gate last. Roll back the other hooks if installation fails.
        std::array pending = {
            safetyhook::create_mid(first, DelayPose, SafetyHookMid::StartDisabled),
            safetyhook::create_mid(second, DelayPose, SafetyHookMid::StartDisabled),
            safetyhook::create_mid(process.get_first(), BeginCamera, SafetyHookMid::StartDisabled),
            safetyhook::create_mid(aimFree.get_first(legacy ? 5 : 9), CheckFreeAim, SafetyHookMid::StartDisabled)
        };
        for (auto& hook : pending)
        {
            if (!hook || !hook.enable())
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
