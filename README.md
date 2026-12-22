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

The first command downloads about 60 MB of libraries. You only need it again when CMake files change.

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

The player sees the scene through the first object with a **Camera**. The **Environment** panel sets the sky, ambient light and fog of a scene, and the **PS1 look** panel switches each effect on and off.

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

## Try changing game code

1. Start the editor and leave it open.
2. In `projects/sandbox/sandbox_game.cpp`, change `kSpinSpeed`.
3. Run the build command again. **Load new build** appears in the editor's menu bar.
4. Click it, then press **Play**.

`engine::Log("text")` writes to the editor's Console.

## Folders

| Folder | What is in it |
|---|---|
| `engine` | The shared library with the world, scene files, model import, renderer and game code loader |
| `editor` | The editor program |
| `projects/sandbox` | A tiny sample game with its scene, models and pictures |
| `tools` | The Blender add-on |
| `tests` | Automatic tests |
| `cmake` | Library versions and shared build settings |

`render_tests` draws small scenes and checks the pixels. `editor_tests` uses the editor with a pretend mouse and keyboard. Both need a graphics card, so GitHub skips them and your own computers run them.

For fast, optimised builds, use the `mac-release` or `windows-release` preset for building and testing.
