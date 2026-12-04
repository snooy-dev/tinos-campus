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

struct Features
{
    std::string scene;
    std::vector<Seat> seats;
    std::optional<scene_links::Position> lamp;

    struct glaze
    {
        static constexpr auto value = glz::object("scene", &Features::scene, "seats", &Features::seats,
            "lamp", &Features::lamp);
    };
};

struct Config
{
    std::vector<Features> scenes;

    struct glaze
    {
        static constexpr auto value = glz::object("scenes", &Config::scenes);
    };
};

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
            !std::ranges::all_of(features.seats, [](const Seat& seat) { return std::isfinite(seat.yaw_degrees); }))
            return std::unexpected("Invalid scene features in scene_features.json: " + features.scene);
    }
    return std::move(scenes);
}
}
