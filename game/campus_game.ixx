module;
#include "scene_links.hpp"
#include "building_catalog.hpp"
#include "scene_features.hpp"
#include "fog_weather.hpp"

export module CampusGameRuntime;

import std;
import GameApi;
import CampusMenu;
import PocketInventory;
import RadialMenu;
import Level;
import TinoCharacter;
import <glm/gtc/matrix_transform.hpp>;
import "core/log.hpp";

#include "sun_cycle.hpp"
#include "street_lamp.hpp"
#include "scene_transition.hpp"
#include "room_camera.hpp"
#include "building_placement.hpp"

export class CampusGame final : public IGame
{
public:
    std::expected<void, const char*> Initialize(IEngineServices& services, IUiAssets& ui_assets) override
    {
        const auto content = Level::ExecutableContentRoot();
        if (!content)
        {
            error_ = content.error();
            return std::unexpected(error_.c_str());
        }
        Level level(*content);
        const auto opened = level.Open(*content / L"start.json", services);
        if (!opened)
        {
            error_ = "content/start.json: " + opened.error();
            return std::unexpected(error_.c_str());
        }
        Level title(*content);
        if (const auto loaded = title.Open(*content / L"title.json", services); !loaded)
        {
            error_ = "content/title.json: " + loaded.error();
            return std::unexpected(error_.c_str());
        }
        auto logo = ui_assets.LoadUiImage(*content / L"ui" / L"title_logo.png");
        if (!logo) return std::unexpected(logo.error());
        auto prompt = ui_assets.CreateUiText(L"Jua", 28.0f, L"Press Any Key",
            *content / L"ui" / L"fonts" / L"Jua-Regular.ttf");
        if (!prompt) return std::unexpected(prompt.error());

        if (auto started = StartPreview(std::move(level), *content, *content / L"start.json", services, ui_assets);
            !started) return started;
        MeshComponent* greeting = nullptr;
        for (auto* object : title.GetScene().GetLiveObjects())
            if (object->GetLevelId() == "title-tino")
                greeting = dynamic_cast<MeshComponent*>(object);
        if (!greeting) return std::unexpected("Title level requires a title-tino mesh.");
        title_.emplace(std::move(title), std::move(*logo), std::move(*prompt), greeting);
        menu_.BeginPlay();
        return {};
    }

