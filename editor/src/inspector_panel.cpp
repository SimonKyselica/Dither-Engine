#include "inspector_panel.h"

#include <cctype>
#include <cfloat>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_stdlib.h"

#include "engine/component_types.h"

using namespace engine;

namespace {

// Turns a name from the code into a label: "fogStart" becomes "Fog start".
std::string Label(const std::string& name) {
    std::string label;
    for (const char letter : name) {
        const auto code = static_cast<unsigned char>(letter);
        if (label.empty()) {
            label += static_cast<char>(std::toupper(code));
        } else if (std::isupper(code)) {
            label += ' ';
            label += static_cast<char>(std::tolower(code));
        } else {
            label += letter;
        }
    }
    return label;
}

// A list of the loaded meshes or textures.
bool DrawAssetCombo(const char* label, AssetId& value, const Renderer& renderer, bool meshes) {
    const auto isLoaded = [&](AssetId id) {
        return meshes ? renderer.HasMesh(id) : renderer.HasTexture(id);
    };
    std::string current = value == AssetId::None ? "None" : AssetName(value);
    if (value != AssetId::None && !isLoaded(value)) {
        current += " (missing)";
    }
    bool changed = false;
    if (ImGui::BeginCombo(label, current.c_str())) {
        for (std::size_t i = 0; i < AssetIdLimit(); ++i) {
            const auto id = static_cast<AssetId>(i);
            if (id != AssetId::None && !isLoaded(id)) {
                continue;
            }
            const char* name = id == AssetId::None ? "None" : AssetName(id).c_str();
            if (ImGui::Selectable(name, id == value)) {
                value = id;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// Returns true if the user changed the value.
bool DrawField(const Field& field, void* object, const Renderer& renderer) {
    const std::string label = Label(field.name);
    FieldValue value = field.get(object);
    bool changed = false;
    switch (field.kind) {
    case FieldKind::Bool:
        changed = ImGui::Checkbox(label.c_str(), &std::get<bool>(value));
        break;
    case FieldKind::Float:
        changed = ImGui::DragFloat(label.c_str(), &std::get<float>(value), field.dragSpeed,
                                   field.minimum, field.maximum, "%.3f",
                                   ImGuiSliderFlags_ClampOnInput);
        break;
    case FieldKind::Vector:
        changed = ImGui::DragFloat3(label.c_str(), &std::get<Vec3>(value).x, field.dragSpeed);
        break;
    case FieldKind::Color:
        changed = ImGui::ColorEdit3(label.c_str(), &std::get<Vec3>(value).x);
        break;
    case FieldKind::Choice: {
        int& choice = std::get<int>(value);
        if (ImGui::BeginCombo(label.c_str(),
                              field.choices[static_cast<std::size_t>(choice)].c_str())) {
            for (std::size_t i = 0; i < field.choices.size(); ++i) {
                const int index = static_cast<int>(i);
                if (ImGui::Selectable(field.choices[i].c_str(), index == choice)) {
                    choice = index;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        break;
    }
    case FieldKind::Mesh:
    case FieldKind::Texture:
        changed = DrawAssetCombo(label.c_str(), std::get<AssetId>(value), renderer,
                                 field.kind == FieldKind::Mesh);
        break;
    }
    if (changed) {
        field.set(object, value);
    }
    return changed;
}

void DrawFields(Editor& editor, const std::vector<Field>& fields, void* object) {
    ImGui::PushItemWidth(-110.0f); // leaves room for the labels
    for (const Field& field : fields) {
        editor.edited |= DrawField(field, object, editor.renderer);
    }
    ImGui::PopItemWidth();
}

void DrawAddComponent(Editor& editor) {
    if (ImGui::Button("Add component")) {
        ImGui::OpenPopup("add component");
    }
    if (ImGui::BeginPopup("add component")) {
        for (const ComponentType& type : ComponentTypes()) {
            if (!type.find(editor.world, editor.selected) &&
                ImGui::MenuItem(Label(type.name).c_str())) {
                type.add(editor.world, editor.selected);
                editor.edited = true;
            }
        }
        ImGui::EndPopup();
    }
}

} // namespace

void DrawInspectorPanel(Editor& editor) {
    if (!ImGui::Begin("Inspector")) {
        ImGui::End();
        return;
    }
    if (!editor.world.IsValid(editor.selected)) {
        ImGui::TextWrapped("Select an object in the Scene or the Hierarchy.");
        ImGui::End();
        return;
    }

    ImGui::SetNextItemWidth(-FLT_MIN); // the full width
    editor.edited |= ImGui::InputText("##name", &editor.world.Get<Name>(editor.selected).value);
    for (const ComponentType& type : ComponentTypes()) {
        void* component = type.find(editor.world, editor.selected);
        if (!component) {
            continue;
        }
        ImGui::PushID(type.name.c_str());
        bool keep = true; // becomes false when the user clicks the cross
        if (ImGui::CollapsingHeader(Label(type.name).c_str(), type.removable ? &keep : nullptr,
                                    ImGuiTreeNodeFlags_DefaultOpen)) {
            DrawFields(editor, type.fields, component);
        }
        ImGui::PopID();
        if (!keep) {
            type.remove(editor.world, editor.selected);
            editor.edited = true;
        }
    }
    DrawAddComponent(editor);
    ImGui::End();
}

void DrawEnvironmentPanel(Editor& editor) {
    if (ImGui::Begin("Environment")) {
        DrawFields(editor, EnvironmentFields(), &editor.world.environment);
    }
    ImGui::End();
}
