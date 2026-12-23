#include "engine/speakers.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

#include "raylib.h"

#include "engine/log.h"

namespace engine {
namespace {

constexpr std::size_t kMostVoices = 64;
// Volumes change over at least this time. A sudden jump would be heard as a click.
constexpr float kSecondsToFullVolume = 0.01f;

// A sound in normal memory.
struct SoundData {
    std::vector<std::int16_t> samples; // both sides of a moment next to each other
    std::size_t channels = 1;          // 1, or 2 for stereo
    std::size_t frames = 0;
    float framesPerSecond = 0.0f;
};

struct RunningVoice {
    int number = 0;
    std::shared_ptr<const SoundData> data;
    Voice wanted;
    float left = 0.0f; // the volume right now
    float right = 0.0f;
    double position = 0.0; // in frames of the file
    bool stopping = false;
    bool done = false;
};

// ".wav", the way raylib wants to know it.
std::string EndingOf(AssetId file) {
    const std::string& name = AssetName(file);
    std::string ending = name.substr(std::min(name.rfind('.'), name.size()));
    std::transform(ending.begin(), ending.end(), ending.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ending;
}

const unsigned char* BytesOf(const std::string& contents) {
    return reinterpret_cast<const unsigned char*>(contents.data());
}

std::shared_ptr<const SoundData> Decode(AssetId file, const std::string& contents) {
    Wave wave = LoadWaveFromMemory(EndingOf(file).c_str(), BytesOf(contents),
                                   static_cast<int>(contents.size()));
    if (!wave.data || wave.frameCount == 0 || wave.sampleRate == 0) {
        UnloadWave(wave);
        return nullptr;
    }
    WaveFormat(&wave, static_cast<int>(wave.sampleRate), 16,
               static_cast<int>(std::min(wave.channels, 2u)));
    auto data = std::make_shared<SoundData>();
    data->channels = wave.channels;
    data->frames = wave.frameCount;
    data->framesPerSecond = static_cast<float>(wave.sampleRate);
    const auto* samples = static_cast<const std::int16_t*>(wave.data);
    data->samples.assign(samples, samples + data->frames * data->channels);
    UnloadWave(wave);
    return data;
}

float Towards(float from, float to) {
    constexpr float kStep = 1.0f / (kSecondsToFullVolume * Speakers::kFramesPerSecond);
    return to > from ? std::min(from + kStep, to) : std::max(from - kStep, to);
}

void MixVoice(RunningVoice& voice, float* samples, int frames) {
    const SoundData& data = *voice.data;
    const double step = static_cast<double>(data.framesPerSecond) / Speakers::kFramesPerSecond *
                        static_cast<double>(std::clamp(voice.wanted.pitch, 0.01f, 100.0f));
    const auto length = static_cast<double>(data.frames);
    const float goalLeft = voice.stopping ? 0.0f : voice.wanted.left;
    const float goalRight = voice.stopping ? 0.0f : voice.wanted.right;
    // Between two moments of the file, take a mix of both.
    const auto valueAt = [&](std::size_t channel) {
        const auto first = static_cast<std::size_t>(voice.position);
        const std::size_t second =
            first + 1 < data.frames ? first + 1 : (voice.wanted.loop ? 0 : first);
        const float share = static_cast<float>(voice.position - static_cast<double>(first));
        const auto a = static_cast<float>(data.samples[first * data.channels + channel]);
        const auto b = static_cast<float>(data.samples[second * data.channels + channel]);
        return (a + (b - a) * share) / 32768.0f;
    };
    for (int i = 0; i < frames; ++i) {
        if (voice.position >= length) {
            if (!voice.wanted.loop) {
                voice.done = true;
                return;
            }
            voice.position = std::fmod(voice.position, length);
        }
        float left = valueAt(0);
        float right = data.channels > 1 ? valueAt(1) : left;
        if (voice.wanted.onePoint) {
            left = right = (left + right) * 0.5f;
        }
        voice.left = Towards(voice.left, goalLeft);
        voice.right = Towards(voice.right, goalRight);
        samples[i * 2] += left * voice.left;
        samples[i * 2 + 1] += right * voice.right;
        voice.position += step;
    }
    voice.done = voice.stopping && voice.left == 0.0f && voice.right == 0.0f;
}

// raylib's function for this has no room for a pointer to the object.
std::atomic<Speakers*> heard = nullptr;

void SendToDevice(void* samples, unsigned int frames) {
    auto* numbers = static_cast<float*>(samples);
    if (Speakers* speakers = heard) {
        speakers->Mix(numbers, static_cast<int>(frames));
    } else {
        std::fill_n(numbers, std::size_t{frames} * 2, 0.0f);
    }
}

} // namespace

struct Speakers::Impl {
    Reader read;
    std::map<AssetId, std::shared_ptr<const SoundData>> sounds; // nullptr = cannot be read

    // The sound device asks for samples at any time, and not only between two frames. So
    // nobody may touch the voices without holding this lock.
    mutable std::mutex lock;
    std::vector<RunningVoice> voices;
    bool paused = false;
    int lastNumber = 0;

    bool isOpen = false;
    AudioStream stream{};
    Music music{};
    std::string musicFile; // raylib reads from here while the music plays
    float musicVolume = 1.0f;

    RunningVoice* Find(int number) {
        const auto found = std::find_if(voices.begin(), voices.end(), [number](const auto& voice) {
            return voice.number == number;
        });
        return found != voices.end() ? &*found : nullptr;
    }

