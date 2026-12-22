#include "ui_test_hooks.h"

#include <utility>

#include "imgui_internal.h"

static std::vector<UiItem> recordedItems;

void StartRecordingItems() {
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
}

std::vector<UiItem> TakeRecordedItems() {
    return std::exchange(recordedItems, {});
}

// ImGui calls these functions by name when it is built with
// IMGUI_ENABLE_TEST_ENGINE. In the normal editor they are never reached.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext*, ImGuiID, const ImRect&,
                                 const ImGuiLastItemData*) {}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext* context, ImGuiID id, const char* label,
                                  ImGuiItemStatusFlags) {
    const ImGuiLastItemData& item = context->LastItemData;
    if (item.ID == id && context->CurrentWindow) {
        recordedItems.push_back({context->CurrentWindow->RootWindow->Name, label ? label : "",
                                 item.Rect.Min, item.Rect.Max});
    }
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) {
    return nullptr;
}
