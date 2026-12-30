module;

#include <common.hxx>
#include <array>
#include <fstream>
#include <regex>

export module limits;

import common;
import settings;

class LimitAdjuster
{
private:
    size_t    m_increaseby = 2;
    bool      m_patchedXrefs = false;
    bool      m_patchedNumRefs = false;
    uintptr_t m_startAddress = 0;
    size_t    m_elementSize = 0;
    size_t    m_elementsCount = 0;
    size_t    m_xrefCount = 0;
    uint8_t* m_array = nullptr;
public:
    LimitAdjuster(auto startAddress, auto elementSize, auto elementsCount, auto xrefCount) :
        m_startAddress(startAddress), m_elementSize(elementSize), m_elementsCount(elementsCount), m_xrefCount(xrefCount)
    {
    }

    LimitAdjuster& IncreaseBy(auto num)
    {
        if (num > 1)
            m_increaseby = num;
        return *this;
    }

    LimitAdjuster& InsertNewArrayPointer(uint8_t* ptr)
    {
        m_array = ptr;
        return *this;
    }

    uint8_t* GetNewArrayPointer() const
    {
        return m_array;
    }

    size_t GetNewElementsCount() const
    {
        return m_elementsCount * m_increaseby;
    }

    LimitAdjuster& ReplaceXrefs(std::convertible_to<ptrdiff_t> auto&& ...offsets)
    {
        if (!m_patchedXrefs)
        {
            auto list = std::initializer_list<ptrdiff_t>{ offsets... };
            ptrdiff_t max_array_offset = m_elementSize * m_elementsCount;
            auto max_needed_offset = *std::max_element(list.begin(), list.end());
            auto i = 0;

            if (m_array == nullptr)
            {
                auto vec = new std::vector<uint8_t>(m_increaseby * max_array_offset + ((max_needed_offset > max_array_offset) ? max_needed_offset - max_array_offset : 0), 0);
                m_array = vec->data();
            }

            for (auto v : list)
            {
                auto ptr = m_startAddress + v;
                auto pattern = hook::pattern(pattern_str(to_bytes(ptr)));
                pattern.for_each_result([&](hook::pattern_match match)
                {
                    auto xref = match.get<uint32_t>();
                    if (*xref == ptr)
                    {
                        if (v < max_array_offset)
                            injector::AdjustPointer(xref, m_array, m_startAddress, ptr);
                        else
                            injector::WriteMemory(xref, m_array + ((m_elementSize * m_elementsCount * m_increaseby) + (v - max_array_offset)), true);
                    }
                    i++;
                });
            }

            assert(i == m_xrefCount);
            m_patchedXrefs = true;
        }
        return *this;
    }

    LimitAdjuster& ReplaceNumericRefs(std::convertible_to<intptr_t> auto&& ...pointers)
    {
        if (!m_patchedNumRefs && m_patchedXrefs)
        {
            auto TryPatchAddr = [&]<typename T>(intptr_t ptr)
            {
                auto val = injector::ReadMemory<T>(ptr, true);
                if (val == m_elementsCount)
                {
                    injector::WriteMemory<T>(ptr, T(m_elementsCount * m_increaseby), true);
                    return true;
                }
                if (val == m_elementsCount + 1)
                {
                    injector::WriteMemory<T>(ptr, T(m_elementsCount * m_increaseby + 1), true);
                    return true;
                }
                if (val == m_elementsCount - 1)
                {
                    injector::WriteMemory<T>(ptr, T(m_elementsCount * m_increaseby - 1), true);
                    return true;
                }
                return false;
            };

            auto list = std::initializer_list<intptr_t>{ pointers... };
            for (auto v : list)
            {
                if (TryPatchAddr.template operator() < uint64_t > (v))
                    continue;
                if (TryPatchAddr.template operator() < uint32_t > (v))
                    continue;
                if (TryPatchAddr.template operator() < uint16_t > (v))
                    continue;
                if (TryPatchAddr.template operator() < uint8_t > (v))
                    continue;
            }
            m_patchedNumRefs = true;
        }
        return *this;
    }
};

