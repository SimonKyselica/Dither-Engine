# Dither Engine

A small engine and editor for games that look like PS1 games. The full plan is in [PLAN.md](PLAN.md).

## Build and run on a Mac

You need Apple's command line tools (`xcode-select --install`), CMake 3.28 or newer, and Ninja (`brew install cmake ninja`).

```bash
cmake --preset mac
cmake --build --preset mac
ctest --preset mac
./build/mac/bin/Debug/editor
```

The first command downloads about 80 MB of libraries. You only need it again when CMake files change.

## Build and run on Windows

You need Git, CMake 3.28 or newer, and **Visual Studio 2022 or newer** with **Desktop development with C++**. If you don't need the Visual Studio editor, its Build Tools are enough:

```powershell
winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

An older Visual Studio can stay installed, because CMake picks the newest one. If you already ran CMake with the older one, delete the `build\windows` folder first.

Then build and start the editor:

```powershell
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
.\build\windows\bin\Debug\editor.exe
```

## Build a scene

The editor works much like Unity. On Windows, use Ctrl where this says Cmd.

| To do this | Do that |
|---|---|
| Look around | Hold the right mouse button over the Scene panel. W, A, S and D move, Q and E go down and up, Shift is faster, and the wheel changes the speed |
| Add an object | **Create** menu, or right-click an object to add a child |
| Select | Click it in the Scene or the Hierarchy |
| Move, rotate, scale | Press W, E or R, then drag the handles. Hold Cmd to snap |
| Look at the selection | F, or double-click it in the Hierarchy |
| Change its parent or order | Drag it in the Hierarchy: onto a row for a child, between rows for the order |
| Copy, delete | Cmd+D, Delete |
| Undo, redo | Cmd+Z, Cmd+Shift+Z |
| Save | Cmd+S |
| Play, stop | Cmd+P. Stop puts everything back as it was |

The player sees the scene through the first object with a **Camera**. The **Environment** panel sets the sky, ambient light and fog of a scene, and the **PS1 look** panel switches each effect on and off for the whole project.

Scenes are in `projects/sandbox/scenes`. Double-click one in the Project panel to open it. They are plain text, so Git shows exactly what changed.

## Bring in models and pictures

Drop a `.glb`, `.gltf` or `.obj` file on the editor's window. It is copied into the project together with its pictures. Then drag it from the Project panel into the Scene. Pictures can be `.png`, `.jpg`, `.tga` or `.bmp`.

When you save one of these files again, the editor updates the scene within about a second. Whatever you moved, coloured or added in the scene stays.

**From Blender:** use File > Export > glTF 2.0 (.glb), and save into the project's `models` folder. To skip that step from then on, install the add-on:

1. In Blender, open Edit > Preferences > Add-ons, click the arrow in the corner, choose **Install from Disk** and pick `tools/dither_blender.py`.
2. Open your `.blend` file, for example `projects/sandbox/models/hall.blend`, and turn on **Export on save** in Properties > Scene > Dither Engine. The files of the sandbox already have it on.
3. Now every save in Blender also updates the editor.

One unit in Blender is one unit here. Materials keep their base colour, picture, transparency and glow (Emission), and colours painted on the corners work too. To see a surface from one side only, turn on Backface Culling in Blender's material settings.

## Materials

Drop a picture on an object to use it as it is. For more, select the object and click **New material** in the Inspector. A material can be solid, have holes (Cutout), be see-through (Glass) or add light (Glow), and it can be visible from both sides. Several objects can share one material file.

## Prefabs

A prefab is an object saved in a file of its own, to use it many times. Drag an object from the Hierarchy into the Project panel to make one, and drag it back into the Scene for every copy.

- Copies are blue in the Hierarchy. Values that differ from the file are orange in the Inspector, and a right-click on them brings the value of the file back.
- **Apply** saves the changes of one copy in the file, so all copies get them. **Reset** throws the changes away. **Unpack** makes a copy independent.
- In code: `engine::AddPrefab(world, engine::Asset("prefabs/lamp.prefab"))`.

Models work in the same way, except that only Blender can change their file.

## Make things solid

These components are in **Add component**, and their numbers are in the Inspector:

| Component | What it does |
|---|---|
| Collider | Makes an object solid. *Mesh* is exactly the visible shape. *Box*, *Sphere* and *Capsule* are simpler, and **Fit to the mesh** gives them the right size |
| Rigid body | Lets an object with a Collider fall and be pushed |
| Character controller | Lets a person or a monster walk: it stops at walls, climbs stairs, jumps and crouches |

- Models from Blender are solid from the start, and so are the shapes in the **Create** menu. To change that for a whole model, select its file and turn off **Solid**.
- A Collider with **Trigger** turned on stops nothing. It tells your scripts who goes in and out. **Create > Trigger** makes one.
- **Create > Character** makes somebody who can walk, with a Camera as eyes. The object's position is between the feet. It needs a script that says where to go, such as the sandbox's `Player.cpp`.
- **View > Show all colliders** draws lines around everything solid. Triggers always have blue lines.

## Write gameplay in C++

A script is a C++ class that belongs to an object, like a MonoBehaviour in Unity.

1. Select an object and choose **Add component > New script...**. Type a name, such as *Door*.
2. The editor makes `scripts/Door.cpp`, adds it to the object and opens the file. Write your code and save it.
3. Press **Build** (Cmd+B), or just **Play**, which builds first when the code has changed. Mistakes appear in the Console with their file and line. Double-click one to open the file.
4. Change the values in the Inspector. They are saved in the scene, so the same script can be fast on one object and slow on another.

```cpp
#include "engine/script.h"
using namespace engine;

