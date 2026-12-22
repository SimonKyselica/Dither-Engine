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

You need Git, CMake 3.28 or newer, and Visual Studio (or its Build Tools) with **Desktop development with C++**.

```powershell
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
.\build\windows\bin\Debug\editor.exe
```

## Look around

Hold the right mouse button over the Scene panel. Then look with the mouse and move with W, A, S and D. Q and E go down and up, Shift is faster, and the mouse wheel changes the speed.

The **PS1 look** panel switches each effect on and off. Point at an effect to see what it does.

## Try changing game code

1. Start the editor and leave it open.
2. In `projects/sandbox/sandbox_game.cpp`, change `kSpinSpeed`.
3. Run the build command again. The editor's Game code panel says a new build is ready.
4. Press **Reload**.

## Folders

| Folder | What is in it |
|---|---|
| `engine` | The shared library with the world, renderer and game code loader |
| `editor` | The editor program |
| `projects/sandbox` | A tiny sample game |
| `tests` | Automatic tests |
| `cmake` | Library versions and shared build settings |

The `render_tests` program draws small scenes and checks the pixels, so it needs a graphics card. GitHub's build skips it; your own computers run it.

For fast, optimised builds, use the `mac-release` or `windows-release` preset for building and testing.
