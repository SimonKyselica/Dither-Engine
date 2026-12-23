#include "sounds.h"

#include "imgui.h"

void DrawListenButton(Editor& editor, engine::AssetId sound, const engine::Voice& voice) {
    ImGui::BeginDisabled(sound == engine::AssetId::None || editor.playing);
    if (editor.speakers.IsPlaying(editor.listeningTo)) {
        if (ImGui::Button("Stop listening")) {
            StopListening(editor);
        }
    } else if (ImGui::Button("Listen")) {
        Listen(editor, sound, voice);
    }
    ImGui::EndDisabled();
}

void Listen(Editor& editor, engine::AssetId sound, const engine::Voice& voice) {
    StopListening(editor);
    if (editor.withSound) {
        editor.speakers.Open();
    }
    editor.listeningTo = editor.speakers.Play(sound, voice);
}

void StopListening(Editor& editor) {
    editor.speakers.Stop(editor.listeningTo);
    editor.listeningTo = 0;
}
