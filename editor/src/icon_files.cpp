#include "icon_files.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "raylib.h"

using engine::ImageData;

namespace {

// Puts the picture in the middle of a see-through square.
ImageData Square(const ImageData& picture) {
    const int size = std::max(picture.width, picture.height);
    ImageData square(size, size);
    const int left = (size - picture.width) / 2;
    const int top = (size - picture.height) / 2;
    for (int y = 0; y < picture.height; ++y) {
        std::copy_n(picture.At(0, y), static_cast<std::size_t>(picture.width) * 4,
                    square.At(left, top + y));
    }
    return square;
}

// Small pictures keep their sharp pixels when they grow, as in the games.
ImageData Resize(const ImageData& square, int size) {
    ImageData result(size, size);
    const ImageData smaller =
        square.width > size ? engine::ShrinkImage(square, size) : ImageData();
    const ImageData& from = square.width > size ? smaller : square;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            std::copy_n(from.At(x * from.width / size, y * from.height / size), 4,
                        result.At(x, y));
        }
    }
    return result;
}

std::string Png(ImageData picture) {
    const Image image = {
        .data = picture.pixels.data(),
        .width = picture.width,
        .height = picture.height,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    int size = 0;
    unsigned char* bytes = ExportImageToMemory(image, ".png", &size);
    std::string png(reinterpret_cast<const char*>(bytes), static_cast<std::size_t>(size));
    MemFree(bytes);
    return png;
}

// Mac files begin with the highest byte of a number, and Windows ones with the lowest.
void AddBig(std::string& text, std::size_t number) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        text += static_cast<char>((number >> shift) & 0xff);
    }
}
void AddSmall(std::string& text, std::size_t number, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        text += static_cast<char>((number >> (i * 8)) & 0xff);
    }
}

} // namespace

std::string MacIcon(const ImageData& picture) {
    struct Kind {
        const char* name;
        int size;
    };
    // "@2x" ones are for high-resolution screens.
    constexpr Kind kKinds[] = {{"icp4", 16},  {"icp5", 32},  {"ic11", 32}, // 16@2x
                               {"ic12", 64},                              // 32@2x
                               {"ic07", 128}, {"ic13", 256},              // 128@2x
                               {"ic08", 256}, {"ic14", 512},              // 256@2x
                               {"ic09", 512}, {"ic10", 1024}};            // 512@2x
    const ImageData square = Square(picture);
    std::string parts;
    for (const Kind& kind : kKinds) {
        const std::string png = Png(Resize(square, kind.size));
        parts += kind.name;
        AddBig(parts, png.size() + 8);
        parts += png;
    }
    std::string file = "icns";
    AddBig(file, parts.size() + 8);
    return file + parts;
}

std::string WindowsIcon(const ImageData& picture) {
    constexpr int kSizes[] = {16, 24, 32, 48, 64, 256};
    const ImageData square = Square(picture);
    std::string list;
    std::string pictures;
    AddSmall(list, 0, 2);
    AddSmall(list, 1, 2); // an icon and not a mouse pointer
    AddSmall(list, std::size(kSizes), 2);
    std::size_t start = 6 + 16 * std::size(kSizes);
    for (const int size : kSizes) {
        const std::string png = Png(Resize(square, size));
        AddSmall(list, static_cast<std::size_t>(size % 256), 1); // 0 means 256
        AddSmall(list, static_cast<std::size_t>(size % 256), 1);
        AddSmall(list, 0, 2);
        AddSmall(list, 1, 2);
        AddSmall(list, 32, 2); // bits per pixel
        AddSmall(list, png.size(), 4);
        AddSmall(list, start, 4);
        start += png.size();
        pictures += png;
    }
    return list + pictures;
}
