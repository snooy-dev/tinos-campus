export module ImageResource;

import std;
export import MeshResource;

export namespace ImageLoading
{
[[nodiscard]] std::expected<MeshTexture, const char*> Read(const std::filesystem::path& path);
}
