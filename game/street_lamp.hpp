#pragma once

namespace street_lamp
{
inline constexpr float Brightness(double hour)
{
    const auto fade = [](double value) {
        const auto t = std::clamp(value, 0.0, 1.0);
        return static_cast<float>(t * t * (3.0 - 2.0 * t));
    };
    return hour >= 18.0 ? fade((hour - 18.0) / 2.0) : fade((7.0 - hour) / 2.0);
}

static_assert(Brightness(12) == 0 && Brightness(18) == 0 && Brightness(19) == .5f &&
    Brightness(22) == 1 && Brightness(0) == 1 && Brightness(5) == 1 &&
    Brightness(6) == .5f && Brightness(8) == 0);

inline void AddToFrame(GameFrame& frame, const MeshHandle& mesh, double hour)
{
    const auto data = mesh.Data();
    if (!data) return;

    const glm::vec3 position{ 3.13f, 0, .82f };
    const auto brightness = Brightness(hour);
    const glm::vec3 warm{ 1.0f, .66f, .31f };
    const auto fixture_draw = frame.meshes.size();
    frame.meshes.push_back({ data, glm::translate(glm::mat4(1.0f), position), glm::vec3(1.0f), {},
        1.4f * brightness });
    if (brightness > 0.0f)
    {
        const auto direction = glm::normalize(glm::vec3{ -.18f, -1.0f, -.08f });
        // The opaque glass is drawn normally but excluded from the light it encloses.
        frame.spot_light = SpotLight{ position + glm::vec3{ 0, 2.46f, 0 }, direction, warm * (23.0f * brightness),
            5.2f, std::cos(glm::radians(54.0f)), std::cos(glm::radians(29.0f)), fixture_draw };
    }
}
}
