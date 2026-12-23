#include "engine/audio.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "engine/camera_view.h"

namespace engine {
namespace {

constexpr float kSecondsToFadeMusic = 1.0f;
constexpr float kFarSide = 0.85f; // how much less the ear on the other side hears

} // namespace

Loudness LoudnessAt(const Matrix4& ears, Vec3 sound, float volume, float range) {
    const Vec3 way = sound - ears.origin;
    const float distance = Length(way);
    if (range <= 0.0f || distance >= range) {
        return {};
    }
    const float rest = 1.0f - distance / range;
    const float loud = volume * rest * rest;
    // From -1 for the left to 1 for the right. Things that are very close, such as your
    // own feet, are in the middle, so they do not jump from one side to the other.
    const float side = Dot(way, Normalize(ears.axes[0])) / std::max(distance, 1.0f);
    return {loud * (1.0f - kFarSide * std::max(side, 0.0f)),
            loud * (1.0f - kFarSide * std::max(-side, 0.0f))};
}

struct Audio::Impl {
    // A sound that a script has started.
    struct Once {
        int number = 0;
        Entity entity = kNoEntity;
        Vec3 position;
        SoundOptions options;
        bool everywhere = false;
    };
    // A Sound component that can be heard.
    struct Source {
        int number = 0;
        AssetId file = AssetId::None;
    };

    Impl(World& w, Speakers& s) : world(w), speakers(s) {}

    World& world;
    Speakers& speakers;
    std::vector<Once> once;
    std::unordered_map<Entity, Source> sources;
    Matrix4 ears;
    AssetId music = AssetId::None;
    float musicShare = 1.0f; // goes to 0 before the music changes

    void FindEars() {
        if (const Entity camera = FindCamera(world); camera != kNoEntity) {
            ears = ViewFrom(world, camera).Placement();
        }
    }

    Voice VoiceFor(Vec3 position, const SoundOptions& options, bool loop) const {
        const auto [left, right] = LoudnessAt(ears, position, options.volume, options.range);
        return {left, right, options.pitch, loop, true};
    }

    Voice VoiceFor(const Once& sound) const {
        const SoundOptions& options = sound.options;
        return sound.everywhere
                   ? Voice{options.volume, options.volume, options.pitch, false, false}
                   : VoiceFor(sound.position, options, false);
    }

    void Start(AssetId file, Once sound) {
        FindEars(); // it may have moved since the last frame, or this is the first one
        sound.number = speakers.Play(file, VoiceFor(sound));
        if (sound.number != 0) {
            once.push_back(sound);
        }
    }

    void UpdateOnce();
    void UpdateSources();
    void UpdateMusic(float dt);
};

Audio::Audio(World& world, Speakers& speakers) : impl_(std::make_unique<Impl>(world, speakers)) {}

Audio::~Audio() {
    for (const Impl::Once& sound : impl_->once) {
        impl_->speakers.Stop(sound.number);
    }
    for (const auto& [entity, source] : impl_->sources) {
        impl_->speakers.Stop(source.number);
    }
    impl_->speakers.PlayMusic(AssetId::None);
}

void Audio::Play(AssetId sound, Entity at, const SoundOptions& options) {
    if (impl_->world.IsValid(at)) {
        const Vec3 position = impl_->world.WorldMatrix(at).origin;
        impl_->Start(sound, {.entity = at, .position = position, .options = options});
    }
}

void Audio::Play(AssetId sound, Vec3 at, const SoundOptions& options) {
    impl_->Start(sound, {.position = at, .options = options});
}

void Audio::PlayEverywhere(AssetId sound, const SoundOptions& options) {
    impl_->Start(sound, {.options = options, .everywhere = true});
}

void Audio::Update(float dt) {
    impl_->FindEars();
    impl_->UpdateOnce();
    impl_->UpdateSources();
    impl_->UpdateMusic(dt);
    impl_->speakers.Update(dt);
}

void Audio::Impl::UpdateOnce() {
    std::erase_if(once, [this](const Once& sound) { return !speakers.IsPlaying(sound.number); });
    for (Once& sound : once) {
        // If the entity is gone, the sound ends where it was last.
        if (world.IsValid(sound.entity)) {
            sound.position = world.WorldMatrix(sound.entity).origin;
        }
        speakers.Change(sound.number, VoiceFor(sound));
    }
}

void Audio::Impl::UpdateSources() {
    std::erase_if(sources, [this](const auto& item) {
        const auto& [entity, source] = item;
        const Sound* sound = world.IsValid(entity) ? world.TryGet<Sound>(entity) : nullptr;
        if (sound && sound->playing && sound->file == source.file) {
            return false;
        }
        speakers.Stop(source.number);
        return true;
    });
    for (auto [entity, sound] : world.View<Sound>().each()) {
        if (!sound.playing || sound.file == AssetId::None) {
            continue;
        }
        const Voice voice = VoiceFor(
            world.WorldMatrix(entity).origin, {sound.volume, sound.pitch, sound.range}, sound.loop);
        const auto found = sources.find(entity);
        if (found == sources.end()) {
            sources[entity] = {speakers.Play(sound.file, voice), sound.file};
        } else if (speakers.IsPlaying(found->second.number)) {
            speakers.Change(found->second.number, voice);
        } else if (sound.loop) {
            found->second.number = speakers.Play(sound.file, voice); // perhaps it works now
        } else {
            sound.playing = false;
        }
    }
}

void Audio::Impl::UpdateMusic(float dt) {
    const Environment& environment = world.environment;
    const bool stays = music == environment.music;
    // Silence needs no time to fade.
    const float step = music == AssetId::None ? 1.0f : dt / kSecondsToFadeMusic;
    musicShare = MoveTowards(musicShare, stays ? 1.0f : 0.0f, step);
    if (!stays && musicShare <= 0.0f) {
        music = environment.music;
        musicShare = 1.0f;
        speakers.PlayMusic(music);
    }
    speakers.SetMusicVolume(environment.musicVolume * musicShare);
}

} // namespace engine
