#pragma once
#include "Model.h"
#include <random>

namespace ms {

struct GenOptions {
    std::string progression = "auto";
    double density = 0.75;                  ///< плотность нот 0..1
    bool sevenths = false;
    bool melody = true, chords = true, bass = true, drums = true;
};

class Generator {
public:
    explicit Generator(std::uint32_t seed);
    void generate(Project& p, const GenOptions& o);   // заполняет p.tracks

private:
    std::mt19937 rng_;
    double uni();
    int pick(int n);
    Track melodyTrack(const Project&, const std::vector<Chord>&, const GenOptions&);
    Track chordTrack (const Project&, const std::vector<Chord>&, const std::vector<std::vector<int>>&);
    Track bassTrack  (const Project&, const std::vector<Chord>&);
    Track drumTrack  (const Project&, const GenOptions&);
};

} // namespace ms