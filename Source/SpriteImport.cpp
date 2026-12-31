#include "SpriteImport.h"
#include <map>
#include <mutex>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincodec.h>
 #include <wrl/client.h>
#endif

namespace {
bool readBytes(const juce::File& file, juce::MemoryBlock& bytes) {
    if (!dance::isSpriteFile(file) || !file.existsAsFile() || file.getSize() > 64 * 1024 * 1024) return false;
    return file.loadFileAsData(bytes) && bytes.getSize() > 0 && bytes.getSize() <= 64 * 1024 * 1024;
}
juce::Image decodeSprite(const juce::File& file, const juce::MemoryBlock& bytes) {
    if (auto image = juce::ImageFileFormat::loadFrom(bytes.getData(), bytes.getSize()); image.isValid()) return image;
   #if JUCE_WINDOWS
    // JUCE supplies PNG/JPEG/GIF decoding. Windows Imaging Component supplies BMP.
    if (!file.hasFileExtension("bmp")) return {};
    struct ComScope {
        HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~ComScope() { if (SUCCEEDED(result)) CoUninitialize(); }
    } com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return {};
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateStream(&stream))
        || FAILED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(bytes.getData())), static_cast<DWORD>(bytes.getSize())))
        || FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame))) return {};
    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || width < 8 || height < 1
        || width > 32768 || height > 32768 || static_cast<uint64_t>(width) * height > 32 * 1024 * 1024) return {};
    if (FAILED(factory->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                         nullptr, 0, WICBitmapPaletteTypeCustom))) return {};
    juce::Image image(juce::Image::ARGB, static_cast<int>(width), static_cast<int>(height), false, juce::SoftwareImageType());
    juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
    if (FAILED(converter->CopyPixels(nullptr, static_cast<UINT>(pixels.lineStride),
                                     static_cast<UINT>(pixels.lineStride * height), pixels.data))) return {};
    return image;
   #else
    return {};
   #endif
}
}

juce::Image dance::readSpriteImage(const juce::File& file) {
    juce::MemoryBlock bytes;
    return readBytes(file, bytes) ? decodeSprite(file, bytes) : juce::Image{};
}

std::shared_ptr<const dance::SpriteAsset> dance::loadSharedSprite(const juce::File& file) {
    juce::MemoryBlock bytes;
    if (!readBytes(file, bytes)) return {};
    // Content fingerprint also catches same-size edits with unchanged timestamps.
    uint64_t fingerprint = 14695981039346656037ull;
    const auto* data = static_cast<const unsigned char*>(bytes.getData());
    for (size_t i = 0; i < bytes.getSize(); ++i) fingerprint = (fingerprint ^ data[i]) * 1099511628211ull;
    struct Entry {
        size_t size = 0;
        uint64_t fingerprint = 0;
        std::weak_ptr<const SpriteAsset> asset;
    };
    static std::mutex mutex;
    static std::map<juce::String, Entry> cache;
    auto key = file.getFullPathName();
   #if JUCE_WINDOWS
    key = key.toLowerCase();
   #endif
    const std::lock_guard<std::mutex> guard(mutex);
    for (auto it = cache.begin(); it != cache.end();)
        if (it->second.asset.expired()) it = cache.erase(it); else ++it;
    if (const auto found = cache.find(key); found != cache.end())
        if (found->second.size == bytes.getSize() && found->second.fingerprint == fingerprint)
            if (auto asset = found->second.asset.lock()) return asset;
    auto image = decodeSprite(file, bytes);
    if (!image.isValid() || static_cast<int64_t>(image.getWidth()) * image.getHeight() > 32 * 1024 * 1024) return {};
    auto asset = std::make_shared<const SpriteAsset>(SpriteAsset{image});
    cache[key] = {bytes.getSize(), fingerprint, asset};
    return asset;
}
