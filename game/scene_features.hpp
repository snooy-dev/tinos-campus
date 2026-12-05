#pragma once

#include "scene_links.hpp"
#include <numbers>

namespace scene_features
{
struct Seat
{
    scene_links::Position approach;
    scene_links::Position position;
    float yaw_degrees = 0;
    bool front_or_side = false;

    struct glaze
    {
        static constexpr auto value = glz::object("approach", &Seat::approach,
            "position", &Seat::position, "yaw_degrees", &Seat::yaw_degrees,
            "front_or_side", &Seat::front_or_side);
    };
};
}

template<> struct glz::meta<scene_features::Seat> : scene_features::Seat::glaze
{
    static constexpr bool requires_key(std::string_view key, bool) { return key != "front_or_side"; }
};

namespace scene_features
{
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
    std::vector<Chair> chairs;

    struct glaze
    {
        static constexpr auto value = glz::object("scene", &Features::scene, "seats", &Features::seats,
            "lamp", &Features::lamp, "chairs", &Features::chairs);
    };
};
}

template<> struct glz::meta<scene_features::Features> : scene_features::Features::glaze
{
    static constexpr bool requires_key(std::string_view key, bool) { return key != "chairs" && key != "lamp"; }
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
    return std::isfinite(seat.yaw_degrees) &&
        std::ranges::all_of(seat.position, [](float x) { return std::isfinite(x); }) &&
        std::ranges::all_of(seat.approach, [](float x) { return std::isfinite(x); });
}

inline std::optional<float> SeatDistance(const Seat& seat, const scene_links::Position& standing)
{
    if (!seat.front_or_side)
    {
        const float distance = std::hypot(standing[0] - seat.approach[0],
            standing[1] - seat.approach[1], standing[2] - seat.approach[2]);
        if (distance < .70f) return distance;
        return std::nullopt;
    }

    const float dx = standing[0] - seat.position[0];
    const float dz = standing[2] - seat.position[2];
    const float yaw = std::remainder(seat.yaw_degrees, 360.0f) * std::numbers::pi_v<float> / 180.0f;
    const float forward = dx * std::sin(yaw) + dz * std::cos(yaw);
    const float distance = std::hypot(dx, dz);
    if (std::abs(standing[1] - seat.approach[1]) <= .08f &&
        forward >= -.14f && forward <= .52f && distance <= 1.00f)
        return distance;
    return std::nullopt;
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
