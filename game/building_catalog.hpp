#pragma once

#include "scene_links.hpp"

namespace building_catalog
{
struct Asset
{
    std::string glb;
    float scale = 1.0f;
    std::optional<std::string> name;

    struct glaze
    {
        static constexpr auto value = glz::object("glb", &Asset::glb, "scale", &Asset::scale, "name", &Asset::name);
    };
};

}

template<> struct glz::meta<building_catalog::Asset> : building_catalog::Asset::glaze
{
    static constexpr bool requires_key(std::string_view key, bool) { return key != "name"; }
};

namespace building_catalog
{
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
    auto result = content_json::ReadOptional<Catalog>(root, "building_catalog.json");
    if (!result) return std::unexpected(std::move(result.error()));
    if (!*result) return Catalog{};

    auto& catalog = **result;
    const auto is_rectangle = [](const auto& rect) { return rect[0] < rect[2] && rect[1] < rect[3]; };
    if (catalog.scene.empty() || !is_rectangle(catalog.limits) ||
        !std::ranges::all_of(catalog.blocked, is_rectangle) ||
        !std::ranges::all_of(catalog.buildings, [](const Asset& asset) {
            return !asset.glb.empty() && std::isfinite(asset.scale) && asset.scale > 0;
        }))
        return std::unexpected("Invalid building catalog settings.");
    return std::move(catalog);
}
}