class Limits
{
    static void ExpandDentCache()
    {
        // CVehicleDeformation::TexCacheInit registers two callbacks that discard the dents on
        // device loss. The texture factory can restore the pixels if the cache keeps its owners.
        auto lost = hook::pattern("83 3D ? ? ? ? 00 75 0A E8 ? ? ? ? E9 ? ? ? ? C3");
        auto clear = hook::pattern("56 BE ? ? ? ? 83 3E 00 74 09 56 E8 ? ? ? ? 83 C4 04 83 C6 30 81 FE ? ? ? ? 7C E7 5E C3");
        if (lost.size() != 1 || clear.size() != 1 || injector::GetBranchDestination(lost.get_first(9)).get<void>() != clear.get_first())
            return;

        auto pool = pattern_str(to_bytes(*lost.get_first<uintptr_t>(2)));
        auto reset = hook::pattern("83 3D " + pool + "00 0F 84 ? ? ? ? C3");
        const bool legacy = reset.empty();
        if (legacy)
            reset = hook::pattern("83 3D " + pool + "00 75 05 E9 ? ? ? ? C3");
        if (reset.size() != 1)
            return;

        constexpr size_t stride = 0x30;
        alignas(16) static uint8_t cache[40 * stride];
        auto oldCache = *clear.get_first<uintptr_t>(2);
        auto oldEnd = oldCache + 16 * stride;
        auto newCache = uintptr_t(cache);
        auto newEnd = newCache + sizeof(cache);

        // The end pointers also address unrelated globals. Only redirect the loop comparisons.
        // Check every reference before moving any part of the cache.
        std::vector<std::pair<void*, uintptr_t>> refs;
        auto collect = [&](uintptr_t offset, size_t count, const char* prefix = "", const char* suffix = "")
        {
            const bool end = *prefix != 0;
            auto pattern = hook::pattern(prefix + pattern_str(to_bytes((end ? oldEnd : oldCache) + offset)) + suffix);
            if (pattern.size() != count)
                return false;
            pattern.for_each_result([&](hook::pattern_match match)
            {
                refs.emplace_back(match.get<void>(end ? 2 : 0), (end ? newEnd : newCache) + offset);
            });
            return true;
        };

        if (!collect(0, 12) || !collect(4, 2) || !collect(8, 3) || !collect(12, 1))
            return;

        if (!collect(0, 2, "81 FE ", "7C E7") ||
            !collect(4, 1, legacy ? "01 3D " : "81 F9 ", "7C") ||
            !collect(8, 1, "81 FE ", "7C") ||
            !collect(12, 1, "81 FF ", "0F 8C"))
            return;

        for (auto [address, value] : refs)
            injector::WriteMemory(address, value, true);

        injector::MakeRET(lost.get_first());
        injector::MakeRET(reset.get_first());
    }

public:
    Limits()
    {
        FusionFix::onInitEventAsync() += []()
        {
            ExpandDentCache();

            SettingsReader reader;

            // Increasing all pools is not safe, leads to crashing. VehicleStruct: one per car model in memory; the car budget grows
            // with bigger models and with room in the address space (memory.ixx), and a full pool crashes the game.
            static std::vector<std::string> poolNames = { "Task", "VehicleStruct" };

            // [BudgetedIV]
            auto bExtendedLimits = reader.ReadInteger("BudgetedIV", "ExtendedLimits", 0);
            auto nLiveriesLimit = std::clamp(reader.ReadInteger("BudgetedIV", "LiveriesLimit", CHAR_MAX), 0, CHAR_MAX);

            // Pools
            if (bExtendedLimits)
            {
                poolNames.push_back("Anim Manager");    // .wad
                poolNames.push_back("BoundsStore");     // .wbn
                poolNames.push_back("DrawblDictStore"); // .wdd
                poolNames.push_back("IplStore");        // .wpl | .ipl(?)
                poolNames.push_back("PhysicsStore");    // .wbd
                poolNames.push_back("TxdStore");        // .wtd(?)

                // These need to be raised in order to fix a crash during hot coffee scenes when certain objects have more than 150 draw distance in .ides
                poolNames.push_back("Building");
                poolNames.push_back("Dummy Object");
                poolNames.push_back("EntryInfoNodes");
                poolNames.push_back("PtrNode Double");
            }

            auto pattern = hook::pattern("8B C7 0F AF C2 8B F1");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                struct atPool
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        auto name = std::string_view(*(const char**)(regs.esp + 16));

                        if (std::any_of(poolNames.begin(), poolNames.end(), [&name](auto& i) { return i == name; }))
                            regs.edi *= 2;

                        regs.eax = regs.edi * regs.edx;
                    }
                }; injector::MakeInline<atPool>(pattern.get_first(0));
            }
            else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            {
                auto pattern = hook::pattern("8B CF 0F AF C8 51");
                struct atPool
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        auto name = std::string_view(*(const char**)(regs.esp + 16));

                        if (std::any_of(poolNames.begin(), poolNames.end(), [&name](auto& i) { return i == name; }))
                            regs.edi *= 2;

                        regs.ecx = regs.edi * regs.eax;
                    }
                }; injector::MakeInline<atPool>(pattern.get_first(0));
            }

            // Drawable reference list limit, fixes In the Crosshairs mission crash with maxed out draw distance
            {
                auto pattern = hook::pattern("68 C8 32 00 00 E8 ? FF FF FF C3");
                injector::WriteMemory(pattern.get_first(1), 20000, true);
            }

            // Liveries
            if (nLiveriesLimit)
            {
                static std::unordered_map<uintptr_t, std::array<uintptr_t, CHAR_MAX + 1>> liveries;

                auto pattern = find_pattern("89 86 ? ? ? ? 89 86 ? ? ? ? 89 86 ? ? ? ? 89 86 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 86",
                                            "89 86 ? ? ? ? 89 86 ? ? ? ? 89 86 ? ? ? ? 89 86 ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 11 86 ? ? ? ? 80 A6 ? ? ? ? ? 88 8E ? ? ? ? 66 89 86 ? ? ? ? F3 0F 11 86 ? ? ? ? 89 86 ? ? ? ? 5E");
                struct CVehicleModelInfoInitializeHook
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        *(uintptr_t**)(regs.esi + 0x13C) = &liveries[regs.esi][0];
                    }
                }; injector::MakeInline<CVehicleModelInfoInitializeHook>(pattern.get_first(0), pattern.get_first(6));

                pattern = hook::pattern("66 89 46 48 66 89 46 52 5E C3");
                struct CBaseModelInfoTerminateHook
                {
                    void operator()(injector::reg_pack& regs)
                    {
                        *(uint16_t*)(regs.esi + 0x48) = -1;
                        *(uint16_t*)(regs.esi + 0x52) = -1;

                        auto it = liveries.find(regs.esi);
                        if (it != liveries.end())
                        {
                            liveries.erase(it);
                            *(uintptr_t**)(regs.esi + 0x13C) = 0;
                        }
                    }
                }; injector::MakeInline<CBaseModelInfoTerminateHook>(pattern.get_first(0), pattern.get_first(8));

                pattern = hook::pattern("8D B3 ? ? ? ? 33 DB 8D 9B");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    struct CVehicleModelInfoSetVehicleDrawableHook
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            regs.esi = *(uintptr_t*)(regs.ebx + 0x13C);
                        }
                    }; injector::MakeInline<CVehicleModelInfoSetVehicleDrawableHook>(pattern.get_first(0), pattern.get_first(6));
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("8D B5 ? ? ? ? 83 FB 04");
                    struct CVehicleModelInfoSetVehicleDrawableHook
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            regs.esi = *(uintptr_t*)(regs.ebp + 0x13C);
                        }
                    }; injector::MakeInline<CVehicleModelInfoSetVehicleDrawableHook>(pattern.get_first(0), pattern.get_first(6));
                }

                pattern = hook::pattern("FF B4 81 ? ? ? ? 0F BF 41 48");
                if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                {
                    struct LiveryAccessHook
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            auto arr = (uintptr_t**)(regs.ecx + 0x13C);
                            if (arr)
                            {
                                auto ptr = *arr;
                                if (ptr && (int)ptr != -1)
                                {
                                    regs.eax = ptr[regs.eax];
                                    return;
                                }
                            }
                            regs.eax = 0;
                        }
                    }; injector::MakeInline<LiveryAccessHook>(pattern.get_first(0), pattern.get_first(7));

                    injector::WriteMemory<uint8_t>(pattern.get_first(6), 0x50, true); // push eax
                }
                else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                {
                    pattern = hook::pattern("8B 94 8B ? ? ? ? 0F BF 43");
                    struct LiveryAccessHook
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            auto arr = (uintptr_t**)(regs.ebx + 0x13C);
                            if (arr)
                            {
                                auto ptr = *arr;
                                if (ptr && (int)ptr != -1)
                                {
                                    regs.edx = ptr[regs.ecx];
                                    return;
                                }
                            }
                            regs.edx = 0;
                        }
                    }; injector::MakeInline<LiveryAccessHook>(pattern.get_first(0), pattern.get_first(7));

                    pattern = hook::pattern("8B 94 83 ? ? ? ? 0F BF 43");
                    struct LiveryAccessHook2
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            auto arr = (uintptr_t**)(regs.ebx + 0x13C);
                            if (arr)
                            {
                                auto ptr = *arr;
                                if (ptr && (int)ptr != -1)
                                {
                                    regs.edx = ptr[regs.eax];
                                    return;
                                }
                            }
                            regs.edx = 0;
                        }
                    }; injector::MakeInline<LiveryAccessHook2>(pattern.get_first(0), pattern.get_first(7));

                    pattern = hook::pattern("8B 8C 83 ? ? ? ? 0F BF 53");
                    struct LiveryAccessHook3
                    {
                        void operator()(injector::reg_pack& regs)
                        {
                            auto arr = (uintptr_t**)(regs.ebx + 0x13C);
                            if (arr)
                            {
                                auto ptr = *arr;
                                if (ptr && (int)ptr != -1)
                                {
                                    regs.ecx = ptr[regs.eax];
                                    return;
                                }
                            }
                            regs.ecx = 0;
                        }
                    }; injector::MakeInline<LiveryAccessHook3>(pattern.get_first(0), pattern.get_first(7));
                }

                pattern = find_pattern("83 FB 04 7D 45 8D 44 24 24 6A 00", "83 FB 04 7D 47 8D 54 24 20 6A 00");
                injector::WriteMemory<uint8_t>(pattern.get_first(2), nLiveriesLimit, true);
            }
        };
    }
} Limits;

