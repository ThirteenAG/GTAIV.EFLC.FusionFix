module;

#include <common.hxx>
#ifdef ASI_OVERLAY
#include <functional>
#include <optional>
#include <overlay/OverlayD3D9.hpp>
#include <overlay/DebugPage.hpp>
#endif

export module debugmenu;

import common;
import comvars;
import natives;
import overlay;

#ifdef ASI_OVERLAY

// Free camera (Ctrl+B) and the overlay's Debug menu page, Debug builds only. The page draws on the render thread: it
// shows a copy of the game's state and queues its commands, both handled on the game's thread after its scripts ran.
namespace DebugMenu
{
    namespace
    {
        using asi_debug::FreeCamera;
        using asi_debug::Vector;

        struct Choice
        {
            std::string name;
            uint32_t id = 0;
        };

        // What the page shows, copied from the game every frame
        struct GameState
        {
            bool player = false;
            Vector position;
            float hours = 12.0f;
            int weather = -1;
            float speed = 1.0f;
            uint32_t health = 0;
            uint32_t armour = 0;
            uint32_t wanted = 0;
            uint32_t episode = UINT32_MAX;
        };

        std::mutex mutex; // the state, the queue and the lists
        GameState state;
        std::vector<std::function<void()>> commands;
        std::vector<Choice> vehicles, weapons;
        std::vector<std::string> vehicleNames, weaponNames;

        // Kept until switched off: scripts set these too
        std::atomic<bool> godMode = false;
        std::atomic<int> heldWeather = -1;  // -1 while the game picks it
        std::atomic<int> heldMinutes = -1;  // of the day, -1 while the clock runs
        std::atomic<float> heldSpeed = 0.0f; // 0 while the game sets its own

        // The game's thread only
        Player player = 0;
        Ped ped = 0;

        // The table of all models: hash and index pairs
        uint32_t** modelTable = nullptr;
        uint16_t* modelCount = nullptr;

        constexpr float Radians = 3.14159265f / 180.0f;

        void Queue(std::function<void()> command)
        {
            std::lock_guard lock(mutex);
            commands.push_back(std::move(command));
        }

        // The ground below a position, or the water's surface when that is higher
        bool FindGround(const Vector& position, float& z)
        {
            if (!Natives::GetGroundZFor3dCoord(position.x, position.y, position.z + 0.5f, &z))
                return false;
            float water = 0.0f;
            if (Natives::GetWaterHeight(position.x, position.y, position.z, &water) && water > z)
                z = water;
            return true;
        }

        Vehicle PlayerVehicle()
        {
            Vehicle vehicle = 0;
            if (Natives::IsCharInAnyCar(ped))
                Natives::GetCarCharIsUsing(ped, &vehicle);
            return vehicle;
        }

        // Moves the player, or the vehicle it sits in, to the ground below a position. Far away the ground isn't loaded
        // yet: the player waits there, frozen, until it is.
        class Teleport
        {
            Vector target;
            bool waiting = false;
            ULONGLONG started = 0;
            Ped frozenPed = 0;
            Vehicle frozenVehicle = 0;

            void Move(float z)
            {
                if (auto vehicle = PlayerVehicle())
                    Natives::SetCarCoordinates(vehicle, target.x, target.y, z);
                else
                    Natives::SetCharCoordinates(ped, target.x, target.y, z);
            }

            void Freeze(bool freeze)
            {
                if (freeze)
                {
                    frozenVehicle = PlayerVehicle();
                    frozenPed = frozenVehicle ? 0 : ped;
                }
                if (frozenVehicle && Natives::DoesVehicleExist(frozenVehicle))
                    Natives::FreezeCarPosition(frozenVehicle, freeze);
                if (frozenPed && Natives::DoesCharExist(frozenPed))
                    Natives::FreezeCharPosition(frozenPed, freeze);
            }

            void Finish()
            {
                Freeze(false);
                waiting = false;
            }

