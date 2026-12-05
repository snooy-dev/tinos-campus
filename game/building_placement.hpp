#pragma once

class BuildingPlacement
{
public:
    void Load(const std::filesystem::path& root, IEngineServices& services)
    {
        *this = {};
        auto catalog = building_catalog::Read(root);
        if (!catalog)
        {
            LOG(Error, "Building placement: {}", catalog.error());
            return;
        }
        catalog_ = std::move(*catalog);
        std::error_code error;
        const auto canonical_root = std::filesystem::canonical(root, error);
        if (error) return;
        for (const auto& entry : catalog_.buildings)
        {
            const std::filesystem::path asset_path(std::u8string(entry.glb.begin(), entry.glb.end()));
            const auto file = std::filesystem::canonical(canonical_root / asset_path, error);
            const auto relative = file.lexically_relative(canonical_root);
            if (error || asset_path.has_root_path() || relative.empty() || *relative.begin() == ".." ||
                file.extension() != ".glb")
            {
                LOG(Error, "Invalid building GLB path: {}", entry.glb);
                continue;
            }
            auto mesh = services.LoadMeshAsync(file);
            if (const auto ready = mesh.Wait(); !ready)
            {
                LOG(Error, "Building '{}': {}", entry.glb, ready.error());
                continue;
            }
            const auto data = mesh.Data();
            if (!data->skins.empty())
            {
                LOG(Error, "Building '{}' needs a static mesh.", entry.glb);
                continue;
            }
            glm::vec3 low{ std::numeric_limits<float>::infinity() };
            glm::vec3 high = -low;
            for (const auto& instance : data->instances)
            {
                for (const auto& point : data->geometries[instance.geometry].positions)
                {
                    const auto vertex = glm::vec3(instance.transform * glm::vec4(point, 1)) * entry.scale;
                    low = glm::min(low, vertex);
                    high = glm::max(high, vertex);
                }
            }
            const auto size = high - low;
            if (!std::isfinite(size.x) || !std::isfinite(size.y) || !std::isfinite(size.z) ||
                size.x <= 0 || size.z <= 0)
            {
                LOG(Error, "Building '{}' has invalid bounds.", entry.glb);
                continue;
            }
            auto name = entry.name && !entry.name->empty()
                ? std::filesystem::path(std::u8string(entry.name->begin(), entry.name->end())).wstring()
                : asset_path.stem().wstring();
            assets_.push_back({ entry, std::move(name), std::move(mesh), MakeFrame(*data),
                { low.x + size.x / 2, low.y, low.z + size.z / 2 }, size });
        }
        if (assets_.empty()) return;
        auto pad = std::make_shared<MeshData>();
        auto& geometry = pad->geometries.emplace_back();
        constexpr std::uint32_t cells = 32;
        constexpr std::uint32_t stride = cells + 1;
        for (std::uint32_t z = 0; z <= cells; ++z)
            for (std::uint32_t x = 0; x <= cells; ++x)
                geometry.positions.emplace_back(float(x) / cells - .5f, 0, float(z) / cells - .5f);
        for (std::uint32_t z = 0; z < cells; ++z)
            for (std::uint32_t x = 0; x < cells; ++x)
            {
                const auto i = z * stride + x;
                geometry.indices.insert(geometry.indices.end(),
                    { i, i + stride, i + 1, i + 1, i + stride, i + stride + 1 });
            }
        pad->instances.push_back({ 0 });
        pad_border_ = MakeFrame(*pad);
        pad_ = std::move(pad);
    }

    [[nodiscard]] bool Available(std::string_view scene) const
    {
        return !assets_.empty() && scene == catalog_.scene;
    }

    [[nodiscard]] bool HasInstalled(std::string_view glb) const
    {
        return std::ranges::any_of(placed_, [&](const auto& installed) {
            return assets_[installed.asset].entry.glb == glb;
        });
    }

    [[nodiscard]] std::vector<PocketBlueprint> Blueprints() const
    {
        std::vector<PocketBlueprint> blueprints;
        blueprints.reserve(assets_.size());
        for (const auto& asset : assets_)
        {
            const auto& file = asset.entry.glb;
            auto icon = std::filesystem::path(std::u8string(file.begin(), file.end())).stem();
            blueprints.push_back({ asset.name, icon.replace_extension(L".png") });
        }
        return blueprints;
    }

    void SelectBlueprint(std::size_t index)
    {
        selected_ = index;
        EnterBuildMode();
    }

