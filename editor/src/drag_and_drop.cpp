#include "drag_and_drop.h"

#include <algorithm>

#include "imgui.h"

using namespace engine;

namespace {

constexpr const char* kEntity = "ENTITY";
constexpr const char* kFile = "FILE";

} // namespace

void DragEntity(const World& world, Entity entity) {
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kEntity, &entity, sizeof(entity));
        ImGui::TextUnformatted(world.Get<Name>(entity).value.c_str());
        ImGui::EndDragDropSource();
    }
}

void DragFile(AssetId file) {
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kFile, &file, sizeof(file));
        ImGui::TextUnformatted(AssetName(file).c_str());
        ImGui::EndDragDropSource();
    }
}

Entity AcceptEntity(bool& dropped) {
    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
        kEntity,
        ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
    if (!payload) {
        return kNoEntity;
    }
    dropped = payload->IsDelivery();
    return *static_cast<const Entity*>(payload->Data);
}

AssetId AcceptFile(std::initializer_list<FileKind> kinds, bool& dropped) {
    // Look first, so that the target lights up only for files it can use.
    const ImGuiPayload* payload = ImGui::GetDragDropPayload();
    if (!payload || !payload->IsDataType(kFile)) {
        return AssetId::None;
    }
    const AssetId file = *static_cast<const AssetId*>(payload->Data);
    if (std::find(kinds.begin(), kinds.end(), KindOfFile(AssetName(file))) == kinds.end()) {
        return AssetId::None;
    }
    payload = ImGui::AcceptDragDropPayload(kFile, ImGuiDragDropFlags_AcceptBeforeDelivery);
    if (!payload) {
        return AssetId::None;
    }
    dropped = payload->IsDelivery();
    return file;
}