        public:
            void Start(const Vector& position)
            {
                if (waiting)
                    Finish();
                target = position;
                float z = 0.0f;
                if (FindGround(target, z))
                {
                    Move(z);
                    return;
                }
                Move(target.z);
                Freeze(true);
                waiting = true;
                started = GetTickCount64();
            }

            void Update()
            {
                if (!waiting)
                    return;
                Natives::RequestCollisionAtPosn(target.x, target.y, target.z);
                float z = 0.0f;
                const bool found = FindGround(target, z);
                if (!found && GetTickCount64() - started < 8000)
                    return;
                Finish();
                if (found)
                    Move(z);
            }
        } teleport;

        // Loads a vehicle's model and puts one in front of the player, or of the free camera while it flies
        class VehicleSpawn
        {
            uint32_t model = 0;
            bool enter = false;
            ULONGLONG started = 0;

            void Create()
            {
                float heading = 0.0f;
                Vector position;
                if (FreeCamera::Active())
                {
                    position = FreeCamera::Position() + FreeCamera::Forward() * 10.0f;
                    Natives::GetCharHeading(ped, &heading);
                }
                else
                {
                    Natives::GetCharCoordinates(ped, &position.x, &position.y, &position.z);
                    Natives::GetCharHeading(ped, &heading);
                    position = position + Vector{ -std::sin(heading * Radians), std::cos(heading * Radians), 0.0f } * 6.0f;
                    position.z += 1.0f;
                }
                float ground = 0.0f;
                if (FindGround(position, ground))
                    position.z = ground;

                Vehicle vehicle = 0;
                Natives::CreateCar(model, position.x, position.y, position.z, &vehicle, true);
                if (!vehicle)
                    return;
                Natives::SetCarHeading(vehicle, heading);
                Natives::SetCarOnGroundProperly(vehicle);
                if (enter)
                    Natives::WarpCharIntoCar(ped, vehicle);
                Natives::MarkCarAsNoLongerNeeded(&vehicle);
            }

        public:
            void Start(uint32_t hash, bool sitInside)
            {
                if (model)
                    Natives::MarkModelAsNoLongerNeeded(model);
                model = hash;
                enter = sitInside;
                started = GetTickCount64();
                Natives::RequestModel(model);
            }

            void Update()
            {
                if (!model)
                    return;
                const bool loaded = Natives::HasModelLoaded(model);
                if (!loaded && GetTickCount64() - started < 10000)
                    return;
                if (loaded)
                    Create();
                Natives::MarkModelAsNoLongerNeeded(model);
                model = 0;
            }
        } vehicleSpawn;

        std::vector<Choice> FindVehicles()
        {
            std::vector<Choice> found;
            for (uint32_t i = 0; i < *modelCount; ++i)
            {
                const auto hash = (*modelTable)[i * 2];
                if (!Natives::IsThisModelAVehicle(hash) || Natives::IsThisModelATrain(hash))
                    continue;
                std::string key = Natives::GetDisplayNameFromVehicleModel(hash);
                std::string name = Natives::GetStringFromTextFile(key.data());
                found.push_back({ name.empty() || name == "NULL" ? key : name, hash });
            }
            std::ranges::sort(found, {}, &Choice::name);
            // Variants of a vehicle share its name
            for (size_t i = 0; i < found.size();)
            {
                size_t end = i + 1;
                while (end < found.size() && found[end].name == found[i].name)
                    ++end;
                for (size_t variant = i + 1; variant < end; ++variant)
                    found[variant].name += " (" + std::to_string(variant - i + 1) + ")";
                i = end;
            }
            return found;
        }

