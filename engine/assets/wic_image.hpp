// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.
#pragma once

#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstddef>
#include <expected>
#include <vector>

namespace wic_image
{
using Microsoft::WRL::ComPtr;

struct Imaging
{
    HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;

    Imaging()
    {
        if (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE)
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(factory.GetAddressOf()));
    }

    ~Imaging()
    {
        factory.Reset();
        if (SUCCEEDED(apartment)) CoUninitialize();
    }

    Imaging(const Imaging&) = delete;
    Imaging& operator=(const Imaging&) = delete;
};

enum class Error { Open, Frame, Conversion, Size, Pixels };

template<class Byte>
struct Pixels
{
    UINT width = 0, height = 0;
    std::vector<Byte> bytes;
};

template<class Byte>
std::expected<Pixels<Byte>, Error> ReadPixels(IWICBitmapSource& source, UINT limit)
{
    static_assert(sizeof(Byte) == 1);
    Pixels<Byte> pixels;
    auto& [width, height, bytes] = pixels;
    if (FAILED(source.GetSize(&width, &height)) ||
        !width || !height || width > limit || height > limit)
        return std::unexpected(Error::Size);
    bytes.resize(std::size_t(width) * height * 4);
    if (FAILED(source.CopyPixels(nullptr, width * 4, static_cast<UINT>(bytes.size()),
        reinterpret_cast<BYTE*>(bytes.data()))))
        return std::unexpected(Error::Pixels);
    return pixels;
}

template<class Byte>
std::expected<Pixels<Byte>, Error> Decode(IWICImagingFactory& factory, IWICBitmapDecoder& decoder,
    const GUID& format, UINT limit)
{
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder.GetFrame(0, frame.GetAddressOf())))
        return std::unexpected(Error::Frame);
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory.CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(frame.Get(), format, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom)))
        return std::unexpected(Error::Conversion);
    return ReadPixels<Byte>(*converter.Get(), limit);
}

template<class Byte>
std::expected<Pixels<Byte>, Error> ReadPng(const wchar_t* path, const GUID& format,
    UINT limit, WICDecodeOptions metadata)
{
    Imaging imaging;
    ComPtr<IWICBitmapDecoder> decoder;
    if (!imaging.factory ||
        FAILED(imaging.factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ,
            metadata, decoder.GetAddressOf())))
        return std::unexpected(Error::Open);
    GUID container{};
    if (FAILED(decoder->GetContainerFormat(&container)) || container != GUID_ContainerFormatPng)
        return std::unexpected(Error::Frame);
    return Decode<Byte>(*imaging.factory.Get(), *decoder.Get(), format, limit);
}

template<class Byte>
std::expected<Pixels<Byte>, Error> ReadEmbedded(BYTE* data, DWORD size, const GUID& format, UINT limit)
{
    Imaging imaging;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    if (!imaging.factory ||
        FAILED(imaging.factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(data, size)) ||
        FAILED(imaging.factory->CreateDecoderFromStream(stream.Get(), nullptr,
            WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
        return std::unexpected(Error::Open);
    return Decode<Byte>(*imaging.factory.Get(), *decoder.Get(), format, limit);
}
}
