#pragma once

namespace sun_cycle
{
inline constexpr double kTimeStageSeconds = 60.0;
// After midnight, continue counting hours to keep the interpolation monotonic.
inline constexpr std::array kTimeStageHours{ 8.0, 12.0, 18.0, 22.0, 29.0, 32.0 };
inline constexpr double kDaySeconds = kTimeStageSeconds * (kTimeStageHours.size() - 1);

inline constexpr double GameHour(double elapsed_in_day)
{
    const auto stage = static_cast<std::size_t>(elapsed_in_day / kTimeStageSeconds);
    const double progress = (elapsed_in_day - stage * kTimeStageSeconds) / kTimeStageSeconds;
    const double hour = std::lerp(kTimeStageHours[stage], kTimeStageHours[stage + 1], progress);
    return hour < 24.0 ? hour : hour - 24.0;
}

static_assert(kDaySeconds == 300.0 && GameHour(0.0) == 8.0 && GameHour(60.0) == 12.0 &&
    GameHour(120.0) == 18.0 && GameHour(180.0) == 22.0 && GameHour(240.0) == 5.0 &&
    GameHour(90.0) == 15.0 && GameHour(270.0) == 6.5);

inline void ApplySunCycle(RenderData& frame, double hour, glm::vec3 shadow_center)
{
    struct Palette
    {
        double hour;
        glm::vec3 horizon, middle, upper, cloud_shade, cloud_light, sky_ambient, ground_ambient;
        float fog_density;
    };
    // Linear RGB.
    const std::array<Palette, 6> palettes{{
        { 5, {.38f,.19f,.25f}, {.17f,.11f,.24f}, {.055f,.049f,.15f}, {.22f,.14f,.26f}, {.58f,.35f,.43f}, {.11f,.085f,.15f}, {.070f,.053f,.082f}, .145f },
        { 8, {.71f,.83f,.77f}, {.29f,.58f,.76f}, {.12f,.33f,.57f}, {.39f,.47f,.58f}, {.87f,.79f,.68f}, {.23f,.28f,.31f}, {.17f,.20f,.12f}, .027f },
        {12, {.60f,.81f,.83f}, {.22f,.52f,.79f}, {.08f,.26f,.54f}, {.49f,.55f,.65f}, {.78f,.81f,.83f}, {.16f,.23f,.32f}, {.12f,.17f,.085f}, .012f },
        {18, {.67f,.37f,.24f}, {.34f,.19f,.29f}, {.11f,.10f,.24f}, {.784f,.434f,.323f}, {.896f,.687f,.479f}, {.22f,.12f,.11f}, {.13f,.075f,.06f}, .037f },
        {22, {.023f,.039f,.083f}, {.012f,.021f,.062f}, {.004f,.009f,.035f}, {.019f,.028f,.059f}, {.045f,.059f,.106f}, {.028f,.043f,.087f}, {.015f,.023f,.039f}, .090f },
        {29, {.38f,.19f,.25f}, {.17f,.11f,.24f}, {.055f,.049f,.15f}, {.22f,.14f,.26f}, {.58f,.35f,.43f}, {.11f,.085f,.15f}, {.070f,.053f,.082f}, .145f },
    }};
    const double palette_hour = hour < palettes.front().hour ? hour + 24.0 : hour;
    auto next = std::ranges::upper_bound(palettes, palette_hour, {}, &Palette::hour);
    const auto& before = *(next - 1);
    const auto& after = *next;
    const float weight = glm::smoothstep(0.0f, 1.0f,
        static_cast<float>((palette_hour - before.hour) / (after.hour - before.hour)));
    frame.horizon_color = glm::mix(before.horizon, after.horizon, weight);
    frame.fog.density = std::lerp(before.fog_density, after.fog_density, weight);
    frame.zenith_color = glm::mix(before.upper, after.upper, weight);
    frame.sky_atmosphere.middle_color = glm::mix(before.middle, after.middle, weight);
    frame.sky_atmosphere.cloud_shade = glm::mix(before.cloud_shade, after.cloud_shade, weight);
    frame.sky_atmosphere.cloud_light = glm::mix(before.cloud_light, after.cloud_light, weight);
    frame.sky_ambient = glm::mix(before.sky_ambient, after.sky_ambient, weight);
    frame.ground_ambient = glm::mix(before.ground_ambient, after.ground_ambient, weight);

    const float phase = static_cast<float>((hour - 18.0) * std::numbers::pi / 12.0);
    const auto west = glm::normalize(glm::vec3(-0.92f, 0.0f, -0.78f));
    const glm::vec3 north(-west.z, 0.0f, west.x);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const auto sun = glm::normalize(west * std::cos(phase) - up * std::sin(phase) + north * 0.22f);
    frame.direction_to_light = sun;
    frame.shadows_enabled = sun.y > 0.0f;
    if (frame.shadows_enabled)
    {
        const auto light_view = glm::lookAt(shadow_center + sun * 40.0f, shadow_center, up);
        frame.light_view_projection = glm::ortho(-20.0f, 20.0f, -20.0f, 20.0f, 1.0f, 80.0f) * light_view;
    }
}
}
