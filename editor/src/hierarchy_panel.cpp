#include "hierarchy_panel.h"

#include "imgui.h"

using engine::Entity;
using engine::kNoEntity;

namespace {

// Changing the tree while it is being drawn is not safe, so the panel notes what
// was clicked and does it at the end.
struct Clicked {
    bool create = false;
    Entity parentOfNew = kNoEntity;
    Entity destroy = kNoEntity;
};

void DrawEntity(Editor& editor, Entity entity, Clicked& clicked) {
    const auto& children = editor.world.Children(entity);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (entity == editor.selected) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    const std::string& name = editor.world.Get<engine::Name>(entity).value;
    const bool open = ImGui::TreeNodeEx("entity", flags, "%s", name.c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        editor.selected = entity;
    }
    if (ImGui::BeginPopupContextItem()) {
        editor.selected = entity;
        if (ImGui::MenuItem("Add child")) {
            clicked.create = true;
            clicked.parentOfNew = entity;
        }
        if (ImGui::MenuItem("Delete")) {
            clicked.destroy = entity;
        }
        ImGui::EndPopup();
    }
    if (open) {
        for (std::size_t i = 0; i < children.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            DrawEntity(editor, children[i], clicked);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
}

} // namespace

void DrawHierarchyPanel(Editor& editor) {
    Clicked clicked;
    ImGui::Begin("Hierarchy");
    if (ImGui::Button("Add entity")) {
        clicked.create = true;
    }
    const auto& roots = editor.world.Roots();
    for (std::size_t i = 0; i < roots.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        DrawEntity(editor, roots[i], clicked);
        ImGui::PopID();
    }
    ImGui::End();

    if (clicked.create) {
        editor.selected = editor.world.CreateEntity("Entity", clicked.parentOfNew);
    }
    if (clicked.destroy != kNoEntity) {
        editor.world.DestroyEntity(clicked.destroy);
    }
}
