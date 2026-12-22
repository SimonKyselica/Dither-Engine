#include <doctest/doctest.h>

#include <cstring>
#include <set>
#include <tuple>

#include "engine/image.h"

using namespace engine;

namespace {

using Pixel = std::tuple<int, int, int, int>;

Pixel PixelAt(const ImageData& image, int x, int y) {
    const std::uint8_t* p = image.At(x, y);
    return {p[0], p[1], p[2], p[3]};
}

void SetPixel(ImageData& image, int x, int y, int r, int g, int b, int a = 255) {
    const std::uint8_t color[4] = {
        static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b),
        static_cast<std::uint8_t>(a)};
    std::memcpy(image.At(x, y), color, 4);
}

std::set<Pixel> ColorsIn(const ImageData& image) {
    std::set<Pixel> colors;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            colors.insert(PixelAt(image, x, y));
        }
    }
    return colors;
}

ImageData ColorfulImage() {
    ImageData image(64, 64);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            SetPixel(image, x, y, x * 4, y * 4, (x + y) * 2);
        }
    }
    return image;
}

} // namespace

TEST_CASE("reducing colours never goes over the limit") {
    const ImageData image = ColorfulImage();
    for (const int limit : {1, 2, 4, 16, 256}) {
        CAPTURE(limit);
        const auto count = ColorsIn(ReduceColors(image, limit)).size();
        CHECK(count <= static_cast<std::size_t>(limit));
        CHECK(count > static_cast<std::size_t>(limit) / 2); // It should use what it may use.
    }
}

TEST_CASE("reduced colours are 15-bit colours") {
    for (const auto& [r, g, b, a] : ColorsIn(ReduceColors(ColorfulImage(), 256))) {
        for (const int value : {r, g, b}) {
            CHECK(((value >> 3) << 3 | (value >> 5)) == value);
        }
        CHECK(a == 255);
    }
}

TEST_CASE("an image with few colours keeps them apart") {
    ImageData image(3, 1);
    SetPixel(image, 0, 0, 255, 0, 0);
    SetPixel(image, 1, 0, 0, 255, 0);
    SetPixel(image, 2, 0, 0, 0, 255);
    const ImageData result = ReduceColors(image, 16);

    CHECK(PixelAt(result, 0, 0) == Pixel{255, 0, 0, 255});
    CHECK(PixelAt(result, 1, 0) == Pixel{0, 255, 0, 255});
    CHECK(PixelAt(result, 2, 0) == Pixel{0, 0, 255, 255});
}

TEST_CASE("see-through pixels stay see-through and use one palette entry") {
    ImageData image = ColorfulImage();
    SetPixel(image, 5, 5, 200, 10, 10, 0);
    const ImageData result = ReduceColors(image, 4);

    CHECK(PixelAt(result, 5, 5) == Pixel{0, 0, 0, 0});
    CHECK(ColorsIn(result).size() <= 4);
}

TEST_CASE("shrinking keeps the shape and averages the pixels") {
    ImageData image(4, 2);
    for (int y = 0; y < 2; ++y) {
        SetPixel(image, 0, y, 0, 0, 0);
        SetPixel(image, 1, y, 200, 100, 50);
        SetPixel(image, 2, y, 90, 90, 90);
        SetPixel(image, 3, y, 255, 0, 0, 0); // hidden red must not leak out
    }
    const ImageData result = ShrinkImage(image, 2);

    CHECK(result.width == 2);
    CHECK(result.height == 1);
    CHECK(PixelAt(result, 0, 0) == Pixel{100, 50, 25, 255});
    CHECK(PixelAt(result, 1, 0) == Pixel{90, 90, 90, 127});
}

TEST_CASE("small images are not changed by shrinking") {
    const ImageData image = ColorfulImage();
    CHECK(ShrinkImage(image, 64).pixels == image.pixels);
}
