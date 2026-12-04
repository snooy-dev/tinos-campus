#pragma once

class RoomCamera
{
public:
    RoomCamera(glm::vec3 center, glm::vec3 eye, glm::vec3 backward)
        : distance_(std::max(glm::dot(eye - center, backward), 0.1f)),
          pivot_(eye - backward * distance_),
          entry_angles_(std::atan2(backward.x, backward.z),
              std::asin(std::clamp(backward.y, -1.0f, 1.0f))),
          angles_(entry_angles_)
    {
    }

    void Orbit(double dx, double dy)
    {
        constexpr float sensitivity = glm::radians(0.2f);
        angles_.x = std::remainder(angles_.x - static_cast<float>(dx) * sensitivity,
            2.0f * std::numbers::pi_v<float>);
        angles_.y = std::clamp(angles_.y + static_cast<float>(dy) * sensitivity,
            glm::radians(18.0f), glm::radians(58.0f));
    }

    void Zoom(double scroll_y)
    {
        if (!std::isfinite(scroll_y)) return;
        const float delta = static_cast<float>(std::clamp(scroll_y, -20.0, 20.0));
        distance_scale_ = std::clamp(distance_scale_ * std::exp(-.12f * delta), .50f, 1.70f);
    }

    void Reset()
    {
        angles_ = entry_angles_;
        distance_scale_ = 1.0f;
    }

    [[nodiscard]] float Heading() const { return angles_.x; }
    [[nodiscard]] float DistanceScale() const { return distance_scale_; }

    [[nodiscard]] glm::mat4 View() const
    {
        const glm::vec3 backward{
            std::sin(angles_.x) * std::cos(angles_.y),
            std::sin(angles_.y),
            std::cos(angles_.x) * std::cos(angles_.y)
        };
        return glm::lookAt(pivot_ + distance_ * distance_scale_ * backward, pivot_, glm::vec3{ 0, 1, 0 });
    }

private:
    float distance_;
    glm::vec3 pivot_;
    glm::vec2 entry_angles_;
    glm::vec2 angles_;
    float distance_scale_ = 1.0f;
};