        std::vector<Choice> FindWeapons(uint32_t episode)
        {
            std::vector<Choice> found =
            {
                { "Baseball bat", 1 }, { "Pool cue", 2 }, { "Knife", 3 }, { "Grenades", 4 }, { "Molotov cocktails", 5 },
                { "Pistol", 7 }, { "Combat pistol", 9 }, { "Pump shotgun", 10 }, { "Combat shotgun", 11 },
                { "Micro SMG", 12 }, { "SMG", 13 }, { "Assault rifle", 14 }, { "Carbine rifle", 15 },
                { "Combat sniper", 16 }, { "Sniper rifle", 17 }, { "Rocket launcher", 18 },
            };
            if (episode == 1)
                found.append_range(std::initializer_list<Choice>
                {
                    { "Grenade launcher", 21 }, { "Assault shotgun", 22 }, { "Sawn-off pool cue", 24 },
                    { "Sawn-off shotgun", 26 }, { "Automatic 9mm", 27 }, { "Pipe bombs", 28 },
                });
            else if (episode == 2)
                found.append_range(std::initializer_list<Choice>
                {
                    { "Grenade launcher", 21 }, { "Pistol .44", 29 }, { "Automatic shotgun, explosive", 30 },
                    { "Automatic shotgun", 31 }, { "Assault SMG", 32 }, { "Gold SMG", 33 }, { "Advanced MG", 34 },
                    { "Advanced sniper", 35 }, { "Sticky bombs", 36 }, { "Parachute", 41 },
                });
            return found;
        }

        std::vector<std::string> Names(const std::vector<Choice>& choices)
        {
            std::vector<std::string> names;
            for (auto& choice : choices)
                names.push_back(choice.name);
            return names;
        }

        void FillAmmo()
        {
            for (uint32_t slot = 0; slot < 8; ++slot)
            {
                uint32_t weapon = 0, ammo = 0, clip = 0, most = 0;
                Natives::GetCharWeaponInSlot(ped, slot, &weapon, &ammo, &clip);
                if (weapon && Natives::GetMaxAmmo(ped, weapon, &most) && most)
                    Natives::SetCharAmmo(ped, weapon, most);
            }
        }

        void SetWanted(int level)
        {
            Queue([level]
            {
                if (level)
                {
                    Natives::AlterWantedLevel(player, level);
                    Natives::ApplyWantedLevelChangeNow(player);
                }
                else
                    Natives::ClearWantedLevel(player);
            });
        }

        void ClearSurroundings(float radius, bool cars)
        {
            Queue([radius, cars]
            {
                Vector p;
                Natives::GetCharCoordinates(ped, &p.x, &p.y, &p.z);
                if (cars)
                    Natives::ClearAreaOfCars(p.x, p.y, p.z, radius);
                else
                    Natives::ClearAreaOfChars(p.x, p.y, p.z, radius);
            });
        }

        void ReadState()
        {
            GameState now;
            now.player = true;
            Natives::GetCharCoordinates(ped, &now.position.x, &now.position.y, &now.position.z);
            uint32_t hour = 0, minute = 0, weather = 0;
            Natives::GetTimeOfDay(&hour, &minute);
            now.hours = float(hour) + float(minute) / 60.0f;
            Natives::GetCurrentWeather(&weather);
            now.weather = int(weather);
            now.speed = *CTimer::m_fTimeScale;
            Natives::GetCharHealth(ped, &now.health);
            Natives::GetCharArmour(ped, &now.armour);
            Natives::StoreWantedLevel(player, &now.wanted);
            now.episode = *_dwCurrentEpisode;

            const bool newEpisode = now.episode != state.episode;
            auto newVehicles = newEpisode ? FindVehicles() : std::vector<Choice>{};
            std::lock_guard lock(mutex);
            state = now;
            if (newEpisode)
            {
                vehicles = std::move(newVehicles);
                weapons = FindWeapons(now.episode);
                vehicleNames = Names(vehicles);
                weaponNames = Names(weapons);
            }
        }

