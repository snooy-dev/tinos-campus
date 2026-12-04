module Renderer;

import <GL/glew.h>;
import "core/log.hpp";

namespace
{
void BindTexture(unsigned unit, unsigned texture)
{
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
}

void AllocateTexture(unsigned& texture, int width, int height, int format, unsigned channels, unsigned type)
{
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, channels, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
}

std::expected<void, const char*> Renderer::InitializeFogRendering()
{
    glGenVertexArrays(1, &fog_vao_);
    if (!fog_vao_) return std::unexpected("Cannot create the fog fullscreen vertex array.");
    const auto uniform = [this](const char* name) { return glGetUniformLocation(fog_program_, name); };
    fog_uniforms_ = { uniform("uInverseViewProjection"), uniform("uDensity"), uniform("uTime"),
        uniform("uFogColor"), uniform("uSunDirection"), uniform("uSunViewProjection"), uniform("uSunShadows"),
        uniform("uSpotPosition"), uniform("uSpotDirection"), uniform("uSpotRadiance"), uniform("uSpotRange"),
        uniform("uSpotCone"), uniform("uSpotViewProjection"), FindCurveLocations(fog_program_) };
    glUseProgram(fog_program_);
    glUniform1i(uniform("uSceneDepth"), 7);
    glUniform1i(uniform("uSunShadow"), 2);
    glUniform1i(uniform("uSpotShadow"), 6);

    glUseProgram(fog_composite_program_);
    glUniform1i(glGetUniformLocation(fog_composite_program_, "uSceneDepth"), 7);
    glUniform1i(glGetUniformLocation(fog_composite_program_, "uSceneColor"), 8);
    glUniform1i(glGetUniformLocation(fog_composite_program_, "uFog"), 9);
    glUniform1i(glGetUniformLocation(fog_composite_program_, "uFogDistance"), 10);
    fog_composite_inverse_vp_ = glGetUniformLocation(fog_composite_program_, "uInverseViewProjection");
    glUseProgram(0);
    return {};
}

bool Renderer::BeginFogScene(const RenderViewport& area)
{
    if (area.width <= 0 || area.height <= 0) return false;
    auto& target = fog_targets_;
    if (target.width != area.width || target.height != area.height)
    {
        ReleaseFogTargets();
        target.width = area.width;
        target.height = area.height;
        glActiveTexture(GL_TEXTURE0);
        AllocateTexture(target.scene_color, target.width, target.height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
        AllocateTexture(target.scene_depth, target.width, target.height, GL_DEPTH_COMPONENT24,
            GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);
        const auto half_width = (target.width + 1) / 2;
        const auto half_height = (target.height + 1) / 2;
        AllocateTexture(target.scatter, half_width, half_height, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
        AllocateTexture(target.ray_distance, half_width, half_height, GL_R32F, GL_RED, GL_FLOAT);
        glBindTexture(GL_TEXTURE_2D, 0);

        glGenFramebuffers(1, &target.scene);
        glBindFramebuffer(GL_FRAMEBUFFER, target.scene);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.scene_color, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, target.scene_depth, 0);
        const bool scene_complete = target.scene && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glGenFramebuffers(1, &target.volume);
        glBindFramebuffer(GL_FRAMEBUFFER, target.volume);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.scatter, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, target.ray_distance, 0);
        constexpr unsigned attachments[]{ GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        glDrawBuffers(2, attachments);
        const bool volume_complete = target.volume && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!scene_complete || !volume_complete)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            ReleaseFogTargets();
            target.width = area.width;
            target.height = area.height;
            LOG(Error, "Cannot allocate volumetric fog buffers at {}x{}.", area.width, area.height);
            return false;
        }
    }
    if (!target.scene) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, target.scene);
    return true;
}

void Renderer::RenderFog(const RenderFrame& frame, const RenderViewport& area, const glm::mat4& spot_view_projection,
    const std::optional<SpotLight>& spot_light)
{
    const auto& target = fog_targets_;
    const auto inverse_vp = glm::inverse(frame.view_projection);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindFramebuffer(GL_FRAMEBUFFER, target.volume);
    glViewport(0, 0, (target.width + 1) / 2, (target.height + 1) / 2);
    BindTexture(7, target.scene_depth);
    glUseProgram(fog_program_);
    BindWorldCurve(fog_uniforms_.world_curve, frame.world_curve);
    glUniformMatrix4fv(fog_uniforms_.inverse_vp, 1, GL_FALSE, &inverse_vp[0][0]);
    glUniform1f(fog_uniforms_.density, frame.fog.density);
    glUniform1f(fog_uniforms_.time, frame.fog.time);
    glUniform3fv(fog_uniforms_.color, 1, &frame.horizon_color[0]);
    glUniform3fv(fog_uniforms_.sun_direction, 1, &frame.direction_to_light[0]);
    glUniformMatrix4fv(fog_uniforms_.sun_view_projection, 1, GL_FALSE, &frame.light_view_projection[0][0]);
    glUniform1i(fog_uniforms_.sun_shadows, frame.shadows_enabled);
    if (const auto& spot = spot_light)
    {
        glUniform3fv(fog_uniforms_.spot_position, 1, &spot->position[0]);
        glUniform3fv(fog_uniforms_.spot_direction, 1, &spot->direction[0]);
        glUniform3fv(fog_uniforms_.spot_radiance, 1, &spot->radiance[0]);
        glUniform2f(fog_uniforms_.spot_cone, spot->outer_cosine, spot->inner_cosine);
        glUniformMatrix4fv(fog_uniforms_.spot_view_projection, 1, GL_FALSE, &spot_view_projection[0][0]);
    }
    glUniform1f(fog_uniforms_.spot_range, spot_light ? spot_light->range : 0.0f);
    glBindVertexArray(fog_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(area.x, area.y, area.width, area.height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    BindTexture(8, target.scene_color);
    BindTexture(9, target.scatter);
    BindTexture(10, target.ray_distance);
    glUseProgram(fog_composite_program_);
    glUniformMatrix4fv(fog_composite_inverse_vp_, 1, GL_FALSE, &inverse_vp[0][0]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    for (const unsigned unit : { 7u, 8u, 9u, 10u })
        BindTexture(unit, 0);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::ReleaseFogTargets()
{
    auto& target = fog_targets_;
    const unsigned framebuffers[]{ target.scene, target.volume };
    const unsigned textures[]{ target.scene_color, target.scene_depth, target.scatter, target.ray_distance };
    glDeleteFramebuffers(2, framebuffers);
    glDeleteTextures(4, textures);
    target = {};
}

void Renderer::ReleaseFogRendering()
{
    ReleaseFogTargets();
    glDeleteVertexArrays(1, &fog_vao_);
    if (fog_program_) glDeleteProgram(fog_program_);
    if (fog_composite_program_) glDeleteProgram(fog_composite_program_);
    fog_vao_ = fog_program_ = fog_composite_program_ = 0;
}
