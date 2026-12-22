#include "engine/api.h"

// A valid library without an ENGINE_GAME line.
extern "C" ENGINE_GAME_EXPORT int SomethingElse() {
    return 0;
}
