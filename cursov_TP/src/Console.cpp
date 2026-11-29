#include "music/Console.h"
#include "music/Theory.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <string>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <conio.h>        // <-- _kbhit / _getch
#else
  #include <sys/select.h>
  #include <unistd.h>
#endif

namespace ms::ui {
namespace {
const char* RST = "\033[0m";  const char* CYAN = "\033[36m";
const char* YEL = "\033[33m"; const char* GREY = "\033[90m";
const char* GRN = "\033[32m"; const char* MAG  = "\033[35m";
}

void init() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8); SetConsoleCP(CP_UTF8);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE); DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

int keyHit() {
#ifdef _WIN32
    return _kbhit() ? _getch() : 0;
#else
    fd_set fds; FD_ZERO(&fds); FD_SET(STDIN_FILENO, &fds);
    timeval tv{0, 0};
    if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0) return getchar();
    return 0;
#endif
}

void banner() {
    std::cout << CYAN
        << "==========================================================\n"
        << "   CONSOLE MUSIC STUDIO 1.0  —  сервис генерации музыки\n"
        << "   курсовая работа, тема 1 «Сервис генерации случайной музыки»\n"
        << "==========================================================\n" << RST;
}

void help() {
    std::cout <<
    " new [имя]                 новая композиция\n"
    " key <тоника> <лад>        напр.: key A minor | key C major | key D dorian\n"
    " scales                    список ладов\n"
    " bpm <30..300> | bars <N> | seed <N|random>\n"
    " prog list | prog <id>     аккордовая прогрессия\n"
    " gen [all|melody|chords|bass|drums] [prog] [density]\n"
    " show | roll <трек> | mute <трек>\n"
    " inst <трек> wave=saw gain=0.6 glide=0.08 adsr=0.01,0.1,0.6,0.2 ...\n"
    " add <трек> <start> <len> <нота> [vel] [legato]   напр.: add 3 0 1 A4 0.9 1\n"
    " del <трек> <индекс ноты>\n"
    " play | stop               воспроизведение (q — останов)\n"
    " save <файл.cmf> | load <файл.cmf> | export <файл.wav>\n"
    " info | help | quit\n";
}

void showProject(const Project& p) {
    std::cout << GRN << "\n[" << p.title << "]" << RST
              << "  BPM " << p.bpm << "  |  " << p.key.toString()
              << "  |  тактов " << p.bars << " (" << p.beatsPerBar << "/4)"
              << "  |  seed " << p.seed << "  |  прогрессия " << p.progression << "\n";

    const auto& prs = progressions();
    auto it = std::find_if(prs.begin(), prs.end(),
                           [&](const auto& x) { return x.first == p.progression; });
    if (it != prs.end()) {
        std::cout << "  Гармония: ";
        for (int b = 0; b < p.bars; ++b)
            std::cout << MAG << makeChord(it->second[b % it->second.size()]).name(p.key) << RST << " | ";
        std::cout << "\n";
    }
    std::cout << "  №  Трек      Тип     Волна      Нот   Gain  Glide  Mute\n";
    for (std::size_t i = 0; i < p.tracks.size(); ++i) {
        const auto& t = p.tracks[i];
        std::cout << "  " << i << "  " << std::left << std::setw(10) << t.name << std::right
                  << std::setw(7) << (t.inst.kind == InstKind::Drums ? "drums" : (t.inst.mono ? "mono" : "poly"))
                  << std::setw(11) << waveName(t.inst.wave)
                  << std::setw(6) << t.notes.size()
                  << std::setw(7) << std::fixed << std::setprecision(2) << t.inst.gain
                  << std::setw(7) << t.inst.glide
                  << std::setw(6) << (t.muted ? "да" : "-") << "\n";
    }
    std::cout << "  Длительность: " << std::setprecision(1)
              << p.lengthBeats() * p.secondsPerBeat() << " с\n\n";
}

void showRoll(const Project& p, std::size_t idx) {
    if (idx >= p.tracks.size()) { std::cout << "Нет трека " << idx << "\n"; return; }
    const Track& t = p.tracks[idx];
    if (t.notes.empty()) { std::cout << "Трек пуст\n"; return; }

    int lo = 127, hi = 0;
    for (const auto& n : t.notes) { lo = std::min(lo, n.midi); hi = std::max(hi, n.midi); }
    const int cols = std::min(100, static_cast<int>(p.lengthBeats() * 2));
    const double step = p.lengthBeats() / cols;

    std::cout << "\nPiano Roll: трек " << idx << " («" << t.name << "»);  '>' начало, '=' тело, '~' legato\n     ";
    for (int c = 0; c < cols; ++c)
        std::cout << (std::fmod(c * step, p.beatsPerBar) < 1e-9 ? '|' : ' ');
    std::cout << "\n";

    for (int m = hi; m >= lo; --m) {
        std::cout << (p.key.contains(m) ? CYAN : GREY) << std::setw(4) << noteName(m) << RST << " ";
        for (int c = 0; c < cols; ++c) {
            const double b0 = c * step, b1 = b0 + step;
            char ch = (std::fmod(b0, p.beatsPerBar) < 1e-9) ? '|' : ' ';
            bool note = false;
            for (const auto& n : t.notes) {
                if (n.midi != m) continue;
                if (n.start < b1 - 1e-9 && n.start + n.length > b0 + 1e-9) {
                    ch = (n.start >= b0 - 1e-9) ? '>' : (n.legato ? '~' : '=');
                    note = true; break;
                }
            }
            std::cout << (note ? YEL : GREY) << ch << RST;
        }
        std::cout << "\n";
    }
    std::cout << "\n";
}

void progress(double pos, double total, const Project& p) {
    constexpr int W = 40;
    const double f = total > 0 ? std::min(1.0, pos / total) : 0.0;
    const int filled = static_cast<int>(f * W);
    const int bar = std::min(p.bars, static_cast<int>(pos / p.secondsPerBeat() / p.beatsPerBar) + 1);
    std::cout << "\r" << GRN << "[" << std::string(filled, '#') << std::string(W - filled, '.') << "]" << RST
              << std::fixed << std::setprecision(1) << " " << pos << "/" << total << " с   такт "
              << bar << "/" << p.bars << "   (q — стоп)   " << std::flush;
}

void renderProgress(double v) {
    std::cout << "\rРендер треков: " << static_cast<int>(v * 100) << "%   " << std::flush;
}

} // namespace ms::ui