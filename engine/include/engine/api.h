#pragma once

// ENGINE_API marks a function that other libraries may call.
//
// On Windows it must say "export" while the engine itself is being built and
// "import" for everyone who uses it. On Mac and Linux both cases are the same.
#if defined(_WIN32)
    #if defined(ENGINE_BUILDING)
        #define ENGINE_API __declspec(dllexport)
    #else
        #define ENGINE_API __declspec(dllimport)
    #endif
    #define ENGINE_GAME_EXPORT __declspec(dllexport)
#else
    #define ENGINE_API __attribute__((visibility("default")))
    #define ENGINE_GAME_EXPORT __attribute__((visibility("default")))
#endif