    void EnterBuildMode()
    {
        active_ = true;
        demolishing_ = false;
        CancelClick();
    }

    [[nodiscard]] bool Active() const { return active_; }
    [[nodiscard]] bool Demolishing() const { return demolishing_; }

    void CancelClick() { pressed_ = false; }

    void HandleKeys(std::string_view scene, const UiInput& input)
    {
        if (!Available(scene) || !input.focused) return;
        for (const auto& event : input.events) HandleAction(event.type);
    }

    void HandleAction(UiEventType action)
    {
        if (action == UiEventType::BuildMode)
        {
            active_ = !active_;
            demolishing_ = false;
            CancelClick();
        }
        else if (active_ && action == UiEventType::DemolishMode)
        {
            demolishing_ = !demolishing_;
            CancelClick();
        }
        else if (active_ && !demolishing_)
        {
            if (action == UiEventType::RotateLeft) turns_ = (turns_ + 3) % 4;
            if (action == UiEventType::Interact) turns_ = (turns_ + 1) % 4;
            if (action == UiEventType::NextBuilding) selected_ = (selected_ + 1) % assets_.size();
        }
    }

    [[nodiscard]] float ClipAxis(scene_links::Axis axis, float from, float to, float across) const
    {
        for (const auto& building : placed_)
            to = scene_links::ClipAxis(building.placement.rect, axis, from, to, across);
        return to;
    }

    [[nodiscard]] std::optional<PlacementPreview> Update(Scene& scene, const glm::mat4& view_projection,
        const UiInput& input, const glm::vec3& player, const WorldCurve& curve,
        std::span<const scene_links::Footprint> obstacles)
    {
        if (!active_ || !input.focused || !input.pointer_available)
        {
            CancelClick();
            return {};
        }
        for (const auto& event : input.events)
        {
            if (event.type == UiEventType::Press) pressed_ = true;
            const bool apply = event.type == UiEventType::Activate;
            if (!apply && (event.type != UiEventType::Release || !std::exchange(pressed_, false))) continue;
            CancelClick();
            if (const auto ray = ScreenRay(view_projection, input.window, apply ? input.cursor : event.cursor))
            {
                if (demolishing_)
                {
                    const auto target = FindTarget(*ray, curve);
                    if (target != placed_.end())
                    {
                        target->actor->Destroy();
                        placed_.erase(target);
                    }
                }
                else if (const auto candidate = Project(*ray, curve);
                    candidate && CanPlace(candidate->rect, player, obstacles))
                {
                    auto* actor = scene.SpawnActor<Actor>();
                    actor->SetLocalTransform(candidate->transform);
                    const auto& asset = assets_[selected_];
                    actor->AddComponent<MeshComponent>()->SetMesh(asset.mesh, asset.entry.glb);
                    placed_.push_back({ actor, selected_, *candidate });
                }
            }
        }
        const auto ray = ScreenRay(view_projection, input.window, input.cursor);
        if (!ray) return {};
        if (demolishing_)
        {
            const auto target = FindTarget(*ray, curve);
            if (target == placed_.end()) return {};
            return Preview(target->placement, assets_[target->asset], { .76f, .38f, .20f }, { 1.0f, .67f, .39f });
        }
        const auto candidate = Project(*ray, curve);
        if (!candidate) return {};
        const auto& asset = assets_[selected_];
        if (CanPlace(candidate->rect, player, obstacles))
            return Preview(*candidate, asset, { .36f, .67f, .35f }, { .97f, .95f, .79f });
        return Preview(*candidate, asset, { .70f, .29f, .21f }, { .99f, .60f, .48f });
    }

private:
    using Rect = scene_links::Footprint;
    struct Asset
    {
        building_catalog::Asset entry;
        std::wstring name;
        MeshHandle mesh;
        std::shared_ptr<const MeshData> frame;
        glm::vec3 pivot;
        glm::vec3 size;
    };
    struct Placement { Transform transform; Rect rect; };
    struct Installed { Actor* actor; std::size_t asset; Placement placement; };
    struct Ray { glm::vec3 origin, delta; };

