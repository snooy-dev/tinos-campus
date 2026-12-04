// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

module Renderer;

import <GL/glew.h>;
import <cassert>;
import <glm/gtc/matrix_transform.hpp>;
import "core/log.hpp";

Renderer::~Renderer()
{
    Shutdown();
}

std::expected<void, const char*> Renderer::Initialize(Application& application, JobSystem& jobs)
{
    assert(std::this_thread::get_id() == owner_thread_);
    if (thread_.joinable())
    {
        assert(application_ == &application && jobs_ == &jobs);
        return {};
    }

    application_ = &application;
    jobs_ = &jobs;
    const auto terminate_handler = std::get_terminate();
    thread_ = std::jthread([this, terminate_handler]
        {
            std::set_terminate(terminate_handler);
            Run();
        });

    std::unique_lock lock(mutex_);
    condition_.wait(lock, [this] { return ready_; });
    const auto result = initialization_result_;
    lock.unlock();
    if (!result)
        Shutdown();
    return result;
}

void Renderer::Shutdown()
{
    assert(std::this_thread::get_id() == owner_thread_);
    if (!thread_.joinable())
        return;

    jobs_->Drain();
    jobs_->StopRenderTasks();
    thread_.join();
    application_ = nullptr;
    jobs_ = nullptr;
    frame_fences_ = {};
    next_frame_ = 0;
    ready_ = false;
    initialization_result_ = {};
}

void Renderer::WaitForFrameSlot()
{
    assert(std::this_thread::get_id() == owner_thread_);
    assert(thread_.joinable());
    frame_fences_[next_frame_].Wait();
}

JobHandle Renderer::SubmitFrame(RenderFrame frame, std::span<const JobHandle> prerequisites)
{
    assert(frame.framebuffer_width >= 0 && frame.framebuffer_height >= 0);
    WaitForFrameSlot();
    auto handle = jobs_->SubmitRender([this, frame = std::move(frame)] { Render(frame); }, prerequisites);
    frame_fences_[next_frame_] = handle;
    next_frame_ = (next_frame_ + 1) % frame_fences_.size();
    return handle;
}

void Renderer::Run()
{
    const auto context_result = application_->ActivateContext();
    auto result = context_result;
    if (result)
    {
        glewExperimental = GL_TRUE;
        const GLenum error_code = glewInit();
        if (error_code != GLEW_OK)
            result = std::unexpected(
                reinterpret_cast<const char*>(glewGetErrorString(error_code)));
        else
        {
            glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
            result = InitializeMeshRendering();
            if (result)
            {
                float widths[2]{ 1, 1 };
                glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, widths);
                preview_line_width_ = std::min(2.0f, widths[1]);
            }
        }
    }

    if (result)
        jobs_->AttachRenderThread();

    {
        const std::lock_guard lock(mutex_);
        initialization_result_ = result;
        ready_ = true;
    }
    condition_.notify_one();

    if (result)
        jobs_->RunRenderTasks();

    if (context_result)
    {
        ReleaseUiRendering();
        ReleaseFogRendering();
        ReleaseMeshRendering();
        application_->ReleaseContext();
    }
}

glm::mat4 Renderer::BindMeshPose(const MeshDraw& draw, const MeshInstance& instance,
    const Geometry& geometry, const MeshPoseLocations& locations)
{
    glUniform1i(locations.morph_count, 0);
    if (geometry.morph_texture)
    {
        const auto& weights = draw.pose.morph_weights[*instance.pose_node];
        const auto count = static_cast<int>(weights.size());
        glUniform1i(locations.morph_count, count);
        glUniform1i(locations.morph_vertex_count, geometry.vertex_count);
        glUniform1fv(locations.morph_weights, count, weights.data());
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_BUFFER, geometry.morph_texture);
    }
    glUniform1i(locations.has_skin, instance.skin.has_value());
    if (!instance.skin)
        return draw.world * (instance.pose_node ? draw.pose.nodes[*instance.pose_node] : instance.transform);
    const auto& palette = draw.pose.skins[*instance.skin];
    glUniformMatrix4fv(locations.bones, static_cast<int>(palette.size()), GL_FALSE, &palette.front()[0][0]);
    // The joint palette already transforms vertices into GLB scene space.
    return draw.world;
}

