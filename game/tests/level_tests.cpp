// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.
// Build game.vcxproj with /p:LevelTests=true and run level_tests.exe beside content/.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "scene_features.hpp"
#include "building_catalog.hpp"
#include "chair_push.hpp"
import std;
import Level;
import GameApi;

namespace
{
namespace fs = std::filesystem;

constexpr std::string_view level_fixture = R"json({
  "schema_version": 1,
  "active_camera": "view-camera",
  "objects": [
    {
      "id": "triangle",
      "type": "mesh_component",
      "owner": "triangle-actor",
      "parent": "triangle-root",
      "slot": null,
      "transform": {
        "position": [0, 0, 0],
        "rotation": [1, 0, 0, 0],
        "scale": [1, 1, 1]
      },
      "properties": {
        "color": [0.2, 0.7, 1],
        "asset": "삼각형.glb"
      }
    },
    {
      "id": "view-camera",
      "type": "camera_component",
      "owner": "view",
      "parent": null,
      "slot": "primary_camera",
      "transform": {
        "position": [0, 0, 0],
        "rotation": [1, 0, 0, 0],
        "scale": [1, 1, 1]
      },
      "properties": {
        "mode": "perspective",
        "fov_y_radians": 1.0471976,
        "near_plane": 0.1,
        "far_plane": 100
      }
    },
    {
      "id": "triangle-root",
      "type": "actor_component",
      "owner": "triangle-actor",
      "parent": null,
      "slot": null,
      "transform": {
        "position": [0, 0, 0],
        "rotation": [1, 0, 0, 0],
        "scale": [1, 1, 1]
      },
      "properties": {}
    },
    {
      "id": "view",
      "type": "camera_actor",
      "owner": null,
      "parent": null,
      "slot": null,
      "transform": {
        "position": [0, 0, 3],
        "rotation": [1, 0, 0, 0],
        "scale": [1, 1, 1]
      },
      "properties": {}
    },
    {
      "id": "triangle-actor",
      "type": "actor",
      "owner": null,
      "parent": null,
      "slot": null,
      "transform": {
        "position": [0, 0, 0],
        "rotation": [1, 0, 0, 0],
        "scale": [1, 1, 1]
      },
      "properties": {}
    }
  ]
}
)json";

void Check(bool condition, std::string_view message)
{
    if (!condition)
    {
        std::println("FAIL: {}", message);
        std::exit(1);
    }
}

template<class T>
T Require(std::expected<T, std::string> result)
{
    Check(result.has_value(), result ? "" : result.error());
    if constexpr (!std::is_void_v<T>)
        return std::move(*result);
}

class Services : public IEngineServices
{
public:
    MeshHandle LoadMeshAsync(fs::path path) override
    {
        ++requests;
        auto state = std::make_shared<MeshDetail::LoadState>();
        auto data = MeshLoading::Read(path).and_then(MeshLoading::Parse);
        if (data)
        {
            state->data = std::move(*data);
            state->status = MeshStatus::Ready;
        }
        else
        {
            state->error = data.error();
            state->status = MeshStatus::Failed;
        }
        return MeshHandle(state);
    }
    int requests = 0;
};

std::string Read(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    Check(stream.good(), "open test file for reading");
    return { std::istreambuf_iterator<char>(stream), {} };
}

void Write(const fs::path& path, std::string_view bytes)
{
    std::ofstream stream(path, std::ios::binary);
    stream.write(bytes.data(), bytes.size());
    stream.close();
    Check(stream.good(), "write test file");
}

std::string Change(std::string text, std::string_view from, std::string_view to)
{
    const auto position = text.find(from);
    Check(position != std::string::npos, from);
    return text.replace(position, from.size(), to);
}

GameObject* Find(Scene& scene, std::string_view id)
{
    for (auto* object : scene.GetLiveObjects())
        if (object->GetLevelId() == id)
            return object;
    return nullptr;
}
}

