module;
#include "scene_links.hpp"
#include "building_catalog.hpp"
#include "scene_features.hpp"
#include "chair_push.hpp"
#include "fog_weather.hpp"

export module CampusGameRuntime;

import std;
import GameApi;
import CampusMenu;
import CampusDialogue;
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
        auto prompt = campus_ui::CreateText(ui_assets, *content, 28.0f, L"Press Any Key");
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
            std::pair{ L"Q", 14.0f },
            std::pair{ L"R", 15.0f }, std::pair{ L"X", 15.0f },
            std::pair{ L"문 열기", 19.0f }, std::pair{ L"문을 열 수 없습니다", 19.0f },
            std::pair{ L"앉기", 19.0f }, std::pair{ L"일어나기", 19.0f },
            std::pair{ L"건물 배치", 19.0f }, std::pair{ L"건물 철거", 19.0f },
            std::pair{ L"설치", 16.0f }, std::pair{ L"왼쪽 회전", 16.0f },
            std::pair{ L"다음 모델", 16.0f }, std::pair{ L"철거 모드", 16.0f },
            std::pair{ L"철거", 16.0f }, std::pair{ L"배치 모드", 16.0f }, std::pair{ L"종료", 16.0f },
            std::pair{ L"Tab", 14.0f }, std::pair{ L"메뉴", 16.0f }, std::pair{ L"오른쪽 회전", 16.0f },
            std::pair{ L"총장님과 대화하기", 19.0f }
        };
        static_assert(labels.size() == static_cast<std::size_t>(HudLabel::Count));
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [caption, size] = labels[index];
            auto texture = campus_ui::CreateText(ui_assets, content, size, caption);
            if (!texture) return std::unexpected(texture.error());
            hud_labels_[index] = std::move(*texture);
        }
        if (auto initialized = radial_.Initialize(ui_assets, content); !initialized)
            return initialized;
        if (auto initialized = dialogue_.Initialize(ui_assets, content); !initialized)
            return initialized;
        return menu_.Initialize(ui_assets, content);
    }

    GameFrame Update(double delta_seconds, float aspect_ratio, const Input& input,
        const UiInput& ui_input) override
    {
        if (title_ && title_->state != TitleState::Hidden)
        {
            const bool ready = std::exchange(title_->state, TitleState::Ready) == TitleState::Ready;
            if (ready && ui_input.focused && ui_input.key_pressed && !transition_.Active())
                transition_.Begin();
            if (!transition_.Update(std::min(delta_seconds, 0.05)))
                return { DrawTitle(delta_seconds, aspect_ratio, ui_input.window), true };

            title_->state = TitleState::Hidden;
            menu_.BeginPlay();
            suppress_title_movement_ = input.movement_held;
            delta_seconds = 0;
        }
        if (ui_input.focused && !input.movement_held)
            suppress_title_movement_ = false;

        const bool was_talking = dialogue_.Open();
        const bool was_paused = menu_.Paused() || pocket_.Open();
        const bool can_build = buildings_.Available(active_name_);
        const auto radial = !was_talking && !was_paused && !transition_.Active()
            ? radial_.Update(ui_input, can_build)
            : RadialMenu::UpdateResult{};
        if (was_talking)
        {
            if (const auto next = dialogue_.Update(ui_input))
                restoration_stage_ = *next;
        }
        else if (radial.captured)
        {
            const UiInput released_pointer{ ui_input.window, ui_input.cursor, false, ui_input.focused };
            (void)pocket_.Update(released_pointer, can_build);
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
            if (!was_pocket_open && !pocket_.Open() &&
                menu_.Update(ui_input) == CampusMenu::Action::ReturnToTitle && title_)
            {
                title_->state = TitleState::Opening;
                title_->seconds = 0;
                return { DrawTitle(0, aspect_ratio, ui_input.window), true };
            }
        }
        bool apply_from_toolbar = false;
        bool pointer_on_toolbar = false;
        const bool paused = menu_.Paused() || pocket_.Open();
        if (was_talking || paused || radial.captured || transition_.Active()) workshop_interaction_.Reset();
        if (!was_talking && !was_paused && !paused && !radial.captured)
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
                const bool was_building = buildings_.Active();
                buildings_.HandleKeys(active_name_, ui_input);
                if (!was_building || !buildings_.Active()) placement_cursor_.reset();
                if (buildings_.Active() && can_build)
                {
                    const auto toolbar = LayoutWorkshop(ui_input.window, buildings_.Demolishing());
                    pointer_on_toolbar = PlacementPointerBlocked(ui_input, toolbar.bounds);
                    auto pointer = ui_input;
                    std::erase_if(pointer.events, [](const auto& event) {
                        return event.type != UiEventType::Press && event.type != UiEventType::Release &&
                            event.type != UiEventType::Cancel;
                    });
                    const auto action = workshop_interaction_.Update(toolbar.buttons, pointer);
                    if (action.button)
                    {
                        const auto command = WorkshopControls(toolbar.demolishing)[action.button - 1].command;
                        if (command == UiEventType::Activate) apply_from_toolbar = true;
                        else buildings_.HandleAction(command);
                    }
                }
                else workshop_interaction_.Reset();
                if (!buildings_.Active() && ui_input.focused &&
                    std::ranges::contains(ui_input.events, UiEventType::Interact, &UiEvent::type))
                    Interact();
                if (!transition_.Active() && !dialogue_.Open())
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
        const bool dialogue_captured = was_talking || dialogue_.Open();
        const bool can_place = buildings_.Available(active_name_);
        std::optional<WorkshopHud> workshop;
        if (!dialogue_captured && !paused && !radial_.Open() && !transition_.Active() &&
            buildings_.Active() && can_place)
            workshop = LayoutWorkshop(ui_input.window, buildings_.Demolishing());

        std::optional<PlacementPreview> building_preview;
        if (!was_paused && !radial.captured && workshop)
        {
            auto placement = ui_input;
            if (pointer_on_toolbar || PlacementPointerBlocked(ui_input, workshop->bounds))
            {
                std::erase_if(placement.events, [](const auto& event) {
                    return event.type == UiEventType::Press || event.type == UiEventType::Release;
                });
                placement.pointer_available = placement.pointer_available && placement_cursor_.has_value();
                placement.cursor = placement_cursor_.value_or(UiPoint{});
                buildings_.CancelClick();
            }
            else if (ui_input.focused && ui_input.pointer_available)
                placement_cursor_ = ui_input.cursor;
            if (apply_from_toolbar) placement.events.push_back({ UiEventType::Activate });
            building_preview = buildings_.Update(scene, view_projection, placement, player, world_curve,
                StaticObstacles());
        }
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
        else if (dialogue_.Open())
            frame.ui = dialogue_.Draw(ui_input.window);
        else if (radial_.Open())
            frame.ui = radial_.Draw(ui_input.window, can_place);
        else if (pocket_.Open())
            frame.ui = pocket_.Draw(ui_input, can_place);
        else
        {
            frame.ui = menu_.Draw(ui_input.window);
            if (workshop)
                DrawWorkshop(frame.ui, *workshop);
            if (!menu_.Paused() && !dialogue_captured)
            {
                DrawGameplayHints(frame);
                if (active_->president ||
                    (active_name_ == "library.json" && restoration_stage_ != RestorationStage::Meet))
                    dialogue_.DrawObjective(frame.ui, CurrentRestorationStage());
            }
        }
        const bool capture_cursor = !dialogue_.Open() && !paused && !radial_.Open() && !workshop;
        return { std::move(frame), dialogue_captured || paused || radial.captured || transition_.Active(),
            capture_cursor };
    }
    void Shutdown() override
    {
        title_.reset();
        dialogue_.Close();
        buildings_ = {};
        restoration_stage_ = RestorationStage::Meet;
        active_ = nullptr;
        scenes_.clear();
        tino_mesh_ = {};
        lamp_mesh_ = {};
    }