std::vector<uint32_t> WeaponInfoHashes;
SafetyHookInline shGetWeaponInfoIdByHash = {};
int __cdecl getWeaponInfoIdByHash(int hash, int defaultId)
{
    constexpr int UNKNOWN_WEAPON_ID = 55;
    constexpr int CUSTOM_WEAPON_START_ID = 58;
    constexpr int WEAPON_NOT_FOUND = -1;

    // Check if this is a vanilla weapon
    int vanillaId = shGetWeaponInfoIdByHash.unsafe_ccall<int>(hash, WEAPON_NOT_FOUND);
    if (vanillaId != WEAPON_NOT_FOUND)
        return vanillaId;

    // Don't register unknown weapons
    if (defaultId == UNKNOWN_WEAPON_ID)
        return UNKNOWN_WEAPON_ID;

    // Check if this custom weapon was already registered
    auto it = std::find(WeaponInfoHashes.begin(), WeaponInfoHashes.end(), hash);
    if (it != WeaponInfoHashes.end())
        return static_cast<int>(std::distance(WeaponInfoHashes.begin(), it)) + CUSTOM_WEAPON_START_ID;

    // Register new custom weapon
    int newWeaponId = static_cast<int>(WeaponInfoHashes.size()) + CUSTOM_WEAPON_START_ID;
    WeaponInfoHashes.push_back(hash);

    return newWeaponId;
}

