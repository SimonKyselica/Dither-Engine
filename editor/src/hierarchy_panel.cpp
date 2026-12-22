#include "hierarchy_panel.h"

#include <algorithm>
#include <functional>

#include "imgui.h"

#include "assets.h"
#include "drag_and_drop.h"
#include "objects.h"
#include "place_in_tree.h"

using engine::AssetId;
using engine::Entity;
using engine::FileKind;
using engine::kNoEntity;

namespace {

constexpr ImVec4 kPrefabColor{0.55f, 0.78f, 1.0f, 1.0f};

// Changing the tree while it is being drawn is not safe, so the panel notes what
// to do and does it at the end.
using Later = std::function<void()>;

bool IsBelow(const engine::World& world, Entity entity, Entity parent) {
    while (world.IsValid(entity)) {
        entity = world.Parent(entity);
        if (entity == parent && entity != kNoEntity) {
            return true;
        }
    }
    return false;
}

void Move(Editor& editor, Entity entity, Entity parent, Entity before) {
    if (parent == editor.world.Parent(entity) && parent != kNoEntity &&
        !editor.world.Get<engine::PrefabLink>(entity).key.empty()) {
        editor.message = "The order inside a copy comes from its file.";
        return;
    }
    if (editor.world.SetParentInPlace(entity, parent, before)) {
        editor.selected = entity;
        editor.revealSelected = true;
        editor.edited = true;
    }
}

Entity NextSibling(const engine::World& world, Entity entity) {
    const auto& siblings = ChildrenOf(world, world.Parent(entity));
    const auto next = std::find(siblings.begin(), siblings.end(), entity) + 1;
    return next != siblings.end() ? *next : kNoEntity;
}

// Dropping on the edge of a row puts the entity between the rows, and dropping on
// the middle makes it a child.
void AcceptDrop(Editor& editor, Entity entity, bool open, Later& later) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    bool dropped = false;
    const Entity dragged = AcceptEntity(dropped);
    if (dragged != kNoEntity) {
        const ImVec2 low = ImGui::GetItemRectMin();
        const ImVec2 high = ImGui::GetItemRectMax();
        const float where = (ImGui::GetMousePos().y - low.y) / (high.y - low.y);
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_DragDropTarget);
        ImDrawList& list = *ImGui::GetWindowDrawList();

        Entity parent = editor.world.Parent(entity);
        Entity before = kNoEntity;
        if (where < 0.25f) {
            before = entity;
            list.AddLine(low, {high.x, low.y}, color, 2.0f);
        } else if (where > 0.75f && !open) {
            before = NextSibling(editor.world, entity);
            list.AddLine({low.x, high.y}, high, color, 2.0f);
        } else {
            parent = entity;
            list.AddRect(low, high, color, 0.0f, 0, 2.0f);
        }
        if (dropped) {
            later = [&editor, dragged, parent, before] { Move(editor, dragged, parent, before); };
        }
    }
    bool fileDropped = false;
    if (const AssetId file = AcceptFile({FileKind::Model, FileKind::Prefab}, fileDropped);
        fileDropped) {
        later = [&editor, file, entity] { AddToScene(editor, file, entity); };
    } else if (const AssetId look =
                   AcceptFile({FileKind::Material, FileKind::Picture}, fileDropped);
               fileDropped) {
        SetMaterialOf(editor, entity, look);
    }
    ImGui::EndDragDropTarget();
}

// Parts of a model or prefab are blue. `partOfCopy` tells whether the parent is one.
void DrawEntity(Editor& editor, Entity entity, bool partOfCopy, Later& later) {
    const auto& children = editor.world.Children(entity);
    const auto& link = editor.world.Get<engine::PrefabLink>(entity);
    partOfCopy = link.source != AssetId::None || (partOfCopy && !link.key.empty());
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (entity == editor.selected) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    if (editor.revealSelected && IsBelow(editor.world, editor.selected, entity)) {
        ImGui::SetNextItemOpen(true);
    }
    const std::string& name = editor.world.Get<engine::Name>(entity).value;
    ImGui::PushStyleColor(ImGuiCol_Text, partOfCopy ? kPrefabColor
                                                    : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    const bool open = ImGui::TreeNodeEx("entity", flags, "%s", name.c_str());
    ImGui::PopStyleColor();
    if (editor.revealSelected && entity == editor.selected && !ImGui::IsItemVisible()) {
        ImGui::SetScrollHereY();
    }
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        editor.selected = entity;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        LookAtSelected(editor);
    }
    DragEntity(editor.world, entity);
    AcceptDrop(editor, entity, open, later);

    if (ImGui::BeginPopupContextItem()) {
        editor.selected = entity;
        if (ImGui::MenuItem("Look at (F)")) {
            LookAtSelected(editor);
        }
        if (ImGui::MenuItem("Duplicate")) {
            later = [&editor] { DuplicateSelected(editor); };
        }
        if (ImGui::MenuItem("Delete")) {
            later = [&editor] { DeleteSelected(editor); };
        }
        if (ImGui::MenuItem("Save as a prefab", nullptr, false, !editor.playing)) {
            later = [&editor, entity] { MakePrefab(editor, entity); };
        }
        ImGui::SetItemTooltip("Saves this object in a file, to use it again anywhere.\n"
                              "You can also drag it into the Project panel.");
        ImGui::Separator();
        if (ImGui::BeginMenu("Add child")) {
            // Adding is safe here: the lists that are being drawn are read again
            // for every row.
            DrawCreateMenu(editor, entity);
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
    if (open) {
        // Ask for the list every time, because "Add child" may just have grown it.
        for (std::size_t i = 0; i < editor.world.Children(entity).size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            DrawEntity(editor, editor.world.Children(entity)[i], partOfCopy, later);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
}

} // namespace

void DrawHierarchyPanel(Editor& editor) {
    if (!ImGui::Begin("Hierarchy")) {
        ImGui::End();
        return;
    }
    HandleObjectKeys(editor);
    if (ImGui::Button("Create")) {
        ImGui::OpenPopup("create");
    }
    if (ImGui::BeginPopup("create")) {
        DrawCreateMenu(editor, kNoEntity);
        ImGui::EndPopup();
    }

    Later later;
    const bool revealing = editor.revealSelected;
    for (std::size_t i = 0; i < editor.world.Roots().size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        DrawEntity(editor, editor.world.Roots()[i], false, later);
        ImGui::PopID();
    }
    if (revealing) {
        editor.revealSelected = false;
    }

    // The empty space below the tree. Dropping here moves to the top level.
    const ImVec2 space = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("empty space", {std::max(space.x, 1.0f), std::max(space.y, 20.0f)});
    if (ImGui::IsItemClicked()) {
        editor.selected = kNoEntity;
    }
    if (ImGui::BeginDragDropTarget()) {
        bool dropped = false;
        const Entity dragged = AcceptEntity(dropped);
        if (dropped) {
            later = [&editor, dragged] { Move(editor, dragged, kNoEntity, kNoEntity); };
        }
        bool fileDropped = false;
        const AssetId file = AcceptFile({FileKind::Model, FileKind::Prefab}, fileDropped);
        if (fileDropped) {
            later = [&editor, file] { AddToScene(editor, file); };
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::End();
    if (later) {
        later();
    }
}
