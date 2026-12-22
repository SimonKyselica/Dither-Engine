#include "input_panel.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "imgui.h"
#include "imgui_stdlib.h"

using engine::ControlId;
using engine::ControlKind;
using engine::InputAction;
using engine::InputBinding;

namespace {

// What the user is pressing right now, for choosing a key by pressing it.
std::optional<ControlId> PressedControl(const Editor& editor) {
    const auto count = static_cast<ControlId>(engine::ControlNames().size());
    for (ControlId id = 0; id < count; ++id) {
        if (engine::KindOfControl(id) != ControlKind::MouseMovement &&
            std::abs(editor.readControl(id)) > 0.7f) {
            return id;
        }
    }
    return std::nullopt;
}

bool DrawControlList(ControlId& control) {
    bool changed = false;
    const auto& names = engine::ControlNames();
    if (ImGui::BeginCombo("##control", names[static_cast<std::size_t>(control)].c_str())) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto id = static_cast<ControlId>(i);
            if (ImGui::Selectable(names[i].c_str(), id == control)) {
                control = id;
                changed = true;
            }
            if (id == control && ImGui::IsWindowAppearing()) {
                ImGui::SetScrollHereY();
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// A row with one key. Returns false if it should be removed.
bool DrawBinding(InputBinding& binding) {
    const float remove = ImGui::GetFrameHeight();
    const float space = ImGui::GetStyle().ItemInnerSpacing.x;
    const float width = ImGui::GetContentRegionAvail().x - remove - space * 2;
    ImGui::SetNextItemWidth(width * 0.65f);
    DrawControlList(binding.control);
    ImGui::SameLine(0, space);
    ImGui::SetNextItemWidth(width * 0.35f);
    ImGui::DragFloat("##amount", &binding.amount, 0.01f, -1000.0f, 1000.0f, "%.2f");
    ImGui::SetItemTooltip("What this key adds to the value of the action.\n"
                          "Use -1 for the opposite direction.");
    ImGui::SameLine(0, space);
    const bool keep = !ImGui::Button("x", {remove, 0});
    ImGui::SetItemTooltip("Remove this key");
    return keep;
}

// Waits for a key after "Add a key" was clicked.
void Listen(Editor& editor, InputAction& action) {
    InputListening& listening = editor.listening;
    ImGui::TextUnformatted("Press a key, or move a stick...");
    ImGui::SameLine();
    if (ImGui::SmallButton("Cancel")) {
        listening = {};
        return;
    }
    const auto pressed = PressedControl(editor);
    if (!pressed) {
        listening.ready = true; // the click on the button itself is over
    } else if (listening.ready && !ImGui::IsAnyItemHovered()) {
        const bool known =
            std::any_of(action.bindings.begin(), action.bindings.end(),
                        [&](const InputBinding& binding) { return binding.control == *pressed; });
        if (!known) {
            action.bindings.push_back({*pressed, 1.0f});
        }
        listening = {};
    }
}

// Returns false if the action should be removed.
bool DrawAction(Editor& editor, InputAction& action, int index) {
    // Everything after ### keeps the row open while the name changes.
    std::string label = action.name;
    if (editor.playing) {
        char value[32];
        std::snprintf(value, sizeof(value), "   %.2f",
                      static_cast<double>(editor.input.Value(action.name)));
        label += value;
    }
    if (!ImGui::TreeNodeEx((label + "###action").c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
        return true;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##name", &action.name);
    ImGui::SetItemTooltip("Scripts ask for this name: input().Pressed(\"%s\")",
                          action.name.c_str());
    for (std::size_t i = 0; i < action.bindings.size();) {
        ImGui::PushID(static_cast<int>(i));
        const bool keep = DrawBinding(action.bindings[i]);
        ImGui::PopID();
        if (keep) {
            ++i;
        } else {
            action.bindings.erase(action.bindings.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    bool keep = true;
    if (editor.listening.action == index) {
        Listen(editor, action);
    } else {
        if (ImGui::Button("Add a key")) {
            editor.listening = {.action = index, .ready = false};
        }
        ImGui::SameLine();
        if (ImGui::Button("Add the mouse")) {
            action.bindings.push_back({engine::FindControl("Mouse X").value_or(0), 0.1f});
        }
        ImGui::SameLine();
        keep = !ImGui::Button("Delete action");
    }
    ImGui::TreePop();
    return keep;
}

std::string FreeName(const std::vector<InputAction>& actions) {
    for (int number = 1;; ++number) {
        const std::string name = number > 1 ? "New action " + std::to_string(number) : "New action";
        if (std::none_of(actions.begin(), actions.end(),
                         [&](const InputAction& action) { return action.name == name; })) {
            return name;
        }
    }
}

} // namespace

void DrawInputPanel(Editor& editor) {
    if (!ImGui::Begin("Input")) {
        editor.listening = {};
        ImGui::End();
        return;
    }
    std::vector<InputAction>& actions = editor.project.input;
    for (std::size_t i = 0; i < actions.size();) {
        ImGui::PushID(static_cast<int>(i));
        const bool keep = DrawAction(editor, actions[i], static_cast<int>(i));
        ImGui::PopID();
        if (keep) {
            ++i;
        } else {
            actions.erase(actions.begin() + static_cast<std::ptrdiff_t>(i));
            editor.listening = {};
        }
    }
    if (ImGui::Button("New action")) {
        actions.push_back({FreeName(actions), {}});
    }
    if (editor.input.actions != actions) {
        editor.input.actions = actions; // works at once, also while playing
    }
    ImGui::End();
}
