#include "music/Audio.h"
#include "music/Exceptions.h"
#include "music/IO.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <mmsystem.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "winmm.lib")
  #endif
#endif


namespace ms {

#ifdef _WIN32
/// Реальный вывод звука: 4 буфера в отдельном потоке, связь через атомарные переменные.
class WaveOutBackend final : public IAudioBackend {
public:
    ~WaveOutBackend() override { stop(); }

    void play(std::vector<std::int16_t> pcm, int sr, int ch) override {
        stop();
        if (pcm.empty()) throw AudioError("пустой аудиобуфер");
        pcm_ = std::move(pcm); sr_ = sr; ch_ = ch;
        duration_ = static_cast<double>(pcm_.size() / ch_) / sr_;
        { std::lock_guard<std::mutex> l(mtx_); error_.clear(); }
        stop_ = false; playing_ = true; pos_ = 0.0;
        worker_ = std::thread([this] { run(); });
    }
    void stop() noexcept override {
        stop_ = true;
        if (worker_.joinable()) worker_.join();     // RAII-подобная гарантия завершения
        playing_ = false;
    }
    bool isPlaying() const noexcept override { return playing_.load(); }
    double position() const noexcept override { return pos_.load(); }
    double duration() const noexcept override { return duration_; }
    std::string name() const override { return "WinMM waveOut (4 буфера, отдельный поток)"; }
    std::string lastError() const override { std::lock_guard<std::mutex> l(mtx_); return error_; }

private:
    void run() noexcept {                            // исключения не должны покидать поток
        HWAVEOUT h = nullptr; HANDLE ev = nullptr;
        try {
            WAVEFORMATEX fmt{};
            fmt.wFormatTag = WAVE_FORMAT_PCM;
            fmt.nChannels = static_cast<WORD>(ch_);
            fmt.nSamplesPerSec = static_cast<DWORD>(sr_);
            fmt.wBitsPerSample = 16;
            fmt.nBlockAlign = static_cast<WORD>(ch_ * 2);
            fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;

            ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            const MMRESULT r = waveOutOpen(&h, WAVE_MAPPER, &fmt,
                                           reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT);
            if (r != MMSYSERR_NOERROR) throw AudioError("waveOutOpen, код " + std::to_string(r));

            const std::size_t total = pcm_.size() * sizeof(std::int16_t);
            std::size_t chunk = (fmt.nAvgBytesPerSec / 8) / fmt.nBlockAlign * fmt.nBlockAlign;
            chunk = std::max<std::size_t>(chunk, fmt.nBlockAlign * 256);
            constexpr int NB = 4;
            std::vector<std::vector<char>> data(NB, std::vector<char>(chunk));
            WAVEHDR hdr[NB]{};
            std::size_t off = 0, played = 0;

            auto push = [&](int i) -> bool {
                if (off >= total) return false;
                const std::size_t n = std::min(chunk, total - off);
                std::memcpy(data[i].data(),
                            reinterpret_cast<const char*>(pcm_.data()) + off, n);
                off += n;
                hdr[i] = WAVEHDR{};
                hdr[i].lpData = data[i].data();
                hdr[i].dwBufferLength = static_cast<DWORD>(n);
                waveOutPrepareHeader(h, &hdr[i], sizeof(WAVEHDR));
                waveOutWrite(h, &hdr[i], sizeof(WAVEHDR));
                return true;
            };

            int queued = 0;
            for (int i = 0; i < NB; ++i) if (push(i)) ++queued;

            while (queued > 0 && !stop_) {
                WaitForSingleObject(ev, 40);
                for (int i = 0; i < NB; ++i) {
                    if ((hdr[i].dwFlags & WHDR_PREPARED) && (hdr[i].dwFlags & WHDR_DONE)) {
                        played += hdr[i].dwBufferLength;
                        waveOutUnprepareHeader(h, &hdr[i], sizeof(WAVEHDR));
                        hdr[i].dwFlags = 0;
                        --queued;
                        pos_.store(static_cast<double>(played / fmt.nBlockAlign) / sr_);
                        if (!stop_ && push(i)) ++queued;
                    }
                }
            }
            waveOutReset(h);
            for (int i = 0; i < NB; ++i)
                if (hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &hdr[i], sizeof(WAVEHDR));
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> l(mtx_); error_ = e.what();
        }
        if (h)  waveOutClose(h);
        if (ev) CloseHandle(ev);
        playing_ = false;
    }

    std::thread worker_;
    std::atomic<bool> stop_{false}, playing_{false};
    std::atomic<double> pos_{0.0};
    double duration_ = 0.0;
    int sr_ = 44100, ch_ = 2;
    std::vector<std::int16_t> pcm_;
    mutable std::mutex mtx_;
    std::string error_;
};
#endif // _WIN32

/// Кроссплатформенный后备-вариант: сохраняет WAV и эмулирует транспорт.
class FileBackend final : public IAudioBackend {
public:
    ~FileBackend() override { stop(); }
    void play(std::vector<std::int16_t> pcm, int sr, int ch) override {
        stop();
        duration_ = static_cast<double>(pcm.size() / ch) / sr;
        writeWavPcm("playback.wav", pcm, sr, ch);
        stop_ = false; playing_ = true;
        t0_ = std::chrono::steady_clock::now();
        worker_ = std::thread([this] {
            while (!stop_ && elapsed() < duration_)
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
            playing_ = false;
        });
    }
    void stop() noexcept override {
        stop_ = true;
        if (worker_.joinable()) worker_.join();
        playing_ = false;
    }
    bool isPlaying() const noexcept override { return playing_.load(); }
    double position() const noexcept override { return std::min(elapsed(), duration_.load()); }
    double duration() const noexcept override { return duration_; }
    std::string name() const override { return "File backend (playback.wav)"; }
    std::string lastError() const override { return {}; }
private:
    double elapsed() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count();
    }
    std::thread worker_;
    std::atomic<bool> stop_{false}, playing_{false};
    std::atomic<double> duration_{0.0};
    std::chrono::steady_clock::time_point t0_{};
};

std::unique_ptr<IAudioBackend> createAudioBackend() {
#ifdef _WIN32
    return std::make_unique<WaveOutBackend>();
#else
    return std::make_unique<FileBackend>();
#endif
}

} // namespace ms