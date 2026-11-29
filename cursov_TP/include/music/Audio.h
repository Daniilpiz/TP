#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ms {

/// Паттерн Strategy: подменяемая звуковая подсистема.
class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;
    virtual void play(std::vector<std::int16_t> pcm, int sampleRate, int channels) = 0;
    virtual void stop() noexcept = 0;
    virtual bool isPlaying() const noexcept = 0;
    virtual double position() const noexcept = 0;     // сек
    virtual double duration() const noexcept = 0;     // сек
    virtual std::string name() const = 0;
    virtual std::string lastError() const = 0;
};

std::unique_ptr<IAudioBackend> createAudioBackend();

} // namespace ms