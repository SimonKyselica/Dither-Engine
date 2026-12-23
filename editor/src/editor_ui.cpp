#include "editor_ui.h"

#include <algorithm>

#include "imgui.h"
#include "imgui_internal.h" // DockBuilder, used for the default panel layout
#include "ImGuizmo.h"

#include "engine/animation.h"

#include "assets.h"
#include "console_panel.h"
#include "hierarchy_panel.h"
#include "input_panel.h"
#include "inspector_panel.h"
#include "look_panel.h"
#include "menu_bar.h"
#include "project_panel.h"
#include "projects.h"
#include "scene_panel.h"

using namespace engine;

namespace {

// Places the panels the first time. After that, ImGui remembers the user's own
// layout in a file.
void DrawDockSpace(Editor& editor) {
    // Change this name when the default layout changes. Otherwise ImGui keeps
    // using the layout it saved earlier, and new panels float around loose.
    const ImGuiID dockSpace = ImGui::GetID("MainDockSpace5");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (editor.resetLayout || !ImGui::DockBuilderGetNode(dockSpace)) {
        editor.resetLayout = false;
        ImGui::DockBuilderRemoveNode(dockSpace);
        ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockSpace, viewport->WorkSize);
        ImGuiID center = dockSpace;
        ImGuiID right =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.25f, nullptr, &center);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.24f, nullptr, &center);
        const ImGuiID left =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.22f, nullptr, &center);
        const ImGuiID rightBottom =
            ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.33f, nullptr, &right);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Environment", rightBottom);
        ImGui::DockBuilderDockWindow("Input", rightBottom);
        ImGui::DockBuilderDockWindow("PS1 look", rightBottom);
        ImGui::DockBuilderDockWindow("Project", bottom);
        ImGui::DockBuilderDockWindow("Console", bottom);
        ImGui::DockBuilderDockWindow("Scene", center);
        ImGui::DockBuilderDockWindow("Game", center);
        ImGui::DockBuilderFinish(dockSpace);
        if (editor.panelToFront.empty()) {
            editor.panelToFront = "Scene";
        }
    }
    ImGui::DockSpaceOverViewport(dockSpace, viewport);
}

// Turns finished changes into steps to undo.
void RecordEdits(Editor& editor) {
    // Nothing is being dragged or typed, so changes are complete.
    const bool finished = !ImGui::IsAnyItemActive() && !ImGuizmo::IsUsingAny();
    if (editor.fileEdit && finished) {
        FinishFileEdit(editor); // files are saved while playing, too
    }
    if (editor.playing) {
        editor.edited = false; // Stop undoes everything at once
        return;
    }
    if (!editor.edited) {
        editor.history.RememberSelection(editor.world, editor.selected);
    } else if (finished) {
        CommitEdits(editor);
    }
}

} // namespace

void UpdateGame(Editor& editor, float dt) {
    // After a pause, such as opening a menu, do not jump far ahead.
    dt = std::min(dt, 0.1f);
    editor.gameInput.Update(editor.input, editor.readControl, editor.playing, editor.gamePanel, dt);
    if (editor.playing) {
        editor.scripts->Update(dt);
    }
    UpdateAnimations(
        editor.world, [&editor](AssetId mesh) { return editor.library.FindSkeleton(mesh); },
        editor.playing || editor.animateScene ? dt : 0.0f, editor.project.look.AnimationRate());
    if (editor.playing) {
        editor.audio->Update(dt);
    } else {
        editor.speakers.Update(dt);
    }
}

void DrawEditor(Editor& editor) {
    ImGuizmo::BeginFrame();
    ScanProject(editor);
    UpdateProject(editor);
    UpdateAssets(editor);
    DrawMenuBar(editor);
    DrawDockSpace(editor);
    DrawHierarchyPanel(editor);
    DrawInspectorPanel(editor);
    DrawEnvironmentPanel(editor);
    DrawInputPanel(editor);
    DrawLookPanel(editor.project.look);
    DrawProjectPanel(editor);
    DrawConsolePanel(editor);
    DrawScenePanel(editor); // first, so that its tab is on the left
    DrawGamePanel(editor);
    DrawDialogs(editor);
    RecordEdits(editor);
    if (!editor.panelToFront.empty() &&
        ImGui::FindWindowByName(editor.panelToFront.c_str())) {
        ImGui::SetWindowFocus(editor.panelToFront.c_str());
        editor.panelToFront.clear();
    }
}
