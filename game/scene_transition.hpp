#pragma once

class SceneTransition
{
public:
    [[nodiscard]] bool Active() const { return phase_ != Phase::Idle; }

    void Begin()
    {
        phase_ = Phase::Darkening;
        elapsed_ = 0;
    }

    // Return true once, after an opaque frame has been submitted.
    [[nodiscard]] bool Update(double seconds)
    {
        if (phase_ == Phase::Black)
        {
            phase_ = Phase::Brightening;
            elapsed_ = 0;
            return true;
        }
        if (Active())
        {
            elapsed_ = std::clamp(elapsed_ + seconds, 0.0, kDuration);
            if (elapsed_ >= kDuration)
                phase_ = phase_ == Phase::Darkening ? Phase::Black : Phase::Idle;
        }
        return false;
    }

    [[nodiscard]] float Openness() const
    {
        if (phase_ == Phase::Idle) return 1;
        if (phase_ == Phase::Black) return 0;
        const float t = static_cast<float>(elapsed_ / kDuration);
        const float eased = t * t * (3 - 2 * t);
        return phase_ == Phase::Darkening ? 1 - eased : eased;
    }

private:
    enum class Phase { Idle, Darkening, Black, Brightening };
    static constexpr double kDuration = 0.3;
    Phase phase_ = Phase::Idle;
    double elapsed_ = 0;
};
