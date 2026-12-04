// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module Renderer;

import std;
import Application;
import JobSystem;
import GameApi;
export import MeshResource;

export struct RenderViewport { int x, y, width, height; };

export struct RenderFrame
{
    int framebuffer_width = 0;
    int framebuffer_height = 0;
    glm::mat4 view_projection{ 1.0f };
    std::vector<MeshDraw> meshes;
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
    std::optional<RenderViewport> viewport;
    std::function<void()> draw_overlay;
    UiFrame ui;
    SkyAtmosphere sky_atmosphere;
    std::optional<PlacementPreview> placement_preview;
    std::optional<SpotLight> spot_light;
    VolumetricFog fog;
    WorldCurve world_curve;
};

export inline RenderFrame MakeRenderFrame(int width, int height, GameFrame frame)
{
    return { width, height, frame.view_projection, std::move(frame.meshes), frame.camera,
        frame.direction_to_light, frame.light_view_projection, frame.shadows_enabled,
        frame.sky_ambient, frame.ground_ambient, frame.sky_view_projection,
        frame.horizon_color, frame.zenith_color, frame.sky_enabled, {}, {}, std::move(frame.ui),
        frame.sky_atmosphere, std::move(frame.placement_preview), frame.spot_light, frame.fog, frame.world_curve };
}

// Lifecycle and frame submission belong to the main thread; Application and JobSystem must outlive Renderer.
export class Renderer
{
public:
    ~Renderer();

    [[nodiscard]] std::expected<void, const char*> Initialize(Application& application, JobSystem& jobs);
    // Drains the shared job system and closes its external submissions before detaching.
    void Shutdown();
    // Wait before sampling input; SubmitFrame also enforces the two-slot limit.
    void WaitForFrameSlot();
    [[nodiscard]] MeshHandle LoadMeshAsync(std::filesystem::path path);
    // Completion covers the render task, not GPU execution or display scanout.
    JobHandle SubmitFrame(RenderFrame frame, std::span<const JobHandle> prerequisites = {});

private:
    void Run();
    void Render(const RenderFrame& frame);
    struct CurveLocations { int axis, profile; };
    static CurveLocations FindCurveLocations(unsigned program);
    static void BindWorldCurve(const CurveLocations& locations, const WorldCurve& curve);
    struct ShadowMap { unsigned framebuffer = 0, depth = 0; };
    static bool InitializeShadowMap(ShadowMap& map);
    void RenderShadowMap(const ShadowMap& map, const glm::mat4& light_view_projection,
        const RenderFrame& frame, std::optional<std::size_t> fixture_draw = {});

    void RenderSky(const RenderFrame& frame);
    std::expected<void, const char*> InitializeFogRendering();
    bool BeginFogScene(const RenderViewport& area);
    void RenderFog(const RenderFrame& frame, const RenderViewport& area, const glm::mat4& spot_view_projection,
        const std::optional<SpotLight>& spot_light);
    void ReleaseFogTargets();
    void ReleaseFogRendering();
    struct FogTargets
    {
        int width = 0, height = 0;
        unsigned scene = 0, scene_color = 0, scene_depth = 0;
        unsigned volume = 0, scatter = 0, ray_distance = 0;
    } fog_targets_;
    unsigned fog_program_ = 0, fog_composite_program_ = 0, fog_vao_ = 0;
    struct FogLocations
    {
        int inverse_vp, density, time, color, sun_direction, sun_view_projection, sun_shadows;
        int spot_position, spot_direction, spot_radiance, spot_range, spot_cone, spot_view_projection;
        CurveLocations world_curve;
    } fog_uniforms_{};
    int fog_composite_inverse_vp_ = -1;
    void RenderUi(const RenderFrame& frame);
    void DrawLitMesh(const MeshDraw& draw, unsigned primitive);
    float preview_line_width_ = 1.0f;
    std::expected<void, const char*> InitializeUiRendering(unsigned program);
    void ReleaseUiRendering();
    unsigned UploadUiTexture(const UiTextureHandle& owner);
    struct UiGpuTexture
    {
        std::weak_ptr<const UiTexture> owner;
        unsigned texture = 0;
    };
    struct UiLocations { int window, rect, color, has_texture, radius; } ui_uniforms_{};
    std::unordered_map<const UiTexture*, UiGpuTexture> ui_textures_;
    unsigned ui_program_ = 0, ui_vao_ = 0;
    int ui_texture_limit_ = 0;
    [[nodiscard]] std::expected<void, const char*> InitializeMeshRendering();
    struct Geometry
    {
        unsigned vao = 0, vertices = 0, normals = 0, texcoords = 0, indices = 0;
        unsigned joints = 0, weights = 0, morph_buffer = 0, morph_texture = 0;
        int vertex_count = 0;
        int count = 0;
    };
    struct MeshPoseLocations
    {
        int has_skin, bones, morph_count, morph_weights, morph_vertex_count;
    };
    static glm::mat4 BindMeshPose(const MeshDraw& draw, const MeshInstance& instance,
        const Geometry& geometry, const MeshPoseLocations& locations);
    struct Resource
    {
        std::weak_ptr<const MeshData> owner;
        std::vector<Geometry> geometries;
        std::vector<unsigned> textures;
        const char* error = nullptr;
        bool error_reported = false;
    };
    [[nodiscard]] std::expected<Resource*, const char*> Upload(const std::shared_ptr<const MeshData>& data);
    static void Release(Resource& resource);
    void CollectUnusedMeshes();
    void ReleaseMeshRendering();
    std::unordered_map<const MeshData*, Resource> meshes_;
    unsigned program_ = 0;
    unsigned shadow_program_ = 0;
    ShadowMap sun_shadow_, spot_shadow_;
    unsigned sky_program_ = 0, sky_vao_ = 0, sky_vertices_ = 0, sky_indices_ = 0;
    unsigned sky_cloud_texture_ = 0;
    int sky_index_count_ = 0;
    struct SkyLocations
    {
        int view_projection, horizon_color, zenith_color;
        int middle_color, sun_direction, cloud_shade, cloud_light, cloud_offset;
    } sky_uniforms_{};
    static constexpr int kShadowSize = 1024;
    struct ShadowLocations
    {
        int light_view_projection, model, base_alpha, alpha_cutoff, has_base_texture;
        MeshPoseLocations pose;
        CurveLocations world_curve;
    } shadow_uniforms_{};
    struct ShaderLocations
    {
        int view_projection, model, normal_matrix, camera, base_color;
        int metallic, roughness, alpha_cutoff, has_normals, has_base_texture, has_metallic_roughness_texture;
        int light_view_projection, direction_to_light, shadows_enabled;
        int sky_ambient, ground_ambient, placement_tint;
        int spot_position, spot_direction, spot_radiance, spot_range, spot_cone;
        int spot_view_projection;
        int emissive, has_emissive_texture;
        MeshPoseLocations pose;
        CurveLocations world_curve;
    } uniforms_{};

    const std::thread::id owner_thread_{ std::this_thread::get_id() };
    Application* application_ = nullptr;
    JobSystem* jobs_ = nullptr;
    std::mutex mutex_;
    std::condition_variable condition_;
    std::array<JobHandle, 2> frame_fences_;
    std::size_t next_frame_ = 0;
    std::expected<void, const char*> initialization_result_;
    bool ready_ = false;
    std::jthread thread_;
};
