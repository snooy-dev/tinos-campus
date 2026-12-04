#pragma once

#include "scene_links.hpp"

namespace building_catalog
{
struct Asset
{
    std::string glb;
    float scale = 1.0f;

    struct glaze
    {
        static constexpr auto value = glz::object("glb", &Asset::glb, "scale", &Asset::scale);
    };
};

struct Catalog
{
    std::string scene;
    float ground_y = 0;
    scene_links::Footprint limits;
    std::vector<scene_links::Footprint> blocked;
    std::vector<Asset> buildings;

    struct glaze
    {
        static constexpr auto value = glz::object("scene", &Catalog::scene, "ground_y", &Catalog::ground_y,
            "limits", &Catalog::limits, "blocked", &Catalog::blocked, "buildings", &Catalog::buildings);
    };
};

inline std::expected<Catalog, std::string> Read(const std::filesystem::path& root)
{
    const auto file = root / "building_catalog.json";
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error == std::errc::no_such_file_or_directory) return Catalog{};
    if (error || size > 64 * 1024) return std::unexpected("Cannot read building_catalog.json.");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!std::ifstream(file, std::ios::binary).read(bytes.data(), static_cast<std::streamsize>(size)))
        return std::unexpected("Cannot read building_catalog.json.");
    auto result = level_json::Read<Catalog>(bytes);
    if (!result) return std::unexpected(result.error().message);
    const auto is_rectangle = [](const auto& rect) { return rect[0] < rect[2] && rect[1] < rect[3]; };
    if (result->scene.empty() || !is_rectangle(result->limits) ||
        !std::ranges::all_of(result->blocked, is_rectangle) ||
        !std::ranges::all_of(result->buildings, [](const Asset& asset) {
            return !asset.glb.empty() && std::isfinite(asset.scale) && asset.scale > 0;
        }))
        return std::unexpected("Invalid building catalog settings.");
    return std::move(*result);
}
}
