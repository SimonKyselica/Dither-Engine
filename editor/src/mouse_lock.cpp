#include "mouse_lock.h"

#include "imgui.h"

namespace {
constexpr ImGuiConfigFlags kNoMouse =
    ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
}

void MouseLock::Lock() {
    if (!IsLocked()) {
        lock_.Lock();
        ImGui::GetIO().ConfigFlags |= kNoMouse;
    }
}

void MouseLock::Unlock() {
    if (IsLocked()) {
        lock_.Unlock();
        ImGui::GetIO().ConfigFlags &= ~kNoMouse;
    }
}