class Spin : public Script {
public:
    float speed = 45.0f; // degrees per second

    void OnUpdate(float dt) override {
        transform().rotation.y += speed * dt;
    }
};

REGISTER_SCRIPT(Spin, speed);
```

The last line makes the class known to the editor. Every variable in it appears in the Inspector. It can be a `float`, `int`, `bool`, `std::string` or `Vec3`.

| Inside a script | What it does |
|---|---|
| `OnStart()`, `OnUpdate(dt)` | Called once at the start, and then every frame |
| `OnInteract(player)` | Called when another script calls `Interact` on this object |
| `OnDamage(amount, attacker)` | Called when another script calls `Damage` on this object |
| `OnTriggerEnter(other)`, `OnTriggerExit(other)` | Called when somebody goes into a trigger, and out again |
| `transform()` | Position, rotation and scale of the object |
| `TryGet<Light>()` | Another component of the object, or `nullptr` |
| `world().Find("Lamp")` | Another object by its name |
| `FindScript<Door>(entity)` | The script of another object, or `nullptr` |
| `input().Held("Run")` | Whether a key is down. `Pressed` and `Released` are true for one frame |
| `input().Value("Move right")` | A number, from keys as well as from a gamepad stick |
| `physics().Raycast(from, direction, distance)` | The first solid thing on a line, for looking and shooting |
| `physics().Push(entity, strength)` | Gives a Rigid body a push |
| `TryGet<CharacterController>()->velocity` | Set X and Z in every frame to walk, and Y to jump |
| `Log("text")` | Writes to the Console |

While playing, the Inspector shows the values of the running script, and you can change them. Stop brings the old ones back, so note down the ones you like.

`projects/sandbox/scripts` has seven short examples. Press Play in the sandbox and try them:

| Key | What it does |
|---|---|
| W, A, S, D and the mouse | Walk and look around |
| Left shift | Run |
| Space | Jump |
| Left Ctrl | Crouch, for example to get below the balcony |
| E | Open and close a door |
| Left mouse button | Shoot at targets and crates |
| Esc | Gives the mouse back to the editor |

If a script fails with a C++ exception, only that script stops. A worse mistake, such as using a `nullptr`, closes the whole editor. The next time you open the project, it offers to bring back the unsaved changes of the scene.

**Code editors:** after the first build, names complete themselves in VS Code on the Mac: install its **clangd** extension and open the project's folder. On Windows, open the solution in the project's `build\windows` folder with Visual Studio. If you build there instead of in the editor, **Load new build** appears in the menu bar.

## Choose the keys

Scripts ask for actions such as *Jump*, and the **Input** panel says which keys belong to them. Open an action, click **Add a key** and press the key, a mouse button or a gamepad button. The number beside it is what the key adds: *Move right* has D with 1 and A with -1.

## Start your own game

**File > New project...** makes a folder with a small scene and a script, anywhere you like. It is separate from the engine, so it can have its own Git repository. **File > Open project...** lists the projects you used before.

The name, the start scene, the keys and the PS1 look are saved by themselves in `project.json`. To choose the start scene, right-click it in the Project panel.

Every computer builds the code of a project for itself, into the project's `build` folder. Don't put that folder in Git.

## Give your game to others

**File > Export game...** makes a game that runs without the editor. Choose its name, first scene, icon and window. Any picture of the project can be the icon. The first export takes some minutes on a slow computer, because the whole engine becomes a part of the game. Later ones take seconds.

| System | What you get | What to send |
|---|---|---|
| Mac | `My game.app` | Right-click it, choose Compress, and send the `.zip` |
| Windows | A folder with `My game.exe`, `game.data` and `licenses.txt` | The whole folder as a `.zip` |

Each computer makes games for its own kind only: export on Windows for Windows, and on a Mac for Macs. A Mac with an Apple chip makes games for other Macs with Apple chips, from macOS 11 on. Players don't have to install anything.

**The first start on another computer.** The game has no paid certificate, so both systems warn about it:

- On a Mac, open the game once and close the warning. Then click **Open Anyway** in System Settings > Privacy & Security.
- On Windows, click **More info** and then **Run anyway**.

**While playing**, Esc makes a pause, a click goes on, and Q quits during a pause. Alt+Enter (Option+Enter on a Mac) switches between the full screen and a window.

If something goes wrong for a player, ask for the log: `~/Library/Logs/My game.log` on a Mac, and `%LOCALAPPDATA%\My game\log.txt` on Windows. Everything your scripts write with `Log` is in it too.

All scenes, models, pictures, materials and prefabs of the project go into `game.data`, also the ones that no scene uses. Scripts and `.blend` files stay with you.

## Folders

| Folder | What is in it |
|---|---|
| `engine` | The shared library with the world, scene files, model import, renderer, physics, scripts and input |
| `editor` | The editor program |
| `runtime` | What an exported game has instead of the editor: its window and the pause |
| `projects/sandbox` | A tiny sample game with its scene, scripts, models and pictures |
| `templates/new_project` | What a new project begins with |
| `tools` | The Blender add-on |
| `tests` | Automatic tests |
| `cmake` | Library versions and shared build settings |

`project_tests` builds small games with the real compiler, and exports the sandbox. `render_tests` draws small scenes and checks the pixels. `editor_tests` uses the editor with a pretend mouse and keyboard. The last two need a graphics card, so GitHub skips them and your own computers run them.

For fast, optimised builds, use the `mac-release` or `windows-release` preset for building and testing.
