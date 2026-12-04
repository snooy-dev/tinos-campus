#pragma once

struct LibrarySeat
{
    glm::vec3 approach;
    glm::vec3 position;
    float yaw;
};

inline constexpr std::array kLibrarySeats{
    LibrarySeat{ { -2.92f, 0, -.42f }, { -3.94f, .55f, -.42f }, std::numbers::pi_v<float> / 2 },
    LibrarySeat{ { -1.43f, 0, 1.05f }, { -1.43f, .39f, .42f }, std::numbers::pi_v<float> },
    LibrarySeat{ { .45f, 0, 1.05f }, { .45f, .39f, .42f }, std::numbers::pi_v<float> },
};

inline const LibrarySeat* FindLibrarySeat(glm::vec3 position)
{
    const LibrarySeat* nearest = nullptr;
    float best = .70f;
    for (const auto& seat : kLibrarySeats)
    {
        const auto distance = glm::distance(position, seat.approach);
        if (distance < best)
        {
            best = distance;
            nearest = &seat;
        }
    }
    return nearest;
}
