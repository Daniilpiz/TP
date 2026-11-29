#include "music/Synth.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <random>
#include <thread>

namespace ms {
namespace {
constexpr double PI = 3.14159265358979323846;

/// PolyBLEP — подавление алиасинга на разрывах пилы/меандра.
inline double blep(double t, double dt) {
    if (t < dt)          { t /= dt;         return t + t - t * t - 1.0; }
    if (t > 1.0 - dt)    { t = (t - 1.0)/dt; return t * t + t + t + 1.0; }
    return 0.0;
}

inline double osc(Waveform w, double& phase, double dt, std::mt19937& rng) {
    double v = 0.0;
    switch (w) {
        case Waveform::Sine:     v = std::sin(2 * PI * phase); break;
        case Waveform::Saw:      v = 2.0 * phase - 1.0; v -= blep(phase, dt); break;
        case Waveform::Square:   v = (phase < 0.5 ? 1.0 : -1.0);
                                 v += blep(phase, dt) - blep(std::fmod(phase + 0.5, 1.0), dt); break;
        case Waveform::Triangle: v = 4.0 * std::fabs(phase - 0.5) - 1.0; break;
        case Waveform::Noise:    v = std::uniform_real_distribution<double>(-1.0, 1.0)(rng); break;
    }
    phase += dt;                       // непрерывная фаза — ключ к плавным переходам
    if (phase >= 1.0) phase -= 1.0;
    return v;
}
} // namespace

std::vector<float> Renderer::renderTrack(const Track& tr, const Project& p, std::size_t frames) const {
    std::vector<float> out(frames * 2, 0.0f);
    if (tr.muted || tr.notes.empty()) return out;

    const double spb = p.secondsPerBeat(), sr = sr_;
    const float gL = tr.inst.gain * static_cast<float>(std::cos((tr.inst.pan + 1.0) * PI / 4));
    const float gR = tr.inst.gain * static_cast<float>(std::sin((tr.inst.pan + 1.0) * PI / 4));
    std::mt19937 rng(12345u);

    auto notes = tr.notes;
    std::stable_sort(notes.begin(), notes.end(),
                     [](const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });

    const auto& env = tr.inst.env;
    const double kLP = 1.0 - std::exp(-2.0 * PI * std::min(tr.inst.cutoff, sr * 0.45) / sr);

    // ---------- Ударные ----------
    if (tr.inst.kind == InstKind::Drums) {
        for (const auto& n : notes) {
            const std::size_t s0 = static_cast<std::size_t>(n.start * spb * sr);
            const int type = n.midi;                       // 36 kick, 38 snare, 42 hat
            const double dur   = type == 36 ? 0.35 : type == 38 ? 0.25 : 0.07;
            const double decay = type == 36 ? 9.0  : type == 38 ? 16.0 : 55.0;
            double ph = 0.0, prevNoise = 0.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(dur * sr); ++i) {
                const std::size_t idx = s0 + i; if (idx >= frames) break;
                const double t = i / sr, a = std::exp(-t * decay);
                double v;
                if (type == 36) {                          // pitch-envelope бочки
                    const double f = 45.0 + 95.0 * std::exp(-t * 32.0);
                    ph += f / sr; v = std::sin(2 * PI * ph) * 1.3;
                } else {
                    const double nz = std::uniform_real_distribution<double>(-1, 1)(rng);
                    if (type == 38) v = 0.75 * nz + 0.35 * std::sin(2 * PI * 190.0 * t);
                    else { v = nz - prevNoise; prevNoise = nz; }   // ФВЧ для хэта
                }
                const float s = static_cast<float>(v * a * n.velocity);
                out[idx * 2] += s * gL; out[idx * 2 + 1] += s * gR;
            }
        }
        return out;
    }

    // ---------- Полифония: ADSR + equal-power crossfade ----------
    if (!tr.inst.mono) {
        const double a = std::max(1e-4, env.attack), d = std::max(1e-4, env.decay);
        const double s = env.sustain, r = std::max(1e-3, env.release);
        auto level = [&](double t) {
            if (t < a)     return std::sin(0.5 * PI * t / a);          // sin-атака
            if (t < a + d) return 1.0 - (1.0 - s) * ((t - a) / d);
            return s;
        };
        for (const auto& n : notes) {
            const std::size_t s0 = static_cast<std::size_t>(n.start * spb * sr);
            const double gate = n.length * spb + tr.inst.overlap;     // перекрытие нот
            const std::size_t len = static_cast<std::size_t>((gate + r) * sr) + 1;
            const double dt = midiToFreq(n.midi) / sr, gl = level(gate);
            double ph = 0.0, lp = 0.0;
            for (std::size_t i = 0; i < len; ++i) {
                const std::size_t idx = s0 + i; if (idx >= frames) break;
                const double t = i / sr;
                const double amp = (t <= gate) ? level(t)
                                   : gl * std::cos(0.5 * PI * std::min(1.0, (t - gate) / r)); // cos-релиз
                const double v = osc(tr.inst.wave, ph, dt, rng);
                lp += kLP * (v - lp);
                const float sm = static_cast<float>(lp * amp * n.velocity);
                out[idx * 2] += sm * gL; out[idx * 2 + 1] += sm * gR;
            }
        }
        return out;
    }

