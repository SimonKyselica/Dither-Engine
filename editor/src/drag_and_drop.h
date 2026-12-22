#pragma once

#include <initializer_list>

#include "engine/files.h"
#include "engine/world.h"

// Objects and files that are dragged from one panel to another.

// Call right after drawing the thing that can be dragged.
void DragEntity(const engine::World& world, engine::Entity entity);
void DragFile(engine::AssetId file);

// Call between ImGui::BeginDragDropTarget and EndDragDropTarget. They return what
// is held over the last item, or None. `dropped` becomes true when the mouse
// button is released.
engine::Entity AcceptEntity(bool& dropped);
engine::AssetId AcceptFile(std::initializer_list<engine::FileKind> kinds, bool& dropped);