        // The game's thread, after its scripts
        void Update()
        {
            player = Natives::ConvertIntToPlayerIndex(Natives::GetPlayerId());
            ped = 0;
            if (!Natives::IsNetworkSession() && Natives::IsPlayerPlaying(player))
                Natives::GetPlayerChar(player, &ped);
            std::vector<std::function<void()>> pending;
            {
                std::lock_guard lock(mutex);
                pending.swap(commands);
                if (!ped)
                    state.player = false;
            }
            if (!ped)
                return;

            for (auto& command : pending)
                command();
            teleport.Update();
            vehicleSpawn.Update();

            if (godMode)
                Natives::SetCharInvincible(ped, true);
            if (float speed = heldSpeed)
                Natives::SetTimeScale(speed);
            if (int minutes = heldMinutes; minutes >= 0)
            {
                uint32_t hour = 0, minute = 0;
                Natives::GetTimeOfDay(&hour, &minute);
                if (int(hour * 60 + minute) != minutes)
                    Natives::SetTimeOfDay(minutes / 60, minutes % 60);
            }
            if (int weather = heldWeather; weather >= 0)
            {
                uint32_t current = 0;
                Natives::GetCurrentWeather(&current);
                if (int(current) != weather)
                    Natives::ForceWeatherNow(weather);
            }
            ReadState();
        }

        GameState State()
        {
            std::lock_guard lock(mutex);
            return state;
        }

        void Draw(asi_overlay::OverlayUI& ui)
        {
            asi_debug::DrawMenu(ui);

            const auto now = State();
            if (!now.player)
                return;

            if (heldWeather >= 0 && ui.Section("Weather control"))
            {
                if (ui.Button("Release the weather", "Gives the weather back to the game.", "Release"))
                {
                    heldWeather = -1;
                    Queue([] { Natives::ReleaseWeather(); });
                }
            }

            if (ui.Section("Player"))
            {
                bool god = godMode;
                if (ui.Toggle("God mode", god, "The player takes no damage."))
                {
                    godMode = god;
                    if (!god)
                        Queue([] { Natives::SetCharInvincible(ped, false); });
                }
                ui.Value("Health", std::to_string(now.health > 100 ? now.health - 100 : 0) + "%"); // dead at 100, full at 200
                if (ui.Button("Full health", nullptr, "Fill"))
                    Queue([] { Natives::SetCharHealth(ped, 200); });
                ui.Value("Armour", std::to_string(now.armour) + "%");
                if (ui.Button("Full armour", nullptr, "Fill"))
                    Queue([] { Natives::AddArmourToChar(ped, 100); });
                int wanted = int(now.wanted);
                if (ui.SliderInt("Wanted level", wanted, 0, 6))
                    SetWanted(wanted);
                if (ui.Button("Clear the wanted level", nullptr, "Clear"))
                    SetWanted(0);
            }

            if (ui.Section("Weapons"))
            {
                static int weapon = 0;
                static int ammo = 500;
                std::vector<Choice> choices;
                std::vector<std::string> names;
                {
                    std::lock_guard lock(mutex);
                    choices = weapons;
                    names = weaponNames;
                }
                weapon = std::clamp(weapon, 0, int(names.size()) - 1);
                ui.Combo("Weapon", weapon, names);
                ui.SliderInt("Ammo", ammo, 1, 1000, "%d", "The game keeps it within the weapon's maximum.");
                if (ui.Button("Give the weapon", nullptr, "Give"))
                    Queue([id = choices[weapon].id, ammo = ammo] { Natives::GiveWeaponToChar(ped, id, ammo, false); });
                if (ui.Button("Fill all ammo", "Maximum ammo for every weapon the player carries.", "Fill"))
                    Queue(FillAmmo);
            }

            if (ui.Section("Vehicles"))
            {
                static int vehicle = 0;
                static bool enter = false;
                std::vector<Choice> choices;
                std::vector<std::string> names;
                {
                    std::lock_guard lock(mutex);
                    choices = vehicles;
                    names = vehicleNames;
                }
                vehicle = std::clamp(vehicle, 0, (std::max)(int(names.size()) - 1, 0));
                ui.Combo("Vehicle", vehicle, names);
                ui.Toggle("Sit inside", enter, "Puts the player at the wheel.");
                if (ui.Button("Spawn the vehicle", "In front of the player, or of the free camera while it flies.", "Spawn") && !choices.empty())
                    Queue([hash = choices[vehicle].id, sit = enter] { vehicleSpawn.Start(hash, sit); });
            }

            if (ui.Section("Surroundings"))
            {
                static float radius = 100.0f;
                ui.Slider("Radius", radius, 10.0f, 300.0f, "%.0f m", "Around the player.");
                if (ui.Button("Remove people", nullptr, "Remove"))
                    ClearSurroundings(radius, false);
                if (ui.Button("Remove vehicles", nullptr, "Remove"))
                    ClearSurroundings(radius, true);
            }
        }

