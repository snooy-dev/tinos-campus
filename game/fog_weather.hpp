#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <random>

class FogWeather
{
public:
    explicit FogWeather(std::mt19937::result_type seed = static_cast<std::mt19937::result_type>(
        std::chrono::steady_clock::now().time_since_epoch().count())) : random_(seed) {}

    [[nodiscard]] float Update(std::uint64_t day, double seconds_in_day)
    {
        if (day_ != day)
        {
            const bool next = roll_(random_);
            previous_ = day_ ? foggy_ : next;
            foggy_ = next;
            day_ = day;
        }

        constexpr double fade_seconds = 12.0;
        const auto t = std::clamp(seconds_in_day / fade_seconds, 0.0, 1.0);
        const auto blend = static_cast<float>(t * t * (3.0 - 2.0 * t));
        return std::lerp(static_cast<float>(previous_), static_cast<float>(foggy_), blend);
    }

private:
    std::mt19937 random_;
    std::bernoulli_distribution roll_{ 0.40 };
    std::optional<std::uint64_t> day_;
    bool previous_ = false, foggy_ = false;
};
