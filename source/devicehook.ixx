module;

#include <common.hxx>
#include <array>
#include <atomic>

export module devicehook;

import common;

// Replaces one function in the table of the game's Direct3D 9 device. A script hook can put a device of its own in front
// of the real one while the game runs, so there can be several tables with the replacement, each with another original.
export template<size_t Index, typename Function>
class DeviceHook
{
    struct Table
    {
        void** Functions{};
        Function Original{};
    };

    std::array<Table, 8> Tables{};
    std::atomic<size_t> Count{};

    Table* Find(void** functions)
    {
        for (size_t i = 0; i < Count; i++)
        {
            if (Tables[i].Functions == functions)
                return &Tables[i];
        }
        return nullptr;
    }

public:
    Function Original(IDirect3DDevice9* device)
    {
        return Find(*reinterpret_cast<void***>(device))->Original;
    }

    // Also for every frame: the Direct3D 9 runtime writes its own functions back when the device is reset. A hook that
    // was installed after this one stays, it calls the replacement.
    void Install(IDirect3DDevice9* device, Function replacement)
    {
        auto functions = *reinterpret_cast<void***>(device);
        auto current = reinterpret_cast<Function>(functions[Index]);
        if (current == replacement)
            return;
        if (auto table = Find(functions))
        {
            if (current != table->Original)
                return;
        }
        else
        {
            if (Count == Tables.size())
                return;
            Tables[Count] = { functions, current };
            ++Count;
        }
        injector::WriteMemory(&functions[Index], replacement, true);
    }

    void Remove(Function replacement)
    {
        for (size_t i = 0; i < Count; i++)
        {
            auto& table = Tables[i];
            if (table.Functions[Index] == reinterpret_cast<void*>(replacement))
                injector::WriteMemory(&table.Functions[Index], table.Original, true);
        }
    }
};
