module;

#include <common.hxx>

export module cardents;

import common;
import comvars;

// Dents are kept in 16 textures, one per dented car. They are created in the default pool since 1.0.8.0, so the
// game deletes them when the device is lost and creates blank ones after the reset, and every car looks repaired after
// alt-tabbing or changing the graphics settings. Here each texture is copied whenever the game has written to it. After
// the reset the cars get their textures back, filled from the copies.
namespace CarDents
{
    constexpr size_t SlotCount = 16;
    constexpr size_t TextureSize = 128 * 128 * sizeof(float);

    struct Texture
    {
        void** vtable;
    };

    struct TextureLock
    {
        int32_t level;
        void* bits;
        int32_t unk[6];
    };

    // The part of a car's paint shader that shows the dents
    struct Shader
    {
        uint8_t pad[0xCD];
        bool dented;
        uint8_t pad2[6];
        Texture* dents;
    };
    static_assert(offsetof(Shader, dents) == 0xD4);

    struct Drawable
    {
        void* unk;
        Shader* shader;
    };

    struct Vehicle
    {
        uint8_t pad[0x34];
        Drawable* drawable;
    };

    struct Deformation
    {
        uint8_t impacts[0x80];
        Vehicle* vehicle;
        int32_t slot; // -1: none
    };
    static_assert(offsetof(Deformation, slot) == 0x84);

    struct Slot
    {
        Deformation* owner; // null: free
        int32_t priority;   // -1: free
        Texture* texture;
        void* bits;         // where the game last wrote
        TextureLock lock;
    };
    static_assert(sizeof(Slot) == 0x30);

    struct Kept
    {
        Deformation* owner; // null: nothing to give back
        int32_t priority;
        bool dented;
    };

    Slot* pSlots = nullptr;
    void(__cdecl* OnDeviceLost)() = nullptr;
    void(__cdecl* OnDeviceReset)() = nullptr;

    std::unique_ptr<uint8_t[]> copies;
    std::array<Kept, SlotCount> kept{};
    bool bLost = false;

    Shader* GetShader(const Deformation* deformation)
    {
        auto vehicle = deformation->vehicle;
        return vehicle && vehicle->drawable ? vehicle->drawable->shader : nullptr;
    }

    bool Restore(size_t i)
    {
        auto& slot = pSlots[i];
        auto owner = kept[i].owner;
        auto shader = GetShader(owner);
        if (!shader || owner->slot != -1 || slot.owner || !slot.texture)
            return false;

        auto Lock = reinterpret_cast<bool(__thiscall*)(Texture*, int32_t, int32_t, TextureLock*, int32_t)>(slot.texture->vtable[19]);
        auto Unlock = reinterpret_cast<void(__thiscall*)(Texture*, TextureLock*)>(slot.texture->vtable[20]);

        slot.lock.bits = nullptr;
        if (!Lock(slot.texture, 0, 0, &slot.lock, 3) || !slot.lock.bits)
            return false;

        slot.bits = slot.lock.bits;
        memcpy(slot.bits, &copies[i * TextureSize], TextureSize);
        Unlock(slot.texture, &slot.lock);

        slot.owner = owner;
        slot.priority = kept[i].priority;
        owner->slot = static_cast<int32_t>(i);
        shader->dents = slot.texture;
        shader->dented = kept[i].dented;
        return true;
    }

    void __cdecl OnDeviceLostHook()
    {
        bLost = true;

        // Cars still waiting for their dents stay remembered if the device is lost again before the reset
        for (size_t i = 0; i < SlotCount; i++)
        {
            if (auto owner = pSlots[i].owner)
            {
                auto shader = GetShader(owner);
                kept[i] = { owner, pSlots[i].priority, shader && shader->dented };
            }
        }

        OnDeviceLost();
    }

    void __cdecl OnDeviceResetHook()
    {
        // The game registers its callbacks again from here, at the end of the list being run, so on the first reset this
        // runs twice. The second run would replace the restored textures with blank ones.
        if (!bLost)
            return;

        bLost = false;
        OnDeviceReset();

        for (size_t i = 0; i < SlotCount; i++)
        {
            if (kept[i].owner)
                Restore(i);
        }

        kept.fill({});
    }

    // The game has written to a slot and is about to unlock its texture
    void OnWritten(uintptr_t slot)
    {
        auto i = (slot - reinterpret_cast<uintptr_t>(pSlots)) / sizeof(Slot);
        if (i < SlotCount && pSlots[i].bits)
            memcpy(&copies[i * TextureSize], pSlots[i].bits, TextureSize);
    }

    // A car is deleted
    void OnRelease(uintptr_t deformation)
    {
        for (auto& it : kept)
        {
            if (it.owner == reinterpret_cast<Deformation*>(deformation))
                it.owner = nullptr;
        }
    }
}

class CarDentsFix
{
public:
    CarDentsFix()
    {
        FusionFix::onInitEvent() += []()
        {
            using namespace CarDents;

            // Older versions keep the textures in the managed pool and don't lose them
            auto written = find_pattern<4>("05 ? ? ? ? 83 C0 10 8B 48 F8 50 8B 11 FF 52 50", "05 ? ? ? ? 8B 48 08 8B 11 83 C0 10 50 8B 42 50 FF D0");
            if (written.size() != 4)
                return;

            auto release = hook::pattern("83 B9 80 00 00 00 00 74 ? 8B 81 84 00 00 00 83 F8 FF 74 ? 8D 04 40 C1 E0 04 05");
            if (release.size() != 1)
                return;

            uint32_t** pOnDeviceLost = nullptr;
            uint32_t** pOnDeviceReset = nullptr;

            auto pattern = hook::pattern("6A 00 6A 00 68 ? ? ? ? 6A 00 8D 4C 24 2C E8 ? ? ? ? 6A 00 6A 00 68 ? ? ? ? 6A 00");
            if (!pattern.empty())
            {
                pOnDeviceLost = pattern.get_first<uint32_t*>(5);
                pOnDeviceReset = pattern.get_first<uint32_t*>(25);
            }
            else
            {
                pattern = hook::pattern("53 53 68 ? ? ? ? 53 8D 4C 24 30 E8 ? ? ? ? 53 53 68 ? ? ? ? BE ? ? ? ? 53");
                if (pattern.empty())
                    return;

                pOnDeviceLost = pattern.get_first<uint32_t*>(3);
                pOnDeviceReset = pattern.get_first<uint32_t*>(20);
            }

            pSlots = *release.get_first<Slot*>(27);
            OnDeviceLost = reinterpret_cast<decltype(OnDeviceLost)>(*pOnDeviceLost);
            OnDeviceReset = reinterpret_cast<decltype(OnDeviceReset)>(*pOnDeviceReset);
            copies = std::make_unique<uint8_t[]>(SlotCount * TextureSize);

            static std::array<SafetyHookMid, 4> WrittenHooks;
            for (size_t i = 0; i < WrittenHooks.size(); i++)
            {
                WrittenHooks[i] = safetyhook::create_mid(written.get(i).get<void>(5), [](SafetyHookContext& regs)
                {
                    OnWritten(regs.eax);
                });
            }

            static auto ReleaseHook = safetyhook::create_mid(release.get_first(0), [](SafetyHookContext& regs)
            {
                OnRelease(regs.ecx);
            });

            injector::WriteMemory(pOnDeviceLost, &OnDeviceLostHook, true);
            injector::WriteMemory(pOnDeviceReset, &OnDeviceResetHook, true);
        };
    }
} CarDentsFix;
