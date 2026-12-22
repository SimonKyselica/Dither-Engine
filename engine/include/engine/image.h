#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"

namespace engine {

// A picture in normal memory: four bytes per pixel (red, green, blue, alpha),
// starting at the top left.
struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    ImageData() = default;
    ImageData(int w, int h)
        : width(w), height(h), pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4) {}

    std::uint8_t* At(int x, int y) { return &pixels[Offset(x, y)]; }
    const std::uint8_t* At(int x, int y) const { return &pixels[Offset(x, y)]; }

private:
    std::size_t Offset(int x, int y) const {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                static_cast<std::size_t>(x)) * 4;
    }
};

// Reads the contents of a PNG, JPEG, TGA or BMP file. Returns nothing and sets
// `error` if that is not possible.
ENGINE_API std::optional<ImageData> DecodeImage(std::string_view bytes, std::string& error);

// Shrinks the image until neither side is longer than maxSize. The shape is
// kept, and smaller images are returned unchanged.
ENGINE_API ImageData ShrinkImage(const ImageData& image, int maxSize);

// Reduces the image to a small palette of 15-bit colours, like PS1 textures,
// which usually had 16 or 256 colours. Alpha becomes fully on or fully off, and
// "fully off" uses up one palette entry.
ENGINE_API ImageData ReduceColors(const ImageData& image, int maxColors);

} // namespace engine
