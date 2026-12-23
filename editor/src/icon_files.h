#pragma once

#include <string>

#include "engine/image.h"

// Both systems want the picture of a program in several sizes, in one file of a
// format that nothing else uses. Any picture works: it is made square first.

std::string MacIcon(const engine::ImageData& picture);     // the contents of an .icns file
std::string WindowsIcon(const engine::ImageData& picture); // the contents of an .ico file