        float FrameTime()
        {
            static LARGE_INTEGER frequency{}, last{};
            LARGE_INTEGER now{};
            if (!frequency.QuadPart)
                QueryPerformanceFrequency(&frequency);
            QueryPerformanceCounter(&now);
            const float dt = last.QuadPart ? float(double(now.QuadPart - last.QuadPart) / double(frequency.QuadPart)) : 0.0f;
            last = now;
            return dt;
        }

        void* CViewportGame__vftable = nullptr;

        // The field of view of the view being handed over, for the projection that follows it
        std::optional<float> viewFov;

        // CCamFinal hands the final view to the game viewport: its frame (right, forward, up, position; field of view at
        // +0x50) is already copied to the viewport's +0x4B0, where streaming, levels of detail and sound take it from, and
        // the render camera (right, up, back, position) is set next. Both get the free camera; the game's own stays. The
        // radar's viewport takes the same way.
        void OnFinalView(uintptr_t viewport, float* matrix)
        {
            viewFov.reset();
            if (*reinterpret_cast<void**>(viewport) != CViewportGame__vftable || *reinterpret_cast<uint8_t*>(viewport + 0x558) & 4) // mirrored
                return;
            auto frame = reinterpret_cast<float*>(viewport + 0x4B0);
            auto row = [](float* rows, int index) -> Vector& { return reinterpret_cast<Vector&>(rows[index * 4]); };

            auto position = row(frame, 3);
            auto forward = row(frame, 1);
            Vector up{ 0.0f, 0.0f, 1.0f };
            float fov = frame[0x50 / 4];
            // The keys belong to the overlay while it is open
            const float dt = FrameTime();
            if (!FreeCamera::Update(Overlay::IsOpen() ? 0.0f : dt, position, forward, up, &fov))
                return;

            const auto right = forward.Cross(up);
            row(frame, 0) = right;
            row(frame, 1) = forward;
            row(frame, 2) = up;
            row(frame, 3) = position;
            frame[0x50 / 4] = fov;
            row(matrix, 0) = right;
            row(matrix, 1) = up;
            row(matrix, 2) = forward * -1.0f;
            row(matrix, 3) = position;
            viewFov = fov;
        }

        // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        injector::hook_back<void(__fastcall*)(void*, void*, void*, float, float, float, float)> hbSetPerspective;
        void __fastcall SetPerspective(void* viewports, void* edx, void* viewport, float fov, float aspect, float zNear, float zFar)
        {
            hbSetPerspective.fun(viewports, edx, viewport, viewFov.value_or(fov), aspect, zNear, zFar);
        }

