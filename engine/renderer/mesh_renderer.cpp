// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.
module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

module Renderer;
import <GL/glew.h>;
import <cassert>;
import ImageResource;

namespace
{
void Fail(const std::shared_ptr<MeshDetail::LoadState>& state, std::string error)
{
    state->error = std::move(error);
    state->status.store(MeshStatus::Failed, std::memory_order_release);
    state->status.notify_all();
}

unsigned Compile(unsigned type, const char* source)
{
    const auto shader = glCreateShader(type);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    int ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
#ifdef _DEBUG
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        OutputDebugStringA(log);
#endif
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

std::optional<std::string> ReadShader(const std::filesystem::path& path)
{
    const auto bytes = MeshLoading::Read(path);
    if (!bytes || bytes->empty()) return {};
    std::string source(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    constexpr std::string_view include = "#include \"world_curve.glsl\"";
    if (const auto offset = source.find(include); offset != std::string::npos)
    {
        const auto curve = MeshLoading::Read(path.parent_path() / "world_curve.glsl");
        if (!curve || curve->empty()) return {};
        source.replace(offset, include.size(), reinterpret_cast<const char*>(curve->data()), curve->size());
    }
    return source;
}

std::expected<unsigned, const char*> LoadProgram(const std::filesystem::path& vertex_path,
    const std::filesystem::path& fragment_path)
{
    const auto vertex = ReadShader(vertex_path);
    const auto fragment = ReadShader(fragment_path);
    if (!vertex || !fragment)
        return std::unexpected("Cannot read shader files beside the executable.");
    const auto vs = Compile(GL_VERTEX_SHADER, vertex->c_str());
    const auto fs = Compile(GL_FRAGMENT_SHADER, fragment->c_str());
    if (!vs || !fs)
    {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return std::unexpected("Shader compilation failed.");
    }
    const auto program = glCreateProgram();
    if (program)
    {
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    int linked = 0;
    if (program) glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked)
    {
        if (program)
        {
#ifdef _DEBUG
            char log[2048]{};
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            OutputDebugStringA(log);
#endif
        }
        if (program) glDeleteProgram(program);
        return std::unexpected("Shader linking failed.");
    }
    return program;
}
}

MeshHandle Renderer::LoadMeshAsync(std::filesystem::path path)
{
    assert(std::this_thread::get_id() == owner_thread_);
    auto state = std::make_shared<MeshDetail::LoadState>();
    if (!thread_.joinable() || !jobs_)
    {
        Fail(state, "Mesh loading requires an initialized renderer.");
        return MeshHandle(state);
    }
    jobs_->SubmitIo([this, state, path = std::move(path)]
    {
        auto bytes = MeshLoading::Read(path);
        if (!bytes)
        {
            Fail(state, std::move(bytes.error()));
            return;
        }
        jobs_->SubmitCpu([this, state, bytes = std::move(*bytes)]
        {
            auto data = MeshLoading::Parse(bytes);
            if (!data)
            {
                Fail(state, std::move(data.error()));
                return;
            }
            // Submit only prepared data: an IO prerequisite here would stall later frames.
            jobs_->SubmitRender([this, state, data = std::move(*data)]
            {
                auto uploaded = Upload(data);
                if (!uploaded)
                {
                    Fail(state, uploaded.error());
                    return;
                }
                state->data = data;
                state->status.store(MeshStatus::Ready, std::memory_order_release);
                state->status.notify_all();
            });
        });
    });
    return MeshHandle(state);
}

bool Renderer::InitializeShadowMap(ShadowMap& map)
{
    glGenTextures(1, &map.depth);
    glBindTexture(GL_TEXTURE_2D, map.depth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize,
        0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glGenFramebuffers(1, &map.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, map.framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, map.depth, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool complete = map.framebuffer && map.depth &&
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    return complete;
}

Renderer::CurveLocations Renderer::FindCurveLocations(unsigned program)
{
    return { glGetUniformLocation(program, "uCurveAxis"), glGetUniformLocation(program, "uCurveProfile") };
}

std::expected<void, const char*> Renderer::InitializeMeshRendering()
{
    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size())
        return std::unexpected("Cannot locate the executable for PBR shader loading.");
    executable.resize(length);
    const auto shaders = std::filesystem::path(executable).parent_path() / "contents" / "shaders";
    auto pbr = LoadProgram(shaders / "pbr.vert", shaders / "pbr.frag");
    if (!pbr) return std::unexpected(pbr.error());
    program_ = *pbr;
    auto shadow = LoadProgram(shaders / "shadow.vert", shaders / "shadow.frag");
    if (!shadow) return std::unexpected(shadow.error());
    shadow_program_ = *shadow;
    const auto uniform = [this](const char* name) { return glGetUniformLocation(program_, name); };
    const auto pose = [](unsigned program) -> MeshPoseLocations
    {
        return { glGetUniformLocation(program, "uHasSkin"), glGetUniformLocation(program, "uBones[0]"),
            glGetUniformLocation(program, "uMorphCount"), glGetUniformLocation(program, "uMorphWeights[0]"),
            glGetUniformLocation(program, "uMorphVertexCount") };
    };
    uniforms_ = { uniform("uViewProjection"), uniform("uModel"), uniform("uNormalMatrix"),
        uniform("uCamera"), uniform("uBaseColor"), uniform("uMetallic"), uniform("uRoughness"),
        uniform("uAlphaCutoff"), uniform("uHasNormals"), uniform("uHasBaseTexture"),
        uniform("uHasMetallicRoughnessTexture"), uniform("uLightViewProjection"),
        uniform("uDirectionToLight"), uniform("uShadowsEnabled"),
        uniform("uSkyAmbient"), uniform("uGroundAmbient"), uniform("uPlacementTint"),
        uniform("uSpotPosition"), uniform("uSpotDirection"), uniform("uSpotRadiance"),
        uniform("uSpotRange"), uniform("uSpotCone"), uniform("uSpotViewProjection"),
        uniform("uEmissive"), uniform("uHasEmissiveTexture"),
        pose(program_), FindCurveLocations(program_) };
    glUseProgram(program_);
    glUniform1i(uniform("uEmissiveTexture"), 5);
    glUniform1i(uniform("uSpotShadowMap"), 6);
    glUniform1i(uniform("uBaseTexture"), 0);
    glUniform1i(uniform("uMetallicRoughnessTexture"), 1);
    glUniform1i(uniform("uShadowMap"), 2);
    glUniform1i(uniform("uMorphDeltas"), 3);
    glUseProgram(shadow_program_);
    const auto shadow_uniform = [this](const char* name) { return glGetUniformLocation(shadow_program_, name); };
    shadow_uniforms_ = { shadow_uniform("uLightViewProjection"), shadow_uniform("uModel"),
        shadow_uniform("uBaseAlpha"), shadow_uniform("uAlphaCutoff"), shadow_uniform("uHasBaseTexture"),
        pose(shadow_program_), FindCurveLocations(shadow_program_) };
    glUniform1i(shadow_uniform("uBaseTexture"), 0);
    glUniform1i(shadow_uniform("uMorphDeltas"), 3);

    if (!InitializeShadowMap(sun_shadow_))
        return std::unexpected("Sun shadow framebuffer creation failed.");
    if (!InitializeShadowMap(spot_shadow_))
        return std::unexpected("Spotlight shadow framebuffer creation failed.");

    auto fog = LoadProgram(shaders / "fog.vert", shaders / "fog.frag");
    if (!fog) return std::unexpected(fog.error());
    fog_program_ = *fog;
    auto composite = LoadProgram(shaders / "fog.vert", shaders / "fog_composite.frag");
    if (!composite) return std::unexpected(composite.error());
    fog_composite_program_ = *composite;
    if (auto initialized = InitializeFogRendering(); !initialized) return initialized;

    auto sky = LoadProgram(shaders / "sky.vert", shaders / "sky.frag");
    if (!sky) return std::unexpected(sky.error());
    sky_program_ = *sky;
    sky_uniforms_ = { glGetUniformLocation(sky_program_, "uSkyViewProjection"),
        glGetUniformLocation(sky_program_, "uHorizonColor"),
        glGetUniformLocation(sky_program_, "uZenithColor"),
        glGetUniformLocation(sky_program_, "uMiddleColor"),
        glGetUniformLocation(sky_program_, "uSunDirection"),
        glGetUniformLocation(sky_program_, "uCloudShade"),
        glGetUniformLocation(sky_program_, "uCloudLight"),
        glGetUniformLocation(sky_program_, "uCloudOffset") };
    auto clouds = ImageLoading::Read(shaders.parent_path() / "textures" / "sky" / "clouds.png");
    if (!clouds) return std::unexpected(clouds.error());
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, &sky_cloud_texture_);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, sky_cloud_texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, clouds->width, clouds->height,
        0, GL_RGBA, GL_UNSIGNED_BYTE, clouds->rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    glUseProgram(sky_program_);
    glUniform1i(glGetUniformLocation(sky_program_, "uCloudTexture"), 4);
    if (!sky_cloud_texture_ || glGetError() != GL_NO_ERROR)
        return std::unexpected("Cannot upload sky cloud texture.");

    constexpr unsigned longitude_segments = 32, latitude_segments = 16;
    std::vector<glm::vec3> positions;
    std::vector<unsigned> indices;
    for (unsigned latitude = 0; latitude <= latitude_segments; ++latitude)
    {
        const float angle = std::numbers::pi_v<float> * latitude / latitude_segments;
        for (unsigned longitude = 0; longitude <= longitude_segments; ++longitude)
        {
            const float azimuth = 2.0f * std::numbers::pi_v<float> * longitude / longitude_segments;
            positions.emplace_back(std::sin(angle) * std::cos(azimuth), std::cos(angle),
                std::sin(angle) * std::sin(azimuth));
        }
    }
    for (unsigned latitude = 0; latitude < latitude_segments; ++latitude)
        for (unsigned longitude = 0; longitude < longitude_segments; ++longitude)
        {
            const unsigned a = latitude * (longitude_segments + 1) + longitude;
            const unsigned b = a + longitude_segments + 1;
            if (latitude != 0)
                indices.insert(indices.end(), { a, b, a + 1 });
            if (latitude + 1 != latitude_segments)
                indices.insert(indices.end(), { a + 1, b, b + 1 });
        }
    sky_index_count_ = static_cast<int>(indices.size());
    while (glGetError() != GL_NO_ERROR) {}
    glGenVertexArrays(1, &sky_vao_);
    glGenBuffers(1, &sky_vertices_);
    glGenBuffers(1, &sky_indices_);
    glBindVertexArray(sky_vao_);
    glBindBuffer(GL_ARRAY_BUFFER, sky_vertices_);
    glBufferData(GL_ARRAY_BUFFER, positions.size() * sizeof(glm::vec3), positions.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sky_indices_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned), indices.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    if (!sky_vao_ || !sky_vertices_ || !sky_indices_ || glGetError() != GL_NO_ERROR)
        return std::unexpected("Sky dome GPU upload failed.");
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    const auto ui = LoadProgram(shaders / "ui.vert", shaders / "ui.frag");
    if (!ui) return std::unexpected(ui.error());
    return InitializeUiRendering(*ui);
}

std::expected<Renderer::Resource*, const char*> Renderer::Upload(const std::shared_ptr<const MeshData>& data)
{
    assert(std::this_thread::get_id() != owner_thread_);
    if (!data) return std::unexpected("Missing mesh data.");
    const auto existing = meshes_.find(data.get());
    if (existing != meshes_.end())
    {
        if (!existing->second.owner.expired())
        {
            if (existing->second.error) return std::unexpected(existing->second.error);
            return &existing->second;
        }
        Release(existing->second);
        meshes_.erase(existing);
    }

    // CPU data stays available so another initialization can recreate its GPU objects.
    Resource resource;
    resource.owner = data;
    glActiveTexture(GL_TEXTURE0);
    while (glGetError() != GL_NO_ERROR) {}
    const auto fail_upload = [&]() -> std::expected<Resource*, const char*>
    {
        glBindVertexArray(0);
        Release(resource);
        resource.error = "Mesh GPU upload failed.";
        meshes_.emplace(data.get(), std::move(resource));
        return std::unexpected("Mesh GPU upload failed.");
    };
    for (const auto& image : data->textures)
    {
        auto& texture = resource.textures.emplace_back(0);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, image.srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8,
            image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, image.min_filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, image.mag_filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, image.wrap_s);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, image.wrap_t);
        if (image.min_filter >= GL_NEAREST_MIPMAP_NEAREST) glGenerateMipmap(GL_TEXTURE_2D);
        if (!texture || glGetError() != GL_NO_ERROR) return fail_upload();
    }
    for (const auto& source : data->geometries)
    {
        auto& geometry = resource.geometries.emplace_back();
        glGenVertexArrays(1, &geometry.vao);
        glGenBuffers(1, &geometry.vertices);
        glGenBuffers(1, &geometry.indices);
        glBindVertexArray(geometry.vao);
        glBindBuffer(GL_ARRAY_BUFFER, geometry.vertices);
        glBufferData(GL_ARRAY_BUFFER, source.positions.size() * sizeof(glm::vec3),
            source.positions.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
        const auto upload_attribute = [](unsigned& buffer, unsigned location, int components, const auto& values)
        {
            if (values.empty()) return;
            glGenBuffers(1, &buffer);
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glBufferData(GL_ARRAY_BUFFER, values.size() * sizeof(values.front()), values.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(location);
            glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, sizeof(values.front()), nullptr);
        };
        upload_attribute(geometry.normals, 1, 3, source.normals);
        upload_attribute(geometry.texcoords, 2, 2, source.texcoords);
        upload_attribute(geometry.joints, 3, 4, source.joints);
        upload_attribute(geometry.weights, 4, 4, source.weights);
        if (!source.morph_deltas.empty())
        {
            int max_texels = 0;
            glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &max_texels);
            if (max_texels <= 0 || source.morph_deltas.size() > static_cast<std::size_t>(max_texels))
                return fail_upload();
            geometry.vertex_count = static_cast<int>(source.positions.size());
            glGenBuffers(1, &geometry.morph_buffer);
            glBindBuffer(GL_TEXTURE_BUFFER, geometry.morph_buffer);
            glBufferData(GL_TEXTURE_BUFFER, source.morph_deltas.size() * sizeof(glm::vec4),
                source.morph_deltas.data(), GL_STATIC_DRAW);
            glGenTextures(1, &geometry.morph_texture);
            glBindTexture(GL_TEXTURE_BUFFER, geometry.morph_texture);
            glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, geometry.morph_buffer);
            if (!geometry.morph_buffer || !geometry.morph_texture)
                return fail_upload();
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, geometry.indices);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, source.indices.size() * sizeof(std::uint32_t),
            source.indices.data(), GL_STATIC_DRAW);
        geometry.count = static_cast<int>(source.indices.size());
        if (!geometry.vao || !geometry.vertices || !geometry.indices ||
            (!source.normals.empty() && !geometry.normals) ||
            (!source.texcoords.empty() && !geometry.texcoords) ||
            (!source.joints.empty() && (!geometry.joints || !geometry.weights)) ||
            glGetError() != GL_NO_ERROR)
            return fail_upload();
    }
    glBindVertexArray(0);
    return &meshes_.emplace(data.get(), std::move(resource)).first->second;
}

