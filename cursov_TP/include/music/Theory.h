#pragma once
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace ms {

enum class ScaleType : int {
    Major = 0, NaturalMinor, HarmonicMinor, MelodicMinor, Dorian, Phrygian,
    Lydian, Mixolydian, Locrian, MajorPentatonic, MinorPentatonic, Blues
};

struct ScaleDef { const char* id; const char* alias; const char* title; std::vector<int> steps; };

const std::vector<ScaleDef>& scales();
const ScaleDef& scaleDef(ScaleType t);
ScaleType scaleFromName(const std::string& s);

int pitchClassFromName(const std::string& s);   // "C", "F#", "Bb" -> 0..11
std::string pitchClassName(int pc);
std::string noteName(int midi);                 // 69 -> "A4"
int noteFromName(const std::string& s);         // "A4" -> 69  (regex)

inline double midiToFreq(int m) { return 440.0 * std::pow(2.0, (m - 69) / 12.0); }

struct Key {
    int tonic = 9;                              // A
    ScaleType type = ScaleType::NaturalMinor;

    int size() const;
    int degreeToMidi(int degree, int octave = 0) const;
    bool contains(int midi) const;
    int snap(int midi) const;                   // ближайшая нота лада
    std::string toString() const;
};

struct Chord {
    int root = 0;                               // ступень лада (0 = I)
    std::vector<int> degrees;
    std::vector<int> notes(const Key& k, int octave = 0) const;
    std::string name(const Key& k) const;       // "Am", "Cmaj7", "Bdim"
};

Chord makeChord(int rootDegree, int ext = 0);   // 0 — трезвучие, 1 — септаккорд, 2 — нонаккорд
const std::vector<std::pair<std::string, std::vector<int>>>& progressions();

/// Голосоведение: обращение/октава next, минимизирующие суммарное движение голосов.
std::vector<int> voiceLead(const std::vector<int>& prev, const std::vector<int>& next);

} // namespace ms