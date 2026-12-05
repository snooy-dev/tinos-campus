#pragma once

#include "scene_links.hpp"

namespace scene_features
{
struct Seat
{
    scene_links::Position approach;
    scene_links::Position position;
    float yaw_degrees = 0;

    struct glaze
    {
        static constexpr auto value = glz::object("approach", &Seat::approach,
            "position", &Seat::position, "yaw_degrees", &Seat::yaw_degrees);
    };
};

struct Chair
{
    std::string actor;
    scene_links::Footprint bounds;
    scene_links::Footprint clearance;
    std::vector<Seat> seats;

    struct glaze
    {
        static constexpr auto value = glz::object("actor", &Chair::actor,
            "bounds", &Chair::bounds, "clearance", &Chair::clearance, "seats", &Chair::seats);
    };
};

struct Features
{
    std::string scene;
    std::vector<Seat> seats;
    std::optional<scene_links::Position> lamp;
    std::optional<scene_links::Footprint> walk_bounds;
    std::vector<scene_links::Footprint> obstacles;
    std::vector<Chair> chairs;

    struct glaze
    {
        static constexpr auto value = glz::object("scene", &Features::scene, "seats", &Features::seats,
            "lamp", &Features::lamp, "walk_bounds", &Features::walk_bounds,
            "obstacles", &Features::obstacles, "chairs", &Features::chairs);
    };
};

}

template<>
struct glz::meta<scene_features::Features> : scene_features::Features::glaze
{
    static constexpr bool requires_key(std::string_view key, bool)
    {
        return key != "chairs" && key != "lamp" && key != "walk_bounds" && key != "obstacles";
    }
};

namespace scene_features
{
struct Config
{
    std::vector<Features> scenes;

    struct glaze
    {
        static constexpr auto value = glz::object("scenes", &Config::scenes);
    };
};

inline bool IsValidSeat(const Seat& seat)
{
    return std::isfinite(seat.yaw_degrees) && std::ranges::all_of(seat.position, [](float x) { return std::isfinite(x); }) &&
        std::ranges::all_of(seat.approach, [](float x) { return std::isfinite(x); });
}

inline bool IsValidChair(const Chair& chair)
{
    const auto rectangle = [](const scene_links::Footprint& bounds) {
        return bounds[0] < bounds[2] && bounds[1] < bounds[3] &&
            std::ranges::all_of(bounds, [](float x) { return std::isfinite(x); });
    };
    return !chair.actor.empty() && rectangle(chair.bounds) && rectangle(chair.clearance) &&
        !chair.seats.empty() && std::ranges::all_of(chair.seats, IsValidSeat);
}

inline std::expected<std::vector<Features>, std::string> Read(const std::filesystem::path& root)
{
    auto result = content_json::ReadOptional<Config>(root, "scene_features.json");
    if (!result) return std::unexpected(std::move(result.error()));
    if (!*result) return std::vector<Features>{};

    auto& scenes = (**result).scenes;
    std::unordered_set<std::string_view> names;
    for (const auto& features : scenes)
    {
        if (features.walk_bounds && !scene_links::IsRectangle(*features.walk_bounds))
            return std::unexpected("Invalid walk bounds for " + features.scene);
        if (!std::ranges::all_of(features.obstacles, scene_links::IsRectangle))
            return std::unexpected("Invalid obstacles for " + features.scene);
        if (!scene_links::IsSceneName(features.scene) || !names.insert(features.scene).second ||
            !std::ranges::all_of(features.seats, IsValidSeat) || !std::ranges::all_of(features.chairs, IsValidChair))
            return std::unexpected("Invalid scene features in scene_features.json: " + features.scene);
        std::unordered_set<std::string_view> actors;
        for (const auto& chair : features.chairs)
            if (!actors.insert(chair.actor).second)
                return std::unexpected("Duplicate pushable chair in scene_features.json: " + chair.actor);
    }
    return std::move(scenes);
}
}
