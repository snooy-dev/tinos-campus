export module GameApi;
import std;
export import Input;
export import GameUi;
export import MeshResource;

export inline constexpr unsigned kGameApiVersion = 22;

export struct SpotLight
{
    glm::vec3 position;
    glm::vec3 direction;
    glm::vec3 radiance;
    float range;
    float outer_cosine, inner_cosine;
    std::optional<std::size_t> fixture_draw;
};

export struct PlacementPreview
{
    MeshDraw footprint;
    MeshDraw footprint_border;
    MeshDraw frame;
    glm::vec3 ground_color;
    glm::vec3 line_color;
};

export struct SkyAtmosphere
{
    glm::vec3 middle_color{ 0.30f, 0.52f, 0.71f };
    glm::vec3 cloud_shade{ 0.64f, 0.65f, 0.69f };
    glm::vec3 cloud_light{ 0.95f, 0.95f, 0.95f };
    float cloud_offset = 0.0f;
};

export struct VolumetricFog
{
    float density = 0.0f;
    float time = 0.0f;
};

export struct WorldCurve
{
    glm::vec2 origin{ 0 }, forward{ 0 };
    float start = 0.0f, strength = 0.0f, max_bend_distance = 0.0f;

    [[nodiscard]] float Along(glm::vec3 point) const
    {
        return glm::dot(glm::vec2(point.x, point.z) - origin, forward);
    }

    [[nodiscard]] constexpr float Drop(float along) const
    {
        const float distance = std::max(along - start, 0.0f);
        const float bend = std::min(distance, max_bend_distance);
        return strength * bend * (2.0f * distance - bend);
    }

    [[nodiscard]] constexpr float Slope(float along) const
    {
        return 2.0f * strength * std::clamp(along - start, 0.0f, max_bend_distance);
    }
};

static_assert(WorldCurve{ {}, {}, 4, .0625f, 8 }.Drop(4) == 0.0f);
static_assert(WorldCurve{ {}, {}, 4, .0625f, 8 }.Drop(8) == 1.0f);
static_assert(WorldCurve{ {}, {}, 4, .0625f, 8 }.Drop(16) == 8.0f);

export struct RenderData
{
    glm::mat4 view_projection{ 1.0f };
    std::vector<MeshDraw> meshes;
    // xyz is a perspective eye position (w=1) or a direction toward an orthographic camera (w=0).
    glm::vec4 camera{ 0.0f, 0.0f, 1.0f, 0.0f };
    glm::vec3 direction_to_light{ 0.4f, 1.0f, 0.6f };
    glm::mat4 light_view_projection{ 1.0f };
    bool shadows_enabled = false;
    glm::vec3 sky_ambient{ 0.16f };
    glm::vec3 ground_ambient{ 0.16f };
    glm::mat4 sky_view_projection{ 1.0f };
    glm::vec3 horizon_color{ 0.55f, 0.73f, 0.83f };
    glm::vec3 zenith_color{ 0.10f, 0.32f, 0.65f };
    bool sky_enabled = false;
    UiFrame ui;
    SkyAtmosphere sky_atmosphere;
    std::optional<PlacementPreview> placement_preview;
    std::optional<SpotLight> spot_light;
    VolumetricFog fog;
    WorldCurve world_curve;
};

export struct GameFrame
{
    RenderData render;
    bool gameplay_paused = false;
    bool capture_cursor = false;
};

// Borrowed on the main thread until Shutdown returns; no work may be submitted during shutdown.
export class IEngineServices
{
public:
    virtual ~IEngineServices() = default;
    [[nodiscard]] virtual MeshHandle LoadMeshAsync(std::filesystem::path path) = 0;
};

// Both binaries must use the same compiler, architecture and runtime configuration.
export class IGame
{
public:
    virtual ~IGame() = default;
    virtual std::expected<void, const char*> Initialize(IEngineServices& services, IUiAssets& ui_assets) = 0;
    // aspect_ratio must be finite and positive.
    // Frames contain engine-owned mesh data, never game objects or callbacks.
    virtual GameFrame Update(double delta_seconds, float aspect_ratio, const Input& input,
        const UiInput& ui_input) = 0;
    // Also called after failed initialization; stop and join all game-owned work.
    virtual void Shutdown() = 0;
};

export using CreateGameFunction = IGame* (__cdecl*)(unsigned) noexcept;
export using DestroyGameFunction = void (__cdecl*)(IGame*) noexcept;
