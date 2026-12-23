#include "look_panel.h"

#include <array>
#include <cstdio>
#include <string>

#include "imgui.h"

using engine::RenderSettings;

namespace {

// A checkbox whose sliders are greyed out while the effect is off.
template <typename DrawDetails>
void Effect(const char* label, bool& enabled, const char* explanation, DrawDetails drawDetails) {
    ImGui::PushID(label);
    ImGui::Checkbox(label, &enabled);
    ImGui::SetItemTooltip("%s", explanation);
    ImGui::BeginDisabled(!enabled);
    ImGui::Indent();
    drawDetails();
    ImGui::Unindent();
    ImGui::EndDisabled();
    ImGui::PopID();
}

void NoDetails() {}

struct Resolution {
    const char* label;
    int width;
    int height;
};
constexpr std::array kResolutions = {
    Resolution{"256 x 192", 256, 192},
    Resolution{"320 x 240 (PS1)", 320, 240},
    Resolution{"426 x 240 (wide)", 426, 240},
    Resolution{"640 x 480", 640, 480},
};

void ResolutionCombo(RenderSettings& settings) {
    char current[32];
    std::snprintf(current, sizeof(current), "%d x %d", settings.width, settings.height);
    if (ImGui::BeginCombo("Size", current)) {
        for (const Resolution& option : kResolutions) {
            const bool selected =
                option.width == settings.width && option.height == settings.height;
            if (ImGui::Selectable(option.label, selected)) {
                settings.width = option.width;
                settings.height = option.height;
            }
        }
        ImGui::EndCombo();
    }
}

template <std::size_t Count>
void NumberCombo(const char* label, int& value, const std::array<int, Count>& options) {
    if (ImGui::BeginCombo(label, std::to_string(value).c_str())) {
        for (const int option : options) {
            if (ImGui::Selectable(std::to_string(option).c_str(), option == value)) {
                value = option;
            }
        }
        ImGui::EndCombo();
    }
}

} // namespace

void SetAllEffects(RenderSettings& settings, bool enabled) {
    settings.lowResolution = enabled;
    settings.vertexSnapping = enabled;
    settings.textureWarping = enabled;
    settings.colorReduction = enabled;
    settings.dithering = enabled;
    settings.smallTextures = enabled;
    settings.lighting = enabled;
    settings.fog = enabled;
    settings.choppyAnimation = enabled;
}

void DrawLookPanel(RenderSettings& settings) {
    if (!ImGui::Begin("PS1 look")) {
        ImGui::End();
        return;
    }
    if (ImGui::Button("All on")) {
        SetAllEffects(settings, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("All off")) {
        SetAllEffects(settings, false);
    }
    ImGui::PushItemWidth(-90.0f);

    Effect("Low resolution", settings.lowResolution,
           "Draws a small picture and scales it up with sharp pixels.",
           [&] { ResolutionCombo(settings); });
    Effect("Vertex snapping", settings.vertexSnapping,
           "Moves triangle corners to whole pixels, which makes moving things wobble.",
           [&] { ImGui::SliderFloat("Step", &settings.snapStep, 0.25f, 4.0f, "%.2f px"); });
    Effect("Texture warping", settings.textureWarping,
           "Bends textures on surfaces that lead away from the camera.",
           [&] { ImGui::SliderFloat("Amount", &settings.warpAmount, 0.0f, 1.0f, "%.2f"); });
    Effect("15-bit color", settings.colorReduction,
           "Uses 32 levels of red, green and blue instead of 256.", NoDetails);
    ImGui::BeginDisabled(!settings.colorReduction);
    Effect("Dithering", settings.dithering,
           "Hides color steps with a fine pixel pattern. Needs 15-bit color.", NoDetails);
    ImGui::EndDisabled();
    Effect("Small textures", settings.smallTextures, "Shrinks textures and limits their colors.",
           [&] {
               NumberCombo("Max size", settings.textureSize, std::array{32, 64, 128, 256});
               NumberCombo("Colors", settings.textureColors, std::array{4, 16, 256});
           });
    Effect("Lighting", settings.lighting,
           "Works out light per triangle corner. Off means full brightness.", NoDetails);
    Effect("Fog", settings.fog,
           "Fades distant things into the sky color and does not draw what is beyond. "
           "The Environment panel sets the distances.",
           NoDetails);
    Effect("Choppy animation", settings.choppyAnimation,
           "Characters change their pose only a few times per second, while everything else "
           "stays smooth.",
           [&] { ImGui::SliderInt("Per second", &settings.posesPerSecond, 5, 30); });

    ImGui::PopItemWidth();
    ImGui::End();
}