void Renderer::BindWorldCurve(const CurveLocations& locations, const WorldCurve& curve)
{
    glUniform4f(locations.axis, curve.origin.x, curve.origin.y, curve.forward.x, curve.forward.y);
    glUniform3f(locations.profile, curve.start, curve.strength, curve.max_bend_distance);
}

void Renderer::RenderShadowMap(const ShadowMap& map, const glm::mat4& light_view_projection,
    const RenderFrame& frame, std::optional<std::size_t> fixture_draw)
{
    glBindFramebuffer(GL_FRAMEBUFFER, map.framebuffer);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.1f, 2.0f);
    glUseProgram(shadow_program_);
    BindWorldCurve(shadow_uniforms_.world_curve, frame.world_curve);
    glUniformMatrix4fv(shadow_uniforms_.light_view_projection, 1, GL_FALSE,
        &light_view_projection[0][0]);
    for (std::size_t index = 0; index < frame.meshes.size(); ++index)
    {
        if (fixture_draw == index) continue;
        const auto& draw = frame.meshes[index];
        const auto resource = Upload(draw.data);
        if (!resource) continue;
        for (const auto& instance : draw.data->instances)
        {
            const auto& geometry = (*resource)->geometries[instance.geometry];
            const auto model = BindMeshPose(draw, instance, geometry, shadow_uniforms_.pose);
            const auto& material = draw.data->geometries[instance.geometry].material;
            glUniformMatrix4fv(shadow_uniforms_.model, 1, GL_FALSE, &model[0][0]);
            glUniform1f(shadow_uniforms_.base_alpha, material.base_color.a);
            glUniform1f(shadow_uniforms_.alpha_cutoff, material.alpha_cutoff);
            glUniform1i(shadow_uniforms_.has_base_texture, material.base_texture.has_value());
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D,
                material.base_texture ? (*resource)->textures[*material.base_texture] : 0);
            glFrontFace(glm::determinant(glm::mat3(model)) < 0.0f ? GL_CW : GL_CCW);
            if (material.double_sided) glDisable(GL_CULL_FACE);
            else glEnable(GL_CULL_FACE);
            glBindVertexArray(geometry.vao);
            glDrawElements(GL_TRIANGLES, geometry.count, GL_UNSIGNED_INT, nullptr);
        }
    }
    glBindVertexArray(0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::RenderSky(const RenderFrame& frame)
{
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, sky_cloud_texture_);
    glUseProgram(sky_program_);
    glUniformMatrix4fv(sky_uniforms_.view_projection, 1, GL_FALSE, &frame.sky_view_projection[0][0]);
    glUniform3fv(sky_uniforms_.horizon_color, 1, &frame.horizon_color[0]);
    glUniform3fv(sky_uniforms_.zenith_color, 1, &frame.zenith_color[0]);
    const auto& atmosphere = frame.sky_atmosphere;
    glUniform3fv(sky_uniforms_.middle_color, 1, &atmosphere.middle_color[0]);
    glUniform3fv(sky_uniforms_.sun_direction, 1, &frame.direction_to_light[0]);
    glUniform3fv(sky_uniforms_.cloud_shade, 1, &atmosphere.cloud_shade[0]);
    glUniform3fv(sky_uniforms_.cloud_light, 1, &atmosphere.cloud_light[0]);
    glUniform1f(sky_uniforms_.cloud_offset, atmosphere.cloud_offset);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(sky_vao_);
    glDrawElements(GL_TRIANGLES, sky_index_count_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void Renderer::Render(const RenderFrame& frame)
{
    assert(std::this_thread::get_id() != owner_thread_);
    CollectUnusedMeshes();
    if (frame.framebuffer_width == 0 || frame.framebuffer_height == 0)
        return;

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (frame.shadows_enabled)
        RenderShadowMap(sun_shadow_, frame.light_view_projection, frame);
    glm::mat4 spot_view_projection{ 1.0f };
    auto spot_light = frame.spot_light;
    if (auto& spot = spot_light)
    {
        const auto& curve = frame.world_curve;
        const float along = curve.Along(spot->position);
        spot->position.y -= curve.Drop(along);
        spot->direction.y -= curve.Slope(along) *
            glm::dot(curve.forward, glm::vec2(spot->direction.x, spot->direction.z));
        spot->direction = glm::normalize(spot->direction);
        const glm::vec3 up = std::abs(spot->direction.y) > .95f
            ? glm::vec3{ 0, 0, 1 } : glm::vec3{ 0, 1, 0 };
        const auto view = glm::lookAt(spot->position, spot->position + spot->direction, up);
        const auto projection = glm::perspective(2.0f * std::acos(spot->outer_cosine), 1.0f, .18f, spot->range);
        spot_view_projection = projection * view;
        RenderShadowMap(spot_shadow_, spot_view_projection, frame, spot->fixture_draw);
    }
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sun_shadow_.depth);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, spot_shadow_.depth);
    const auto area = frame.viewport.value_or(RenderViewport{
        0, 0, frame.framebuffer_width, frame.framebuffer_height });
    const bool fog_active = frame.fog.density > 0.0f && BeginFogScene(area);
    glViewport(fog_active ? 0 : area.x, fog_active ? 0 : area.y, area.width, area.height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (frame.sky_enabled)
        RenderSky(frame);
    glUseProgram(program_);
    BindWorldCurve(uniforms_.world_curve, frame.world_curve);
    glUniformMatrix4fv(uniforms_.view_projection, 1, GL_FALSE, &frame.view_projection[0][0]);
    glUniform4fv(uniforms_.camera, 1, &frame.camera[0]);
    glUniform3fv(uniforms_.direction_to_light, 1, &frame.direction_to_light[0]);
    glUniformMatrix4fv(uniforms_.light_view_projection, 1, GL_FALSE, &frame.light_view_projection[0][0]);
    glUniform1i(uniforms_.shadows_enabled, frame.shadows_enabled);
    glUniform3fv(uniforms_.sky_ambient, 1, &frame.sky_ambient[0]);
    glUniform3fv(uniforms_.ground_ambient, 1, &frame.ground_ambient[0]);
    if (const auto& spot = spot_light)
    {
        glUniform3fv(uniforms_.spot_position, 1, &spot->position[0]);
        glUniform3fv(uniforms_.spot_direction, 1, &spot->direction[0]);
        glUniform3fv(uniforms_.spot_radiance, 1, &spot->radiance[0]);
        glUniform2f(uniforms_.spot_cone, spot->outer_cosine, spot->inner_cosine);
        glUniformMatrix4fv(uniforms_.spot_view_projection, 1, GL_FALSE, &spot_view_projection[0][0]);
    }
    glUniform1f(uniforms_.spot_range, spot_light ? spot_light->range : 0.0f);
    glUniform4f(uniforms_.placement_tint, 0, 0, 0, 0);
    for (const auto& draw : frame.meshes)
        DrawLitMesh(draw, GL_TRIANGLES);

    if (const auto& preview = frame.placement_preview)
    {
        glm::vec3 ground, lines;
        switch (preview->state)
        {
        case PlacementPreviewState::Allowed:
            ground = { .04f, .72f, .42f };
            lines = { .95f, .98f, 1.0f };
            break;
        case PlacementPreviewState::Blocked:
            ground = { .74f, .026f, .022f };
            lines = { 1.0f, .32f, .26f };
            break;
        case PlacementPreviewState::Demolish:
            ground = { .88f, .20f, .03f };
            lines = { 1.0f, .48f, .13f };
            break;
        }
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        glDepthMask(GL_FALSE);
        glUniform4f(uniforms_.placement_tint, ground.r, ground.g, ground.b, .55f);
        DrawLitMesh(preview->footprint, GL_TRIANGLES);

        glDepthFunc(GL_LEQUAL);
        glLineWidth(preview_line_width_);
        const auto border = glm::mix(ground, lines, .7f);
        glUniform4f(uniforms_.placement_tint, border.r, border.g, border.b, .9f);
        DrawLitMesh(preview->footprint_border, GL_LINES);
        glUniform4f(uniforms_.placement_tint, lines.r, lines.g, lines.b, .82f);
        DrawLitMesh(preview->frame, GL_LINES);
        glLineWidth(1.0f);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
    if (fog_active)
        RenderFog(frame, area, spot_view_projection, spot_light);
    RenderUi(frame);
    if (frame.draw_overlay)
        frame.draw_overlay();
    application_->Present();
}

void Renderer::DrawLitMesh(const MeshDraw& draw, unsigned primitive)
{
    const auto resource = Upload(draw.data);
    if (!resource)
    {
#ifdef _DEBUG
        const auto failed = meshes_.find(draw.data.get());
        if (failed != meshes_.end() && !failed->second.error_reported)
        {
            LOG(Error, "{}", resource.error());
            failed->second.error_reported = true;
        }
#endif
        return;
    }
    for (const auto& instance : draw.data->instances)
    {
        const auto& geometry = (*resource)->geometries[instance.geometry];
        const auto model = BindMeshPose(draw, instance, geometry, uniforms_.pose);
        const auto linear = glm::mat3(model);
        const float determinant = glm::determinant(linear);
        const auto& material = draw.data->geometries[instance.geometry].material;
        const bool has_normals = geometry.normals != 0 && determinant != 0.0f && std::isfinite(determinant);
        const auto normal = has_normals ? glm::transpose(glm::inverse(linear)) : glm::mat3(1.0f);
        const auto color = material.base_color * glm::vec4(draw.color, 1.0f);
        glUniformMatrix4fv(uniforms_.model, 1, GL_FALSE, &model[0][0]);
        glUniformMatrix3fv(uniforms_.normal_matrix, 1, GL_FALSE, &normal[0][0]);
        glUniform4fv(uniforms_.base_color, 1, &color[0]);
        glUniform1f(uniforms_.metallic, material.metallic);
        glUniform1f(uniforms_.roughness, material.roughness);
        glUniform1f(uniforms_.alpha_cutoff, material.alpha_cutoff);
        glUniform1i(uniforms_.has_normals, has_normals);
        glUniform1i(uniforms_.has_base_texture, material.base_texture.has_value());
        glUniform1i(uniforms_.has_metallic_roughness_texture, material.metallic_roughness_texture.has_value());
        const auto emissive = material.emissive * draw.emission_scale;
        glUniform3fv(uniforms_.emissive, 1, &emissive[0]);
        glUniform1i(uniforms_.has_emissive_texture, material.emissive_texture.has_value());
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, material.emissive_texture ? (*resource)->textures[*material.emissive_texture] : 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, material.base_texture ? (*resource)->textures[*material.base_texture] : 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,
            material.metallic_roughness_texture ? (*resource)->textures[*material.metallic_roughness_texture] : 0);
        glFrontFace(determinant < 0.0f ? GL_CW : GL_CCW);
        if (material.double_sided) glDisable(GL_CULL_FACE);
        else glEnable(GL_CULL_FACE);
        glBindVertexArray(geometry.vao);
        glDrawElements(primitive, geometry.count, GL_UNSIGNED_INT, nullptr);
    }
}
