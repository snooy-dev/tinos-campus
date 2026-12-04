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
        return StartPreview(std::move(level), *content, *content / L"start.json", services, ui_assets);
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
        const auto blueprints = buildings_.BlueprintNames();
        if (auto initialized = pocket_.Initialize(ui_assets, blueprints); !initialized)
            return initialized;
        for (const auto& [target, caption] : std::array{
            std::pair{ &door_prompt_, L"E  문 열기" }, std::pair{ &door_error_, L"문을 열 수 없습니다" },
            std::pair{ &sit_prompt_, L"E  앉기" }, std::pair{ &stand_prompt_, L"E  일어나기" },
            std::pair{ &build_prompt_, L"B  건물 배치" },
            std::pair{ &build_controls_, L"클릭 설치   Q/E 회전   R 모델 변경   X 철거   B 종료" },
            std::pair{ &demolish_controls_, L"클릭 철거   X 배치로   B 종료" } })
        {
            auto label = ui_assets.CreateUiText(L"Segoe UI", 20, caption);
            if (!label) return std::unexpected(label.error());
            *target = std::move(*label);
        }
        return menu_.Initialize(ui_assets, content);
    }

    GameFrame Update(double delta_seconds, float aspect_ratio, const Input& input,
        const UiInput& ui_input) override
    {
        const bool was_paused = menu_.Paused() || pocket_.Open();
        if (!transition_.Active())
        {
            const bool was_pocket_open = pocket_.Open();
            if (!menu_.Paused())
            {
                if (const auto blueprint = pocket_.Update(ui_input, buildings_.Available(active_name_)))
                    buildings_.SelectBlueprint(*blueprint);
            }
            if (!was_pocket_open && !pocket_.Open())
                menu_.Update(ui_input);
        }
        const bool paused = menu_.Paused() || pocket_.Open();
        if (!was_paused && !paused)
        {
            elapsed_world_ += delta_seconds;
            cloud_offset_ = std::fmod(cloud_offset_ + static_cast<float>(delta_seconds) * 0.0035f, 1.0f);
            if (transition_.Active())
            {
                if (transition_.Update(std::min(delta_seconds, 0.05)))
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
                    MovePlayer(input, delta_seconds);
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
                world_curve = { { player.x, player.z }, glm::normalize(forward), 4.0f, .035f, 19.0f };
        }
        std::optional<PlacementPreview> building_preview;
        const auto over_launcher = [&](UiPoint point) {
            return pocket_.PointerOverLauncher(ui_input.window, point);
        };
        const bool on_launcher = ui_input.pointer_available &&
            (over_launcher(ui_input.cursor) || std::ranges::any_of(ui_input.events, [&](const UiEvent& event) {
                return (event.type == UiEventType::Press || event.type == UiEventType::Release) &&
                    over_launcher(event.cursor);
            }));
        const bool can_place = buildings_.Available(active_name_);
        if (!was_paused && !paused && !transition_.Active() && can_place && !on_launcher)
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
            sun_cycle::ApplySunCycle(frame, hour, player);
            frame.fog.density *= fog_strength;
            frame.fog.time = static_cast<float>(elapsed_world_);
            frame.sky_atmosphere.cloud_offset = cloud_offset_;
            const auto sky_projection = camera.GetProjectionMode() == ProjectionMode::Perspective
                ? camera.GetProjectionMatrix(aspect_ratio)
                : glm::perspective(glm::radians(60.0f), aspect_ratio, 0.1f, 10.0f);
            frame.sky_view_projection = sky_projection * glm::mat4(glm::mat3(view));
            frame.sky_enabled = true;
        }
        if (const auto* features = active_->features; features && features->lamp)
            street_lamp::AddToFrame(frame, lamp_mesh_, ToVector(*features->lamp), hour);
        frame.ui = pocket_.Open() ? pocket_.Draw(ui_input.window, can_place) : menu_.Draw(ui_input.window);
        if (!paused && !transition_.Active())
        {
            pocket_.DrawLauncher(frame.ui);
            if (buildings_.Active() && can_place)
                DrawInteractionPrompt(frame.ui, buildings_.Demolishing() ? demolish_controls_ : build_controls_);
            else if (const auto* prompt = InteractionPrompt(AvailableInteraction()))
                DrawInteractionPrompt(frame.ui, *prompt);
            else if (can_place)
                DrawInteractionPrompt(frame.ui, build_prompt_);
        }
        if (const float opacity = transition_.Opacity(); opacity > 0)
            frame.ui.quads.push_back({ { 0, 0, ui_input.window.width, ui_input.window.height }, { 0, 0, 0, opacity } });
        return { std::move(frame), paused || transition_.Active() };
    }
    void Shutdown() override
    {
        buildings_ = {};
        active_ = nullptr;
        scenes_.clear();
        tino_mesh_ = {};
        lamp_mesh_ = {};
    }

private:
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

    const UiTextureHandle* InteractionPrompt(const Interaction& interaction) const
    {
        if (std::holds_alternative<Stand>(interaction)) return &stand_prompt_;
        if (const auto* door = std::get_if<const scene_links::Door*>(&interaction))
            return *door == failed_door_ ? &door_error_ : &door_prompt_;
        if (std::holds_alternative<const scene_features::Seat*>(interaction)) return &sit_prompt_;
        return nullptr;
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
    }

    static void DrawInteractionPrompt(UiFrame& frame, const UiTextureHandle& label)
    {
        const auto size = label->Size();
        const UiRect box{ (frame.window.width - size.width - 32) / 2,
            frame.window.height - size.height - 40, size.width + 32, size.height + 16 };
        frame.quads.push_back({ box, { .07f, .12f, .12f, .92f } });
        frame.quads.push_back({ { box.x + 16, box.y + 8, size.width, size.height }, { 1, 1, 1, 1 }, label });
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
    const scene_links::Door* pending_door_ = nullptr;
    const scene_links::Door* failed_door_ = nullptr;
    UiTextureHandle door_prompt_, door_error_;
    UiTextureHandle sit_prompt_, stand_prompt_;
    UiTextureHandle build_prompt_, build_controls_, demolish_controls_;
    BuildingPlacement buildings_;
    CampusMenu menu_;
    PocketInventory pocket_;
    std::string error_;
    double elapsed_world_ = 0.0;
    FogWeather fog_weather_;
    float cloud_offset_ = 0.0f;
};
