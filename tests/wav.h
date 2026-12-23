#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// Makes sound files for tests.

inline void AddNumber(std::string& text, std::uint32_t number, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        text += static_cast<char>((number >> (8 * i)) & 0xff);
    }
}

// A .wav file. `sides` has one steady value for each side.
inline std::string Wav(const std::vector<float>& sides, float seconds, int rate = 44100) {
    const auto channels = static_cast<std::uint32_t>(sides.size());
    const auto frames = static_cast<std::uint32_t>(std::lround(seconds * static_cast<float>(rate)));
    std::string data;
    for (std::uint32_t i = 0; i < frames; ++i) {
        for (const float value : sides) {
            const auto number = static_cast<std::int16_t>(std::lround(value * 32767.0f));
            AddNumber(data, static_cast<std::uint16_t>(number), 2);
        }
    }
    const auto bytes = static_cast<std::uint32_t>(data.size());
    const auto samples = static_cast<std::uint32_t>(rate);
    std::string file = "RIFF";
    AddNumber(file, 36 + bytes, 4);
    file += "WAVEfmt ";
    AddNumber(file, 16, 4);
    AddNumber(file, 1, 2);
    AddNumber(file, channels, 2);
    AddNumber(file, samples, 4);
    AddNumber(file, samples * channels * 2, 4);
    AddNumber(file, channels * 2, 2);
    AddNumber(file, 16, 2);
    file += "data";
    AddNumber(file, bytes, 4);
    return file + data;
}
