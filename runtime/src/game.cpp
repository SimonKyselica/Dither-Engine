#include "game.h"

#include "raylib.h"

#include "engine/animation.h"
#include "engine/basic_shapes.h"
#include "engine/camera_view.h"
#include "engine/log.h"
#include "engine/path_text.h"
#include "engine/scene_file.h"

#include "screen.h"

using namespace engine;

Game::Game(const GameFiles& files) : files_(files) {
    LoadBasicShapes(renderer_);
    library_.Open(files.folder);
    world_.prefabs = &library_;
    input_.actions = files.project.input;
}

std::string Game::Start() {
    const std::string& scene = files_.project.startScene;
    const SceneLoadResult result = LoadScene(files_.folder / PathFromText(scene), world_);
    if (!result.Ok()) {
        return scene + ": " + result.error;
    }
    for (const auto* list : {&result.warnings, &result.notes}) {
        for (const std::string& text : *list) {
            LogWarning(scene + ": " + text);
        }
    }
    physics_.emplace(world_, [this](AssetId mesh) {
        library_.Load(mesh);
        return renderer_.Triangles(mesh);
    });
    audio_.emplace(world_, speakers_);
    scripts_.emplace(world_, input_, *physics_, *audio_, files_.scripts);
    return {};
}

void Game::Frame(float dt) {
    UpdatePause();
    UpdateInput(dt);
    if (!paused_) {
        scripts_->Update(dt);
        UpdateAnimations(
            world_, [this](AssetId mesh) { return library_.FindSkeleton(mesh); }, dt,
            files_.project.look.AnimationRate());
        audio_->Update(dt);
    }
    speakers_.Pause(paused_);

    BeginDrawing();
    ClearBackground(BLACK);
    if (const Entity camera = FindCamera(world_); camera != kNoEntity) {
        const RenderSettings& look = files_.project.look;
        const PicturePlace place = PlacePicture(look);
        if (place.width > 0 && place.height > 0) {
            renderer_.Render(world_, ViewFrom(world_, camera), look, place.width, place.height,
                             picture_);
            DrawPicture(picture_, place);
        }
    } else {
        DrawMessage({"Nothing to see", "This scene has no Camera."});
    }
    if (paused_) {
        DrawRectangle(0, 0, GetRenderWidth(), GetRenderHeight(), {0, 0, 0, 150});
#if defined(__APPLE__)
        DrawMessage({"PAUSED", "Click to go on", "Option+Enter: window or full screen", "Q: quit"});
#else
        DrawMessage({"PAUSED", "Click to go on", "Alt+Enter: window or full screen", "Q: quit"});
#endif
    }
    EndDrawing();
    if (!IsWindowFocused()) {
        WaitTime(0.02); // leaves the computer to the program that is in use
    }
}

void Game::UpdatePause() {
    // Wait until both keys are up. While macOS shows its animation, the game does not
    // hear about keys that are let go, and would think they are still down.
    const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    if (alt && IsKeyPressed(KEY_ENTER)) {
        switchSoon_ = true;
    } else if (switchSoon_ && !alt && !IsKeyDown(KEY_ENTER)) {
        switchSoon_ = false;
        SwitchFullScreen();
    }
    // The window has the focus a moment after it opens, and that is no pause.
    const bool focused = IsWindowFocused();
    const bool left = wasFocused_ && !focused;
    wasFocused_ = focused;
    if (!paused_) {
        paused_ = left || IsKeyPressed(KEY_ESCAPE);
        return;
    }
    // Letters depend on the keyboard, unlike KEY_Q. That is A on a French one.
    for (int letter = GetCharPressed(); letter != 0; letter = GetCharPressed()) {
        quit_ = quit_ || letter == 'q' || letter == 'Q';
    }
    // When the button is let go, because the click must not fire a gun as well.
    if (focused && (IsKeyPressed(KEY_ESCAPE) || IsMouseButtonReleased(MOUSE_BUTTON_LEFT))) {
        paused_ = false;
    }
}

void Game::UpdateInput(float dt) {
    if (input_.IsMouseLocked() && !paused_) {
        mouse_.Lock();
    } else {
        mouse_.Unlock();
    }
    // The first frames after locking contain a jump, which TakeMovement leaves out.
    const bool jumps = mouse_.IsLocked() && mouse_.TakeMovement() == Vec2{};
    input_.Update(
        [&](ControlId control) {
            const bool ignored =
                paused_ || (jumps && KindOfControl(control) == ControlKind::MouseMovement);
            return ignored ? 0.0f : ReadControl(control);
        },
        dt);
}