    [[nodiscard]] static std::shared_ptr<const MeshData> MakeFrame(const MeshData& data)
    {
        struct Edge { glm::vec3 normal; bool shared = false, crease = false; };
        auto frame = std::make_shared<MeshData>();
        auto& lines = frame->geometries.emplace_back();
        std::map<std::array<double, 3>, std::uint32_t> welded;
        std::map<std::pair<std::uint32_t, std::uint32_t>, Edge> edges;
        for (const auto& instance : data.instances)
        {
            const auto& source = data.geometries[instance.geometry];
            for (std::size_t i = 0; i + 2 < source.indices.size(); i += 3)
            {
                std::array<glm::vec3, 3> points;
                for (std::size_t corner = 0; corner < points.size(); ++corner)
                    points[corner] = glm::vec3(instance.transform *
                        glm::vec4(source.positions[source.indices[i + corner]], 1));
                const auto cross = glm::cross(points[1] - points[0], points[2] - points[0]);
                const auto length = glm::length(cross);
                if (!(length > 0) || !std::isfinite(length)) continue;
                const auto normal = cross / length;
                std::array<std::uint32_t, 3> ids;
                for (std::size_t corner = 0; corner < points.size(); ++corner)
                {
                    const auto& p = points[corner];
                    const auto [vertex, added] = welded.try_emplace(
                        std::array{ std::round(p.x * 1e5), std::round(p.y * 1e5), std::round(p.z * 1e5) },
                        static_cast<std::uint32_t>(lines.positions.size()));
                    if (added) lines.positions.push_back(p);
                    ids[corner] = vertex->second;
                }
                for (std::size_t corner = 0; corner < ids.size(); ++corner)
                {
                    const auto [a, b] = std::minmax(ids[corner], ids[(corner + 1) % ids.size()]);
                    if (a == b) continue;
                    const auto [edge, added] = edges.try_emplace({ a, b }, Edge{ normal });
                    if (added) continue;
                    edge->second.shared = true;
                    edge->second.crease |= std::abs(glm::dot(edge->second.normal, normal)) < .8660254f;
                }
            }
        }
        // Boundary edges and creases keep coplanar triangulation out of the preview.
        for (const auto& [vertices, edge] : edges)
            if (!edge.shared || edge.crease)
                lines.indices.insert(lines.indices.end(), { vertices.first, vertices.second });
        if (lines.indices.empty()) frame->geometries.clear();
        else frame->instances.push_back({ 0 });
        return frame;
    }

    [[nodiscard]] static std::optional<Ray> ScreenRay(const glm::mat4& vp, UiSize window, UiPoint cursor)
    {
        if (window.width <= 0 || window.height <= 0 || cursor.x < 0 || cursor.y < 0 ||
            cursor.x >= window.width || cursor.y >= window.height) return {};
        const auto inverse = glm::inverse(vp);
        const float x = 2 * cursor.x / window.width - 1;
        const float y = 1 - 2 * cursor.y / window.height;
        const auto near = inverse * glm::vec4{ x, y, -1, 1 };
        const auto far = inverse * glm::vec4{ x, y, 1, 1 };
        if (near.w == 0 || far.w == 0) return {};
        const auto origin = glm::vec3(near) / near.w;
        return Ray{ origin, glm::vec3(far) / far.w - origin };
    }

    [[nodiscard]] static std::optional<float> HitHeight(const Ray& ray, const WorldCurve& curve,
        float first, float last, float bottom, float top)
    {
        const float along = curve.Along(ray.origin);
        const float speed = glm::dot(glm::vec2(ray.delta.x, ray.delta.z), curve.forward);
        const auto height = [&](float t) {
            return ray.origin.y + t * ray.delta.y + curve.Drop(along + t * speed);
        };
        const float entry_height = height(first);
        if (entry_height >= bottom && entry_height <= top) return first;
        const bool descending = entry_height > top;
        if (descending)
        {
            // In unbent space the ray height is convex and may miss the ground again beyond the horizon.
            const auto slope = [&](float t) { return ray.delta.y + curve.Slope(along + t * speed) * speed; };
            if (slope(first) >= 0) return {};
            if (slope(last) > 0)
            {
                float left = first, right = last;
                for (int i = 0; i < 18; ++i)
                {
                    const float middle = std::midpoint(left, right);
                    if (slope(middle) < 0) left = middle;
                    else right = middle;
                }
                last = std::midpoint(left, right);
            }
            if (height(last) > top) return {};
        }
        else if (height(last) < bottom)
            return {};
        const float plane = descending ? top : bottom;
        for (int i = 0; i < 18; ++i)
        {
            const float middle = std::midpoint(first, last);
            if (descending ? height(middle) > plane : height(middle) < plane)
                first = middle;
            else
                last = middle;
        }
        return last;
    }

