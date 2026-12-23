#include "inspector_panel.h"

#include <cfloat>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

#include "imgui.h"
#include "imgui_stdlib.h"

#include "engine/animation.h"
#include "engine/component_types.h"
#include "engine/prefab.h"
#include "engine/script.h"

#include "assets.h"
#include "fields.h"
#include "file_view.h"
#include "objects.h"
#include "projects.h"
#include "sounds.h"

using namespace engine;

namespace {

// Some buttons replace the object that is being drawn, so they wait until the end.
using Later = std::function<void()>;

bool HasMesh(Editor& editor, Entity entity) {
    const auto* object = editor.world.TryGet<MeshRenderer>(entity);
    return object && editor.renderer.MeshBounds(object->mesh).has_value();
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
                if (type.name == "Collider") {
                    if (HasMesh(editor, editor.selected)) {
                        FitCollider(editor, editor.selected);
                    } else {
                        // There is nothing that it could follow.
                        editor.world.Get<Collider>(editor.selected).shape = Collider::Shape::Box;
                    }
                }
                editor.edited = true;
            }
        }
        ImGui::SeparatorText("Scripts");
        for (const ScriptType& type : editor.module.Scripts()) {
            Scripts* scripts = editor.world.TryGet<Scripts>(editor.selected);
            if (!(scripts && scripts->Find(type.name)) &&
                ImGui::MenuItem(Label(type.name).c_str())) {
                scripts = scripts ? scripts : &editor.world.Add<Scripts>(editor.selected);
                scripts->list.push_back({type.name, {}});
                editor.edited = true;
            }
        }
        if (ImGui::MenuItem("New script...")) {
            editor.dialog = Dialog::NewScript;
        }
        ImGui::EndPopup();
    }
}

// Tells which file the object was copied from, and what can be done about it.
void DrawPrefabRow(Editor& editor, Entity copy, bool found, Later& later) {
    const AssetId file = editor.world.Get<PrefabLink>(copy).source;
    const bool isModel = KindOfFile(AssetName(file)) == FileKind::Model;
    ImGui::TextWrapped("%s %s", copy == editor.selected ? "Copy of" : "Part of",
                       AssetName(file).c_str());
    if (!found) {
        ImGui::TextWrapped("The file is missing. Your changes are kept until it is back.");
    }
    if (found && !isModel) {
        if (ImGui::Button("Apply")) {
            later = [&editor, copy] { ApplyToPrefab(editor, copy); };
        }
        ImGui::SetItemTooltip("Saves the changes in the file. All other copies get them too.");
        ImGui::SameLine();
    }
    if (found) {
        if (ImGui::Button("Reset")) {
            later = [&editor, copy] {
                editor.selected = ResetToPrefab(editor.world, copy);
                editor.edited = true;
            };
        }
        ImGui::SetItemTooltip("Throws away everything you changed in this copy.");
        ImGui::SameLine();
    }
    if (ImGui::Button("Unpack")) {
        Unpack(editor.world, copy);
        editor.edited = true;
    }
    ImGui::SetItemTooltip("Makes this copy independent. It will not follow the file any more.");
    if (found) {
        ImGui::SameLine();
        if (ImGui::Button("Show file")) {
            later = [&editor, file] { SelectFile(editor, file); };
        }
    }
    ImGui::Separator();
}

void DrawMaterialButton(Editor& editor, const MeshRenderer& object, Later& later) {
    if (KindOfFile(AssetName(object.material)) == FileKind::Material) {
        if (ImGui::Button("Edit material")) {
            later = [&editor, file = object.material] { SelectFile(editor, file); };
        }
    } else if (ImGui::Button("New material")) {
        later = [&editor] { NewMaterialFor(editor, editor.selected); };
    }
    ImGui::SetItemTooltip("A material can be glass, glow, or be seen from both sides.");
}

void DrawColliderButton(Editor& editor, Entity entity) {
    const bool hasMesh = HasMesh(editor, entity);
    if (editor.world.Get<Collider>(entity).shape == Collider::Shape::Mesh) {
        if (!hasMesh) {
            ImGui::TextWrapped("This object has no mesh to follow. Choose another shape.");
        }
    } else if (hasMesh) {
        if (ImGui::Button("Fit to the mesh")) {
            FitCollider(editor, entity);
            editor.edited = true;
        }
        ImGui::SetItemTooltip("Makes the collider as large as the visible object.");
    }
}

void DrawAnimatorHelp(Editor& editor) {
    if (!SkeletonOf(editor.world, editor.selected,
                    [&editor](AssetId mesh) { return editor.library.FindSkeleton(mesh); })) {
        ImGui::TextWrapped("The model of this object has no animations.");
    } else if (!editor.playing) {
        if (ImGui::Checkbox("Animate the Scene", &editor.animateScene)) {
            RestartAnimations(editor);
        }
        ImGui::SetItemTooltip("Shows how everything moves, without playing the game.");
    }
}

