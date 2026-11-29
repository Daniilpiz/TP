#include "music/Generator.h"
#include "music/Exceptions.h"
#include <algorithm>
#include <cmath>

namespace ms {

Generator::Generator(std::uint32_t seed) : rng_(seed ? seed : 1u) {}
double Generator::uni()      { return std::uniform_real_distribution<double>(0.0, 1.0)(rng_); }
int    Generator::pick(int n){ return std::uniform_int_distribution<int>(0, n - 1)(rng_); }

void Generator::generate(Project& p, const GenOptions& o) {
    const auto& presets = progressions();
    const std::vector<int>* degs = nullptr;
    if (o.progression == "auto") {
        const auto& pr = presets[pick(static_cast<int>(presets.size()))];
        degs = &pr.second; p.progression = pr.first;
    } else {
        auto it = std::find_if(presets.begin(), presets.end(),
                               [&](const auto& pr) { return pr.first == o.progression; });
        if (it == presets.end()) throw CommandError("неизвестная прогрессия: " + o.progression);
        degs = &it->second; p.progression = it->first;
    }

    std::vector<Chord> chords;
    for (int bar = 0; bar < p.bars; ++bar)
        chords.push_back(makeChord((*degs)[bar % degs->size()], o.sevenths ? 1 : 0));

    // Плавная гармония: голосоведение между соседними аккордами.
    std::vector<std::vector<int>> voicings;
    std::vector<int> prev;
    for (const auto& c : chords) {
        auto v = voiceLead(prev, c.notes(p.key, -1));
        voicings.push_back(v);
        prev = v;
    }

    p.tracks.clear();
    if (o.drums)  p.tracks.push_back(drumTrack(p, o));
    if (o.bass)   p.tracks.push_back(bassTrack(p, chords));
    if (o.chords) p.tracks.push_back(chordTrack(p, chords, voicings));
    if (o.melody) p.tracks.push_back(melodyTrack(p, chords, o));
}

Track Generator::melodyTrack(const Project& p, const std::vector<Chord>& chords, const GenOptions& o) {
    Track t; t.name = "Lead";
    t.inst.wave = Waveform::Saw;
    t.inst.mono = true;  t.inst.glide = 0.055;              // портаменто
    t.inst.env  = {0.012, 0.10, 0.62, 0.20};
    t.inst.gain = 0.55f; t.inst.pan = 0.12f; t.inst.cutoff = 5200;

    const int n = p.key.size(), lo = -2, hi = n + 2, S = hi - lo + 1;

    // Матрица переходов цепи Маркова по ступеням лада.
    std::vector<std::vector<double>> W(S, std::vector<double>(S, 0.0));
    for (int i = lo; i <= hi; ++i)
        for (int j = lo; j <= hi; ++j) {
            const int st = std::abs(i - j);
            double w = st == 0 ? 0.20 : st == 1 ? 1.00 : st == 2 ? 0.75 :
                       st == 3 ? 0.35 : st == 4 ? 0.22 : st == 5 ? 0.10 : 0.03;
            if (std::abs(p.key.degreeToMidi(j) - p.key.degreeToMidi(i)) > 9) w *= 0.2;
            W[i - lo][j - lo] = w;
        }

    static const std::vector<std::vector<double>> rhythms = {
        {1,1,1,1}, {1,.5,.5,1,1}, {.5,.5,1,1,1}, {1,1,.5,.5,1},
        {1.5,.5,1,1}, {2,1,1}, {.5,.5,.5,.5,1,1}, {1,.5,.5,2}
    };

    int cur = 0, lastLeap = 0;
    const double k = p.beatsPerBar / 4.0;
    for (int bar = 0; bar < p.bars; ++bar) {
        const auto& ch = chords[bar % chords.size()];
        const auto& rh = rhythms[pick(static_cast<int>(rhythms.size()))];
        double pos = bar * p.beatsPerBar;
        for (std::size_t q = 0; q < rh.size(); ++q) {
            const double dur = rh[q] * k;
            if (pos + dur > (bar + 1) * p.beatsPerBar + 1e-9) break;
            const bool strong = std::fmod(pos, 2.0) < 1e-9;
            const bool last   = (bar == p.bars - 1 && q + 1 == rh.size());
            if (!last && uni() > o.density) { pos += dur; continue; }   // пауза

            std::vector<double> w = W[cur - lo];
            for (int j = lo; j <= hi; ++j) {
                const bool tone = std::any_of(ch.degrees.begin(), ch.degrees.end(),
                                              [&](int d) { return ((d - j) % n + n) % n == 0; });
                if (tone && strong) w[j - lo] *= 2.2;                   // аккордовый тон на сильную долю
                if (std::abs(lastLeap) >= 3 && (j - cur) * lastLeap < 0) w[j - lo] *= 1.7;
            }
            const int next = last ? 0 : lo + std::discrete_distribution<int>(w.begin(), w.end())(rng_);

            NoteEvent e;
            e.start    = pos;
            e.midi     = p.key.degreeToMidi(next, 0);
            e.legato   = !last && uni() < 0.35;
            e.length   = last ? dur : (e.legato ? dur : dur * 0.85);
            e.velocity = static_cast<float>(std::min(1.0, 0.62 + 0.28 * (strong ? 1.0 : 0.55) + 0.1 * uni()));
            t.notes.push_back(e);

            lastLeap = next - cur; cur = next; pos += dur;
        }
    }
    return t;
}

Track Generator::chordTrack(const Project& p, const std::vector<Chord>& chords,
                            const std::vector<std::vector<int>>& voicings) {
    Track t; t.name = "Chords";
    t.inst.wave = Waveform::Triangle;
    t.inst.mono = false; t.inst.overlap = 0.12;             // equal-power crossfade
    t.inst.env  = {0.20, 0.30, 0.85, 0.60};                 // «пэд»: долгая атака/релиз
    t.inst.gain = 0.34f; t.inst.pan = -0.15f; t.inst.cutoff = 4200;
    for (int bar = 0; bar < p.bars; ++bar)
        for (int m : voicings[bar % voicings.size()]) {
            NoteEvent e;
            e.start = bar * p.beatsPerBar; e.length = p.beatsPerBar;
            e.midi = m; e.velocity = 0.55f;
            t.notes.push_back(e);
        }
    return t;
}

Track Generator::bassTrack(const Project& p, const std::vector<Chord>& chords) {
    Track t; t.name = "Bass";
    t.inst.wave = Waveform::Square;
    t.inst.mono = true; t.inst.glide = 0.03;
    t.inst.env  = {0.006, 0.07, 0.75, 0.12};
    t.inst.gain = 0.5f; t.inst.cutoff = 1500;

    static const std::vector<std::vector<std::pair<double,double>>> pats = {
        {{0,1},{1,1},{2,1},{3,1}},
        {{0,1.5},{1.5,.5},{2,1},{3,1}},
        {{0,.5},{.5,.5},{1,1},{2,.5},{2.5,.5},{3,1}},
        {{0,2},{2,1},{3,1}}
    };
    const double k = p.beatsPerBar / 4.0;
    for (int bar = 0; bar < p.bars; ++bar) {
        const auto cn = chords[bar % chords.size()].notes(p.key, -2);
        const auto& pat = pats[pick(static_cast<int>(pats.size()))];
        for (std::size_t i = 0; i < pat.size(); ++i) {
            NoteEvent e;
            e.start  = bar * p.beatsPerBar + pat[i].first * k;
            e.length = pat[i].second * k;
            e.midi   = cn[0];
            if (i + 1 == pat.size() && uni() < 0.35) e.midi = uni() < 0.5 ? cn[0] + 12 : cn[2];
            e.legato = uni() < 0.30;
            if (!e.legato) e.length *= 0.8;
            e.velocity = (i == 0) ? 0.95f : 0.75f;
            t.notes.push_back(e);
        }
    }
    return t;
}

Track Generator::drumTrack(const Project& p, const GenOptions& o) {
    Track t; t.name = "Drums";
    t.inst.kind = InstKind::Drums; t.inst.gain = 0.85f;
    auto add = [&](int midi, double beat, float vel) {
        NoteEvent e; e.start = beat; e.length = 0.25; e.midi = midi; e.velocity = vel;
        t.notes.push_back(e);
    };
    const double k = p.beatsPerBar / 4.0;
    for (int bar = 0; bar < p.bars; ++bar) {
        const double b0 = bar * p.beatsPerBar;
        add(36, b0, 0.95f); add(36, b0 + 2 * k, 0.85f);
        if (uni() < 0.35) add(36, b0 + 2.5 * k, 0.7f);
        add(38, b0 + 1 * k, 0.9f); add(38, b0 + 3 * k, 0.9f);
        for (double b = 0; b < 4; b += 0.5)
            if (uni() < o.density) add(42, b0 + b * k, b == 0 ? 0.7f : 0.45f);
        if (bar % 4 == 3)                                   // сбивка
            for (double b = 3; b < 4; b += 0.25) add(38, b0 + b * k, 0.5f + 0.4f * static_cast<float>(b - 3));
    }
    return t;
}

} // namespace ms