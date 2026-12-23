# Dither Engine: plan

Written 22 December 2026.

**Status:** milestones 0, 1 and 2 are done and work on the Mac and on Windows. Milestones 3 to 8 are built and work on the Mac. On Windows, automatic tests check the scripts, the physics, the animations, the sound and the export, but the editor and an exported game still have to be tried there by a person.

## Goal

A small engine with a Unity-like editor for making first-person, survival and adventure games that look like PS1 games. The editor and the games run on macOS and Windows. Linux comes later.

It is for your own games first. Learning how engines work is part of the point, but we use existing libraries wherever writing our own would teach little.

## What we decided

| Topic | Decision |
|---|---|
| Gameplay code | C++ first, Lua added later for small things like doors and dialogue |
| Graphics | PS1 look with modern limits; every effect adjustable per project |
| Levels | Model in Blender, import as glTF, arrange and light in the editor |
| Platforms | macOS and Windows from the start, Linux near the end |
| Teamwork | Claude builds the engine and explains key parts; you write gameplay |
| Code hosting | Public GitHub repo that also builds the Windows and Mac versions |

## Libraries

| Job | Choice | Why |
|---|---|---|
| Window, input, drawing, audio | raylib 6.0 | Simple C API. Moving bones and mixing sounds is our own code, so tests of them need neither a graphics card nor speakers |
| Editor UI | Dear ImGui 1.92.7 (docking version) with rlImGui | The usual choice for engine tools; gives Unity-style dockable panels |
| ECS | EnTT 4.0 | Fast, well tested, needs C++20 |
| Physics | Jolt 5.7 | Solid character controller, raycasts and triggers |
| Scene files | nlohmann/json 3.12 | Readable text files that work well with Git |
| Move/rotate/scale handles | ImGuizmo | Avoids writing 3D handles ourselves |
| Model and picture files | cgltf, tinyobjloader and stb_image | Tiny readers for .glb, .gltf, .obj, .png and .jpg; raylib already brings two of them |
| Tests | doctest | Small and quick to compile |
| Scripting (later) | Lua 5.4 with sol2 | Simple C++ bindings |

raylib 6.2 is newer, but rlImGui's tagged release pairs raylib 6.0 with ImGui 1.92.7. We start on that matched set and upgrade on purpose, not by accident. CMake downloads every library at a fixed version, so both computers always build the same thing. Each library is added in the milestone that first needs it; milestone 0 uses raylib, ImGui, rlImGui, EnTT and doctest.

## How it fits together

```
engine     shared library: world, rendering, physics, audio, assets
editor     the Unity-like app, uses engine
runtime    the small program that ships with an exported game, uses engine
game       your C++ gameplay code, one library per game project
```

- **In the editor**, your game code is a separate library. You press Build, and the editor loads the new version. It reloads with Play stopped, because swapping code in the middle of a running game is fragile.
- **In an exported game**, engine and game code are combined into one program, with the assets packed beside it.

### Unity-like on top, ECS underneath

You work with entities, components and scripts, as in Unity. EnTT stores the data underneath, so the engine's own systems (rendering, physics, animation) stay fast. You never have to use EnTT directly.

Your gameplay code looks like this:

```cpp
class Door : public Script {
public:
    float openAngle = 90.0f;
    float speed = 2.0f;

    void OnInteract(Entity player) override { opening = true; }

    void OnUpdate(float dt) override {
        if (opening)
            transform().RotateTowardsY(openAngle, speed * dt);
    }

private:
    bool opening = false;
};

REGISTER_SCRIPT(Door, openAngle, speed);
```

The last line puts `openAngle` and `speed` in the Inspector and saves them in the scene. The scene only stores the name of a script and the values you changed, so it also opens when the code does not compile. Lua scripts will appear in the Inspector in the same way.

## The PS1 look

| Real PS1 behaviour | How we recreate it |
|---|---|
| Low resolution, often 320x240 | Draw to a small image, then scale it up with sharp pixels |
| Wobbly vertices | Snap vertex positions to a coarse grid in the shader |
| Warped textures | Turn off perspective correction for textures |
| 15-bit colour with dithering | Reduce colours and apply a 4x4 dither pattern |
| Small textures with 16 or 256 colours | Shrink and reduce colours when a texture is imported |
| Simple lighting | Light per vertex, plus vertex colours painted in Blender |
| Short view distance | Fog, with objects beyond it skipped |
| Choppy animation | Optional low animation frame rate, such as 15 per second |

We keep a depth buffer, which the PS1 did not have, so you never have to fight polygon sorting.

## Milestones

Each one ends with something you can run on both computers.

**0. Foundation.** Git repo, CMake setup, libraries, automatic Mac and Windows builds. It also tests the riskiest part first.
*Done when:* a window with dockable panels opens on your Mac and PC, and a separately built C++ game library can change an entity inside it.

**1. PS1 renderer.** All the effects above except choppy animation, which arrives with milestone 8.
*Done when:* you can fly through a test room and switch each effect on and off.

**2. World and scenes.** Entities, parent/child objects, component registration, saving and loading.
*Done when:* a scene saves to a file and loads back identical, checked by automatic tests.

**3. Editor.** Hierarchy, Inspector, Scene view, Game view, Project files, Console, undo/redo, Play and Stop.
*Done when:* you can build a small scene without touching code, press Play, and get everything back on Stop.

**4. Assets.** Blender import, texture conversion, materials, prefabs, automatic re-import when a file changes.
*Done when:* you save in Blender and the room updates in the editor.

**5. C++ gameplay.** Script class, new-project template, Build button, input actions for keyboard, mouse and gamepad.
*Done when:* you write the door above, press Build, and tune its speed in the Inspector.

**6. Physics and first-person controller.** Collisions, triggers, raycasts, walking, stairs, crouching.
*Done when:* you can walk around a Blender room, open a door and shoot a target.

**7. Export: the first playable game.** Mac app and Windows folder, packed assets, icon and window settings.
*Done when:* that room runs as a standalone game on both computers, without the editor.

**8. Animation and audio.** Skinned characters, blending, 3D sound, music.
*Done when:* an enemy walks, turns and makes positional footsteps.

**9. Survival and adventure features.** HUD and menus, dialogue, inventory base, save games, scene changes, fixed cameras, enemy pathfinding.
*Done when:* a short two-room survival demo can be finished, saved and loaded.

**10. Lua.** Scripts that reload while the game runs, using the same components as C++.

**11. Linux and polish.** Linux builds, profiler, better error messages, short docs.

By milestone 7 you can start a real game. Your game then shows which later features matter most, so the order after that can change.

## Not in version 1

Multiplayer, running on a real PS1, visual scripting, level-drawing tools inside the editor, mobile and web export. Level-drawing tools are the most likely to be added later, since they suit first-person games.

## Risks

| Risk | What we do about it |
|---|---|
| Sharing raylib, ImGui and EnTT between separate libraries can fail, especially on Windows | Prove it in milestone 0. Fallback: Play runs the game as its own program |
| Apple has deprecated OpenGL, which raylib uses on Mac | It has not been announced as removed. We keep drawing code in one part of the engine so it can be replaced |
| A crash in your C++ code can also crash the editor | The editor saves a recovery copy of the scene before each Play |
| macOS warns players about apps that are not signed | Fine for testing. Public release needs a paid Apple Developer account |
| The project grows too big to finish | Each milestone must be usable by itself, and new ideas wait until the current one is done |

## Needed from you

- **Windows PC:** Visual Studio Build Tools with the C++ workload, CMake and Git.