void Renderer::Release(Resource& resource)
{
    for (auto& geometry : resource.geometries)
    {
        glDeleteBuffers(1, &geometry.indices);
        glDeleteTextures(1, &geometry.morph_texture);
        glDeleteBuffers(1, &geometry.morph_buffer);
        glDeleteBuffers(1, &geometry.weights);
        glDeleteBuffers(1, &geometry.joints);
        glDeleteBuffers(1, &geometry.texcoords);
        glDeleteBuffers(1, &geometry.normals);
        glDeleteBuffers(1, &geometry.vertices);
        glDeleteVertexArrays(1, &geometry.vao);
    }
    resource.geometries.clear();
    for (auto texture : resource.textures)
        glDeleteTextures(1, &texture);
    resource.textures.clear();
}

void Renderer::CollectUnusedMeshes()
{
    for (auto it = meshes_.begin(); it != meshes_.end(); )
        if (it->second.owner.expired())
        {
            Release(it->second);
            it = meshes_.erase(it);
        }
        else
            ++it;
}

void Renderer::ReleaseMeshRendering()
{
    glDeleteTextures(1, &sky_cloud_texture_);
    sky_cloud_texture_ = 0;
    glDeleteBuffers(1, &sky_indices_);
    glDeleteBuffers(1, &sky_vertices_);
    glDeleteVertexArrays(1, &sky_vao_);
    if (sky_program_) glDeleteProgram(sky_program_);
    sky_program_ = sky_vao_ = sky_vertices_ = sky_indices_ = 0;
    sky_index_count_ = 0;
    for (auto& [key, resource] : meshes_)
        Release(resource);
    meshes_.clear();
    for (auto* map : { &sun_shadow_, &spot_shadow_ })
    {
        glDeleteFramebuffers(1, &map->framebuffer);
        glDeleteTextures(1, &map->depth);
        *map = {};
    }
    if (shadow_program_) glDeleteProgram(shadow_program_);
    if (program_) glDeleteProgram(program_);
    program_ = shadow_program_ = 0;
}