    // ---------- Монофония: портаменто (плавный переход между нотами) ----------
    const std::size_t glideN = static_cast<std::size_t>(std::max(0.0, tr.inst.glide) * sr);
    std::vector<std::size_t> start(notes.size()), gateEnd(notes.size());
    for (std::size_t i = 0; i < notes.size(); ++i) {
        start[i] = static_cast<std::size_t>(notes[i].start * spb * sr);
        const double end = (i + 1 < notes.size() && notes[i].legato)
                         ? std::max(notes[i + 1].start, notes[i].start + 0.01)
                         : notes[i].start + notes[i].length;
        gateEnd[i] = static_cast<std::size_t>(end * spb * sr);
    }

    enum class St { Idle, A, D, S, R } st = St::Idle;
    const double aStep = 1.0 / std::max(1.0, env.attack * sr);
    const double dStep = (1.0 - env.sustain) / std::max(1.0, env.decay * sr);
    double amp = 0, freq = 440, ratio = 1, ph = 0, lp = 0, vel = 0.8, relStep = 0;
    std::size_t glideLeft = 0, noteEnd = 0, nx = 0;

    for (std::size_t i = 0; i < frames; ++i) {
        while (nx < notes.size() && start[nx] <= i) {
            const double f = midiToFreq(notes[nx].midi);
            const bool smooth = nx > 0 && notes[nx - 1].legato && st != St::Idle;
            if (smooth && glideN > 0) {                    // f(t)=f0*(f1/f0)^(t/T)
                ratio = std::pow(f / freq, 1.0 / static_cast<double>(glideN));
                glideLeft = glideN;
            } else { freq = f; glideLeft = 0; ratio = 1.0; st = St::A; }
            vel = notes[nx].velocity; noteEnd = gateEnd[nx]; ++nx;
        }
        if (st != St::Idle && st != St::R && i >= noteEnd) {
            st = St::R; relStep = amp / std::max(1.0, env.release * sr);
        }
        switch (st) {
            case St::A: amp += aStep; if (amp >= 1.0)        { amp = 1.0;         st = St::D; } break;
            case St::D: amp -= dStep; if (amp <= env.sustain){ amp = env.sustain; st = St::S; } break;
            case St::S: amp = env.sustain; break;
            case St::R: amp -= relStep; if (amp <= 0.0)      { amp = 0.0;         st = St::Idle; } break;
            case St::Idle: break;
        }
        if (glideLeft) { freq *= ratio; --glideLeft; }
        if (st == St::Idle || amp <= 0.0) continue;

        const double v = osc(tr.inst.wave, ph, freq / sr, rng);
        lp += kLP * (v - lp);
        const float sm = static_cast<float>(lp * amp * vel);
        out[i * 2] += sm * gL; out[i * 2 + 1] += sm * gR;
    }
    return out;
}

AudioBuffer Renderer::render(const Project& p, std::atomic<double>* progress) const {
    const double total = p.lengthBeats() * p.secondsPerBeat() + 1.5;   // + хвост релиза
    const std::size_t frames = static_cast<std::size_t>(total * sr_);
    AudioBuffer buf; buf.sampleRate = sr_; buf.channels = 2;
    buf.data.assign(frames * 2, 0.0f);
    if (progress) progress->store(0.0);

    std::vector<const Track*> act;
    for (const auto& t : p.tracks) if (!t.muted && !t.notes.empty()) act.push_back(&t);

    const unsigned hw = std::thread::hardware_concurrency();
    if (act.size() > 1 && hw > 1) {                       // параллелизм данных (тема 5)
        std::vector<std::future<std::vector<float>>> fs;
        fs.reserve(act.size());
        for (const Track* t : act)
            fs.push_back(std::async(std::launch::async,
                         [this, t, &p, frames] { return renderTrack(*t, p, frames); }));
        std::size_t done = 0;
        for (auto& f : fs) {
            auto v = f.get();
            for (std::size_t i = 0; i < v.size(); ++i) buf.data[i] += v[i];   // редукция
            if (progress) progress->store(0.9 * static_cast<double>(++done) / fs.size());
        }
    } else {
        std::size_t done = 0;
        for (const Track* t : act) {
            auto v = renderTrack(*t, p, frames);
            for (std::size_t i = 0; i < v.size(); ++i) buf.data[i] += v[i];
            if (progress && !act.empty()) progress->store(0.9 * static_cast<double>(++done) / act.size());
        }
    }

    // Мастер: фейды + мягкий ограничитель.
    const std::size_t fadeIn = static_cast<std::size_t>(0.005 * sr_);
    const std::size_t fadeOut = static_cast<std::size_t>(0.35 * sr_);
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        double g = p.master;
        if (i < fadeIn)              g *= static_cast<double>(i) / fadeIn;
        if (i + fadeOut > frames)    g *= static_cast<double>(frames - i) / fadeOut;
        for (int c = 0; c < 2; ++c) {
            float& x = buf.data[i * 2 + c];
            x = static_cast<float>(std::tanh(x * g));
            peak = std::max(peak, std::fabs(x));
        }
    }
    if (peak > 0.999f) { const float k = 0.999f / peak; for (auto& x : buf.data) x *= k; }
    if (progress) progress->store(1.0);
    return buf;
}

std::vector<std::int16_t> toPcm16(const AudioBuffer& b) {
    std::vector<std::int16_t> pcm(b.data.size());
    for (std::size_t i = 0; i < b.data.size(); ++i) {
        const float x = std::max(-1.0f, std::min(1.0f, b.data[i]));
        pcm[i] = static_cast<std::int16_t>(x * 32767.0f);
    }
    return pcm;
}

} // namespace ms