#include "../source/plantfade.hxx"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>

int main()
{
    static_assert(sizeof(void*) == 4, "Run this engine-layout test as Win32");
    for (int view = 1; view <= 100; ++view)
        for (int detail = 1; detail <= 100; ++detail)
            for (float extra : {0.5f, 1.0f, 2.0f, 4.0f})
            {
                const float W = 10.0f + 100.0f * (detail - 1) / 99.0f;
                const float M = (0.725f + 1.275f * (view - 1) / 99.0f) * extra;
                const auto r = PlantFade::CalculateRanges(W, M);
                assert(r);
                for (float authored : {10.0f, 12.0f, 15.0f, 20.0f})
                    assert(r->generation - (authored * M + 0.4f * W) >= 4.9999f);
                assert(r->generation >= 20.0f + 0.5f * W);
            }

    const auto reference = PlantFade::CalculateRanges(50.0f, 1.0f);
    assert(reference && reference->generation == 45.0f && reference->discovery == 85.0f);
    assert(PlantFade::CalculateRanges(10.0f, 1.0f)->generation == 29.0f);
    assert(PlantFade::CalculateRanges(110.0f, 2.0f)->generation == 89.0f);
    assert(!PlantFade::CalculateRanges(50.0f, std::numeric_limits<float>::quiet_NaN()));
    assert(!PlantFade::CalculateRanges(0.0f, 1.0f));

    std::array<std::byte, 0x40> manager;
    manager.fill(std::byte{0xA5});
    const auto untouched = manager;
    PlantFade::ApplyRanges(manager.data(), *reference);
    for (size_t i = 0; i < manager.size(); ++i)
        if (!(i >= 0x14 && i < 0x18) && !(i >= 0x1C && i < 0x24))
            assert(manager[i] == untouched[i]);
    assert(PlantFade::Read<uint32_t>(manager.data(), 0x18) == 0xA5A5A5A5);

    // A reflection may precede the main G-buffer phase and have another scale.
    std::array<std::byte, 0x410> viewport{};
    std::array<std::byte, 0x30> reflection{}, main{}, other{};
    reflection[0x1A] = std::byte{0}; main[0x1A] = std::byte{1}; other[0x1A] = std::byte{1};
    void* phases[]{reflection.data(), other.data(), main.data()};
    auto* phaseArray = phases;
    const uint16_t count = 3;
    std::memcpy(viewport.data() + 0x400, &phaseArray, sizeof(phaseArray));
    std::memcpy(viewport.data() + 0x404, &count, sizeof(count));
    const auto type = [&](void* p) { return p == other.data() ? 17 : 31; };
    assert(PlantFade::FindMainScenePhase(viewport.data(), type) == main.data());
    main[0x1A] = std::byte{0};
    assert(!PlantFade::FindMainScenePhase(viewport.data(), type));
    std::cout << "Plant fade: slider/scale coverage, fixed-pool fields and main-phase selection passed\n";
}
