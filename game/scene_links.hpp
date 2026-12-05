#pragma once

#include "content_json.hpp"

namespace scene_links
{
using Position = std::array<float, 3>;
using Footprint = std::array<float, 4>;
using FloorStep = std::array<float, 2>;

struct Room
{
    std::string scene;
    Footprint bounds;
    Position spawn;
    std::vector<Footprint> obstacles;
    std::vector<FloorStep> floor_steps;

    struct glaze
    {
        static constexpr auto value = glz::object("scene", &Room::scene, "bounds", &Room::bounds,
            "spawn", &Room::spawn, "obstacles", &Room::obstacles, "floor_steps", &Room::floor_steps);
    };
};
}

template<> struct glz::meta<scene_links::Room> : scene_links::Room::glaze
{
    static constexpr bool requires_key(std::string_view key, bool) { return key != "floor_steps"; }
};

namespace scene_links
{
struct Door
{
    std::string from;
    Position position;
    std::string to;
    Position arrival;

    struct glaze
    {
        static constexpr auto value = glz::object("from", &Door::from, "position", &Door::position,
            "to", &Door::to, "arrival", &Door::arrival);
    };
};

struct Links
{
    std::vector<Room> rooms;
    std::vector<Door> doors;

    struct glaze
    {
        static constexpr auto value = glz::object("rooms", &Links::rooms, "doors", &Links::doors);
    };
};

inline bool Contains(const Footprint& box, float x, float z)
{
    return x >= box[0] && z >= box[1] && x <= box[2] && z <= box[3];
}

inline bool Walkable(const Room& room, float x, float z)
{
    return Contains(room.bounds, x, z) && std::ranges::none_of(room.obstacles,
        [&](const Footprint& obstacle) { return Contains(obstacle, x, z); });
}

inline float FloorHeight(const Room& room, float z)
{
    float height = 0.0f;
    for (const auto& step : room.floor_steps)
    {
        if (z < step[0]) break;
        height = step[1];
    }
    return height;
}

inline bool ValidFloor(const Room& room)
{
    float previous_z = room.bounds[1];
    for (const auto& step : room.floor_steps)
    {
        if (!(previous_z < step[0] && step[0] < room.bounds[3]) || !std::isfinite(step[1]))
            return false;
        previous_z = step[0];
    }
    return true;
}

inline bool IsSceneName(std::string_view name)
{
    constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyz0123456789_-";
    return name.size() > 5 && name.ends_with(".json") &&
        name.substr(0, name.size() - 5).find_first_not_of(allowed) == std::string_view::npos;
}

inline std::expected<Links, std::string> Read(const std::filesystem::path& root)
{
    auto links = content_json::ReadOptional<Links>(root, "scene_links.json");
    if (!links) return std::unexpected(std::move(links.error()));
    if (!*links) return Links{};
    auto& config = **links;

    const auto rectangle = [](const Footprint& box) { return box[0] < box[2] && box[1] < box[3]; };
    std::unordered_set<std::string> rooms;
    for (const auto& room : config.rooms)
        if (!IsSceneName(room.scene) || !rooms.insert(room.scene).second || !rectangle(room.bounds) ||
            !std::ranges::all_of(room.obstacles, rectangle) || !Walkable(room, room.spawn[0], room.spawn[2]) ||
            !ValidFloor(room))
            return std::unexpected("Invalid room in scene_links.json: " + room.scene);
    for (const auto& door : config.doors)
    {
        if (!IsSceneName(door.from) || !IsSceneName(door.to) || door.from == door.to)
            return std::unexpected("Invalid door in scene_links.json: " + door.from);
        const auto room = std::ranges::find(config.rooms, door.to, &Room::scene);
        if (room != config.rooms.end() && !Walkable(*room, door.arrival[0], door.arrival[2]))
            return std::unexpected("Door arrival is outside the walkable area: " + door.to);
    }
    return std::move(config);
}
}
