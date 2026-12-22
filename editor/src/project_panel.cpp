#include "project_panel.h"

#include <algorithm>
#include <string>
#include <system_error>

#include "imgui.h"
#include "raylib.h"

#include "engine/path_text.h"

namespace fs = std::filesystem;

namespace {

constexpr int kDeepestFolder = 8;
constexpr double kSecondsBetweenScans = 1.0;

std::vector<ProjectFile> ReadFolder(const fs::path& folder, int depth) {
    std::vector<ProjectFile> files;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error), end; !error && entry != end;
         entry.increment(error)) {
        const std::string name = engine::PathText(entry->path().filename());
        if (name.starts_with('.') || name.ends_with(".tmp")) {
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

void DrawFiles(Editor& editor, const std::vector<ProjectFile>& files) {
    for (const ProjectFile& file : files) {
        const std::string name = engine::PathText(file.path.filename());
        if (file.folder) {
            if (ImGui::TreeNodeEx(name.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth |
                                                    ImGuiTreeNodeFlags_DefaultOpen)) {
                DrawFiles(editor, file.children);
                ImGui::TreePop();
            }
            continue;
        }
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen |
                                   ImGuiTreeNodeFlags_SpanAvailWidth;
        const bool scene = IsScene(file.path);
        if (scene && file.path == editor.sceneFile) {
            flags |= ImGuiTreeNodeFlags_Selected;
        }
        ImGui::TreeNodeEx(name.c_str(), flags);
        ImGui::SetItemTooltip(scene ? "Double-click to open this scene"
                                    : "Double-click to open this file in its own program");
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            if (scene) {
                AskToSaveBefore(editor,
                                [path = file.path](Editor& e) { OpenScene(e, path); });
            } else {
                OpenURL(engine::PathText(fs::path(file.path).make_preferred()).c_str());
            }
        }
    }
}

} // namespace

bool IsScene(const fs::path& file) {
    return file.extension() == ".scene";
}

void ScanProject(Editor& editor) {
    const double now = ImGui::GetTime();
    if (now >= editor.nextProjectScan) {
        editor.projectFiles = ReadFolder(editor.projectFolder, 0);
        editor.nextProjectScan = now + kSecondsBetweenScans;
    }
}

void DrawProjectPanel(Editor& editor) {
    if (ImGui::Begin("Project")) {
        DrawFiles(editor, editor.projectFiles);
    }
    ImGui::End();
}
