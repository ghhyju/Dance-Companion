#pragma once
#include <juce_graphics/juce_graphics.h>
#include "DanceCore.h"

namespace dance {
// Union of visible pixels across each row's eight frames, in cell coordinates.
// Computing on import keeps the BPM anchor stable as the animation advances.
inline juce::Array<juce::Rectangle<int>> spriteRowInkBounds(const juce::Image& image, int rows) {
    juce::Array<juce::Rectangle<int>> result;
    if (!image.isValid() || rows <= 0 || image.getWidth() < 8 || image.getHeight() < rows) return result;
    const int width = image.getWidth() / 8, height = image.getHeight() / rows;
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    for (int row = 0; row < rows; ++row) {
        int left = width, top = height, right = 0, bottom = 0;
        if (image.hasAlphaChannel()) {
            for (int y = 0; y < height; ++y) for (int x = 0; x < width * 8; ++x)
                if (pixels.getPixelColour(x, row * height + y).getAlpha() > 8) {
                    const int localX = x % width;
                    left = std::min(left, localX); right = std::max(right, localX + 1);
                    top = std::min(top, y); bottom = std::max(bottom, y + 1);
                }
        } else { left = top = 0; right = width; bottom = height; }
        result.add(right > left && bottom > top ? juce::Rectangle<int>(left, top, right - left, bottom - top)
                                               : juce::Rectangle<int>(0, 0, width, height));
    }
    return result;
}
class SpriteFrameCache {
public:
    juce::Image render(const juce::Image& sheet, int rows, int row, int nextRow, double phase, float blend) {
        if (!sheet.isValid() || rows <= 0) return {};
        row = std::clamp(row, 0, rows - 1);
        nextRow = std::clamp(nextRow, 0, rows - 1);
        const auto f = frame(phase, blend);
        const int secondRow = f.second == 0 ? nextRow : row;
        const int amount = juce::roundToInt(f.mix * 256);
        if (source == sheet && cachedRows == rows && firstRow == row && lastRow == secondRow
            && first == f.first && second == f.second && mix == amount) return output;
        source = sheet; cachedRows = rows; firstRow = row; lastRow = secondRow;
        first = f.first; second = f.second; mix = amount;
        const int w = sheet.getWidth() / 8, h = sheet.getHeight() / rows;
        auto extract = [&](int r, int column) {
            // Own software pixels, not a native subsection view shared across editor/layered peers.
            const auto clipped = sheet.getClippedImage({column * w, r * h, w, h});
            juce::Image image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
            {
                juce::Image::BitmapData dest(image, juce::Image::BitmapData::writeOnly);
                const juce::Image::BitmapData src(clipped, juce::Image::BitmapData::readOnly);
                dest.convertFrom(src);
            }
            // Bound per-paint CPU work for unusually large imported sheets.
            const double scale = std::min(1.0, 1024.0 / std::max(w, h));
            if (scale < 1) image = image.rescaled(std::max(1, juce::roundToInt(w * scale)),
                                                std::max(1, juce::roundToInt(h * scale)), juce::Graphics::highResamplingQuality);
            return image;
        };
        auto a = extract(row, f.first);
        if (amount == 0 || (row == secondRow && f.first == f.second)) { output = a; return output; }
        auto b = extract(secondRow, f.second);
        output = juce::Image(juce::Image::ARGB, a.getWidth(), a.getHeight(), false, juce::SoftwareImageType());
        const juce::Image::BitmapData ad(a, juce::Image::BitmapData::readOnly), bd(b, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData result(output, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < result.height; ++y) for (int x = 0; x < result.width; ++x) {
            auto pixel = *reinterpret_cast<const juce::PixelARGB*>(ad.getPixelPointer(x, y));
            pixel.tween(*reinterpret_cast<const juce::PixelARGB*>(bd.getPixelPointer(x, y)), static_cast<juce::uint32>(amount));
            *reinterpret_cast<juce::PixelARGB*>(result.getPixelPointer(x, y)) = pixel;
        }
        return output;
    }
private:
    juce::Image source, output;
    int cachedRows = -1, firstRow = -1, lastRow = -1, first = -1, second = -1, mix = -1;
};

inline void fadeReflection(juce::Image& image, float opacity) {
    juce::Image::BitmapData data(image, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < data.height; ++y) {
        const float alpha = std::clamp(opacity, 0.0f, 1.0f) * (1 - y / static_cast<float>(std::max(1, data.height - 1)));
        for (int x = 0; x < data.width; ++x)
            reinterpret_cast<juce::PixelARGB*>(data.getPixelPointer(x, y))->multiplyAlpha(alpha);
    }
}
}