private:
    enum class TitleState { Opening, Ready, Hidden };

    struct TitleScene
    {
        Level level;
        UiTextureHandle logo, prompt;
        MeshComponent* greeting;
        double seconds = 0;
        TitleState state = TitleState::Opening;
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
        Actor* president;
        const scene_links::Room* room;
        const scene_features::Features* features;
        std::optional<RoomCamera> room_camera;
        MeshHandle seated_mesh;
        std::vector<Actor*> chairs;
        std::vector<chair_push::Body> chair_bodies;
        std::vector<scene_links::Footprint> reserved;
        chair_push::Push push;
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
        if (features && (!features->seats.empty() || !features->chairs.empty()))
        {
            seated_mesh = services_->LoadMeshAsync(content_ / "library" / "tino_sit.glb");
            if (const auto ready = seated_mesh.Wait(); !ready)
                LOG(Error, "Seating mesh for '{}': {}", name, ready.error());
        }
        Actor* president = nullptr;
        for (auto* object : scene.GetLiveObjects())
            if (object->GetLevelId() == "campus-guide")
                president = dynamic_cast<Actor*>(object);
        std::vector<Actor*> chairs;
        std::vector<chair_push::Body> chair_bodies;
        std::vector<scene_links::Footprint> reserved;
        if (room && features && !features->chairs.empty())
        {
            const auto objects = scene.GetLiveObjects();
            for (const auto& chair : features->chairs)
            {
                const auto found = std::ranges::find_if(objects, [&](const GameObject* object) {
                    return object->GetLevelId() == chair.actor;
                });
                auto* actor = found == objects.end() ? nullptr : dynamic_cast<Actor*>(*found);
                if (!actor)
                {
                    error_ = name + ": missing chair actor " + chair.actor;
                    return std::unexpected(error_.c_str());
                }
                const auto position = actor->GetLocalTransform().position;
                chairs.push_back(actor);
                chair_bodies.push_back({ chair.bounds, chair.clearance, { position.x, position.z } });
            }
            const auto keep_clear = [&](const auto& position) {
                constexpr float margin = .36f;
                const auto x = position[0], z = position[2];
                reserved.push_back({ x - margin, z - margin, x + margin, z + margin });
            };
            keep_clear(room->spawn);
            for (const auto& door : links_.doors)
            {
                if (door.from == name) keep_clear(door.position);
                if (door.to == name) keep_clear(door.arrival);
            }
        }
        active_ = &scenes_.try_emplace(name, LoadedScene{ std::move(level), tino, president, room, features,
            std::move(room_camera), std::move(seated_mesh), std::move(chairs),
            std::move(chair_bodies), std::move(reserved), {} }).first->second;
        active_name_ = name;
        SetPlayerPosition(position);
        return {};
    }

    void SetPlayerPosition(const scene_links::Position& position)
    {
        dialogue_.Close();
        active_->push = {};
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

    std::optional<scene_features::Seat> NearbySeat() const
    {
        if (!active_->features || active_->seated_mesh.Status() != MeshStatus::Ready)
            return std::nullopt;

        const auto position = active_->tino->GetLocalTransform().position;
        std::optional<scene_features::Seat> closest;
        float best_distance = .70f;
        const auto consider = [&](scene_features::Seat seat, const chair_push::Point& offset, float height) {
            seat.approach[0] += offset[0];
            seat.approach[1] += height;
            seat.approach[2] += offset[1];
            const float distance = glm::distance(position, ToVector(seat.approach));
            if (distance < best_distance)
            {
                best_distance = distance;
                seat.position[0] += offset[0];
                seat.position[1] += height;
                seat.position[2] += offset[1];
                closest = seat;
            }
        };
        for (const auto& seat : active_->features->seats)
            consider(seat, {}, 0);
        for (std::size_t i = 0; i < active_->chair_bodies.size(); ++i)
            for (const auto& seat : active_->features->chairs[i].seats)
                consider(seat, active_->chair_bodies[i].offset, active_->chairs[i]->GetLocalTransform().position.y);
        return closest;
    }

    struct Stand {};
    using Interaction = std::variant<std::monostate, Stand, const scene_links::Door*, scene_features::Seat, Actor*>;

    Interaction AvailableInteraction() const
    {
        if (active_->tino->UsingSeat()) return Stand{};
        if (const auto* door = NearbyDoor()) return door;
        if (const auto seat = NearbySeat()) return *seat;
        if (auto* president = active_->president; president && glm::distance(president->GetLocalTransform().position,
            active_->tino->GetLocalTransform().position) < 1.75f)
            return president;
        return {};
    }

    [[nodiscard]] RestorationStage CurrentRestorationStage() const
    {
        if (restoration_stage_ == RestorationStage::PlaceKiosk && buildings_.HasInstalled("buildings/kiosk.glb"))
            return RestorationStage::ReportKiosk;
        if (restoration_stage_ == RestorationStage::PlantCedar && buildings_.HasInstalled("flora/cedar_young.glb"))
            return RestorationStage::ReportCedar;
        return restoration_stage_;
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
        else if (const auto* seat = std::get_if<scene_features::Seat>(&interaction))
        {
            active_->push = {};
            active_->tino->Sit(active_->seated_mesh, ToVector(seat->position), glm::radians(seat->yaw_degrees));
            if (active_name_ == "library.json" && restoration_stage_ == RestorationStage::InspectLibrary)
                restoration_stage_ = RestorationStage::ReportLibrary;
        }
        else if (const auto* president = std::get_if<Actor*>(&interaction))
        {
            auto pose = (*president)->GetLocalTransform();
            const auto direction = active_->tino->GetLocalTransform().position - pose.position;
            if (direction.x != 0 || direction.z != 0)
            {
                pose.rotation = glm::angleAxis(std::atan2(direction.x, direction.z), glm::vec3{ 0, 1, 0 });
                (*president)->SetLocalTransform(pose);
            }
            active_->tino->SetInput({});
            active_->level.GetScene().Update(0);
            dialogue_.Begin(CurrentRestorationStage());
        }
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

    std::span<const scene_links::Footprint> StaticObstacles() const
    {
        if (active_->features) return active_->features->obstacles;
        return {};
    }

    void MovePlayer(const Input& input, double seconds)
    {
        auto& scene = active_->level.GetScene();
        auto& tino = *active_->tino;
        const auto previous = tino.GetLocalTransform().position;
        const bool using_seat = tino.UsingSeat();
        tino.SetInput(input);
        const auto step = active_->room ? std::min(seconds, 0.05) : seconds;
        scene.Update(step);
        if (const auto* room = active_->room; room && !using_seat)
        {
            auto transform = tino.GetLocalTransform();
            auto& position = transform.position;
            const auto resolved = chair_push::Move(*room, active_->chair_bodies, active_->reserved, active_->push,
                { previous.x, previous.z }, { position.x, position.z }, static_cast<float>(step));
            position.x = resolved[0];
            position.z = resolved[1];
            if (const auto moved = active_->push.chair)
            {
                const auto index = *moved;
                auto* actor = active_->chairs[index];
                auto chair_transform = actor->GetLocalTransform();
                chair_transform.position.x = active_->chair_bodies[index].offset[0];
                chair_transform.position.z = active_->chair_bodies[index].offset[1];
                actor->SetLocalTransform(chair_transform);
            }
            tino.SetLocalTransform(transform);
        }
        else if (!active_->room)
        {
            auto transform = tino.GetLocalTransform();
            auto& position = transform.position;
            if (const auto* features = active_->features; features && features->walk_bounds)
            {
                const auto& box = *features->walk_bounds;
                position.x = std::clamp(position.x, box[0], box[2]);
                position.z = std::clamp(position.z, box[1], box[3]);
            }

            const auto obstacles = StaticObstacles();
            const bool has_buildings = buildings_.Available(active_name_);
            const auto clip = [&](scene_links::Axis axis, float from, float to, float across)
            {
                for (const auto& obstacle : obstacles)
                    to = scene_links::ClipAxis(obstacle, axis, from, to, across);
                return has_buildings ? buildings_.ClipAxis(axis, from, to, across) : to;
            };
            position.x = clip(scene_links::Axis::X, previous.x, position.x, previous.z);
            position.z = clip(scene_links::Axis::Z, previous.z, position.z, position.x);
            tino.SetLocalTransform(transform);
        }
    }

    enum class HudLabel
    {
        Interact, Build, Alert, RotateLeft, Next, SwitchMode,
        OpenDoor, DoorError, Sit, Stand, BuildMode, DemolishMode,
        Place, TurnLeft, NextModel, ToDemolish, Demolish, ToBuild, Exit, Tab, Menu, TurnRight, Talk, Count
    };

    struct HudHint
    {
        HudLabel key;
        HudLabel action;
    };

    struct WorkshopControl
    {
        std::optional<HudLabel> key;
        HudLabel label;
        UiEventType command;
    };

    static constexpr std::array kBuildControls{
        WorkshopControl{ std::nullopt, HudLabel::Place, UiEventType::Activate },
        WorkshopControl{ HudLabel::RotateLeft, HudLabel::TurnLeft, UiEventType::RotateLeft },
        WorkshopControl{ HudLabel::Interact, HudLabel::TurnRight, UiEventType::Interact },
        WorkshopControl{ HudLabel::Next, HudLabel::NextModel, UiEventType::NextBuilding },
        WorkshopControl{ HudLabel::SwitchMode, HudLabel::ToDemolish, UiEventType::DemolishMode },
        WorkshopControl{ HudLabel::Build, HudLabel::Exit, UiEventType::BuildMode }
    };
    static constexpr std::array kDemolishControls{
        WorkshopControl{ std::nullopt, HudLabel::Demolish, UiEventType::Activate },
        WorkshopControl{ HudLabel::SwitchMode, HudLabel::ToBuild, UiEventType::DemolishMode },
        WorkshopControl{ HudLabel::Build, HudLabel::Exit, UiEventType::BuildMode }
    };

    [[nodiscard]] static std::span<const WorkshopControl> WorkshopControls(bool demolishing)
    {
        return demolishing ? std::span<const WorkshopControl>{ kDemolishControls }
            : std::span<const WorkshopControl>{ kBuildControls };
    }

    struct WorkshopHud
    {
        UiRect bounds;
        float scale;
        std::vector<UiButton> buttons;
        bool demolishing;
    };

    [[nodiscard]] const UiTextureHandle& HudTexture(HudLabel label) const
    {
        return hud_labels_[static_cast<std::size_t>(label)];
    }

    [[nodiscard]] campus_ui::Hint Hint(HudHint hint) const
    {
        return { HudTexture(hint.key), HudTexture(hint.action) };
    }

    struct InteractionPrompt
    {
        HudHint hint;
        glm::vec3 anchor;
        bool beside = false;
    };

    [[nodiscard]] std::optional<InteractionPrompt> NearbyInteractionPrompt() const
    {
        const auto interaction = AvailableInteraction();
        if (std::holds_alternative<Stand>(interaction))
            return InteractionPrompt{ { HudLabel::Interact, HudLabel::Stand },
                active_->tino->GetLocalTransform().position + glm::vec3{ 0, .65f, 0 }, true };
        if (const auto* door = std::get_if<const scene_links::Door*>(&interaction))
        {
            const auto hint = *door == failed_door_
                ? HudHint{ HudLabel::Alert, HudLabel::DoorError }
                : HudHint{ HudLabel::Interact, HudLabel::OpenDoor };
            return InteractionPrompt{ hint, ToVector((*door)->position) + glm::vec3{ 0, 1.35f, 0 } };
        }
        if (const auto* seat = std::get_if<scene_features::Seat>(&interaction))
            return InteractionPrompt{ { HudLabel::Interact, HudLabel::Sit },
                ToVector(seat->position) + glm::vec3{ 0, .6f, 0 } };
        if (const auto* president = std::get_if<Actor*>(&interaction))
            return InteractionPrompt{ { HudLabel::Interact, HudLabel::Talk },
                (*president)->GetLocalTransform().position + glm::vec3{ 0, 1.1f, 0 } };
        return {};
    }

    [[nodiscard]] std::array<campus_ui::Hint, 1> GeneralHints() const
    {
        return { Hint({ HudLabel::Tab, HudLabel::Menu }) };
    }

    void DrawInteractionPrompt(RenderData& frame, const InteractionPrompt& prompt) const
    {
        auto anchor = prompt.anchor;
        anchor.y -= frame.world_curve.Drop(frame.world_curve.Along(anchor));
        const auto clip = frame.view_projection * glm::vec4(anchor, 1.0f);
        if (clip.w <= 0 || std::abs(clip.x) > clip.w || std::abs(clip.y) > clip.w || std::abs(clip.z) > clip.w)
            return;

        const auto hint = Hint(prompt.hint);
        const auto window = frame.ui.window;
        const auto size = campus_ui::Desired(hint);
        const float scale = std::min({ campus_ui::Scale(window), window.width / (size.width + 16),
            window.height / (size.height + 16) });
        if (scale <= 0) return;

        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        const float x = (ndc.x + 1) * .5f * window.width;
        const float y = (1 - ndc.y) * .5f * window.height;
        const float width = size.width * scale;
        const float height = size.height * scale;
        const float margin = 8 * scale;
        const float left = prompt.beside ? x + 40 * scale : x - width / 2;
        const float top = prompt.beside ? y - height / 2 : y - height - margin;
        const float right_limit = std::max(margin, window.width - width - margin);
        const float bottom_limit = std::max(margin, window.height - height - margin);
        campus_ui::DrawHint(frame.ui, hint, { std::clamp(left, margin, right_limit),
            std::clamp(top, margin, bottom_limit), width, height }, scale);
    }

    void DrawGameplayHints(RenderData& frame) const
    {
        if (!buildings_.Active())
            if (const auto prompt = NearbyInteractionPrompt())
                DrawInteractionPrompt(frame, *prompt);
        const auto hints = GeneralHints();
        campus_ui::DrawHints(frame.ui, hints, campus_ui::LayoutHints(frame.ui.window, hints));
    }

    [[nodiscard]] WorkshopHud LayoutWorkshop(UiSize window, bool demolishing) const
    {
        const auto controls = WorkshopControls(demolishing);
        const float available = std::max(1.0f, window.width - 48);
        float x = 12, y = 44, width = 0;
        WorkshopHud toolbar{ {}, campus_ui::Scale(window), {}, demolishing };
        for (std::size_t index = 0; index < controls.size(); ++index)
        {
            const auto& control = controls[index];
            const float key_width = control.key ? HudTexture(*control.key)->Size().width + 22 : 0;
            const float button_width = key_width + HudTexture(control.label)->Size().width + 24;
            if (x > 12 && (x + button_width + 12) * toolbar.scale > available)
            {
                x = 12;
                y += 54;
            }
            toolbar.buttons.push_back({ static_cast<UiButtonId>(index + 1),
                { x, y, button_width, 44 }, HudTexture(control.label) });
            width = std::max(width, x + button_width + 12);
            x += button_width + 10;
        }
        const auto hints = GeneralHints();
        const auto footer = campus_ui::LayoutHints(window, hints);
        const float height = y + 56;
        toolbar.scale = std::min({ toolbar.scale, available / width,
            std::max(0.0f, footer.bounds.y - 40) / height });
        toolbar.bounds = { window.width - (width + 24) * toolbar.scale,
            footer.bounds.y - (height + 16) * toolbar.scale, width * toolbar.scale, height * toolbar.scale };
        for (auto& button : toolbar.buttons)
        {
            auto& rect = button.rect;
            rect = { toolbar.bounds.x + rect.x * toolbar.scale, toolbar.bounds.y + rect.y * toolbar.scale,
                rect.width * toolbar.scale, rect.height * toolbar.scale };
        }
        return toolbar;
    }

    void DrawWorkshop(UiFrame& frame, const WorkshopHud& toolbar) const
    {
        using namespace campus_ui;
        const auto scale = toolbar.scale;
        if (scale <= 0) return;
        const auto box = toolbar.bounds;
        Fill(frame, { box.x, box.y + 4 * scale, box.width, box.height }, shadow, 22 * scale);
        Fill(frame, box, paper, 22 * scale);
        Text(frame, HudTexture(toolbar.demolishing ? HudLabel::DemolishMode : HudLabel::BuildMode),
            { box.x + box.width / 2, box.y + 22 * scale }, scale, teal);
        const auto controls = WorkshopControls(toolbar.demolishing);
        for (std::size_t index = 0; index < toolbar.buttons.size(); ++index)
        {
            const auto& button = toolbar.buttons[index];
            const auto rect = button.rect;
            const bool pressed = workshop_interaction_.Pressed(button.id);
            Fill(frame, { rect.x, rect.y + (pressed ? 0 : 3) * scale, rect.width, rect.height },
                ink, rect.height / 2);
            Fill(frame, rect, pressed ? ink : workshop_interaction_.Hovered(button.id) ? honey : teal,
                rect.height / 2);
            const float center_y = rect.y + rect.height / 2;
            float label_x = rect.x + rect.width / 2;
            if (const auto key_label = controls[index].key)
            {
                const auto& key = HudTexture(*key_label);
                const float key_width = (key->Size().width + 16) * scale;
                Fill(frame, { rect.x + 10 * scale, center_y - 14 * scale, key_width, 28 * scale }, paper, 8 * scale);
                Text(frame, key, { rect.x + 10 * scale + key_width / 2, center_y }, scale, ink);
                label_x += (key_width + 6 * scale) / 2;
            }
            Text(frame, button.label, { label_x, center_y }, scale,
                workshop_interaction_.Hovered(button.id) && !pressed ? ink : paper);
        }
    }

    [[nodiscard]] bool PlacementPointerBlocked(const UiInput& input, UiRect workshop) const
    {
        const auto hints = GeneralHints();
        const auto footer = campus_ui::LayoutHints(input.window, hints).bounds;
        const auto on_hud = [&](UiPoint cursor) {
            return workshop.Contains(cursor) || footer.Contains(cursor);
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
    UiInteraction workshop_interaction_;
    std::optional<UiPoint> placement_cursor_;
    CampusMenu menu_;
    CampusDialogue dialogue_;
    RestorationStage restoration_stage_ = RestorationStage::Meet;
    PocketInventory pocket_;
    RadialMenu radial_;
    std::string error_;
    double elapsed_world_ = 0.0;
    FogWeather fog_weather_;
    float cloud_offset_ = 0.0f;
};
