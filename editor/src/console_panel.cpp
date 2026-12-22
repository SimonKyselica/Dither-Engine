#include "console_panel.h"

#include <array>
#include <cstdio>
#include <string>

#include "imgui.h"

#include "project_panel.h"

using engine::LogLevel;

void DrawConsolePanel(Editor& editor) {
    if (!ImGui::Begin("Console")) {
        ImGui::End();
        return;
    }
    struct Kind {
        const char* name;
        ImVec4 color;
        bool shown = true;
    };
    // In the same order as LogLevel.
    static std::array<Kind, 3> kinds = {{
        {"Info", {0.85f, 0.85f, 0.85f, 1.0f}},
        {"Warnings", {1.0f, 0.8f, 0.3f, 1.0f}},
        {"Errors", {1.0f, 0.45f, 0.4f, 1.0f}},
    }};

    if (ImGui::Button("Clear")) {
        editor.console.Clear();
    }
    std::array<int, 3> counts{};
    for (const Console::Line& line : editor.console.Lines()) {
        counts[static_cast<std::size_t>(line.level)] += line.count;
    }
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        char label[64];
        // Everything after ### is not shown. It keeps the checkbox the same
        // while the number changes.
        std::snprintf(label, sizeof(label), "%s (%d)###%s", kinds[i].name, counts[i],
                      kinds[i].name);
        ImGui::SameLine();
        ImGui::Checkbox(label, &kinds[i].shown);
    }

    ImGui::BeginChild("lines", {}, ImGuiChildFlags_Borders);
    int id = 0;
    for (const Console::Line& line : editor.console.Lines()) {
        const Kind& kind = kinds[static_cast<std::size_t>(line.level)];
        if (!kind.shown) {
            continue;
        }
        const std::string text =
            line.count > 1 ? line.text + "  (" + std::to_string(line.count) + "x)" : line.text;
        ImGui::PushID(id++);
        ImGui::PushStyleColor(ImGuiCol_Text, kind.color);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (!line.file.empty() && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Double-click to open the file");
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                OpenInOwnProgram(line.file);
            }
        }
        if (ImGui::BeginPopupContextItem("line")) {
            if (ImGui::MenuItem("Copy")) {
                ImGui::SetClipboardText(line.text.c_str());
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    // Follow new lines, unless the user scrolled up to read something.
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}
