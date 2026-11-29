#pragma once
#include "Exceptions.h"
#include "Theory.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ms {

enum class Waveform { Sine, Triangle, Saw, Square, Noise };
enum class InstKind { Synth, Drums };

inline const char* waveName(Waveform w) {
    switch (w) {
        case Waveform::Sine:     return "sine";
        case Waveform::Triangle: return "triangle";
        case Waveform::Saw:      return "saw";
        case Waveform::Square:   return "square";
        default:                 return "noise";
    }
}
inline Waveform waveFromName(const std::string& s) {
    if (s == "sine")     return Waveform::Sine;
    if (s == "triangle") return Waveform::Triangle;
    if (s == "saw")      return Waveform::Saw;
    if (s == "square")   return Waveform::Square;
    if (s == "noise")    return Waveform::Noise;
    throw Error("неизвестная форма волны: " + s);
}

struct Envelope { double attack = 0.01, decay = 0.08, sustain = 0.7, release = 0.15; };

struct Instrument {
    InstKind kind = InstKind::Synth;
    Waveform wave = Waveform::Saw;
    Envelope env;
    double glide   = 0.0;      ///< с — портаменто (моно-режим)
    double overlap = 0.0;      ///< с — перекрытие нот (crossfade в поли-режиме)
    double cutoff  = 8000.0;   ///< Гц — ФНЧ
    float  gain    = 0.8f;
    float  pan     = 0.0f;     ///< -1..1
    bool   mono    = false;
};

struct NoteEvent {
    double start = 0.0, length = 1.0;   ///< в долях (beats)
    int    midi = 60;
    float  velocity = 0.8f;
    bool   legato = false;              ///< плавный переход к следующей ноте
};

struct Track {
    std::string name;
    Instrument  inst;
    std::vector<NoteEvent> notes;
    bool muted = false;
    double endBeat() const {
        double e = 0.0;
        for (const auto& n : notes) e = std::max(e, n.start + n.length);
        return e;
    }
};

struct Project {
    std::string title = "Untitled", progression = "auto";
    double bpm = 110.0;
    Key key;
    std::uint32_t seed = 2026;
    int bars = 8, beatsPerBar = 4;
    float master = 0.9f;
    std::vector<Track> tracks;

    double secondsPerBeat() const { return 60.0 / bpm; }
    double lengthBeats() const {
        double e = bars * static_cast<double>(beatsPerBar);
        for (const auto& t : tracks) e = std::max(e, t.endBeat());
        return e;
    }
};

} // namespace ms