    std::expected<void, const char*> StartPreview(Level level, const std::filesystem::path& content,
        const std::filesystem::path& file, IEngineServices& services, IUiAssets& ui_assets)
    {
        const auto links = scene_links::Read(content);
        if (!links)
        {
            error_ = links.error();
            return std::unexpected(error_.c_str());
        }
        links_ = std::move(*links);
        auto features = scene_features::Read(content);
        if (!features)
        {
            error_ = features.error();
            return std::unexpected(error_.c_str());
        }
        features_ = std::move(*features);
        content_ = content;
        services_ = &services;
        auto mesh = services.LoadMeshAsync(content / L"tino.glb");
        if (const auto ready = mesh.Wait(); !ready)
        {
            error_ = "content/tino.glb: " + ready.error();
            return std::unexpected(error_.c_str());
        }
        tino_mesh_ = std::move(mesh);

        const auto name = file.lexically_relative(content).generic_string();
        if (std::ranges::any_of(features_, [](const auto& entry) { return entry.lamp.has_value(); }))
        {
            lamp_mesh_ = services.LoadMeshAsync(content / "street_lamp.glb");
            if (const auto ready = lamp_mesh_.Wait(); !ready)
                LOG(Error, "Campus street lamp: {}", ready.error());
        }
        const auto* room = FindRoom(name);
        if (auto entered = Enter(name, std::move(level), room ? room->spawn : scene_links::Position{ 2, 0, 0 });
            !entered) return entered;
        buildings_.Load(content, services);
        const auto blueprints = buildings_.Blueprints();
        if (auto initialized = pocket_.Initialize(ui_assets, content, blueprints); !initialized)
            return initialized;
        constexpr std::array labels{
            std::pair{ L"E", 15.0f }, std::pair{ L"B", 15.0f }, std::pair{ L"!", 16.0f },
            std::pair{ L"클릭", 14.0f }, std::pair{ L"Q / E", 14.0f },
            std::pair{ L"R", 15.0f }, std::pair{ L"X", 15.0f },
            std::pair{ L"문 열기", 19.0f }, std::pair{ L"문을 열 수 없습니다", 19.0f },
            std::pair{ L"앉기", 19.0f }, std::pair{ L"일어나기", 19.0f },
            std::pair{ L"건물 배치", 19.0f }, std::pair{ L"건물 철거", 19.0f },
            std::pair{ L"설치", 16.0f }, std::pair{ L"회전", 16.0f },
            std::pair{ L"다음 모델", 16.0f }, std::pair{ L"철거 모드", 16.0f },
            std::pair{ L"철거", 16.0f }, std::pair{ L"배치 모드", 16.0f }, std::pair{ L"종료", 16.0f }
        };
        static_assert(labels.size() == static_cast<std::size_t>(HudLabel::Count));
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [caption, size] = labels[index];
            auto texture = ui_assets.CreateUiText(L"Segoe UI", size, caption);
            if (!texture) return std::unexpected(texture.error());
            hud_labels_[index] = std::move(*texture);
        }
        if (auto initialized = radial_.Initialize(ui_assets, content); !initialized)
            return initialized;
        return menu_.Initialize(ui_assets, content);
    }

    GameFrame Update(double delta_seconds, float aspect_ratio, const Input& input,
        const UiInput& ui_input) override
    {
        if (title_)
        {
            const bool ready = std::exchange(title_->ready, true);
            if (ready && ui_input.focused && ui_input.key_pressed && !transition_.Active())
                transition_.Begin();
            if (!transition_.Update(std::min(delta_seconds, 0.05)))
                return { DrawTitle(delta_seconds, aspect_ratio, ui_input.window), true };

            title_.reset();
            suppress_title_movement_ = input.movement_held;
            delta_seconds = 0;
        }
        if (ui_input.focused && !input.movement_held)
            suppress_title_movement_ = false;

        const bool was_paused = menu_.Paused() || pocket_.Open();
        const bool can_build = buildings_.Available(active_name_);
        const auto radial = !was_paused && !transition_.Active()
            ? radial_.Update(ui_input, can_build)
            : RadialMenu::UpdateResult{};
        if (radial.captured)
        {
            const UiInput released_pointer{ ui_input.window, ui_input.cursor, false, ui_input.focused };
            (void)pocket_.Update(released_pointer, can_build);
            menu_.Update(released_pointer);
            if (radial.action == RadialMenu::Action::Build)
                buildings_.EnterBuildMode();
            else if (radial.action == RadialMenu::Action::Pocket)
                pocket_.Show();
        }
        else if (!transition_.Active())
        {
            const bool was_pocket_open = pocket_.Open();
            if (!menu_.Paused())
            {
                if (const auto blueprint = pocket_.Update(ui_input, can_build))
                    buildings_.SelectBlueprint(*blueprint);
            }
            if (!was_pocket_open && !pocket_.Open())
                menu_.Update(ui_input);
        }
        const bool paused = menu_.Paused() || pocket_.Open();
        if (!was_paused && !paused && !radial.captured)
        {
            elapsed_world_ += delta_seconds;
            cloud_offset_ = std::fmod(cloud_offset_ + static_cast<float>(delta_seconds) * 0.0035f, 1.0f);
            if (transition_.Active())
            {
                if (transition_.Update(std::min(delta_seconds, 0.05)) && pending_door_)
                {
                    if (const auto arrived = Travel(*pending_door_); !arrived)
                    {
                        LOG(Error, "Door '{}': {}", pending_door_->to, arrived.error());
                        failed_door_ = pending_door_;
                    }
                    pending_door_ = nullptr;
                }
            }
            else
            {
                buildings_.HandleKeys(active_name_, ui_input);
                if (!buildings_.Active() && ui_input.focused &&
                    std::ranges::contains(ui_input.events, UiEventType::Interact, &UiEvent::type))
                    Interact();
                if (!transition_.Active())
                {
                    UpdateRoomCamera(input, ui_input);
                    auto player_input = input;
                    if (suppress_title_movement_)
                    {
                        player_input.move_right = 0;
                        player_input.move_forward = 0;
                    }
                    MovePlayer(player_input, delta_seconds);
                }
            }
        }
        const auto seconds_in_day = std::fmod(elapsed_world_, sun_cycle::kDaySeconds);
        const auto hour = sun_cycle::GameHour(seconds_in_day);
        const auto day = static_cast<std::uint64_t>(elapsed_world_ / sun_cycle::kDaySeconds);
        const float fog_strength = fog_weather_.Update(day, seconds_in_day);
        auto& scene = active_->level.GetScene();
        const auto& camera = scene.GetActiveCamera();
        const bool perspective = camera.GetProjectionMode() == ProjectionMode::Perspective;
        auto view = camera.GetViewMatrix();
        auto projection = camera.GetProjectionMatrix(aspect_ratio);
        if (const auto& room_camera = active_->room_camera)
        {
            const float aspect_fit = std::min(aspect_ratio / (16.0f / 9.0f), 1.0f);
            const float scale = perspective ? aspect_fit : aspect_fit / room_camera->DistanceScale();
            view = room_camera->View();
            projection[0][0] *= scale;
            projection[1][1] *= scale;
        }
        const auto eye = perspective
            ? glm::vec4(glm::vec3(active_->room_camera ? glm::inverse(view)[3] : camera.GetWorldMatrix()[3]), 1.0f)
            : glm::vec4(view[0][2], view[1][2], view[2][2], 0.0f);
        const glm::mat4 view_projection = projection * view;
        const auto player = active_->tino->GetLocalTransform().position;
        WorldCurve world_curve;
        if (!active_->room && perspective)
        {
            const glm::vec2 forward{ -view[0][2], -view[2][2] };
            if (glm::dot(forward, forward) > 0.0001f)
            {
                const bool campus = active_name_ == "start.json";
                world_curve = { { player.x, player.z }, glm::normalize(forward), 4.0f,
                    campus ? .014f : .035f, campus ? 12.0f : 19.0f };
            }
        }
        const bool can_place = buildings_.Available(active_name_);
        std::optional<WorkshopHud> workshop;
        if (!paused && !radial_.Open() && !transition_.Active() && buildings_.Active() && can_place)
            workshop = LayoutWorkshop(ui_input.window, buildings_.Demolishing());

        std::optional<PlacementPreview> building_preview;
        if (!was_paused && !radial.captured && workshop && !PlacementPointerBlocked(ui_input, workshop->bounds))
            building_preview = buildings_.Update(scene, view_projection, ui_input, player, world_curve);
        else
            buildings_.CancelClick();
        RenderData frame{ view_projection, scene.CollectRenderItems(), eye };
        frame.placement_preview = std::move(building_preview);
        frame.world_curve = world_curve;
        if (active_->room)
        {
            const auto light = glm::normalize(glm::vec3{ .34f, 1.0f, .52f });
            frame.direction_to_light = light;
            frame.sky_ambient = { .62f, .53f, .42f };
            frame.ground_ambient = { .30f, .25f, .22f };
            const auto& bounds = active_->room->bounds;
            const float extent = std::max({ 4.0f, bounds[2] - bounds[0], bounds[3] - bounds[1] });
            const glm::vec3 center{ std::midpoint(bounds[0], bounds[2]), 1, std::midpoint(bounds[1], bounds[3]) };
            frame.light_view_projection = glm::ortho(-extent, extent, -extent, extent, .1f, 4 * extent) *
                glm::lookAt(center + 2 * extent * light, center, glm::vec3{ 0, 1, 0 });
            frame.shadows_enabled = true;
        }
        else
        {
            LightOutdoor(frame, camera, view, aspect_ratio, hour, player);
            frame.fog.density *= fog_strength;
            frame.fog.time = static_cast<float>(elapsed_world_);
            frame.sky_atmosphere.cloud_offset = cloud_offset_;
        }
        if (const auto* features = active_->features; features && features->lamp)
            street_lamp::AddToFrame(frame, lamp_mesh_, ToVector(*features->lamp), hour);
        if (transition_.Active())
        {
            frame.ui.window = ui_input.window;
            DrawTransition(frame.ui);
        }
        else if (radial_.Open())
            frame.ui = radial_.Draw(ui_input.window, can_place);
        else if (pocket_.Open())
            frame.ui = pocket_.Draw(ui_input, can_place);
        else
        {
            frame.ui = menu_.Draw(ui_input.window);
            if (!paused)
                pocket_.DrawLauncher(frame.ui);
            if (workshop)
                DrawWorkshop(frame.ui, *workshop);
            else if (!menu_.Paused())
                DrawInteractionPrompt(frame.ui);
        }
        const bool capture_cursor = !paused && !radial_.Open() && !workshop;
        return { std::move(frame), paused || radial.captured || transition_.Active(), capture_cursor };
    }
    void Shutdown() override
    {
        title_.reset();
        buildings_ = {};
        active_ = nullptr;
        scenes_.clear();
        tino_mesh_ = {};
        lamp_mesh_ = {};
    }