    [[nodiscard]] std::optional<Placement> Project(const Ray& ray, const WorldCurve& curve) const
    {
        // shortcut: pick the bent plane of the campus, use terrain triangles for elevation changes.
        const auto distance = HitHeight(ray, curve, 0, 1, catalog_.ground_y, catalog_.ground_y);
        if (!distance) return {};
        auto center = ray.origin + *distance * ray.delta;
        constexpr float cell = .5f;
        center = { std::round(center.x / cell) * cell, catalog_.ground_y, std::round(center.z / cell) * cell };
        const auto& asset = assets_[selected_];
        const bool quarter_turn = turns_ % 2 != 0;
        const float x = (quarter_turn ? asset.size.z : asset.size.x) * .5f;
        const float z = (quarter_turn ? asset.size.x : asset.size.z) * .5f;
        const auto rotation = glm::angleAxis(glm::radians(90.0f * turns_), glm::vec3{ 0, 1, 0 });
        return Placement{ { center - rotation * asset.pivot, rotation, glm::vec3(asset.entry.scale) },
            { center.x - x, center.z - z, center.x + x, center.z + z } };
    }

    [[nodiscard]] bool CanPlace(const Rect& rect, const glm::vec3& player, std::span<const Rect> obstacles) const
    {
        using scene_links::Overlaps;
        static_assert(Overlaps({ 0, 0, 2, 2 }, { 1, 1, 3, 3 }));
        static_assert(!Overlaps({ 0, 0, 2, 2 }, { 2, 0, 3, 2 }));
        const auto& limits = catalog_.limits;
        constexpr float clearance = scene_links::kPlayerClearance;
        const Rect player_space{ player.x - clearance, player.z - clearance,
            player.x + clearance, player.z + clearance };
        return rect[0] >= limits[0] && rect[1] >= limits[1] && rect[2] <= limits[2] && rect[3] <= limits[3] &&
            !Overlaps(rect, player_space) &&
            std::ranges::none_of(obstacles, [&](const auto& obstacle) { return Overlaps(rect, obstacle); }) &&
            std::ranges::none_of(catalog_.blocked, [&](const auto& blocked) { return Overlaps(rect, blocked); }) &&
            std::ranges::none_of(placed_, [&](const auto& placed) { return Overlaps(rect, placed.placement.rect); });
    }

    [[nodiscard]] std::vector<Installed>::iterator FindTarget(const Ray& ray, const WorldCurve& curve)
    {
        auto nearest = placed_.end();
        float best = 1.0f;
        for (auto it = placed_.begin(); it != placed_.end(); ++it)
        {
            const auto& rect = it->placement.rect;
            const glm::vec3 min{ rect[0], catalog_.ground_y, rect[1] };
            const glm::vec3 max{ rect[2], catalog_.ground_y + assets_[it->asset].size.y, rect[3] };
            float entry = 0, exit = best;
            for (const int axis : { 0, 2 })
            {
                if (std::abs(ray.delta[axis]) < .0001f)
                {
                    if (ray.origin[axis] < min[axis] || ray.origin[axis] > max[axis]) entry = 2;
                    continue;
                }
                const float a = (min[axis] - ray.origin[axis]) / ray.delta[axis];
                const float b = (max[axis] - ray.origin[axis]) / ray.delta[axis];
                entry = std::max(entry, std::min(a, b));
                exit = std::min(exit, std::max(a, b));
            }
            if (entry <= exit)
            {
                if (const auto hit = HitHeight(ray, curve, entry, exit, min.y, max.y))
                {
                    nearest = it;
                    best = *hit;
                }
            }
        }
        return nearest;
    }

    [[nodiscard]] PlacementPreview Preview(const Placement& placement, const Asset& asset,
        const glm::vec3& ground, const glm::vec3& lines) const
    {
        const auto& rect = placement.rect;
        Transform pad;
        pad.position = { std::midpoint(rect[0], rect[2]), catalog_.ground_y + .018f,
            std::midpoint(rect[1], rect[3]) };
        pad.scale = { rect[2] - rect[0], 1, rect[3] - rect[1] };
        const auto pad_world = pad.ToMatrix();
        return { { pad_, pad_world }, { pad_border_, pad_world },
            { asset.frame, placement.transform.ToMatrix() }, ground, lines };
    }

    building_catalog::Catalog catalog_;
    std::vector<Asset> assets_;
    std::vector<Installed> placed_;
    std::shared_ptr<const MeshData> pad_;
    std::shared_ptr<const MeshData> pad_border_;
    std::size_t selected_ = 0;
    int turns_ = 0;
    bool active_ = false, demolishing_ = false, pressed_ = false;
};
