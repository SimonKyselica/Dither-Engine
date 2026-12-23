#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "engine/asset_library.h"
#include "engine/audio.h"
#include "engine/input.h"
#include "engine/mouse_lock.h"
#include "engine/physics.h"
#include "engine/project.h"
#include "engine/renderer.h"
#include "engine/script_runner.h"
#include "engine/script_type.h"
#include "engine/speakers.h"
#include "engine/world.h"

// Everything that is read before the window opens.
struct GameFiles {
    std::filesystem::path folder; // where the opened pack seems to be
    engine::Project project;
    std::vector<engine::ScriptType> scripts;
};

// The game while it is being played. It needs a window.
class Game {
public:
    // Everything must stay alive for as long as the game.
    explicit Game(const GameFiles& files);

    // Returns why there is nothing to play, or an empty text.
    std::string Start();

    void OpenSpeakers() { speakers_.Open(); } // without this, the game is silent
    void Frame(float dt); // moves and draws everything
    void Pause() { paused_ = true; }
    bool WantsToQuit() const { return quit_; }

private:
    void UpdatePause();
    void UpdateInput(float dt);

    const GameFiles& files_;
    engine::World world_;
    engine::Input input_;
    engine::Renderer renderer_;
    engine::AssetLibrary library_{renderer_};
    engine::Picture picture_;
    engine::Speakers speakers_{[this](engine::AssetId file) { return library_.ReadSound(file); }};
    std::optional<engine::Physics> physics_;
    std::optional<engine::Audio> audio_;
    std::optional<engine::ScriptRunner> scripts_; // destroyed first: it uses the others

    engine::MouseLock mouse_;
    bool paused_ = false;
    bool wasFocused_ = false;
    bool switchSoon_ = false; // between the full screen and a window
    bool quit_ = false;
};