int main()
{
    {
        const scene_links::Room hall{ "lecture_hall.json", { -6, -6, 6, 8 }, {}, {},
            { { -.62f, .23f }, { 2.18f, .46f }, { 4.98f, .69f } } };
        Check(scene_links::FloorHeight(hall, -.63f) == 0.0f &&
            scene_links::FloorHeight(hall, -.62f) == .23f &&
            scene_links::FloorHeight(hall, 3.0f) == .46f &&
            scene_links::FloorHeight(hall, 6.0f) == .69f, "match the walking height to the lecture tiers");
        Check(scene_links::FloorHeight(scene_links::Room{}, 6.0f) == 0.0f,
            "rooms without stairs keep a flat floor");
    }
    {
        const scene_features::Seat seat{ { 1.18f, .23f, 1.248f }, { 1.76f, .78f, 1.468f }, 180.0f, true };
        Check(scene_features::SeatDistance(seat, { .88f, .23f, 1.40f }).has_value() &&
            scene_features::SeatDistance(seat, { 2.54f, .23f, 1.46f }).has_value() &&
            scene_features::SeatDistance(seat, { 1.76f, .23f, 1.02f }).has_value(),
            "lecture seating can be reached from the aisle, either side, and the front");
        Check(!scene_features::SeatDistance(seat, { 1.76f, .23f, 1.85f }) &&
            !scene_features::SeatDistance(seat, { 1.18f, .46f, 1.35f }) &&
            !scene_features::SeatDistance(seat, { .62f, .23f, 1.40f }),
            "reject sitting through the backrest, across tiers, or out of range");
    }
    {
        using namespace chair_push;
        const scene_links::Room room{ "test.json", { -3, -3, 3, 3 }, {}, { { 1.8f, -1, 2.4f, 1 } } };
        std::array bodies{
            Body{ { 0, -.4f, .6f, .4f }, { -.2f, -.6f, .9f, .6f } },
            Body{ { 1.2f, -.4f, 1.6f, .4f }, { 1.1f, -.6f, 1.7f, .6f } }
        };
        Push push;
        Point player{ -.30f, 0 };
        player = Move(room, bodies, {}, push, player, { -.15f, 0 }, .05f);
        const auto initial_step = bodies[0].offset[0];
        Check(initial_step > 0 && initial_step < .045f, "chair starts moving gradually on contact");
        player = Move(room, bodies, {}, push, player, { player[0] + .15f, 0 }, .05f);
        Check(bodies[0].offset[0] > initial_step * 2, "holding the same direction builds pushing speed");
        const auto stopped = bodies[0].offset;
        player = Move(room, bodies, {}, push, player, player, .05f);
        Check(bodies[0].offset == stopped && !push.chair, "chair stops when movement stops");
        for (int i = 0; i < 60; ++i)
            player = Move(room, bodies, {}, push, player, { player[0] + .15f, 0 }, .05f);
        Check(bodies[0].offset[0] > .20f && bodies[0].offset[0] < .30f && bodies[1].offset == Point{},
            "preserve clearance next to the neighboring seat without pushing a chain");
        bodies = { Body{ { 0, -.4f, .6f, .4f }, { -.2f, -.6f, .9f, .6f } }, Body{} };
        std::span first{ bodies.data(), 1 };
        const std::array<scene_links::Footprint, 1> reserved{ { { 1.0f, -.6f, 1.6f, .6f } } };
        player = { -.30f, 0 };
        push = {};
        for (int i = 0; i < 60; ++i)
            player = Move(room, first, reserved, push, player, { player[0] + .15f, 0 }, .05f);
        Check(bodies[0].offset[0] > .05f && bodies[0].offset[0] <= .1001f,
            "keep both the chair and its seating clearance away from the doorway");
        Check(!CanMove(room, first, {}, 0, { 1.25f, 0 }) &&
            !CanMove(room, first, {}, 0, { -3.10f, 0 }), "stop before a table or wall");
        player = { 0, -1 };
        const auto previous = bodies[0].offset;
        player = Move(room, first, {}, push, player, { 0, -1.15f }, .05f);
        Check(bodies[0].offset == previous && player[1] < -1, "walking away does not pull furniture");
    }
    const auto content = Require(Level::ExecutableContentRoot());
    const std::string source(level_fixture);
    const auto temp = fs::temp_directory_path() /
        std::format(L"tinos-level-{}-{}", GetCurrentProcessId(),
            std::chrono::steady_clock::now().time_since_epoch().count());
    std::error_code error;
    Check(fs::create_directory(temp, error), "create test directory");
    struct Cleanup
    {
        const fs::path& path;
        ~Cleanup() { std::error_code ignored; fs::remove_all(path, ignored); }
    } cleanup{ temp };
    Check(Require(scene_features::Read(temp)).empty(), "legacy content can omit scene features");
    const std::string configuration = R"json({"scenes":[
        {"scene":"second_room.json","seats":[{"approach":[1,0,2],"position":[1,0.5,2],"yaw_degrees":90,"front_or_side":true}],"lamp":null},
        {"scene":"yard.json","seats":[],"lamp":[3,0,1]}
    ]})json";
    const auto features_path = temp / L"scene_features.json";
    Write(features_path, configuration);
    const auto features = Require(scene_features::Read(temp));
    const auto room = std::ranges::find(features, "second_room.json", &scene_features::Features::scene);
    Check(room != features.end() && room->seats.size() == 1 && room->seats.front().yaw_degrees == 90.0f,
        "seating follows the configured scene name");
    Check(room->seats.front().front_or_side, "load front-or-side seat interaction");
    const auto yard = std::ranges::find(features, "yard.json", &scene_features::Features::scene);
    Check(yard != features.end() && yard->lamp == scene_links::Position{ 3, 0, 1 },
        "lamp follows the configured scene name and position");

    Write(temp / L"building_catalog.json", R"json({
        "scene":"yard.json","ground_y":0,"limits":[-6,-6,6,6],"blocked":[],
        "buildings":[{"glb":"building.glb","scale":1}]
    })json");
    const auto catalog = Require(building_catalog::Read(temp));
    Check(catalog.buildings.size() == 1 && !catalog.buildings.front().name,
        "legacy building catalogs can omit the UI name");
    Write(features_path, Change(configuration, "yard.json", "second_room.json"));
    Check(!scene_features::Read(temp), "reject duplicate scene feature entries");

    const auto path = temp / L"level.json";
    Write(path, source);

    for (const auto& entry : Require(scene_features::Read(content)))
    {
        if (entry.chairs.empty()) continue;
        Level furnished_room(content);
        Services room_services;
        Require(furnished_room.Open(content / entry.scene, room_services));
        const auto objects = furnished_room.GetScene().GetLiveObjects();
        for (const auto& chair : entry.chairs)
            Check(std::ranges::any_of(objects, [&](GameObject* object) {
                return object->GetLevelId() == chair.actor && dynamic_cast<Actor*>(object);
            }), "pushable furniture references an actor in the room");
    }
    Level level(content);
    Services services;
    Require(level.Open(path, services));
    auto& scene = level.GetScene();
    auto* owner = dynamic_cast<Actor*>(Find(scene, "triangle-actor"));
    auto* parent = dynamic_cast<ActorComponent*>(Find(scene, "triangle-root"));
    auto* mesh = dynamic_cast<MeshComponent*>(Find(scene, "triangle"));
    auto* actor = dynamic_cast<CameraActor*>(Find(scene, "view"));
    auto* camera = dynamic_cast<CameraComponent*>(Find(scene, "view-camera"));
    Check(owner && parent && mesh && actor && camera, "restore registered types");
    Check(&mesh->GetActor() == owner && mesh->GetParent() == parent, "restore hierarchy");
    Check(camera == actor->FindPrimaryCamera() && camera == scene.FindActiveCamera(),
        "reuse the primary camera and restore the active reference");
    Check(scene.CollectRenderItems().size() == 1 && services.requests == 1, "load actual GLB");
    const auto pose_fields = Require(level.GetProperties("triangle-actor"));
    Check(std::ranges::find(pose_fields, "transform.rotation", &LevelProperty::name) != pose_fields.end(),
        "enumerate transform through metadata");
    const LevelProperty position[] = { { "transform.position", std::array{ 0.5f, 0.0f, 0.0f } } };
    Require(level.SetProperties("triangle-actor", position, services));
    Check(mesh->GetWorldMatrix()[3].x == 0.5f, "owner setter invalidates child matrix");

    const auto fields = Require(level.GetProperties("view-camera"));
    const auto near_field = std::ranges::find(fields, "near_plane", &LevelProperty::name);
    Check(near_field != fields.end() && std::get<float>(near_field->value) == 0.1f,
        "enumerate camera properties through metadata");
    const LevelProperty rejected[] = { { "near_plane", 200.0f },
        { "transform.position", std::array{ 1.0f, 0.0f, 0.0f } } };
    Check(!level.SetProperties("view-camera", rejected, services) && camera->GetNearPlane() == 0.1f &&
        camera->GetLocalTransform().position.x == 0.0f && camera->GetWorldMatrix()[3].x == 0.0f,
        "camera rejected edit preserves the original value");
    const LevelProperty tiny_fov[] = { { "fov_y_radians", 1e-40f } };
    Check(!level.SetProperties("view-camera", tiny_fov, services) && camera->GetFieldOfView() > 1.0f,
        "reject perspective overflow without changing the camera");
    const LevelProperty tiny_ortho[] = {
        { "mode", "orthographic" }, { "vertical_size", 1e-40f } };
    Check(!level.SetProperties("view-camera", tiny_ortho, services) &&
        camera->GetProjectionMode() == ProjectionMode::Perspective,
        "reject orthographic overflow without changing projection mode");
    const LevelProperty changes[] = { { "mode", "orthographic" }, { "vertical_size", 3.0f },
        { "near_plane", 0.5f } };
    Require(level.SetProperties("view-camera", changes, services));
    const LevelProperty color[] = { { "color", std::array{ 1.0f, 0.0f, 0.0f } } };
    Require(level.SetProperties("triangle", color, services));
    Check(services.requests == 1 && mesh->GetColor().r == 1.0f,
        "color edit preserves the loaded mesh");
    Require(level.Place({ .id = "placed", .type = "camera_actor" }, services));
    Check(!level.Place({ .id = "\xff", .type = "actor" }, services), "reject invalid UTF-8 placement ID");
    Require(level.Place({ .id = "deleted", .type = "actor_component", .owner = "placed" }, services));
    Require(level.Remove("deleted"));
    Check(!level.Remove("placed/primary_camera"), "reject direct primary camera deletion");
    Check(scene.SpawnActor<Actor>() != nullptr, "create transient runtime actor");
    Require(level.Save(path));
    const auto saved = Read(path);
    Level roundtrip(content);
    Require(roundtrip.Open(path, services));
    auto& restored = roundtrip.GetScene();
    Check(restored.GetLiveObjects().size() == 7 && !Find(restored, "deleted") &&
        Find(restored, "placed/primary_camera"), "save only persistent live objects");
    Check(restored.GetActiveCamera().GetProjectionMode() == ProjectionMode::Orthographic &&
        restored.GetActiveCamera().GetNearPlane() == 0.5f &&
        restored.GetActiveCamera().GetOrthographicSize() == 3.0f, "camera round trip");
    Check(restored.CollectRenderItems()[0].world[3].x == 0.5f &&
        restored.CollectRenderItems()[0].color.r == 1.0f, "mesh and transform round trip");
    Require(level.Save(path));
    Check(Read(path) == saved, "deterministic output");
    const LevelProperty edited[] = { { "near_plane", 2.0f } };
    Require(roundtrip.SetProperties("view-camera", edited, services));
    Require(roundtrip.Save(path));
    Check(!level.Save(path), "detect a save from another level instance");
    Write(path, saved);

    const auto bad = temp / L"bad.json";
    const std::pair<std::string_view, std::string_view> invalid[] = {
        { "\"schema_version\": 1", "\"schema_version\": 2" },
        { "\"schema_version\": 1,", "\"schema_version\": 1, \"unexpected\": 0," },
        { "\"schema_version\": 1,", "\"schema_version\": 1, \"\\u0073chema_version\": 1," },
        { "\"active_camera\": \"view-camera\",", "" },
        { "\"active_camera\": \"view-camera\"", "\"active_camera\": \"triangle\"" },
        { "\"id\": \"triangle\"", "\"id\": \"view\"" },
        { "\"id\": \"triangle\"", "\"id\": \"\\uD800\"" },
        { "\"id\": \"triangle\"", "\"id\": \"\xff\"" },
        { "\"owner\": \"triangle-actor\"", "\"owner\": \"view\"" },
        { "\"parent\": \"triangle-root\"", "\"parent\": \"triangle\"" },
        { "\"slot\": \"primary_camera\"", "\"slot\": null" },
        { "\"slot\": null,", "" },
        { "\"near_plane\": 0.1", "\"near_plane\": 1e99" },
        { "\"near_plane\": 0.1", "\"near_plane\": NaN" },
        { "\"near_plane\": 0.1", "\"near_plane\": -1" },
        { "\"fov_y_radians\": 1.0471976", "\"fov_y_radians\": 1e-40" },
        { "\"asset\": \"삼각형.glb\"", "\"asset\": \"../삼각형.glb\"" },
        { "\"asset\": \"삼각형.glb\"", "\"asset\": \"missing.glb\"" },
    };
    for (auto [from, to] : invalid)
    {
        Write(bad, Change(source, from, to));
        const auto opened = level.Open(bad, services);
        Check(!opened, to);
        Check(&level.GetScene() == &scene, "failed open preserves scene");
    }
    for (const auto array : { "[1,2]", "[1,2,3,4]" })
    {
        const auto start = source.find('[', source.find("\"position\""));
        const auto stop = source.find(']', start);
        auto edited = source;
        edited.replace(start, stop - start + 1, array);
        Write(bad, edited);
        Check(!level.Open(bad, services), "reject wrong array lengths");
    }
    Write(bad, source + " garbage");
    Check(!level.Open(bad, services), "reject trailing data");
    Write(bad, std::string(65, '[') + std::string(65, ']'));
    Check(!level.Open(bad, services), "reject deep JSON");
    fs::resize_file(bad, 64 * 1024 * 1024 + 1, error);
    Check(!error && !level.Open(bad, services), "reject oversized level");
    const auto invalid_mesh = temp / L"broken.glb";
    Write(invalid_mesh, "invalid mesh data");
    Write(bad, Change(source, "삼각형.glb", "broken.glb"));
    Level bad_asset(temp);
    auto* previous = &bad_asset.GetScene();
    Check(!bad_asset.Open(bad, services) && &bad_asset.GetScene() == previous,
        "mesh parse failure preserves scene");

    const auto held = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(held != INVALID_HANDLE_VALUE, "lock saved file against replacement");
    Check(!level.Save(path) && Read(path) == saved, "replacement failure preserves original");
    CloseHandle(held);
    Write(path, source);
    const auto conflict = level.Save(path);
    Check(!conflict && conflict.error().contains("conflict") && Read(path) == source,
        "detect a modified original without overwriting it");
    Check(&level.GetScene() == &scene, "save failure preserves scene");
    const auto alternate_case = temp / L"LEVEL.JSON";
    if (fs::equivalent(path, alternate_case, error))
    {
        Check(fs::remove(path, error) && !error, "remove original before alternate-case save");
        const auto deleted = level.Save(alternate_case);
        Check(!deleted && deleted.error().contains("removed") && !fs::exists(alternate_case),
            "alternate-case save detects deleted original");
    }

    auto duplicated = source;
    const auto begin = source.find("\n    {");
    const auto end = source.find("\n    },", begin) + 6;
    auto duplicate = Change(source.substr(begin, end - begin), "\"id\": \"triangle\"", "\"id\": \"aaa\"");
    duplicate = Change(std::move(duplicate), "0.2", "0.9");
    duplicated.insert(end + 1, duplicate + ",");
    Write(bad, duplicated);
    Level shared_mesh(content);
    const int before = services.requests;
    Require(shared_mesh.Open(bad, services));
    const auto draws = shared_mesh.GetScene().CollectRenderItems();
    Check(draws.size() == 2 && services.requests == before + 1 && draws[0].data == draws[1].data,
        "duplicate asset paths share one load and CPU geometry");
    Require(shared_mesh.Save(bad));
    Require(shared_mesh.Open(bad, services));
    Check(shared_mesh.GetScene().CollectRenderItems()[0].color == draws[0].color,
        "save and reopen preserve equal-depth mesh draw order");

    const auto empty_path = temp / L"empty.json";
    Level empty(content);
    Check(empty.GetScene().GetActiveCamera().GetLevelId().empty(), "runtime camera has no level ID");
    Require(empty.Save(empty_path));
    Require(empty.Open(empty_path, services));
    Check(empty.GetScene().GetLiveObjects().empty() && !empty.GetScene().FindActiveCamera(),
        "serialize an implicit camera as a null reference");
    std::println("Level regression tests passed.");
}
