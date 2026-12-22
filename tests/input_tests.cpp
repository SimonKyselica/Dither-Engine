#include <doctest/doctest.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/input.h"
#include "engine/log.h"
#include "engine/project.h"

using namespace engine;

namespace {

// A pretend keyboard, mouse and gamepad.
struct Devices {
    std::map<std::string, float> pressed;

    void Update(Input& input, float dt = 0.1f) const {
        input.Update(
            [this](ControlId control) {
                const auto found = pressed.find(ControlNames()[static_cast<std::size_t>(control)]);
                return found != pressed.end() ? found->second : 0.0f;
            },
            dt);
    }
};

} // namespace

TEST_CASE("every control has its own name") {
    const auto& names = ControlNames();
    CHECK(std::set<std::string>(names.begin(), names.end()).size() == names.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        CHECK(FindControl(names[i]) == static_cast<ControlId>(i));
    }
    CHECK_FALSE(FindControl("Any key"));
}

TEST_CASE("actions add up their controls") {
    Input input;
    input.actions = DefaultInputActions();
    Devices devices;
    devices.pressed = {{"D", 1.0f}};
    devices.Update(input);
    CHECK(input.Value("Move right") == 1.0f);
    devices.pressed = {{"D", 1.0f}, {"A", 1.0f}};
    devices.Update(input);
    CHECK(input.Value("Move right") == 0.0f); // opposite keys cancel out
    devices.pressed = {{"D", 1.0f}, {"Left stick X", 0.7f}};
    devices.Update(input);
    CHECK(input.Value("Move right") == 1.0f); // not faster than one of them
    devices.pressed = {{"Left stick X", -0.25f}};
    devices.Update(input);
    CHECK(input.Value("Move right") == -0.25f);
}

TEST_CASE("mouse movement does not depend on the frame rate") {
    Input input;
    input.actions = DefaultInputActions();
    for (const float dt : {0.01f, 0.1f}) {
        Devices devices;
        devices.pressed = {{"Mouse X", 50.0f}};
        devices.Update(input, dt);
        CHECK(input.Value("Look right") * dt == doctest::Approx(50.0f * 0.12f));
    }
    Devices devices;
    devices.pressed = {{"Mouse X", 50.0f}};
    devices.Update(input, 0.0f); // no time has passed
    CHECK(input.Value("Look right") == 0.0f);
}

TEST_CASE("pressing and releasing happen in one frame each") {
    Input input;
    input.actions = DefaultInputActions();
    Devices devices;
    devices.Update(input);
    CHECK_FALSE(input.Held("Jump"));
    devices.pressed = {{"Space", 1.0f}};
    devices.Update(input);
    CHECK(input.Pressed("Jump"));
    CHECK(input.Held("Jump"));
    devices.Update(input);
    CHECK_FALSE(input.Pressed("Jump"));
    CHECK(input.Held("Jump"));
    devices.pressed.clear();
    devices.Update(input);
    CHECK(input.Released("Jump"));
    CHECK_FALSE(input.Held("Jump"));
    devices.Update(input);
    CHECK_FALSE(input.Released("Jump"));

    input.LockMouse(true);
    input.Reset();
    CHECK_FALSE(input.IsMouseLocked());
}

TEST_CASE("a wrong name is mentioned once and does nothing") {
    std::vector<std::string> lines;
    SetLogHandler([&lines](LogLevel, const std::string& text) { lines.push_back(text); });
    Input input;
    CHECK(input.Value("Jmup") == 0.0f);
    CHECK_FALSE(input.Pressed("Jmup"));
    SetLogHandler(nullptr);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("Jmup") != std::string::npos);
}

TEST_CASE("project settings are saved and loaded") {
    Project project;
    project.name = "Tichý dom";
    project.startScene = "scenes/house.scene";
    project.look.fog = false;
    project.look.textureColors = 256;
    project.look.snapStep = 2.5f;
    project.input = {{"Žmurkni", {{*FindControl("F5"), -0.5f}, {*FindControl("Mouse wheel"), 3.0f}}},
                     {"Nothing yet", {}}};
    const std::string text = ProjectToText(project);
    CHECK(text.find("\"F5\": -0.5") != std::string::npos);

    Project loaded;
    std::string error;
    std::vector<std::string> warnings;
    REQUIRE_MESSAGE(ProjectFromText(text, loaded, error, warnings), error);
    CHECK(warnings.empty());
    CHECK(loaded.name == project.name);
    CHECK(loaded.startScene == project.startScene);
    CHECK(loaded.input == project.input);
    CHECK_FALSE(loaded.look.fog);
    CHECK(loaded.look.textureColors == 256);
    CHECK(ProjectToText(loaded) == text);
}

TEST_CASE("mistakes in a project file do no harm") {
    Project project;
    project.name = "Before";
    std::string error;
    std::vector<std::string> warnings;
    CHECK_FALSE(ProjectFromText("{", project, error, warnings));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(ProjectFromText("[]", project, error, warnings));
    CHECK_FALSE(ProjectFromText(R"({"format": 99})", project, error, warnings));
    CHECK(project.name == "Before");

    CHECK(ProjectFromText(R"({"format": 1, "colour": 3, "look": {"fog": "yes"},
        "input": {"Jump": {"Any key": 1, "Space": "a lot", "Enter": 1}, "Duck": 3}})",
                          project, error, warnings));
    CHECK(warnings.size() == 5);
    REQUIRE(project.input.size() == 1);
    CHECK(project.input[0].bindings.size() == 1);
    CHECK(project.look.fog);
    CHECK(project.name == "My game");
}