// Wave slots: the slots of waveslots.xml are made in the audio heap, which only has room for the game's own file. The heap
// grows by what the file needs beyond that (mods with more slots), and with Extended Limits by the engine slots added: the
// game looks up STREAM_ENGINE_1 to STREAM_ENGINE_25, the file has 15, the missing ones are added to the parsed file.
namespace EngineWaveSlots
{
    constexpr uint32_t MaxEngineSlots = 25;
    constexpr uint32_t EngineSlotSize = 794624; // The size of every STREAM_ENGINE slot in the file
    constexpr uint32_t EngineSlotHeaderSize = 2048;
    constexpr uint32_t StockWaveSlotBytes = 120633344; // The slots of the game's waveslots.xml

    constexpr uint32_t SlotBytes(uint32_t size)
    {
        return (size + 127) & ~127u;
    }

    // The memory the slots of waveslots.xml take, as the game counts it, and which engine slots the file has
    uint32_t ReadWaveSlots(std::array<bool, MaxEngineSlots + 1>& present)
    {
        std::ifstream file(GetExeModulePath() / "pc" / "audio" / "config" / "waveslots.xml", std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        uint32_t bytes = 0;
        static const std::regex slotPattern(R"re(<Slot>[\s\S]*?<Name[^>]*>([^<]*)</Name>[\s\S]*?<Size value="(\d+)")re");
        for (auto it = std::sregex_iterator(text.begin(), text.end(), slotPattern); it != std::sregex_iterator(); ++it)
        {
            auto name = (*it)[1].str();
            if (name == "TEST")
                continue;
            bytes += SlotBytes(static_cast<uint32_t>(std::stoul((*it)[2].str())));
            int32_t n = 0;
            if (sscanf_s(name.c_str(), "STREAM_ENGINE_%d", &n) == 1 && n >= 1 && n <= (int32_t)MaxEngineSlots)
                present[n] = true;
        }
        return bytes;
    }

    void* (__fastcall* LoadTree_path)(void* parManager, void* edx, const char* path, const char* ext) = nullptr;
    void* (__fastcall* LoadTree)(void* parManager, void* edx, void* stream) = nullptr;
    void* (__cdecl* OpenMemoryStream)(const void* data, int32_t size, const char* name, bool owner) = nullptr;
    void (__fastcall* CloseStream)(void* stream) = nullptr;
    void (__fastcall* DestroyTree)(void* tree) = nullptr;
    void (__cdecl* Delete)(void* ptr) = nullptr;

    // parTreeNode
    const char* GetName(uintptr_t node)
    {
        return *(const char**)node;
    }
    uintptr_t GetNext(uintptr_t node)
    {
        return *(uintptr_t*)(node + 0x18);
    }
    uintptr_t GetFirstChild(uintptr_t node)
    {
        return *(uintptr_t*)(node + 0x1C);
    }
    const char* GetData(uintptr_t node)
    {
        return *(uint32_t*)(node + 0x24) ? *(const char**)(node + 0x20) : nullptr;
    }

    void* __fastcall LoadWaveSlots(void* parManager, void* edx, const char* path, const char* ext)
    {
        auto tree = LoadTree_path(parManager, edx, path, ext);
        if (!tree)
            return tree;

        auto root = *(uintptr_t*)tree;
        std::array<bool, MaxEngineSlots + 1> present{};
        for (auto slot = GetFirstChild(root); slot; slot = GetNext(slot))
        {
            for (auto child = GetFirstChild(slot); child; child = GetNext(child))
            {
                if (std::string_view(GetName(child)) != "Name")
                    continue;
                int32_t n = 0;
                if (auto name = GetData(child); name && sscanf_s(name, "STREAM_ENGINE_%d", &n) == 1 && n >= 1 && n <= (int32_t)MaxEngineSlots)
                    present[n] = true;
            }
        }

        std::string xml = "<WaveSlots>";
        for (uint32_t n = 1; n <= MaxEngineSlots; n++)
        {
            if (!present[n])
                xml += std::format("<Slot><Name content=\"ascii\">STREAM_ENGINE_{}</Name><MaxHeaderSize value=\"{}\" />"
                    "<LoadType content=\"ascii\">BANK</LoadType><Size value=\"{}\" /></Slot>", n, EngineSlotHeaderSize, EngineSlotSize);
        }
        xml += "</WaveSlots>";

        auto stream = OpenMemoryStream(xml.data(), (int32_t)xml.size(), "waveslots", false);
        auto extra = LoadTree(parManager, edx, stream);
        CloseStream(stream);
        if (!extra)
            return tree;

        // Move the new slots to the end of the file's slots (parTreeNode: parent, next sibling, first child)
        auto extraRoot = *(uintptr_t*)extra;
        auto last = (uintptr_t*)(root + 0x1C);
        while (*last)
            last = (uintptr_t*)(*last + 0x18);
        *last = GetFirstChild(extraRoot);
        *(uintptr_t*)(extraRoot + 0x1C) = 0;
        for (auto slot = *last; slot; slot = GetNext(slot))
            *(uintptr_t*)(slot + 0x14) = root;

        DestroyTree(extra);
        Delete(extra);
        return tree;
    }
}

class ExtendedLimits
{
public:
    ExtendedLimits()
    {
        FusionFix::onInitEvent() += []()
        {
            SettingsReader reader;

            using namespace EngineWaveSlots;

            // [BudgetedIV]
            auto bExtendedLimits = reader.ReadInteger("BudgetedIV", "ExtendedLimits", 0) != 0;

            std::array<bool, MaxEngineSlots + 1> present{};
            auto bytes = ReadWaveSlots(present);
            if (bExtendedLimits)
            {
                for (uint32_t n = 1; n <= MaxEngineSlots; n++)
                {
                    if (!present[n])
                        bytes += SlotBytes(EngineSlotSize);
                }
            }

            // audGtaAudioEngine::InitClass, the audio heap (smaller on PCs with less than 1.5 GB of RAM): room for the slots,
            // and some for their headers
            uint32_t grow = bytes > StockWaveSlotBytes ? ((bytes - StockWaveSlotBytes) + 0x1FFFF) & ~0xFFFFu : 0;
            auto pattern = hook::pattern("BE 00 00 E0 07 E8");
            injector::WriteMemory<uint32_t>(pattern.get_first(1), 0x7E00000 + grow, true);
            pattern = hook::pattern("BE 00 00 30 07");
            injector::WriteMemory<uint32_t>(pattern.get_first(1), 0x7300000 + grow, true);

            if (!bExtendedLimits)
                return;

            // audWaveSlot::InitClass, reading waveslots.xml
            pattern = hook::pattern("FF 35 ? ? ? ? E8 ? ? ? ? 8B F8 89 7C 24 24 85 FF");
            if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            {
                LoadTree_path = (decltype(LoadTree_path))injector::MakeCALL(pattern.get_first(6), LoadWaveSlots, true).get();
                LoadTree = (decltype(LoadTree))injector::GetBranchDestination(hook::pattern("51 56 57 6A 01 6A 00 FF 74 24 1C 8B F9 FF 74 24 1C B9 ? ? ? ? E8 ? ? ? ? 8B F0 85 F6 74 3C 56 8B CF E8").get_first(36)).as_int();
                OpenMemoryStream = (decltype(OpenMemoryStream))hook::pattern("8B 4C 24 04 81 EC 00 02 00 00 85 C9 74 ? 8B 94 24 08 02 00 00 85 D2 74").get_first(0);
                pattern = hook::pattern("8B CF E8 ? ? ? ? 57 E8 ? ? ? ? 8B 0D ? ? ? ? 83 C4 04 85 C9");
            }
            else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
            {
                pattern = hook::pattern("8B 15 ? ? ? ? 8B 0D ? ? ? ? 68 ? ? ? ? 52 E8 ? ? ? ? 8B F0");
                LoadTree_path = (decltype(LoadTree_path))injector::MakeCALL(pattern.get_first(18), LoadWaveSlots, true).get();
                LoadTree = (decltype(LoadTree))injector::GetBranchDestination(hook::pattern("51 8B 44 24 0C 56 57 6A 01 6A 00 8B F9 8B 4C 24 18 50 51 B9 ? ? ? ? E8 ? ? ? ? 8B F0 85 F6 74 3F 56 8B CF E8").get_first(38)).as_int();
                OpenMemoryStream = (decltype(OpenMemoryStream))hook::pattern("8B 4C 24 04 81 EC 00 02 00 00 85 C9 74 ? 8B 84 24 08 02 00 00 85 C0 74").get_first(0);
                pattern = hook::pattern("8B CE E8 ? ? ? ? 56 E8 ? ? ? ? 8B 0D ? ? ? ? 83 C4 04 3B CF");
            }
            DestroyTree = (decltype(DestroyTree))injector::GetBranchDestination(pattern.get_first(2)).as_int();
            Delete = (decltype(Delete))injector::GetBranchDestination(pattern.get_first(8)).as_int();
            CloseStream = (decltype(CloseStream))hook::pattern("56 8B F1 83 7E 14 00 75 0B 83 7E 10 00 74 05 E8").get_first(0);
        };

        FusionFix::onInitEventAsync() += []()
        {
            SettingsReader reader;

            // [BudgetedIV]
            auto bExtendedLimits = reader.ReadInteger("BudgetedIV", "ExtendedLimits", 0);

            if (bExtendedLimits)
            {
                // Stores
                {
                    enum CModelInfoStore
                    {
                        ms_baseModels,
                        ms_instanceModels,
                        ms_timeModels,
                        ms_weaponModels,
                        ms_vehicleModels,
                        ms_pedModels,
                        ms_mloModels,
                        ms_mlo,
                        stru_F27FC4,
                        ms_amat,
                        ms_2dfxRefs1,
                        ms_2dfxRefs2,
                        ms_particleAttrs,
                        ms_explosionAttrs,
                        ms_procObjsAttrs,
                        ms_ladderInfo,
                        ms_spawnPointAttrs,
                        ms_lightShaftAttrs,
                        ms_scrollBars,
                        ms_swayableAttrs,
                        ms_bouyancyAttrs,
                        ms_audioAttrs,
                        ms_worldPointAttrs,
                        ms_walkDontWalkAttrs,

                        amount
                    };

                    struct CDataStore
                    {
                        uint32_t nSize;
                        uint32_t nAllocated;
                        uint32_t pData;
                    };

                    auto pattern = hook::pattern("8B C8 E8 ? ? ? ? B9 ? ? ? ? A3");
                    auto CModelInfoStore__ms_baseModels = *pattern.get_first<CDataStore*>(8);

                    for (size_t i = CModelInfoStore::ms_baseModels; i < CModelInfoStore::amount; i++)
                    {
                        CModelInfoStore__ms_baseModels[i].nSize *= 2;
                    }

                    // MLOs
                    {
                        pattern = find_pattern("B9 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? FF 35", "B9 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? A1");
                        auto ms_mloPortalStore = *pattern.get_first<CDataStore*>(1);
                        auto ms_mloRoomStore = *pattern.get_first<CDataStore*>(11);

                        ms_mloPortalStore->nSize *= 2;
                        ms_mloRoomStore->nSize *= 2;
                    }
                }

                // Handling
                {
                    constexpr auto increaseby = 2;
                    auto ms_iStandardLines = 160;
                    auto ms_iBikeLines = 40;
                    auto ms_iFlyingLines = 40;
                    auto ms_iBoatLines = 40;

                    auto ms_iStandardLinesLimit = ms_iStandardLines * increaseby;
                    auto ms_iBikeLinesLimit = ms_iBikeLines * increaseby;
                    auto ms_iFlyingLinesLimit = ms_iFlyingLines * increaseby;
                    auto ms_iBoatLinesLimit = ms_iBoatLines * increaseby;

                    static std::vector<uint8_t> handling((0x110 * ms_iStandardLinesLimit) + (0x40 * ms_iBikeLinesLimit) + (0x60 * ms_iFlyingLinesLimit) + (0xE0 * ms_iBoatLinesLimit), 0);

                    auto aHandlingLines = *find_pattern("8D B0 ? ? ? ? 57 8B CE E8 ? ? ? ? 8B CE E8", "8D B0 ? ? ? ? 53 8B CE").get_first<uintptr_t>(2);

                    auto aBikeHandlingLines   = aHandlingLines + (0x110 * ms_iStandardLines);
                    auto aFlyingHandlingLines = aHandlingLines + (0x110 * ms_iStandardLines) + (0x40 * ms_iBikeLines);
                    auto aBoatHandlingLines   = aHandlingLines + (0x110 * ms_iStandardLines) + (0x40 * ms_iBikeLines) + (0x60 * ms_iFlyingLines);

                    auto HandlingLines = LimitAdjuster(aHandlingLines, 0x110, ms_iStandardLines, 25).IncreaseBy(increaseby).InsertNewArrayPointer(handling.data()).ReplaceXrefs(0x0, 0xF8, 0xFC, 0x100, 0xAA00, 0xAAFC);

                    //auto BikeHandlingLines = LimitAdjuster(aBikeHandlingLines, 0x40, ms_iBikeLines, 7).IncreaseBy(increaseby).InsertNewArrayPointer(handling.data() + (0x110 * ms_iStandardLinesLimit)).ReplaceXrefs(0);
                    auto FlyingHandlingLines = LimitAdjuster(aFlyingHandlingLines, 0x40, ms_iFlyingLines, 5).IncreaseBy(increaseby).InsertNewArrayPointer(handling.data() + (0x110 * ms_iStandardLinesLimit) + (0x40 * ms_iBikeLinesLimit)).ReplaceXrefs(0);
                    auto BoatHandlingLines   = LimitAdjuster(aBoatHandlingLines, 0x40, ms_iBoatLines, 5).IncreaseBy(increaseby).InsertNewArrayPointer(handling.data() + (0x110 * ms_iStandardLinesLimit) + (0x40 * ms_iBikeLinesLimit) + (0x60 * ms_iFlyingLinesLimit)).ReplaceXrefs(0);

                    auto pattern = find_pattern("BF 9F 00 00 00 8D 64 24 ? 8B CE E8 ? ? ? ? 81 C6 ? ? ? ? 4F 79 ? 5F 5E C3", "BE 9F ? ? ? EB 03 8D 49 00 8B CA E8 ? ? ? ? 81 C2 ? ? ? ? 83 EE 01 79 EE 5E C3");
                    injector::WriteMemory(pattern.get_first(1), ms_iStandardLinesLimit - 1, true);

                    pattern = find_pattern("BF ? ? ? ? 8D 64 24 00 8B CE E8 ? ? ? ? 83 C6 40 4F 79 F3 5F 5E C3 56 57 BE ? ? ? ? BF ? ? ? ? 8D 64 24 00 8B CE E8 ? ? ? ? 81 C6 ? ? ? ? 4F 79 F0 5F", "BA ? ? ? ? 8D 9B ? ? ? ? E8 ? ? ? ? 83 C1 40 83 EA 01 79 F3 C3");
                    injector::WriteMemory(pattern.get_first(1), ms_iBikeLinesLimit - 1, true);

                    pattern = find_pattern("BF ? ? ? ? 8D 64 24 00 8B CE E8 ? ? ? ? 83 C6 60 4F 79 F3 5F 5E C3 56", "BA ? ? ? ? 8D 9B ? ? ? ? E8 ? ? ? ? 83 C1 60 83 EA 01 79 F3 C3");
                    injector::WriteMemory(pattern.get_first(1), ms_iFlyingLinesLimit - 1, true);

                    pattern = find_pattern("BF 27 00 00 00 8D 64 24 ? 8B CE E8 ? ? ? ? 81 C6 ? ? ? ? 4F 79 ? 5F 5E C3", "BA 27 ? ? ? 8D 9B ? ? ? ? E8 ? ? ? ? 81 C1 ? ? ? ? 83 EA 01 79 F0 C3");
                    injector::WriteMemory(pattern.get_first(1), ms_iBoatLinesLimit - 1, true);

                    // bikeHandlingCount
                    pattern = find_pattern("83 FA 28 7D ? 8B C2 C1 E0 ? 05", "83 FA 28 7D ? 56 8B F2 C1 E6");
                    injector::MakeNOP(pattern.get_first(3), 2);

                    // flyingHandlingCount
                    pattern = find_pattern("7D ? 8D 04 52 C1 E0 ? 05", "7D ? 56 8D 34 49 C1 E6");
                    injector::MakeNOP(pattern.get_first(0), 2);

                    // boatHandlingCount
                    pattern = find_pattern("7D ? 8B C2 69 C0 ? ? ? ? 05 ? ? ? ? 89 86", "7D ? 56 8B F2 69 F6");
                    injector::MakeNOP(pattern.get_first(0), 2);
                }

                // Carcols
                {
                    intptr_t ref1 = 0;
                    intptr_t ref2 = 0;

                    auto pattern = find_pattern("81 3D ? ? ? ? ? ? ? ? 0F 8D ? ? ? ? 8D 84 24", "81 3D ? ? ? ? ? ? ? ? 0F 8D ? ? ? ? 8D 8C 24");
                    ref1 = (intptr_t)pattern.get_first(6);
    
                    pattern = hook::pattern("81 FA ? ? ? ? 0F 8D ? ? ? ? 42");
                    if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                    {
                        ref2 = (intptr_t)pattern.get_first(2);
                    }
                    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                    {
                        pattern = hook::pattern("81 3D ? ? ? ? ? ? ? ? 0F 8D ? ? ? ? 83 05");
                        ref2 = (intptr_t)pattern.get_first(6);
                    }

                    pattern = hook::pattern("8B 87 ? ? ? ? 25 ? ? ? ? 0B C8 89 8F");
                    if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                    {
                        auto adwCarColors = LimitAdjuster(*pattern.get_first<uintptr_t>(2), 4, 196, 23).ReplaceXrefs(0).ReplaceNumericRefs(ref1, ref2);
                    }
                    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                    {
                        pattern = hook::pattern("8B 94 36 ? ? ? ? 03 F6 33 C0");
                        auto adwCarColors = LimitAdjuster(*pattern.get_first<uintptr_t>(3), 4, 196, 23).ReplaceXrefs(0).ReplaceNumericRefs(ref1, ref2);
                    }

                    pattern = find_pattern("8B 04 8D ? ? ? ? 89 06", "8B 0C 85 ? ? ? ? 89 0E");
                    auto adwPoliceScannerCarColorPrefixes = LimitAdjuster(*pattern.get_first<uintptr_t>(3), 4, 197, 3).ReplaceXrefs(0);

                    pattern = find_pattern("8B 04 8D ? ? ? ? 89 46", "8B 14 85 ? ? ? ? 89 56");
                    auto adwPoliceScannerCarColors = LimitAdjuster(*pattern.get_first<uintptr_t>(3), 4, 196, 3).ReplaceXrefs(0);
                }

                // VehOffs
                {
                    auto pattern = find_pattern("81 C7 ? ? ? ? 83 BB ? ? ? ? ? 7D", "81 C7 ? ? ? ? 83 BE");
                    auto VehOff = LimitAdjuster(*pattern.get_first<uintptr_t>(2), 640, 205, 6).ReplaceXrefs(0, 0x1C0, 0x1E0);
                }

                // WeaponInfo
                {
                    auto ref1 = (intptr_t)find_pattern("BF ? ? ? ? 8D 64 24 ? 8B CE E8 ? ? ? ? 81 C6 ? ? ? ? 4F 79 ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 5F 5E C3 56", "BE ? ? ? ? EB ? 8D 49 ? E8").get_first(1);
                    auto ref2 = (intptr_t)hook::pattern("83 F8 ? 7C ? 8B 44 24 ? C3").get_first(2);

                    auto pattern = find_pattern("81 C3 ? ? ? ? 89 03", "81 C7 ? ? ? ? 89 07");
                    auto aWeaponInfo = *pattern.get_first<uintptr_t>(2);
                    auto WeaponInfo = LimitAdjuster(aWeaponInfo, 0x110, 60, 16).ReplaceXrefs(0, 0x24, 0x1A98, 0x1A9C, 0x1AB4, 0x1B30, 0x3430, 0x3540, 0x363C, 0x3870, 0x3980, 0x3DC0).ReplaceNumericRefs(ref1, ref2);

                    // The two loops over every entry's +0x24 field stop at the old array's end (cmp reg, imm; jl). That address is
                    // also a separate global, so it can't go through ReplaceXrefs. Unpatched, the loops run off the new array
                    // whenever it is allocated below the exe (Proton), or stop after one entry otherwise.
                    auto oldEnd = aWeaponInfo + 0x110 * 60 + 0x24;
                    auto newEnd = uintptr_t(WeaponInfo.GetNewArrayPointer() + 0x110 * WeaponInfo.GetNewElementsCount() + 0x24);
                    hook::pattern("81 ? " + pattern_str(to_bytes(oldEnd)) + "7C").for_each_result([&](hook::pattern_match match)
                    {
                        injector::WriteMemory(match.get<void>(2), newEnd, true);
                    });

                    pattern = hook::pattern("8B 44 24 04 83 F8 3C 7D ? 69 C0 10 01 00 00 05");
                    injector::MakeNOP(pattern.get_first(7), 2);

                    pattern = hook::pattern("8B 4C 24 ? 33 C0 3B 0C 85");
                    shGetWeaponInfoIdByHash = safetyhook::create_inline(pattern.get_first(0), getWeaponInfoIdByHash);
                }
            }
        };
    }
} ExtendedLimits;