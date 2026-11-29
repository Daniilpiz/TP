#pragma once
#include "Model.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ms {

struct AudioBuffer {                       // interleaved float [-1..1]
    int sampleRate = 44100, channels = 2;
    std::vector<float> data;
    double duration() const { return static_cast<double>(data.size() / channels) / sampleRate; }
};

class Renderer {
public:
    explicit Renderer(int sampleRate = 44100) : sr_(sampleRate) {}
    /// Параллельный рендер треков (std::async) + микс + мастер-обработка.
    AudioBuffer render(const Project& p, std::atomic<double>* progress = nullptr) const;
    /// Потокобезопасно: не изменяет состояние объекта.
    std::vector<float> renderTrack(const Track& t, const Project& p, std::size_t frames) const;
    int sampleRate() const { return sr_; }
private:
    int sr_;
};

std::vector<std::int16_t> toPcm16(const AudioBuffer& b);

} // namespace ms