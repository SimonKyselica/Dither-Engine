# EPSX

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

## Try changing game code

1. Start the editor and leave it open.
2. In `projects/sandbox/sandbox_game.cpp`, change `kSpinSpeed`.
3. Run the build command again. **Load new build** appears in the editor's menu bar.
4. Click it, then press **Play**.

`engine::Log("text")` writes to the editor's Console.

## Folders

| Folder | What is in it |
|---|---|
| `engine` | The shared library with the world, scene files, renderer and game code loader |
| `editor` | The editor program |
| `projects/sandbox` | A tiny sample game and its scene |
| `tests` | Automatic tests |
| `cmake` | Library versions and shared build settings |

`render_tests` draws small scenes and checks the pixels. `editor_tests` uses the editor with a pretend mouse and keyboard. Both need a graphics card, so GitHub skips them and your own computers run them.

For fast, optimised builds, use the `mac-release` or `windows-release` preset for building and testing.
