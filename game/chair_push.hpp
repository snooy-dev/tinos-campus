#pragma once

#include "scene_links.hpp"
#include <algorithm>
#include <span>

namespace chair_push
{
using Point = std::array<float, 2>;
using scene_links::Footprint;

struct Body
{
    Footprint bounds;
    Footprint clearance;
    Point offset{};
};

struct Push
{
    std::optional<std::size_t> chair;
    std::size_t axis = 0;
    float direction = 0;
    float speed = 0;
};

inline Footprint Shifted(const Footprint& bounds, const Point& offset)
{
    return { bounds[0] + offset[0], bounds[1] + offset[1], bounds[2] + offset[0], bounds[3] + offset[1] };
}

inline float Overlap(const Footprint& a, const Footprint& b)
{
    return std::max(0.0f, std::min(a[2], b[2]) - std::max(a[0], b[0])) *
        std::max(0.0f, std::min(a[3], b[3]) - std::max(a[1], b[1]));
}

inline bool CanMove(const scene_links::Room& room, std::span<const Body> bodies,
    std::span<const Footprint> reserved, std::size_t index, const Point& next_offset)
{
    const auto& chair = bodies[index];
    const auto old_bounds = Shifted(chair.bounds, chair.offset);
    const auto bounds = Shifted(chair.bounds, next_offset);
    if (!scene_links::Contains(room.bounds, bounds[0], bounds[1]) ||
        !scene_links::Contains(room.bounds, bounds[2], bounds[3]))
        return false;

    const auto old_space = Shifted(chair.clearance, chair.offset);
    const auto new_space = Shifted(chair.clearance, next_offset);
    constexpr float epsilon = .00001f;
    for (std::size_t axis = 0; axis < 2; ++axis)
        if (new_space[axis] < std::min(old_space[axis], room.bounds[axis]) - epsilon ||
            new_space[axis + 2] > std::max(old_space[axis + 2], room.bounds[axis + 2]) + epsilon)
            return false;

    // Some seats already tuck under a table. A push may preserve or reduce that overlap.
    const auto clears = [&](const Footprint& obstacle) {
        return Overlap(bounds, obstacle) <= Overlap(old_bounds, obstacle) + epsilon &&
            Overlap(new_space, obstacle) <= Overlap(old_space, obstacle) + epsilon;
    };
    if (!std::ranges::all_of(room.obstacles, clears) || !std::ranges::all_of(reserved, clears))
        return false;
    for (std::size_t other = 0; other < bodies.size(); ++other)
    {
        if (other == index) continue;
        const auto other_space = Shifted(bodies[other].clearance, bodies[other].offset);
        if (!clears(Shifted(bodies[other].bounds, bodies[other].offset)) ||
            Overlap(bounds, other_space) > Overlap(old_bounds, other_space) + epsilon)
            return false;
    }
    return true;
}

inline Point Move(const scene_links::Room& room, std::span<Body> bodies,
    std::span<const Footprint> reserved, Push& push, Point player, const Point& goal, float seconds)
{
    const Push previous = std::exchange(push, {});
    constexpr float radius = .24f;
    constexpr float contact_gap = .001f;
    for (std::size_t axis = 0; axis < 2; ++axis)
    {
        auto target = player;
        target[axis] = goal[axis];
        const float movement = target[axis] - player[axis];
        if (movement == 0 || !scene_links::Walkable(room, target[0], target[1]))
            continue;

        const float direction = movement > 0 ? 1.0f : -1.0f;
        auto contact = target[axis];
        std::optional<std::size_t> hit;
        for (std::size_t i = 0; i < bodies.size(); ++i)
        {
            auto expanded = Shifted(bodies[i].bounds, bodies[i].offset);
            expanded[0] -= radius;
            expanded[1] -= radius;
            expanded[2] += radius;
            expanded[3] += radius;
            if (!scene_links::Contains(expanded, target[0], target[1]))
                continue;
            const float middle = (expanded[axis] + expanded[axis + 2]) * .5f;
            if (scene_links::Contains(expanded, player[0], player[1]) && (player[axis] - middle) * direction >= 0)
                continue;
            const float edge = expanded[axis + (direction > 0 ? 0 : 2)] - direction * contact_gap;
            if ((edge - contact) * direction <= 0)
            {
                contact = edge;
                hit = i;
            }
        }
        if (!hit)
        {
            player = target;
            continue;
        }

        contact = direction > 0 ? std::max(contact, player[axis]) : std::min(contact, player[axis]);
        player[axis] = contact;
        if (push.chair)
            continue;
        const bool continued = previous.chair == hit && previous.axis == axis && previous.direction == direction;
        const float speed = std::min(1.05f, (continued ? previous.speed : 0.0f) + 5.0f * seconds);
        push = { hit, axis, direction, speed };
        const float amount = std::min(std::abs(goal[axis] - contact), speed * seconds) * direction;
        auto next_offset = bodies[*hit].offset;
        next_offset[axis] += amount;
        if (CanMove(room, bodies, reserved, *hit, next_offset))
        {
            bodies[*hit].offset = next_offset;
            player[axis] += amount;
        }
    }
    return player;
}
}
