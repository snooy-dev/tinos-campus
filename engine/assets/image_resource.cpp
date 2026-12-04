module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "wic_image.hpp"

module ImageResource;

std::expected<MeshTexture, const char*> ImageLoading::Read(const std::filesystem::path& path)
{
    using wic_image::Error;
    auto pixels = wic_image::ReadPng<std::uint8_t>(
        path.c_str(), GUID_WICPixelFormat32bppRGBA, 8192, WICDecodeMetadataCacheOnLoad);
    if (!pixels)
    {
        switch (pixels.error())
        {
        case Error::Open: return std::unexpected("Cannot open PNG image.");
        case Error::Frame: return std::unexpected("Expected a PNG image.");
        case Error::Conversion: return std::unexpected("Cannot convert PNG pixels to RGBA.");
        case Error::Size: return std::unexpected("PNG dimensions must be within 1-8192 pixels.");
        case Error::Pixels: return std::unexpected("Cannot read PNG pixels.");
        }
        std::unreachable();
    }
    MeshTexture image;
    image.width = static_cast<int>(pixels->width);
    image.height = static_cast<int>(pixels->height);
    image.rgba = std::move(pixels->bytes);
    return image;
}
