#include "engine/image.h"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <utility>

// The code of a small library that raylib brings along. STATIC keeps it inside this
// file. raylib has a copy of its own, which cannot read .jpg and .tga, and an exported
// game contains both.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505) // functions that nobody uses
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO // we read the files ourselves
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#include "external/stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace engine {
namespace {

constexpr int kOpaqueAlpha = 128;

// One 15-bit colour (0-31 per channel) and how many pixels use it.
struct ColorCount {
    std::array<int, 3> rgb;
    int count;
};

using ColorBox = std::vector<ColorCount>;

int PackColor(int r, int g, int b) {
    return (r << 10) | (g << 5) | b;
}

// Turns 0-31 into 0-255 so that 31 becomes exactly 255.
std::uint8_t ExpandChannel(int value) {
    return static_cast<std::uint8_t>((value << 3) | (value >> 2));
}

// The channel in which the colours of this box differ most, and by how much.
std::pair<int, int> WidestChannel(const ColorBox& box) {
    std::pair<int, int> widest{0, 0};
    for (int channel = 0; channel < 3; ++channel) {
        const auto index = static_cast<std::size_t>(channel);
        const auto [low, high] =
            std::minmax_element(box.begin(), box.end(), [index](const auto& a, const auto& b) {
                return a.rgb[index] < b.rgb[index];
            });
        const int range = high->rgb[index] - low->rgb[index];
        if (range > widest.second) {
            widest = {channel, range};
        }
    }
    return widest;
}

// Splits a box in two so that both halves cover about the same number of pixels.
ColorBox SplitBox(ColorBox& box) {
    const auto channel = static_cast<std::size_t>(WidestChannel(box).first);
    std::sort(box.begin(), box.end(),
              [channel](const auto& a, const auto& b) { return a.rgb[channel] < b.rgb[channel]; });

    long long total = 0;
    for (const ColorCount& color : box) {
        total += color.count;
    }
    long long seen = 0;
    std::size_t middle = 0;
    while (middle + 1 < box.size() && seen + box[middle].count <= total / 2) {
        seen += box[middle].count;
        ++middle;
    }
    middle = std::max<std::size_t>(middle, 1);

    const auto splitPoint = box.begin() + static_cast<std::ptrdiff_t>(middle);
    ColorBox second(splitPoint, box.end());
    box.erase(splitPoint, box.end());
    return second;
}

int AverageColor(const ColorBox& box) {
    std::array<long long, 3> sum{};
    long long total = 0;
    for (const ColorCount& color : box) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            sum[channel] += static_cast<long long>(color.rgb[channel]) * color.count;
        }
        total += color.count;
    }
    const auto average = [&](std::size_t channel) {
        return static_cast<int>((sum[channel] + total / 2) / total);
    };
    return PackColor(average(0), average(1), average(2));
}

} // namespace

std::optional<ImageData> DecodeImage(std::string_view bytes, std::string& error) {
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = nullptr;
    if (bytes.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                       static_cast<int>(bytes.size()), &width, &height, &channels,
                                       4);
    }
    if (!pixels) {
        error = "it is not a readable PNG, JPEG, TGA or BMP picture.";
        return std::nullopt;
    }
    const std::unique_ptr<stbi_uc, void (*)(void*)> owner(pixels, stbi_image_free);
    ImageData image(width, height);
    std::copy_n(pixels, image.pixels.size(), image.pixels.begin());
    return image;
}