    std::shared_ptr<const SoundData> DataOf(AssetId sound) {
        if (const auto known = sounds.find(sound); known != sounds.end()) {
            return known->second;
        }
        std::shared_ptr<const SoundData> data;
        if (const auto contents = read(sound)) {
            data = Decode(sound, *contents);
            if (!data) {
                LogError(AssetName(sound) + " cannot be played. Sounds must be .wav, .ogg or .mp3 "
                                            "files.");
            }
        } else {
            LogError("There is no sound " + AssetName(sound) + ".");
        }
        sounds[sound] = data;
        return data;
    }

    void StopMusic() {
        if (IsMusicValid(music)) {
            UnloadMusicStream(music);
        }
        music = {};
        musicFile.clear();
    }
};

Speakers::Speakers(Reader read) : impl_(std::make_unique<Impl>()) {
    impl_->read = std::move(read);
}

Speakers::~Speakers() {
    if (impl_->isOpen) {
        impl_->StopMusic();
        UnloadAudioStream(impl_->stream);
        CloseAudioDevice();
        heard = nullptr;
    }
}

bool Speakers::Open() {
    if (impl_->isOpen) {
        return true;
    }
    if (IsAudioDeviceReady()) {
        return false; // other Speakers are using it
    }
    InitAudioDevice();
    if (!IsAudioDeviceReady()) {
        LogWarning("This computer has nothing to play sound with.");
        return false;
    }
    heard = this;
    impl_->stream = LoadAudioStream(kFramesPerSecond, 32, 2);
    SetAudioStreamCallback(impl_->stream, SendToDevice);
    PlayAudioStream(impl_->stream);
    // Music keeps playing when a frame takes much longer than usual, for example while a
    // model is read.
    SetAudioStreamBufferSizeDefault(8192);
    impl_->isOpen = true;
    return true;
}

int Speakers::Play(AssetId sound, const Voice& voice) {
    if (sound == AssetId::None) {
        return 0;
    }
    std::shared_ptr<const SoundData> data = impl_->DataOf(sound);
    const std::lock_guard guard(impl_->lock);
    std::erase_if(impl_->voices, [](const RunningVoice& v) { return v.done; });
    if (!data || impl_->voices.size() >= kMostVoices) {
        return 0;
    }
    const int number = ++impl_->lastNumber;
    impl_->voices.push_back({.number = number,
                             .data = std::move(data),
                             .wanted = voice,
                             .left = voice.left,
                             .right = voice.right});
    return number;
}

void Speakers::Change(int number, const Voice& voice) {
    const std::lock_guard guard(impl_->lock);
    if (RunningVoice* running = impl_->Find(number)) {
        running->wanted = voice;
    }
}

void Speakers::Stop(int number) {
    const std::lock_guard guard(impl_->lock);
    if (RunningVoice* running = impl_->Find(number)) {
        running->stopping = true;
    }
}

bool Speakers::IsPlaying(int number) const {
    const std::lock_guard guard(impl_->lock);
    const RunningVoice* running = impl_->Find(number);
    return running && !running->done && !running->stopping;
}

void Speakers::Pause(bool paused) {
    if (paused == impl_->paused) {
        return;
    }
    {
        const std::lock_guard guard(impl_->lock);
        impl_->paused = paused;
    }
    if (IsMusicValid(impl_->music)) {
        paused ? PauseMusicStream(impl_->music) : ResumeMusicStream(impl_->music);
    }
}

void Speakers::PlayMusic(AssetId file) {
    impl_->StopMusic();
    if (file == AssetId::None || !impl_->isOpen) {
        return;
    }
    auto contents = impl_->read(file);
    if (!contents) {
        LogError("There is no music " + AssetName(file) + ".");
        return;
    }
    impl_->musicFile = std::move(*contents);
    impl_->music =
        LoadMusicStreamFromMemory(EndingOf(file).c_str(), BytesOf(impl_->musicFile),
                                  static_cast<int>(impl_->musicFile.size()));
    if (!IsMusicValid(impl_->music)) {
        impl_->music = {};
        LogError(AssetName(file) + " cannot be played. Music must be a .wav, .ogg or .mp3 file.");
        return;
    }
    impl_->music.looping = true;
    ::SetMusicVolume(impl_->music, impl_->musicVolume);
    PlayMusicStream(impl_->music);
}

void Speakers::SetMusicVolume(float volume) {
    impl_->musicVolume = volume;
    if (IsMusicValid(impl_->music)) {
        ::SetMusicVolume(impl_->music, volume);
    }
}

void Speakers::Update(float dt) {
    if (IsMusicValid(impl_->music)) {
        UpdateMusicStream(impl_->music);
    }
    if (!impl_->isOpen && dt > 0.0f) {
        const int frames = static_cast<int>(std::min(dt, 1.0f) * kFramesPerSecond);
        std::vector<float> nobodyHears(static_cast<std::size_t>(frames) * 2);
        Mix(nobodyHears.data(), frames);
    }
}

float Speakers::LengthOf(AssetId sound) {
    const auto data = impl_->DataOf(sound);
    return data ? static_cast<float>(data->frames) / data->framesPerSecond : 0.0f;
}

void Speakers::Forget(AssetId sound) {
    impl_->sounds.erase(sound); // voices that play it now keep their copy
}

void Speakers::ForgetAll() {
    impl_->sounds.clear();
}

void Speakers::Mix(float* samples, int frames) {
    std::fill_n(samples, static_cast<std::size_t>(frames) * 2, 0.0f);
    const std::lock_guard guard(impl_->lock);
    if (impl_->paused) {
        return;
    }
    for (RunningVoice& voice : impl_->voices) {
        if (!voice.done) {
            MixVoice(voice, samples, frames);
        }
    }
}

} // namespace engine
