#pragma once

#include <string>
#include <vector>

#include "imgui.h"

// Lets automatic tests find a button by its label instead of by its position.
// ImGui reports every item it draws, but only after StartRecordingItems.
struct UiItem {
    std::string window;
    std::string label;
    ImVec2 low;
    ImVec2 high;
};

void StartRecordingItems();

// Everything drawn since the last call.
std::vector<UiItem> TakeRecordedItems();
