#include "music/IO.h"
#include "music/Exceptions.h"
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <cctype>

namespace ms {

// ------------------------------ сохранение ------------------------------
void saveProject(const Project& p, const std::string& path) {
    std::ofstream f(path);
    if (!f) throw FileError("не удалось создать файл: " + path);
    f << std::fixed << std::setprecision(4);
    f << "CMF 1\n";
    f << "title \"" << p.title << "\"\n";
    f << "bpm " << p.bpm << "\nbars " << p.bars << "\nmeter " << p.beatsPerBar << "\n";
    f << "key " << pitchClassName(p.key.tonic) << " " << scaleDef(p.key.type).id << "\n";
    f << "seed " << p.seed << "\nmaster " << p.master << "\nprogression " << p.progression << "\n";
    for (const auto& t : p.tracks) {
        const auto& i = t.inst;
        f << "track \"" << t.name << "\"\n";
        f << "inst kind=" << (i.kind == InstKind::Drums ? "drums" : "synth")
          << " wave=" << waveName(i.wave) << " gain=" << i.gain << " pan=" << i.pan
          << " mono=" << (i.mono ? 1 : 0) << " glide=" << i.glide << " overlap=" << i.overlap
          << " cutoff=" << i.cutoff << " muted=" << (t.muted ? 1 : 0)
          << " adsr=" << i.env.attack << ',' << i.env.decay << ',' << i.env.sustain << ',' << i.env.release
          << "\n";
        for (const auto& n : t.notes)
            f << "note " << n.start << " " << n.length << " " << noteName(n.midi)
              << " " << n.velocity << " legato=" << (n.legato ? 1 : 0) << "\n";
    }
    if (!f) throw FileError("ошибка записи: " + path);
}

// ------------------------------ загрузка ------------------------------
namespace {
double toNum(const std::string& s, std::size_t line) {
    try { return std::stod(s); }
    catch (const std::exception&) { throw FormatError(line, "ожидалось число, получено '" + s + "'"); }
}
std::unordered_map<std::string, std::string> attrs(const std::string& s) {
    static const std::regex kv(R"((\w+)=("[^"]*"|\S+))");
    std::unordered_map<std::string, std::string> m;
    for (auto it = std::sregex_iterator(s.begin(), s.end(), kv); it != std::sregex_iterator(); ++it)
        m[(*it)[1].str()] = (*it)[2].str();
    return m;
}
std::vector<double> csv(const std::string& s) {                 // итератор по «отрицательным» совпадениям
    static const std::regex comma(",");
    std::vector<double> v;
    for (auto it = std::sregex_token_iterator(s.begin(), s.end(), comma, -1);
         it != std::sregex_token_iterator(); ++it)
        v.push_back(std::stod(it->str()));
    return v;
}
} // namespace

Project loadProject(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw FileError("не удалось открыть файл: " + path);

    Project p; p.tracks.clear();
    std::string line;
    std::size_t no = 0;
    Track* cur = nullptr;

    static const std::regex reHeader (R"(^CMF\s+1\s*$)");
    static const std::regex reComment(R"(^\s*(#.*)?$)");
    static const std::regex reCmd    (R"(^\s*(\w+)\s*(.*)$)");
    static const std::regex reQuoted (R"re("([^"]*)")re");   // <-- разделитель re
    static const std::regex reKey    (R"(^(\S+)\s+(\S+)\s*$)");
    static const std::regex reNote   (R"(^note\s+(\S+)\s+(\S+)\s+(\S+)(?:\s+(\S+))?(?:\s+(.*))?$)");

    while (std::getline(f, line)) {
        ++no;
        if (std::regex_match(line, reComment)) continue;
        if (no == 1) {
            if (!std::regex_match(line, reHeader)) throw FormatError(no, "ожидается заголовок 'CMF 1'");
            continue;
        }
        std::smatch m;
        if (!std::regex_match(line, m, reCmd)) throw FormatError(no, "не разобрано: " + line);
        const std::string cmd = m[1].str(), rest = m[2].str();

        if (cmd == "title") {
            std::smatch q; if (!std::regex_search(rest, q, reQuoted)) throw FormatError(no, "ожидается \"имя\"");
            p.title = q[1].str();
        } else if (cmd == "bpm")    { p.bpm = toNum(rest, no);
                                      if (p.bpm < 30 || p.bpm > 300) throw FormatError(no, "BPM вне 30..300"); }
        else if (cmd == "bars")   { p.bars = static_cast<int>(toNum(rest, no));
                                      if (p.bars < 1 || p.bars > 256) throw FormatError(no, "bars вне 1..256"); }
        else if (cmd == "meter")  { p.beatsPerBar = static_cast<int>(toNum(rest, no)); }
        else if (cmd == "master") { p.master = static_cast<float>(toNum(rest, no)); }
        else if (cmd == "seed")   { p.seed = static_cast<std::uint32_t>(toNum(rest, no)); }
        else if (cmd == "progression") { p.progression = rest; }
        else if (cmd == "key") {
            std::smatch k; if (!std::regex_match(rest, k, reKey)) throw FormatError(no, "key <тоника> <лад>");
            try { p.key.tonic = pitchClassFromName(k[1].str()); p.key.type = scaleFromName(k[2].str()); }
            catch (const Error& e) { throw FormatError(no, e.what()); }
        } else if (cmd == "track") {
            std::smatch q; if (!std::regex_search(rest, q, reQuoted)) throw FormatError(no, "track \"имя\"");
            p.tracks.push_back(Track{});
            cur = &p.tracks.back();
            cur->name = q[1].str();
        } else if (cmd == "inst") {
            if (!cur) throw FormatError(no, "inst вне трека");
            auto a = attrs(rest);
            auto has = [&](const char* k) { return a.count(k) != 0; };
            if (has("kind"))  cur->inst.kind = a["kind"] == "drums" ? InstKind::Drums : InstKind::Synth;
            if (has("wave"))  cur->inst.wave = waveFromName(a["wave"]);
            if (has("gain"))  cur->inst.gain = static_cast<float>(toNum(a["gain"], no));
            if (has("pan"))   cur->inst.pan  = static_cast<float>(toNum(a["pan"], no));
            if (has("mono"))  cur->inst.mono = toNum(a["mono"], no) != 0;
            if (has("muted")) cur->muted     = toNum(a["muted"], no) != 0;
            if (has("glide"))   cur->inst.glide   = toNum(a["glide"], no);
            if (has("overlap")) cur->inst.overlap = toNum(a["overlap"], no);
            if (has("cutoff"))  cur->inst.cutoff  = toNum(a["cutoff"], no);
            if (has("adsr")) {
                auto v = csv(a["adsr"]);
                if (v.size() != 4) throw FormatError(no, "adsr=A,D,S,R");
                cur->inst.env = {v[0], v[1], v[2], v[3]};
            }
        } else if (cmd == "note") {
            if (!cur) throw FormatError(no, "note вне трека");
            std::smatch n;
            if (!std::regex_match(line, n, reNote)) throw FormatError(no, "note <start> <len> <pitch> [vel]");
            NoteEvent e;
            e.start  = toNum(n[1].str(), no);
            e.length = toNum(n[2].str(), no);
            const std::string pitch = n[3].str();
            try {
                e.midi = (std::isdigit(static_cast<unsigned char>(pitch[0])) || pitch[0] == '-')
                       ? static_cast<int>(toNum(pitch, no)) : noteFromName(pitch);
            } catch (const Error& err) { throw FormatError(no, err.what()); }
            if (n[4].matched) e.velocity = static_cast<float>(toNum(n[4].str(), no));
            if (n[5].matched) { auto a = attrs(n[5].str()); if (a.count("legato")) e.legato = a["legato"] != "0"; }
            if (e.midi < 0 || e.midi > 127) throw FormatError(no, "нота вне диапазона MIDI");
            cur->notes.push_back(e);
        } else throw FormatError(no, "неизвестная директива: " + cmd);
    }
    return p;
}

// ------------------------------ WAV ------------------------------
namespace {
void put32(std::ostream& o, std::uint32_t v) {
    const char b[4] = {char(v & 255), char((v >> 8) & 255), char((v >> 16) & 255), char((v >> 24) & 255)};
    o.write(b, 4);
}
void put16(std::ostream& o, std::uint16_t v) {
    const char b[2] = {char(v & 255), char((v >> 8) & 255)};
    o.write(b, 2);
}
} // namespace

void writeWavPcm(const std::string& path, const std::vector<std::int16_t>& pcm, int sr, int ch) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw FileError("не удалось создать WAV: " + path);
    const auto dataBytes = static_cast<std::uint32_t>(pcm.size() * 2);
    f.write("RIFF", 4); put32(f, 36 + dataBytes); f.write("WAVE", 4);
    f.write("fmt ", 4); put32(f, 16); put16(f, 1);
    put16(f, static_cast<std::uint16_t>(ch));
    put32(f, static_cast<std::uint32_t>(sr));
    put32(f, static_cast<std::uint32_t>(sr * ch * 2));
    put16(f, static_cast<std::uint16_t>(ch * 2)); put16(f, 16);
    f.write("data", 4); put32(f, dataBytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(dataBytes));
    if (!f) throw FileError("ошибка записи WAV: " + path);
}

void writeWav(const std::string& path, const AudioBuffer& buf) {
    writeWavPcm(path, toPcm16(buf), buf.sampleRate, buf.channels);
}

} // namespace ms