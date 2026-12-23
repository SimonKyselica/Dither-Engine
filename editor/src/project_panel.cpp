#include "project_panel.h"

#include <algorithm>
#include <string>
#include <system_error>
#include <utility>

#include "imgui.h"
#include "imgui_internal.h" // a drop target for the whole panel
#include "raylib.h"

#include "engine/files.h"
#include "engine/path_text.h"

#include "assets.h"
#include "drag_and_drop.h"
#include "objects.h"
#include "sounds.h"

namespace fs = std::filesystem;

using engine::AssetId;
using engine::FileKind;

namespace {

constexpr int kDeepestFolder = 8;
constexpr double kSecondsBetweenScans = 1.0;

std::vector<ProjectFile> ReadFolder(const fs::path& folder, int depth) {
    std::vector<ProjectFile> files;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end;
         entry.increment(error)) {
        const std::string name = engine::PathText(entry->path().filename());
        // Blender keeps the previous version of a file as .blend1.
        if (name.starts_with('.') || name.ends_with(".tmp") || name.ends_with(".import") ||
            name.ends_with(".blend1") || (depth == 0 && name == "build")) {
            continue;
        }
        std::error_code ignored;
        ProjectFile file{.path = entry->path(), .folder = entry->is_directory(ignored)};
        if (file.folder && depth < kDeepestFolder) {
            file.children = ReadFolder(file.path, depth + 1);
        }
        files.push_back(std::move(file));
    }
    std::sort(files.begin(), files.end(), [](const ProjectFile& a, const ProjectFile& b) {
        return a.folder != b.folder ? a.folder : a.path < b.path; // folders first
    });
    return files;
}

const char* HintFor(FileKind kind) {
    switch (kind) {
    case FileKind::Scene:
        return "Double-click to open this scene";
    case FileKind::Model:
    case FileKind::Prefab:
        return "Drag it into the Scene, or double-click to add it";
    case FileKind::Material:
    case FileKind::Picture:
        return "Drag it onto an object in the Scene";
    case FileKind::Sound:
        return "Double-click to listen, or drag it into the Scene";
    case FileKind::Other:
        break;
    }
    return "Double-click to open this file in its own program";
}

void OpenFile(Editor& editor, const fs::path& path, AssetId file, FileKind kind) {
    if (kind == FileKind::Scene) {
        AskToSaveBefore(editor, [path](Editor& e) { OpenScene(e, path); });
    } else if (kind == FileKind::Model || kind == FileKind::Prefab) {
        AddToScene(editor, file);
    } else if (kind == FileKind::Sound) {
        Listen(editor, file);
    } else if (kind != FileKind::Material) {
        OpenInOwnProgram(path);
    }
}

void DrawFile(Editor& editor, const fs::path& path, const std::string& name) {
    const AssetId file = editor.library.NameOf(path);
    const FileKind kind = engine::KindOfFile(name);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen |
                               ImGuiTreeNodeFlags_SpanAvailWidth;
    if (file == editor.selectedFile || path == editor.sceneFile) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    ImGui::TreeNodeEx(name.c_str(), flags);
    if (!ImGui::IsDragDropActive()) {
        ImGui::SetItemTooltip("%s", HintFor(kind));
    }
    DragFile(file);
    if (ImGui::BeginPopupContextItem()) {
        if ((kind == FileKind::Model || kind == FileKind::Prefab || kind == FileKind::Sound) &&
            ImGui::MenuItem("Add to the scene")) {
            AddToScene(editor, file);
        }
        const std::string scene = engine::AssetName(file);
        if (kind == FileKind::Scene &&
            ImGui::MenuItem("Start the project with this scene", nullptr,
                            editor.project.startScene == scene)) {
            editor.project.startScene = scene;
        }
        if (ImGui::MenuItem("Open in its own program")) {
            OpenInOwnProgram(path);
        }
        if (ImGui::MenuItem("Show in folder")) {
            OpenInOwnProgram(path.parent_path());
        }
        ImGui::EndPopup();
    }
    if (!ImGui::IsItemHovered()) {
        return;
    }
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        OpenFile(editor, path, file, kind);
    } else if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
               ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] == 1) {
        // Only when the button is released: dragging a file onto the Inspector
        // must not replace the object that is shown there.
        SelectFile(editor, file);
    }
}

void DrawFiles(Editor& editor, const std::vector<ProjectFile>& files) {
    for (const ProjectFile& file : files) {
        const std::string name = engine::PathText(file.path.filename());
        if (!file.folder) {
            DrawFile(editor, file.path, name);
        } else if (ImGui::TreeNodeEx(name.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth |
                                                       ImGuiTreeNodeFlags_DefaultOpen)) {
            DrawFiles(editor, file.children);
            ImGui::TreePop();
        }
    }
}

} // namespace

void OpenInOwnProgram(const fs::path& file) {
    OpenURL(engine::PathText(fs::path(file).make_preferred()).c_str());
}

bool IsScene(const fs::path& file) {
    return engine::KindOfFile(engine::PathText(file.filename())) == FileKind::Scene;
}

void ScanProject(Editor& editor) {
    const double now = ImGui::GetTime();
    if (now >= editor.nextProjectScan) {
        editor.projectFiles = ReadFolder(editor.projectFolder, 0);
        editor.codeOutdated = IsCodeOutdated(editor.projectFolder);
        editor.nextProjectScan = now + kSecondsBetweenScans;
    }
}

void DrawProjectPanel(Editor& editor) {
    engine::Entity toSave = engine::kNoEntity;
    if (ImGui::Begin("Project")) {
        DrawFiles(editor, editor.projectFiles);
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID)) {
            bool dropped = false;
            const engine::Entity dragged = AcceptEntity(dropped);
            if (dragged != engine::kNoEntity) {
                ImGui::GetWindowDrawList()->AddRect(
                    window->InnerRect.Min, window->InnerRect.Max,
                    ImGui::GetColorU32(ImGuiCol_DragDropTarget), 0.0f, 0, 2.0f);
                toSave = dropped ? dragged : engine::kNoEntity;
            }
            ImGui::EndDragDropTarget();
        }
    }
    ImGui::End();
    if (toSave != engine::kNoEntity) {
        MakePrefab(editor, toSave);
    }
}