        class Init
        {
        public:
            Init()
            {
                FusionFix::onInitEvent() += []
                {
                    auto view = hook::pattern("E8 ? ? ? ? F3 0F 10 46 54 51 8B CB F3 0F 11 04 24 E8 ? ? ? ? F3 0F 10 46 58");
                    if (!view.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
                    {
                        CViewportGame__vftable = *hook::pattern("C7 86 60 05 00 00 00 00 00 00 C7 06 ? ? ? ? EB 02 33 F6 6A 10 B9 ? ? ? ? E8 ? ? ? ? B9 ? ? ? ? 89 30 E8 ? ? ? ? 8B 4F 08 6A 00").get_first<void*>(12);
                        static auto ViewHook = safetyhook::create_mid(view.get_first(), [](SafetyHookContext& regs)
                        {
                            OnFinalView(regs.edi, reinterpret_cast<float*>(regs.eax));
                        });
                        static auto ProjectionHook = safetyhook::create_mid(hook::pattern("F3 0F 10 46 50 F3 0F 11 4C 24 04 F3 0F 11 04 24 53 E8").get_first(5), [](SafetyHookContext& regs)
                        {
                            if (viewFov)
                                regs.xmm0.f32[0] = *viewFov;
                        });

                        auto models = hook::pattern("8B 44 24 04 89 44 24 04 66 A1 ? ? ? ? 66 85 C0 74 3F 68 ? ? ? ? 0F B7 C0 6A 08 50 FF 35");
                        modelCount = *models.get_first<uint16_t*>(10);
                        modelTable = *models.get_first<uint32_t**>(32);
                    }
                    else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
                    {
                        CViewportGame__vftable = *hook::pattern("F3 0F 11 86 60 05 00 00 C7 06 ? ? ? ? EB 02 33 F6 6A 10").get_first<void*>(10);
                        // Before the matrix is pushed for the call
                        static auto ViewHook = safetyhook::create_mid(hook::pattern("8D 4C 24 30 51 8B CE 89 83 38 05 00 00 E8 ? ? ? ? D9 47 54 51").get_first(4), [](SafetyHookContext& regs)
                        {
                            OnFinalView(regs.ebx, reinterpret_cast<float*>(regs.ecx));
                        });
                        // A call, not a mid hook: other modules find and replace the same call
                        hbSetPerspective.fun = injector::MakeCALL(hook::pattern("D9 47 50 D9 1C 24 56 E8 ? ? ? ? 5F 5E 5B 8B E5 5D C3").get_first(7), SetPerspective, true).get();

                        auto models = hook::pattern("66 A1 ? ? ? ? 66 85 C0 76 ? 8B 0D ? ? ? ? 68 ? ? ? ? 0F B7 C0 6A 08 50 51 8D 54 24 14 52 E8 ? ? ? ? 83 C4 14 85 C0 74 ? 83 C0 04 74 ? 8B 00 C3 83 C8 FF C3");
                        modelCount = *models.get_first<uint16_t*>(2);
                        modelTable = *models.get_first<uint32_t**>(13);
                    }

                    FusionFix::onGameProcessEvent() += Update;

                    FreeCamera::speed = 15.0f;
                    FreeCamera::maxSpeed = 300.0f;
                    FreeCamera::UseOwnMouse();
                    asi_debug::Menu::SetTime({
                        [] { return State().hours; },
                        [](float hours)
                        {
                            const int minutes = std::clamp(int(hours * 60.0f + 0.5f), 0, 24 * 60 - 1);
                            if (heldMinutes >= 0)
                                heldMinutes = minutes;
                            Queue([minutes] { Natives::SetTimeOfDay(minutes / 60, minutes % 60); });
                        },
                        [] { return heldMinutes >= 0; },
                        [](bool freeze) { heldMinutes = freeze ? int(State().hours * 60.0f + 0.5f) : -1; } });
                    asi_debug::Menu::SetWeather({
                        { "Extra sunny", "Sunny", "Sunny and windy", "Cloudy", "Rain", "Drizzle", "Foggy", "Lightning" },
                        [] { return State().weather; },
                        [](int weather)
                        {
                            heldWeather = weather;
                            Queue([weather] { Natives::ForceWeatherNow(weather); });
                        } });
                    asi_debug::Menu::SetTeleport({
                        [](Vector& position)
                        {
                            const auto now = State();
                            position = now.position;
                            return now.player;
                        },
                        [](const Vector& position) { Queue([position] { teleport.Start(position); }); } });
                    asi_debug::Menu::SetSpeed({
                        [] { const float speed = heldSpeed; return speed > 0.0f ? speed : State().speed; },
                        [](float speed)
                        {
                            heldSpeed = speed == 1.0f ? 0.0f : speed;
                            if (speed == 1.0f)
                                Queue([] { Natives::SetTimeScale(1.0f); });
                        },
                        0.1f });
                    asi_overlay::Overlay::AddPage("Debug", "Debug menu", Draw, -100);
                };
            }
        } init;
    }
}
#endif
