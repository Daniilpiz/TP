#include "music/Theory.h"
#include "music/Exceptions.h"
#include <algorithm>
#include <cctype>
#include <regex>

namespace ms {

const std::vector<ScaleDef>& scales() {
    static const std::vector<ScaleDef> t = {
        {"major",          "ionian", "Мажор (ионийский)",        {0,2,4,5,7,9,11}},
        {"minor",          "aeolian","Натуральный минор (эолийский)",{0,2,3,5,7,8,10}},
        {"harmonic_minor", "harm",   "Гармонический минор",      {0,2,3,5,7,8,11}},
        {"melodic_minor",  "mel",    "Мелодический минор",       {0,2,3,5,7,9,11}},
        {"dorian",         "",       "Дорийский",                {0,2,3,5,7,9,10}},
        {"phrygian",       "",       "Фригийский",               {0,1,3,5,7,8,10}},
        {"lydian",         "",       "Лидийский",                {0,2,4,6,7,9,11}},
        {"mixolydian",     "",       "Миксолидийский",           {0,2,4,5,7,9,10}},
        {"locrian",        "",       "Локрийский",               {0,1,3,5,6,8,10}},
        {"pent_major",     "pmaj",   "Мажорная пентатоника",     {0,2,4,7,9}},
        {"pent_minor",     "pmin",   "Минорная пентатоника",     {0,3,5,7,10}},
        {"blues",          "",       "Блюзовая",                 {0,3,5,6,7,10}},
    };
    return t;
}

const ScaleDef& scaleDef(ScaleType t) { return scales().at(static_cast<std::size_t>(t)); }

static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

ScaleType scaleFromName(const std::string& n) {
    const std::string s = lower(n);
    for (std::size_t i = 0; i < scales().size(); ++i)
        if (s == scales()[i].id || (*scales()[i].alias && s == scales()[i].alias))
            return static_cast<ScaleType>(i);
    throw Error("неизвестный лад: " + n);
}

int pitchClassFromName(const std::string& n) {
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    if (n.empty()) throw Error("пустое имя тоники");
    const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(n[0])));
    if (c < 'A' || c > 'G') throw Error("неверная тоника: " + n);
    int pc = base[c - 'A'];
    for (std::size_t i = 1; i < n.size(); ++i) {
        if (n[i] == '#') ++pc;
        else if (n[i] == 'b') --pc;
        else throw Error("неверная тоника: " + n);
    }
    return (pc % 12 + 12) % 12;
}

std::string pitchClassName(int pc) {
    static const char* n[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return n[((pc % 12) + 12) % 12];
}

std::string noteName(int midi) { return pitchClassName(midi % 12) + std::to_string(midi / 12 - 1); }

int noteFromName(const std::string& s) {                       // тема 3: регулярные выражения
    static const std::regex re(R"(^([A-Ga-g])([#b]?)(-?\d{1,2})$)");
    std::smatch m;
    if (!std::regex_match(s, m, re)) throw Error("неверная нота: " + s);
    return (std::stoi(m[3].str()) + 1) * 12 + pitchClassFromName(m[1].str() + m[2].str());
}

int Key::size() const { return static_cast<int>(scaleDef(type).steps.size()); }

int Key::degreeToMidi(int degree, int octave) const {
    const auto& st = scaleDef(type).steps;
    const int n = static_cast<int>(st.size());
    const int o = static_cast<int>(std::floor(static_cast<double>(degree) / n));
    const int i = degree - o * n;
    return 60 + tonic + 12 * (octave + o) + st[i];
}

bool Key::contains(int midi) const {
    const int pc = ((midi - tonic) % 12 + 12) % 12;
    const auto& st = scaleDef(type).steps;
    return std::find(st.begin(), st.end(), pc) != st.end();
}

int Key::snap(int midi) const {
    if (contains(midi)) return midi;
    for (int d = 1; d < 6; ++d) {
        if (contains(midi - d)) return midi - d;
        if (contains(midi + d)) return midi + d;
    }
    return midi;
}

std::string Key::toString() const { return pitchClassName(tonic) + " " + scaleDef(type).id; }

std::vector<int> Chord::notes(const Key& k, int octave) const {
    std::vector<int> v;
    v.reserve(degrees.size());
    for (int d : degrees) v.push_back(k.degreeToMidi(d, octave));
    return v;
}

std::string Chord::name(const Key& k) const {
    const auto v = notes(k, 0);
    std::string s = pitchClassName(((v[0] % 12) + 12) % 12);
    if (v.size() < 3) return s + "5";
    const int third = v[1] - v[0], fifth = v[2] - v[0];
    const bool minor = third == 3, dim = fifth == 6, aug = fifth == 8;
    if (dim) s += "dim"; else if (aug) s += "aug"; else if (minor) s += "m";
    if (v.size() > 3) {
        const int sev = v[3] - v[0];
        if (sev == 11)      s += minor ? "(maj7)" : "maj7";
        else if (sev == 10) s += dim ? "7b5" : "7";
        else if (sev == 9)  s += "7";
    }
    return s;
}

Chord makeChord(int rootDegree, int ext) {
    Chord c;
    c.root = rootDegree;
    c.degrees = {rootDegree, rootDegree + 2, rootDegree + 4};
    if (ext >= 1) c.degrees.push_back(rootDegree + 6);
    if (ext >= 2) c.degrees.push_back(rootDegree + 8);
    return c;
}

const std::vector<std::pair<std::string, std::vector<int>>>& progressions() {
    static const std::vector<std::pair<std::string, std::vector<int>>> p = {
        {"pop",     {0,4,5,3}},                 // I–V–vi–IV
        {"jazz",    {1,4,0,0}},                 // ii–V–I
        {"andalus", {0,6,5,4}},                 // i–VII–VI–V
        {"epic",    {0,5,2,6}},                 // i–VI–III–VII
        {"canon",   {0,4,5,2,3,0,3,4}},
        {"blues12", {0,0,0,0,3,3,0,0,4,3,0,4}},
        {"fifties", {0,5,3,4}},
        {"modal",   {0,6,3,0}}
    };
    return p;
}

static int nearestOctave(int pitch, int ref) {
    int best = pitch, bd = 1000;
    for (int o = -3; o <= 3; ++o) {
        const int c = pitch + 12 * o, d = std::abs(c - ref);
        if (d < bd) { bd = d; best = c; }
    }
    return best;
}

std::vector<int> voiceLead(const std::vector<int>& prev, const std::vector<int>& next) {
    if (prev.empty() || next.empty()) return next;
    std::vector<int> best = next;
    double bestCost = 1e18;
    for (std::size_t r = 0; r < next.size(); ++r) {
        std::vector<int> cand(next.size());
        double cost = 0.0;
        for (std::size_t i = 0; i < next.size(); ++i) {
            const int ref = prev[std::min(i, prev.size() - 1)];
            const int v = nearestOctave(next[(i + r) % next.size()], ref);
            cand[i] = v;
            cost += std::abs(v - ref);
            if (v < 45) cost += (45 - v) * 0.7;
            if (v > 79) cost += (v - 79) * 0.7;
        }
        std::sort(cand.begin(), cand.end());
        if (cost < bestCost) { bestCost = cost; best = cand; }
    }
    return best;
}

} // namespace ms