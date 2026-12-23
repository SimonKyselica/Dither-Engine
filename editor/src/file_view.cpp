#include "file_view.h"

#include <algorithm>
#include <string>
#include <utility>

#include "imgui.h"

#include "engine/component_types.h"
#include "engine/files.h"
#include "engine/path_text.h"

#include "fields.h"
#include "objects.h"
#include "sounds.h"

using namespace engine;

namespace {

// Notes a change that is still going on. FinishFileEdit writes it to the file
// when the mouse button or text field is released.
void EditFile(Editor& editor, const std::filesystem::path& file, std::string text) {
    if (!editor.fileEdit) {
        editor.fileEdit = {.file = file, .asset = editor.selectedFile,
                           .before = ReadWholeFile(file), .after = {}};
    }
    editor.fileEdit->after = std::move(text);
}

void DrawPicture(Editor& editor, AssetId picture) {
    editor.library.Load(picture);
    const Renderer::TextureInfo info = editor.renderer.FindTexture(picture, editor.project.look);
    if (info.handle == 0) {
        ImGui::TextWrapped("This picture cannot be read. The Console says why.");
        return;
    }
    const auto width = static_cast<float>(info.width);
    const auto height = static_cast<float>(info.height);
    const float scale =
        std::min(ImGui::GetContentRegionAvail().x, 220.0f) / std::max(width, height);
    ImGui::Image(static_cast<ImTextureID>(info.handle), {width * scale, height * scale});
    ImGui::TextDisabled("%d x %d pixels", info.width, info.height);
    if (editor.project.look.smallTextures) {
        ImGui::TextWrapped("Shown as in the game, with at most %d pixels and %d colours.",
                           editor.project.look.textureSize, editor.project.look.textureColors);
    }
}

void DrawMaterial(Editor& editor) {
    const AssetId id = editor.selectedFile;
    editor.library.Load(id);
    const Material* saved = editor.renderer.FindMaterial(id);
    if (!saved) {
        ImGui::TextWrapped("This material cannot be read. The Console says why.");
        return;
    }
    ImGui::TextWrapped("Changes everything that uses this material.");
    ImGui::Spacing();
    Material material = *saved;
    if (DrawFields(editor, MaterialFields(), &material)) {
        editor.renderer.SetMaterial(id, material); // visible while you drag
        EditFile(editor, editor.library.PathOf(id), FieldsToText(MaterialFields(), &material));
    }
    if (material.texture != AssetId::None) {
        ImGui::Spacing();
        DrawPicture(editor, material.texture);
    }
}

void DrawAddToScene(Editor& editor) {
    if (ImGui::Button("Add to the scene")) {
        AddToScene(editor, editor.selectedFile);
    }
    ImGui::SetItemTooltip("Or drag the file from Project into the Scene.");
}

void DrawModel(Editor& editor) {
    const auto* info = editor.library.InfoAbout(editor.selectedFile);
    if (!info) {
        ImGui::TextWrapped("This model cannot be read. The Console says why.");
        return;
    }
    ImGui::Text("%d objects, %d triangles", info->objects, info->triangles);
    ImGui::TextDisabled("%d materials, %d pictures inside", info->materials, info->pictures);
    DrawAddToScene(editor);
    if (!info->animations.empty() &&
        ImGui::CollapsingHeader("Animations", ImGuiTreeNodeFlags_DefaultOpen)) {
        for (const auto& [name, length] : info->animations) {
            ImGui::BulletText("%s, %.2f seconds", name.c_str(), static_cast<double>(length));
        }
    }
    if (!ImGui::CollapsingHeader("Import", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ModelSettings settings = info->settings;
    if (editor.fileEdit) {
        FieldsFromText(editor.fileEdit->after, ModelSettingsFields(), &settings);
    }
    if (DrawFields(editor, ModelSettingsFields(), &settings)) {
        EditFile(editor, editor.library.SettingsFileOf(editor.selectedFile),
                 FieldsToText(ModelSettingsFields(), &settings));
    }
    ImGui::TextWrapped("Longest edge cuts large triangles into smaller ones, so that light and "
                       "textures look right on big walls and floors. 0 turns it off.");
    ImGui::Spacing();
    ImGui::TextWrapped("Turn 180 is for characters that walk backwards, because they look at you "
                       "in the Front view of Blender.");
}

void DrawSound(Editor& editor) {
    const float length = editor.speakers.LengthOf(editor.selectedFile);
    if (length <= 0.0f) {
        ImGui::TextWrapped("This sound cannot be read. The Console says why.");
        return;
    }
    ImGui::Text("%.2f seconds", static_cast<double>(length));
    DrawListenButton(editor, editor.selectedFile);
    ImGui::SameLine();
    DrawAddToScene(editor);
    ImGui::Spacing();
    ImGui::TextWrapped("In a script:\nPlaySound(\"%s\");", AssetName(editor.selectedFile).c_str());
    ImGui::Spacing();
    ImGui::TextWrapped("For music, choose it in the Environment panel.");
}

} // namespace

void DrawFileView(Editor& editor) {
    const AssetId file = editor.selectedFile;
    const std::string name = AssetName(file); // a copy, because names can be added meanwhile
    ImGui::TextWrapped("%s", name.c_str());
    ImGui::Separator();
    ImGui::PushID(name.c_str());
    switch (KindOfFile(name)) {
    case FileKind::Picture:
        DrawPicture(editor, file);
        break;
    case FileKind::Material:
        DrawMaterial(editor);
        break;
    case FileKind::Model:
        DrawModel(editor);
        break;
    case FileKind::Prefab:
        DrawAddToScene(editor);
        ImGui::TextWrapped("To change it, change a copy in the scene and click Apply.");
        break;
    case FileKind::Sound:
        DrawSound(editor);
        break;
    case FileKind::Scene:
    case FileKind::Other:
        ImGui::TextDisabled("Double-click it in Project to open it.");
        break;
    }
    ImGui::PopID();
}