private:
    struct TitleScene
    {
        Level level;
        UiTextureHandle logo, prompt;
        MeshComponent* greeting;
        double seconds = 0;
        bool ready = false;
    };

    static void LightOutdoor(RenderData& frame, const CameraComponent& camera, const glm::mat4& view,
        float aspect_ratio, double hour, glm::vec3 shadow_center)
    {
        sun_cycle::ApplySunCycle(frame, hour, shadow_center);
        const auto sky_projection = camera.GetProjectionMode() == ProjectionMode::Perspective
            ? camera.GetProjectionMatrix(aspect_ratio)
            : glm::perspective(glm::radians(60.0f), aspect_ratio, 0.1f, 10.0f);
        frame.sky_view_projection = sky_projection * glm::mat4(glm::mat3(view));
        frame.sky_enabled = true;
    }

    void DrawTransition(UiFrame& frame) const
    {
        const auto window = frame.window;
        const float radius = std::hypot(window.width, window.height) * 0.5f + 1.0f;
        frame.quads.push_back({ { 0, 0, window.width, window.height },
            { 0, 0, 0, 1 }, {}, 0, radius * transition_.Openness() });
    }

    RenderData DrawTitle(double delta_seconds, float aspect_ratio, UiSize window)
    {
        auto& title = *title_;
        title.seconds += delta_seconds;
        title.greeting->SetAnimationTime(title.seconds);
        auto& scene = title.level.GetScene();
        const auto& camera = scene.GetActiveCamera();
        const auto view = camera.GetViewMatrix();
        const auto eye = camera.GetProjectionMode() == ProjectionMode::Perspective
            ? glm::vec4(glm::vec3(camera.GetWorldMatrix()[3]), 1.0f)
            : glm::vec4(view[0][2], view[1][2], view[2][2], 0.0f);
        RenderData frame{ camera.GetProjectionMatrix(aspect_ratio) * view, scene.CollectRenderItems(), eye };
        LightOutdoor(frame, camera, view, aspect_ratio, 10.0, { 2, 0, -5.5f });
        frame.fog.time = static_cast<float>(title.seconds);
        frame.sky_atmosphere.cloud_offset = static_cast<float>(std::fmod(title.seconds * 0.0035, 1.0));

        frame.ui.window = window;
        const auto logo = title.logo->Size();
        const float logo_scale = std::min(window.width * .56f / logo.width, window.height * .42f / logo.height);
        campus_ui::Text(frame.ui, title.logo, { window.width * .5f, window.height * .24f },
            logo_scale, campus_ui::white);

        const auto prompt = title.prompt->Size();
        const float prompt_scale = std::min(window.width * .6f / prompt.width, window.height / 720.0f);
        const UiPoint center{ window.width * .5f, window.height * .87f };
        auto shadow = campus_ui::ink;
        shadow[3] = .3f;
        campus_ui::Text(frame.ui, title.prompt,
            { center.x, center.y + prompt_scale }, prompt_scale, shadow);
        campus_ui::Text(frame.ui, title.prompt, center, prompt_scale, campus_ui::white);
        if (transition_.Active())
            DrawTransition(frame.ui);
        return frame;
    }

    struct LoadedScene
    {
        Level level;
        Tino* tino;
        const scene_links::Room* room;
        const scene_features::Features* features;
        std::optional<RoomCamera> room_camera;
        MeshHandle seated_mesh;
    };

    static glm::vec3 ToVector(const scene_links::Position& position)
    {
        return { position[0], position[1], position[2] };
    }

    const scene_links::Room* FindRoom(std::string_view name) const
    {
        const auto room = std::ranges::find(links_.rooms, name, &scene_links::Room::scene);
        return room == links_.rooms.end() ? nullptr : &*room;
    }

    std::expected<void, const char*> Enter(const std::string& name, Level level, const scene_links::Position& position)
    {
        auto& scene = level.GetScene();
        const auto* room = FindRoom(name);
        auto* tino = scene.SpawnActor<Tino>(tino_mesh_);
        std::optional<RoomCamera> room_camera;
        if (room)
        {
            const auto& camera = scene.GetActiveCamera();
            const auto view = camera.GetViewMatrix();
            const auto& bounds = room->bounds;
            room_camera.emplace(glm::vec3{ std::midpoint(bounds[0], bounds[2]), 1,
                std::midpoint(bounds[1], bounds[3]) }, glm::vec3(camera.GetWorldMatrix()[3]),
                glm::vec3{ view[0][2], view[1][2], view[2][2] });
        }
        else if (const auto camera = scene.SetActiveCamera(tino->GetCamera()); !camera)
            return camera;
        const auto found = std::ranges::find(features_, name, &scene_features::Features::scene);
        const auto* features = found != features_.end() ? &*found : nullptr;
        MeshHandle seated_mesh;
        if (features && !features->seats.empty())
        {
            seated_mesh = services_->LoadMeshAsync(content_ / "library" / "tino_sit.glb");
            if (const auto ready = seated_mesh.Wait(); !ready)
                LOG(Error, "Seating mesh for '{}': {}", name, ready.error());
        }
        active_ = &scenes_.try_emplace(name, LoadedScene{ std::move(level), tino, room, features,
            std::move(room_camera), std::move(seated_mesh) }).first->second;
        active_name_ = name;
        SetPlayerPosition(position);
        return {};
    }

    void SetPlayerPosition(const scene_links::Position& position)
    {
        if (auto& camera = active_->room_camera)
        {
            camera->Reset();
            active_->tino->SetRoomCameraHeading(camera->Heading());
        }
        auto transform = active_->tino->GetLocalTransform();
        transform.position = ToVector(position);
        active_->tino->SetLocalTransform(transform);
        active_->tino->SetInput({});
        active_->level.GetScene().Update(0);
    }

    std::expected<void, std::string> Travel(const scene_links::Door& door)
    {
        if (const auto loaded = scenes_.find(door.to); loaded != scenes_.end())
        {
            active_ = &loaded->second;
            active_name_ = loaded->first;
            SetPlayerPosition(door.arrival);
            return {};
        }
        Level level(content_);
        if (const auto opened = level.Open(content_ / door.to, *services_); !opened)
            return std::unexpected(opened.error());
        if (const auto entered = Enter(door.to, std::move(level), door.arrival); !entered)
            return std::unexpected(entered.error());
        return {};
    }

    const scene_links::Door* NearbyDoor() const
    {
        const auto position = active_->tino->GetLocalTransform().position;
        const scene_links::Door* closest = nullptr;
        float best_distance = 1.4f;
        for (const auto& door : links_.doors)
        {
            if (door.from != active_name_) continue;
            const float distance = glm::distance(position, ToVector(door.position));
            if (distance < best_distance)
            {
                best_distance = distance;
                closest = &door;
            }
        }
        return closest;
    }

    const scene_features::Seat* NearbySeat() const
    {
        if (!active_->features || active_->seated_mesh.Status() != MeshStatus::Ready)
            return nullptr;

        const auto position = active_->tino->GetLocalTransform().position;
        const scene_features::Seat* closest = nullptr;
        float best_distance = .70f;
        for (const auto& seat : active_->features->seats)
        {
            const float distance = glm::distance(position, ToVector(seat.approach));
            if (distance < best_distance)
            {
                best_distance = distance;
                closest = &seat;
            }
        }
        return closest;
    }

    struct Stand {};
    using Interaction = std::variant<std::monostate, Stand, const scene_links::Door*, const scene_features::Seat*>;

    Interaction AvailableInteraction() const
    {
        if (active_->tino->UsingSeat()) return Stand{};
        if (const auto* door = NearbyDoor()) return door;
        if (const auto* seat = NearbySeat()) return seat;
        return {};
    }

    void Interact()
    {
        const auto interaction = AvailableInteraction();
        if (std::holds_alternative<Stand>(interaction))
            active_->tino->Stand();
        else if (const auto* door = std::get_if<const scene_links::Door*>(&interaction))
        {
            failed_door_ = nullptr;
            pending_door_ = *door;
            transition_.Begin();
        }
        else if (const auto* seat = std::get_if<const scene_features::Seat*>(&interaction))
            active_->tino->Sit(active_->seated_mesh, ToVector((*seat)->position), glm::radians((*seat)->yaw_degrees));
    }

    void UpdateRoomCamera(const Input& input, const UiInput& ui_input)
    {
        auto& camera = active_->room_camera;
        if (!camera || !ui_input.focused) return;
        if (input.scroll_y != 0.0) camera->Zoom(input.scroll_y);
        double x = input.orbit_x, y = input.orbit_y;
        for (const auto& event : ui_input.events)
        {
            switch (event.type)
            {
            case UiEventType::OrbitLeft: x -= 75; break;
            case UiEventType::OrbitRight: x += 75; break;
            case UiEventType::OrbitUp: y += 30; break;
            case UiEventType::OrbitDown: y -= 30; break;
            default: break;
            }
        }
        if (x == 0 && y == 0) return;
        camera->Orbit(x, y);
        active_->tino->SetRoomCameraHeading(camera->Heading());
    }

    void MovePlayer(const Input& input, double seconds)
    {
        auto& scene = active_->level.GetScene();
        auto& tino = *active_->tino;
        const auto previous = tino.GetLocalTransform().position;
        const bool using_seat = tino.UsingSeat();
        tino.SetInput(input);
        scene.Update(active_->room ? std::min(seconds, 0.05) : seconds);
        if (const auto* room = active_->room; room && !using_seat)
        {
            auto transform = tino.GetLocalTransform();
            auto& position = transform.position;
            if (!scene_links::Walkable(*room, position.x, previous.z)) position.x = previous.x;
            if (!scene_links::Walkable(*room, position.x, position.z)) position.z = previous.z;
            tino.SetLocalTransform(transform);
        }
        else if (const auto* features = active_->features; !active_->room && features && features->walk_bounds)
        {
            const auto& box = *features->walk_bounds;
            auto transform = tino.GetLocalTransform();
            transform.position.x = std::clamp(transform.position.x, box[0], box[2]);
            transform.position.z = std::clamp(transform.position.z, box[1], box[3]);
            tino.SetLocalTransform(transform);
        }
    }

    enum class HudLabel
    {
        Interact, Build, Alert, Click, Rotate, Next, SwitchMode,
        OpenDoor, DoorError, Sit, Stand, BuildMode, DemolishMode,
        Place, Turn, NextModel, ToDemolish, Demolish, ToBuild, Exit, Count
    };

    struct HudHint
    {
        HudLabel key;
        HudLabel action;
    };

    static constexpr std::array kBuildHints{
        HudHint{ HudLabel::Click, HudLabel::Place }, HudHint{ HudLabel::Rotate, HudLabel::Turn },
        HudHint{ HudLabel::Next, HudLabel::NextModel }, HudHint{ HudLabel::SwitchMode, HudLabel::ToDemolish },
        HudHint{ HudLabel::Build, HudLabel::Exit }
    };
    static constexpr std::array kDemolishHints{
        HudHint{ HudLabel::Click, HudLabel::Demolish }, HudHint{ HudLabel::SwitchMode, HudLabel::ToBuild },
        HudHint{ HudLabel::Build, HudLabel::Exit }
    };

    struct WorkshopHud
    {
        UiRect bounds;
        float scale;
        std::span<const HudHint> hints;
        std::size_t columns;
        bool demolishing;
    };

    static constexpr float kHintGap = 16;
    static constexpr float kHintRowHeight = 32;
    static constexpr float kHintPadding = 14;
    static constexpr float kHudMargin = 24;

    [[nodiscard]] const UiTextureHandle& HudTexture(HudLabel label) const
    {
        return hud_labels_[static_cast<std::size_t>(label)];
    }

    [[nodiscard]] float KeyWidth(HudLabel key) const
    {
        return std::max(26.0f, HudTexture(key)->Size().width + 14);
    }

    [[nodiscard]] float HintWidth(HudHint hint) const
    {
        return KeyWidth(hint.key) + 8 + HudTexture(hint.action)->Size().width;
    }

    [[nodiscard]] float RowWidth(std::span<const HudHint> hints) const
    {
        float width = 0;
        for (const auto hint : hints)
            width += HintWidth(hint) + kHintGap;
        return hints.empty() ? 0 : width - kHintGap;
    }

    void DrawHint(UiFrame& frame, HudHint hint, UiPoint left, float scale, UiColor accent) const
    {
        const float key_width = KeyWidth(hint.key) * scale;
        campus_ui::Fill(frame, { left.x, left.y - 13 * scale, key_width, 26 * scale }, accent, 7 * scale);
        campus_ui::Text(frame, HudTexture(hint.key), { left.x + key_width / 2, left.y }, scale);
        const auto& action = HudTexture(hint.action);
        campus_ui::Text(frame, action, { left.x + key_width + (8 + action->Size().width / 2) * scale, left.y }, scale);
    }

    [[nodiscard]] std::optional<HudHint> InteractionHint() const
    {
        const auto interaction = AvailableInteraction();
        if (std::holds_alternative<Stand>(interaction))
            return HudHint{ HudLabel::Interact, HudLabel::Stand };
        if (const auto* door = std::get_if<const scene_links::Door*>(&interaction))
            return *door == failed_door_
                ? HudHint{ HudLabel::Alert, HudLabel::DoorError }
                : HudHint{ HudLabel::Interact, HudLabel::OpenDoor };
        if (std::holds_alternative<const scene_features::Seat*>(interaction))
            return HudHint{ HudLabel::Interact, HudLabel::Sit };
        if (buildings_.Available(active_name_))
            return HudHint{ HudLabel::Build, HudLabel::BuildMode };
        return {};
    }

    void DrawInteractionPrompt(UiFrame& frame) const
    {
        const auto hint = InteractionHint();
        if (!hint) return;
        const float width = HintWidth(*hint) + 2 * kHintPadding;
        const float scale = std::min(campus_ui::Scale(frame.window), frame.window.width / (width + 2 * kHudMargin));
        const auto box = PlaceUi(frame.window, { width * scale, 46 * scale }, UiAnchor::BottomLeft,
            { (frame.window.width - width * scale) / 2, -kHudMargin * scale });
        campus_ui::Fill(frame, { box.x, box.y + 4 * scale, box.width, box.height }, campus_ui::shadow, 14 * scale);
        campus_ui::Fill(frame, box, campus_ui::paper, 14 * scale);
        DrawHint(frame, *hint, { box.x + kHintPadding * scale, box.y + box.height / 2 }, scale,
            hint->key == HudLabel::Alert ? campus_ui::alert : campus_ui::honey);
    }

    [[nodiscard]] WorkshopHud LayoutWorkshop(UiSize window, bool demolishing) const
    {
        const auto hints = demolishing ? std::span<const HudHint>{ kDemolishHints } : std::span<const HudHint>{ kBuildHints };
        const float scale = campus_ui::Scale(window);
        const float width = RowWidth(hints) + 2 * kHintPadding;
        const auto columns = (width + 2 * kHudMargin) * scale <= window.width ? hints.size() : (hints.size() + 1) / 2;
        const auto second_row = hints.subspan(columns);
        const float panel_width = std::max(RowWidth(hints.first(columns)), RowWidth(second_row)) + 2 * kHintPadding;
        const float panel_height = 54 + (second_row.empty() ? kHintRowHeight : 2 * kHintRowHeight);
        const float fit = std::min(scale, window.width / (panel_width + 2 * kHudMargin));
        const auto bounds = PlaceUi(window, { panel_width * fit, panel_height * fit }, UiAnchor::BottomLeft,
            { (window.width - panel_width * fit) / 2, -kHudMargin * fit });
        return { bounds, fit, hints, columns, demolishing };
    }

    void DrawWorkshop(UiFrame& frame, const WorkshopHud& layout) const
    {
        const auto& [box, scale, hints, columns, demolishing] = layout;
        const auto accent = demolishing ? campus_ui::alert : campus_ui::honey;
        campus_ui::Fill(frame, { box.x, box.y + 5 * scale, box.width, box.height }, campus_ui::shadow, 15 * scale);
        campus_ui::Fill(frame, box, campus_ui::paper, 15 * scale);
        const auto& title = HudTexture(demolishing ? HudLabel::DemolishMode : HudLabel::BuildMode);
        const UiRect heading{ box.x + 8 * scale, box.y + 8 * scale, box.width - 16 * scale, 32 * scale };
        campus_ui::Fill(frame, heading, accent, 8 * scale);
        campus_ui::Text(frame, title, { box.x + box.width / 2, heading.y + heading.height / 2 }, scale);

        float y = box.y + 62 * scale;
        for (const auto row : { hints.first(columns), hints.subspan(columns) })
        {
            float x = box.x + (box.width - RowWidth(row) * scale) / 2;
            for (const auto hint : row)
            {
                DrawHint(frame, hint, { x, y }, scale, campus_ui::honey);
                x += (HintWidth(hint) + kHintGap) * scale;
            }
            y += kHintRowHeight * scale;
        }
    }

    [[nodiscard]] bool PlacementPointerBlocked(const UiInput& input, UiRect workshop) const
    {
        const auto on_hud = [&](UiPoint cursor) {
            return workshop.Contains(cursor) || menu_.PointerOverControl(input.window, cursor) ||
                pocket_.PointerOverLauncher(input.window, cursor);
        };
        return on_hud(input.cursor) || std::ranges::any_of(input.events, [&](const auto& event) {
            return (event.type == UiEventType::Press || event.type == UiEventType::Release) && on_hud(event.cursor);
        });
    }

    std::filesystem::path content_;
    IEngineServices* services_ = nullptr;
    MeshHandle tino_mesh_;
    MeshHandle lamp_mesh_;
    scene_links::Links links_;
    std::vector<scene_features::Features> features_;
    std::map<std::string, LoadedScene> scenes_;
    LoadedScene* active_ = nullptr;
    std::string active_name_;
    SceneTransition transition_;
    std::optional<TitleScene> title_;
    bool suppress_title_movement_ = false;
    const scene_links::Door* pending_door_ = nullptr;
    const scene_links::Door* failed_door_ = nullptr;
    std::array<UiTextureHandle, static_cast<std::size_t>(HudLabel::Count)> hud_labels_;
    BuildingPlacement buildings_;
    CampusMenu menu_;
    PocketInventory pocket_;
    RadialMenu radial_;
    std::string error_;
    double elapsed_world_ = 0.0;
    FogWeather fog_weather_;
    float cloud_offset_ = 0.0f;
};
