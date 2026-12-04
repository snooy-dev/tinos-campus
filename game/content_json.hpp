#pragma once

#include "framework/level_json.hpp"
#include <filesystem>
#include <fstream>

namespace content_json
{
template<class T>
std::expected<std::optional<T>, std::string> ReadOptional(const std::filesystem::path& root, const char* filename)
{
    const auto file = root / filename;
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error == std::errc::no_such_file_or_directory)
        return std::nullopt;
    if (error || size > 64 * 1024)
        return std::unexpected(std::string("Cannot read ") + filename + '.');

    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!std::ifstream(file, std::ios::binary).read(bytes.data(), static_cast<std::streamsize>(size)))
        return std::unexpected(std::string("Cannot read ") + filename + '.');

    auto result = level_json::Read<T>(bytes);
    if (!result)
        return std::unexpected(std::string(filename) + ": " + result.error().message);
    return std::move(*result);
}
}
