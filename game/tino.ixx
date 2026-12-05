// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.
export module TinoCharacter;

import std;
import GameFramework;
import Input;

export class Tino final : public Character
{
public:
    Tino(Scene& scene, MeshHandle mesh) : Character(scene), walk_mesh_(std::move(mesh))
    {
        body_ = AddComponent<MeshComponent>();
        body_->SetMesh(walk_mesh_, "tino.glb");

        arm_ = AddComponent<CameraArmComponent>();
        Transform pivot;
        pivot.position.y = 1.0f;
        arm_->SetLocalTransform(pivot);
        arm_->SetOrbit(camera_yaw_, pitch_);
        camera_ = arm_->AttachCamera(3.0f);
    }

    [[nodiscard]] CameraComponent* GetCamera() const { return camera_; }
    void SetRoomCameraHeading(float yaw) { room_heading_ = yaw; }
    void SetInput(const Input& input) { input_ = input; }
    [[nodiscard]] bool UsingSeat() const { return seat_.has_value(); }

    void Sit(MeshHandle mesh, glm::vec3 position, float yaw)
    {
        constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
        seat_ = SeatMotion{ GetLocalTransform().position, position, body_yaw_,
            body_yaw_ + std::remainder(yaw - body_yaw_, full_turn) };
        body_->SetMesh(std::move(mesh), "library/tino_sit.glb");
        body_->SetAnimationTime(0.0);
        walk_time_ = 0.0;
    }

    void Stand()
    {
        if (seat_) seat_->standing_up = true;
    }

    void Update(double delta_seconds) override
    {
        if (!room_heading_ && input_.scroll_y != 0.0 && std::isfinite(input_.scroll_y))
        {
            const float scroll = static_cast<float>(std::clamp(input_.scroll_y, -20.0, 20.0));
            auto transform = camera_->GetLocalTransform();
            transform.position.z = std::clamp(transform.position.z * std::exp(-.12f * scroll),
                kMinCameraDistance, kMaxCameraDistance);
            camera_->SetLocalTransform(transform);
        }

        if (seat_)
        {
            UpdateSeat(delta_seconds);
            input_ = {};
            return;
        }
        if (!room_heading_ && (input_.orbit_x != 0.0 || input_.orbit_y != 0.0))
        {
            constexpr float sensitivity = glm::radians(0.2f);
            constexpr float overhead_pitch = glm::radians(-90.0f);
            camera_yaw_ = std::remainder(camera_yaw_ - static_cast<float>(input_.orbit_x) * sensitivity,
                2.0f * std::numbers::pi_v<float>);
            pitch_ = std::clamp(pitch_ - static_cast<float>(input_.orbit_y) * sensitivity,
                overhead_pitch, 0.0f);
            arm_->SetOrbit(camera_yaw_, pitch_);
        }

        const glm::vec3 direction{ static_cast<float>(input_.move_right), 0.0f,
            -static_cast<float>(input_.move_forward) };
        if (direction != glm::vec3{ 0.0f })
        {
            const glm::vec3 up{ 0.0f, 1.0f, 0.0f };
            const auto camera_heading = glm::angleAxis(room_heading_.value_or(camera_yaw_), up);
            const auto movement = camera_heading * glm::normalize(direction);
            Move(movement * 3.0f, delta_seconds);
            walk_time_ += delta_seconds;
            body_->SetAnimationTime(walk_time_);

            // The Tino mesh faces local +Z.
            const float target_yaw = std::atan2(movement.x, movement.z);
            constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
            const float remaining = std::remainder(target_yaw - body_yaw_, full_turn);
            constexpr float turn_speed = glm::radians(540.0f);
            const float max_turn = turn_speed * static_cast<float>(delta_seconds);
            body_yaw_ = std::remainder(body_yaw_ + std::clamp(remaining, -max_turn, max_turn),
                full_turn);

            SetBodyYaw(body_yaw_);
        }
        else
        {
            walk_time_ = 0.0;
            body_->SetAnimationTime(std::nullopt);
        }

        input_ = {};
    }

private:
    static constexpr float kMinCameraDistance = 2.0f;
    static constexpr float kMaxCameraDistance = 6.0f;

    struct SeatMotion
    {
        glm::vec3 standing, seated;
        float standing_yaw, seated_yaw;
        double seconds = 0.0;
        bool standing_up = false;
    };

    void SetBodyYaw(float yaw)
    {
        body_yaw_ = yaw;
        auto pose = body_->GetLocalTransform();
        pose.rotation = glm::angleAxis(yaw, glm::vec3{ 0, 1, 0 });
        body_->SetLocalTransform(pose);
    }

    void UpdateSeat(double seconds)
    {
        constexpr double pose_time = .32;
        auto& motion = *seat_;
        motion.seconds = std::clamp(motion.seconds + (motion.standing_up ? -seconds : seconds), 0.0, pose_time);
        const float progress = static_cast<float>(motion.seconds / pose_time);
        const float blend = glm::smoothstep(0.0f, 1.0f, progress);
        auto pose = GetLocalTransform();
        pose.position = glm::mix(motion.standing, motion.seated, blend);
        pose.position.y += .12f * std::sin(std::numbers::pi_v<float> * progress);
        SetLocalTransform(pose);
        SetBodyYaw(std::lerp(motion.standing_yaw, motion.seated_yaw, blend));
        body_->SetAnimationTime(pose_time * blend);
        if (motion.standing_up && motion.seconds == 0.0)
        {
            body_->SetMesh(walk_mesh_, "tino.glb");
            body_->SetAnimationTime(std::nullopt);
            seat_.reset();
        }
    }

    MeshHandle walk_mesh_;
    std::optional<SeatMotion> seat_;
    Input input_;
    double walk_time_ = 0.0;
    float camera_yaw_ = 0.0f;
    float pitch_ = glm::radians(-28.0f);
    float body_yaw_ = 0.0f;
    std::optional<float> room_heading_;
    MeshComponent* body_ = nullptr;
    CameraArmComponent* arm_ = nullptr;
    CameraComponent* camera_ = nullptr;
};