void DrawScripts(Editor& editor, const std::optional<Original>& original, Later& later) {
    Scripts* scripts = editor.world.TryGet<Scripts>(editor.selected);
    if (!scripts) {
        return;
    }
    Scripts* before =
        original ? original->prefab->TryGet<Scripts>(original->entity) : nullptr;
    for (std::size_t i = 0; i < scripts->list.size();) {
        ScriptSlot& slot = scripts->list[i];
        const ScriptType* type = editor.module.FindScript(slot.type);
        Script* running = editor.scripts ? editor.scripts->Find(editor.selected, slot.type) : nullptr;
        ImGui::PushID(slot.type.c_str());
        bool keep = true;
        if (ImGui::CollapsingHeader(Label(slot.type).c_str(), &keep,
                                    ImGuiTreeNodeFlags_DefaultOpen)) {
            if (type && running) {
                // The values that the script has right now. Stop brings the old ones back.
                DrawFields(editor, type->fields, running);
            } else if (type) {
                const ScriptSlot* originalSlot = before ? before->Find(slot.type) : nullptr;
                editor.edited |= DrawFields(editor, type->savedFields, &slot, originalSlot);
            } else {
                ImGui::TextWrapped("%s", editor.build.IsRunning()
                                             ? "The code is being built..."
                                         : editor.module.IsLoaded()
                                             ? "The game code has no script with this name."
                                             : "Its values appear here once the code is built.");
            }
            if (ImGui::SmallButton("Open code")) {
                later = [&editor, name = slot.type] { OpenScriptFile(editor, name); };
            }
        }
        ImGui::PopID();
        if (keep) {
            ++i;
        } else {
            scripts->list.erase(scripts->list.begin() + static_cast<std::ptrdiff_t>(i));
            editor.edited = true;
        }
    }
}

void DrawObject(Editor& editor, Later& later) {
    World& world = editor.world;
    const Entity selected = editor.selected;
    ImGui::SetNextItemWidth(-FLT_MIN); // the full width
    editor.edited |= ImGui::InputText("##name", &world.Get<Name>(selected).value);

    const auto original = FindOriginal(world, selected);
    if (original) {
        DrawPrefabRow(editor, original->copy, true, later);
    } else if (world.Get<PrefabLink>(selected).source != AssetId::None) {
        DrawPrefabRow(editor, selected, false, later);
    }

    for (const ComponentType& type : ComponentTypes()) {
        void* component = type.find(world, selected);
        if (!component) {
            continue;
        }
        // Every copy has its own place, so that is no difference worth showing.
        const bool isPlace = original && original->copy == selected && type.name == "Transform";
        const void* originalComponent =
            original && !isPlace ? type.find(*original->prefab, original->entity) : nullptr;
        ImGui::PushID(type.name.c_str());
        bool keep = true; // becomes false when the user clicks the cross
        if (ImGui::CollapsingHeader(Label(type.name).c_str(), type.removable ? &keep : nullptr,
                                    ImGuiTreeNodeFlags_DefaultOpen)) {
            editor.edited |= DrawFields(editor, type.fields, component, originalComponent);
            if (type.name == "MeshRenderer") {
                DrawMaterialButton(editor, world.Get<MeshRenderer>(selected), later);
            } else if (type.name == "Collider") {
                DrawColliderButton(editor, selected);
            } else if (type.name == "Animator") {
                DrawAnimatorHelp(editor);
            } else if (type.name == "Sound") {
                const Sound& sound = world.Get<Sound>(selected);
                DrawListenButton(editor, sound.file,
                                 {sound.volume, sound.volume, sound.pitch, sound.loop, true});
            }
        }
        ImGui::PopID();
        if (!keep) {
            type.remove(world, selected);
            editor.edited = true;
        }
    }
    DrawScripts(editor, original, later);
    DrawAddComponent(editor);
}

} // namespace

void DrawInspectorPanel(Editor& editor) {
    Later later;
    const bool hasObject = editor.world.IsValid(editor.selected);
    if (hasObject) {
        editor.selectedFile = AssetId::None;
    }
    if (ImGui::Begin("Inspector")) {
        if (hasObject) {
            DrawObject(editor, later);
        } else if (editor.selectedFile != AssetId::None) {
            DrawFileView(editor);
        } else {
            ImGui::TextWrapped("Select an object in the Scene or the Hierarchy, or a file in "
                               "Project.");
        }
    }
    ImGui::End();
    if (later) {
        later();
    }
}

void DrawEnvironmentPanel(Editor& editor) {
    if (ImGui::Begin("Environment")) {
        editor.edited |= DrawFields(editor, EnvironmentFields(), &editor.world.environment);
    }
    ImGui::End();
}
