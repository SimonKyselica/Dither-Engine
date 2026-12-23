#include "screen.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "raylib.h"
#include "rlgl.h"

#if defined(__APPLE__)
    #include <objc/message.h>
    #include <objc/runtime.h>
#endif

bool OpenWindow(const std::string& title, const engine::WindowSettings& settings) {
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(settings.width, settings.height, title.c_str());
    if (!IsWindowReady()) {
        return false;
    }
    SetExitKey(KEY_NULL); // Escape makes a pause instead
    SetWindowMinSize(320, 240);
    if (settings.fullscreen) {
        SwitchFullScreen();
    }
    return true;
}

void SwitchFullScreen() {
#if defined(__APPLE__)
    // The same as a click on the green button. raylib's own function changes the
    // resolution of the whole screen, which is blurry and moves all other windows. This
    // is [window toggleFullScreen:nil] in Apple's own language.
    const auto send = reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend);
    send(static_cast<id>(GetWindowHandle()), sel_registerName("toggleFullScreen:"), nullptr);
#else
    ToggleFullscreen();
#endif
}

PicturePlace PlacePicture(const engine::RenderSettings& look, int screenWidth, int screenHeight) {
    if (!look.lowResolution) {
        return {0, 0, screenWidth, screenHeight};
    }
    float scale = std::min(static_cast<float>(screenWidth) / static_cast<float>(look.width),
                           static_cast<float>(screenHeight) / static_cast<float>(look.height));
    if (scale > 1.0f) {
        // Whole numbers only, so that all the big pixels are the same size.
        scale = std::floor(scale);
    }
    PicturePlace place;
    place.width = static_cast<int>(static_cast<float>(look.width) * scale);
    place.height = static_cast<int>(static_cast<float>(look.height) * scale);
    place.left = (screenWidth - place.width) / 2;
    place.top = (screenHeight - place.height) / 2;
    return place;
}

PicturePlace PlacePicture(const engine::RenderSettings& look) {
    return PlacePicture(look, GetRenderWidth(), GetRenderHeight());
}

void DrawPicture(const engine::Picture& picture, const PicturePlace& place) {
    const Texture2D texture = {
        .id = picture.Texture(),
        .width = picture.Width(),
        .height = picture.Height(),
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    rlLoadIdentity(); // real pixels instead of points
    rlDrawRenderBatchActive();
    rlDisableColorBlend(); // see-through parts of the picture must not show the black
    // A negative height flips it the right way up.
    DrawTexturePro(texture,
                   {0, 0, static_cast<float>(texture.width), -static_cast<float>(texture.height)},
                   {static_cast<float>(place.left), static_cast<float>(place.top),
                    static_cast<float>(place.width), static_cast<float>(place.height)},
                   {0, 0}, 0.0f, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
}

void DrawMessage(const std::vector<std::string>& lines) {
    // raylib's own letters are 10 pixels high. Like the picture, they only look sharp
    // in whole steps.
    rlLoadIdentity();
    const int width = GetRenderWidth();
    const int height = GetRenderHeight();
    const auto widthOf = [&lines](std::size_t line, int step) {
        return MeasureText(lines[line].c_str(), 10 * (line == 0 ? step * 2 : step));
    };
    int step = std::max(1, height / 240);
    for (std::size_t line = 0; line < lines.size(); ++line) {
        while (step > 1 && widthOf(line, step) > width * 9 / 10) {
            --step;
        }
    }
    const int lineHeight = 16 * step;
    int y = (height - lineHeight * (static_cast<int>(lines.size()) + 1)) / 2;
    for (std::size_t line = 0; line < lines.size(); ++line) {
        const int size = 10 * (line == 0 ? step * 2 : step);
        DrawText(lines[line].c_str(), (width - widthOf(line, step)) / 2, y, size,
                   line == 0 ? RAYWHITE : LIGHTGRAY);
        y += line == 0 ? lineHeight * 2 : lineHeight;
    }
}

void ShowProblem(const std::string& problem) {
    std::vector<std::string> lines = {"The game cannot start"};
    for (std::size_t start = 0; start < problem.size();) {
        const std::size_t end = std::min(problem.find('\n', start), problem.size());
        lines.push_back(problem.substr(start, end - start));
        start = end + 1;
    }
    while (!WindowShouldClose() && !IsKeyPressed(KEY_ESCAPE)) {
        BeginDrawing();
        ClearBackground(BLACK);
        DrawMessage(lines);
        EndDrawing();
    }
}