ImageData ShrinkImage(const ImageData& image, int maxSize) {
    const int longest = std::max(image.width, image.height);
    if (longest <= maxSize) {
        return image;
    }

    ImageData result(std::max(1, image.width * maxSize / longest),
                     std::max(1, image.height * maxSize / longest));
    for (int y = 0; y < result.height; ++y) {
        const int top = y * image.height / result.height;
        const int bottom = std::max(top + 1, (y + 1) * image.height / result.height);
        for (int x = 0; x < result.width; ++x) {
            const int left = x * image.width / result.width;
            const int right = std::max(left + 1, (x + 1) * image.width / result.width);

            // Average the covered pixels. Weighting by alpha stops the hidden
            // colour of transparent pixels from leaking into the edges.
            long long sum[3] = {};
            long long alpha = 0;
            for (int sourceY = top; sourceY < bottom; ++sourceY) {
                for (int sourceX = left; sourceX < right; ++sourceX) {
                    const std::uint8_t* pixel = image.At(sourceX, sourceY);
                    for (int channel = 0; channel < 3; ++channel) {
                        sum[channel] += static_cast<long long>(pixel[channel]) * pixel[3];
                    }
                    alpha += pixel[3];
                }
            }
            std::uint8_t* target = result.At(x, y);
            for (int channel = 0; channel < 3; ++channel) {
                target[channel] =
                    alpha > 0 ? static_cast<std::uint8_t>(sum[channel] / alpha) : std::uint8_t{0};
            }
            const long long area = static_cast<long long>(right - left) * (bottom - top);
            target[3] = static_cast<std::uint8_t>(alpha / area);
        }
    }
    return result;
}

// This is the "median cut" method. Put all colours in one box, then keep
// splitting the box that matters most until there is one box per palette entry.
// The average colour of each box becomes the palette.
ImageData ReduceColors(const ImageData& image, int maxColors) {
    std::vector<int> counts(32 * 32 * 32, 0);
    bool hasTransparency = false;
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        if (image.pixels[i + 3] < kOpaqueAlpha) {
            hasTransparency = true;
            continue;
        }
        ++counts[static_cast<std::size_t>(PackColor(
            image.pixels[i] >> 3, image.pixels[i + 1] >> 3, image.pixels[i + 2] >> 3))];
    }

    ColorBox everything;
    for (int packed = 0; packed < static_cast<int>(counts.size()); ++packed) {
        const int count = counts[static_cast<std::size_t>(packed)];
        if (count > 0) {
            everything.push_back({{packed >> 10, (packed >> 5) & 31, packed & 31}, count});
        }
    }

    std::vector<ColorBox> boxes;
    if (!everything.empty()) {
        boxes.push_back(std::move(everything));
    }
    const auto limit = static_cast<std::size_t>(std::max(1, maxColors - (hasTransparency ? 1 : 0)));
    while (!boxes.empty() && boxes.size() < limit) {
        // Prefer boxes that cover many pixels and many different colours.
        long long bestScore = 0;
        std::size_t best = 0;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            long long pixels = 0;
            for (const ColorCount& color : boxes[i]) {
                pixels += color.count;
            }
            const long long score = pixels * WidestChannel(boxes[i]).second;
            if (score > bestScore) {
                bestScore = score;
                best = i;
            }
        }
        if (bestScore == 0) {
            break; // Every box already holds a single colour.
        }
        boxes.push_back(SplitBox(boxes[best]));
    }

    std::vector<int> replacement(counts.size(), 0);
    for (const ColorBox& box : boxes) {
        const int average = AverageColor(box);
        for (const ColorCount& color : box) {
            replacement[static_cast<std::size_t>(
                PackColor(color.rgb[0], color.rgb[1], color.rgb[2]))] = average;
        }
    }

    ImageData result(image.width, image.height); // starts fully transparent
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        if (image.pixels[i + 3] < kOpaqueAlpha) {
            continue;
        }
        const int packed = replacement[static_cast<std::size_t>(PackColor(
            image.pixels[i] >> 3, image.pixels[i + 1] >> 3, image.pixels[i + 2] >> 3))];
        result.pixels[i] = ExpandChannel(packed >> 10);
        result.pixels[i + 1] = ExpandChannel((packed >> 5) & 31);
        result.pixels[i + 2] = ExpandChannel(packed & 31);
        result.pixels[i + 3] = 255;
    }
    return result;
}

} // namespace engine
