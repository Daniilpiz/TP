#include "music/Audio.h"
#include "music/Console.h"
#include "music/Exceptions.h"
#include "music/Generator.h"
#include "music/IO.h"
#include "music/Synth.h"
#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
#include <future>
#include <iostream>
#include <regex>
#include <thread>
#include <unordered_map>
#include <algorithm>
#include <cctype>

using namespace ms;
using Args = std::vector<std::string>;

namespace {
Args tokenize(const std::string& s) {
    static const std::regex re(R"("[^"]*"|\S+)");
    Args out;
    for (auto it = std::sregex_iterator(s.begin(), s.end(), re); it != std::sregex_iterator(); ++it) {
        std::string v = it->str();
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        out.push_back(v);
    }
    return out;
}
double num(const std::string& s) {
    try { return std::stod(s); } catch (...) { throw CommandError("ожидалось число: " + s); }
}
std::string need(const Args& a, std::size_t i, const char* msg) {
    if (i >= a.size()) throw CommandError(std::string("не хватает аргумента: ") + msg);
    return a[i];
}

class Application {
public:
    Application() : audio_(createAudioBackend()), renderer_(44100) {
        project_.title = "Demo";
        project_.key = Key{9, ScaleType::NaturalMinor};
        Generator g(project_.seed);
        g.generate(project_, GenOptions{});
        registerCommands();
    }

    void run() {
        ui::banner();
        std::cout << "Аудиоподсистема: " << audio_->name() << ". Введите 'help'.\n";
        ui::showProject(project_);
        std::string line;
        while (running_) {
            std::cout << YEL << "studio> " << RST << std::flush;
            if (!std::getline(std::cin, line)) break;
            auto a = tokenize(line);
            if (a.empty()) continue;
            auto it = cmds_.find(a[0]);
            try {
                if (it == cmds_.end()) throw CommandError("неизвестная команда: " + a[0]);
                it->second(Args(a.begin() + 1, a.end()));
            } catch (const Error& e) {           // тема 6: перехват на уровне контроллера
                std::cerr << "Ошибка: " << e.what() << "\n";
            } catch (const std::exception& e) {
                std::cerr << "Внутренняя ошибка: " << e.what() << "\n";
            }
        }
        audio_->stop();
        std::cout << "Выход.\n";
    }

private:
    const char* YEL = "\033[33m"; const char* RST = "\033[0m";

    void registerCommands() {
        cmds_["help"] = [](const Args&) { ui::help(); };
        cmds_["quit"] = cmds_["exit"] = [this](const Args&) { running_ = false; };

        cmds_["scales"] = [](const Args&) {
            for (const auto& s : scales()) std::cout << "  " << s.id << "  — " << s.title << "\n";
        };

        cmds_["new"] = [this](const Args& a) {
            audio_->stop();
            project_ = Project{};
            if (!a.empty()) project_.title = a[0];
            Generator g(project_.seed);
            g.generate(project_, GenOptions{});
            ui::showProject(project_);
        };

        cmds_["key"] = [this](const Args& a) {
            Key k;
            k.tonic = pitchClassFromName(need(a, 0, "тоника"));
            k.type  = scaleFromName(need(a, 1, "лад"));
            project_.key = k;
            for (auto& t : project_.tracks)
                if (t.inst.kind == InstKind::Synth)
                    for (auto& n : t.notes) n.midi = k.snap(n.midi);   // приведение к ладу
            std::cout << "Тональность: " << k.toString() << ", ноты приведены к ладу\n";
        };

        cmds_["bpm"] = [this](const Args& a) {
            const double v = num(need(a, 0, "bpm"));
            if (v < 30 || v > 300) throw CommandError("BPM должен быть 30..300");
            project_.bpm = v;
        };
        cmds_["bars"] = [this](const Args& a) {
            const int v = static_cast<int>(num(need(a, 0, "bars")));
            if (v < 1 || v > 64) throw CommandError("bars 1..64");
            project_.bars = v;
        };
        cmds_["seed"] = [this](const Args& a) {
            const std::string s = need(a, 0, "seed|random");
            project_.seed = (s == "random") ? static_cast<std::uint32_t>(std::time(nullptr))
                                            : static_cast<std::uint32_t>(num(s));
            std::cout << "seed = " << project_.seed << " (запустите gen)\n";
        };

        cmds_["prog"] = [this](const Args& a) {
            const std::string s = need(a, 0, "list|id");
            if (s == "list") {
                for (const auto& p : progressions()) {
                    std::cout << "  " << p.first << ": ";
                    for (int d : p.second) std::cout << makeChord(d).name(project_.key) << " ";
                    std::cout << "\n";
                }
                return;
            }
            const auto& prs = progressions();
            if (std::none_of(prs.begin(), prs.end(), [&](const auto& x) { return x.first == s; }))
                throw CommandError("нет прогрессии " + s);
            project_.progression = s;
        };

        cmds_["gen"] = [this](const Args& a) {
            GenOptions o;
            o.progression = project_.progression;
            const std::string part = a.empty() ? "all" : a[0];
            if (a.size() > 1) o.progression = a[1];
            if (a.size() > 2) o.density = std::max(0.1, std::min(1.0, num(a[2])));
            o.drums  = part == "all" || part == "drums";
            o.bass   = part == "all" || part == "bass";
            o.chords = part == "all" || part == "chords";
            o.melody = part == "all" || part == "melody";
            if (!(o.drums || o.bass || o.chords || o.melody)) throw CommandError("часть: all|melody|chords|bass|drums");

            Project tmp = project_;
            Generator g(project_.seed);
            g.generate(tmp, o);
            project_.progression = tmp.progression;
            if (part == "all") project_.tracks = std::move(tmp.tracks);
            else for (auto& nt : tmp.tracks) {
                auto it = std::find_if(project_.tracks.begin(), project_.tracks.end(),
                                       [&](const Track& t) { return t.name == nt.name; });
                if (it != project_.tracks.end()) *it = nt; else project_.tracks.push_back(nt);
            }
            ui::showProject(project_);
        };

        cmds_["show"] = [this](const Args&) { ui::showProject(project_); };
        cmds_["roll"] = [this](const Args& a) {
            ui::showRoll(project_, static_cast<std::size_t>(num(need(a, 0, "номер трека"))));
        };
        cmds_["mute"] = [this](const Args& a) {
            const auto i = static_cast<std::size_t>(num(need(a, 0, "трек")));
            if (i >= project_.tracks.size()) throw CommandError("нет такого трека");
            project_.tracks[i].muted = !project_.tracks[i].muted;
        };

        cmds_["inst"] = [this](const Args& a) {
            const auto i = static_cast<std::size_t>(num(need(a, 0, "трек")));
            if (i >= project_.tracks.size()) throw CommandError("нет такого трека");
            auto& in = project_.tracks[i].inst;
            static const std::regex kv(R"((\w+)=(.+))");
            for (std::size_t k = 1; k < a.size(); ++k) {
                std::smatch m;
                if (!std::regex_match(a[k], m, kv)) throw CommandError("ожидается ключ=значение: " + a[k]);
                const std::string key = m[1], val = m[2];
                if      (key == "wave")    in.wave = waveFromName(val);
                else if (key == "gain")    in.gain = static_cast<float>(num(val));
                else if (key == "pan")     in.pan  = static_cast<float>(num(val));
                else if (key == "glide")   in.glide = num(val);
                else if (key == "overlap") in.overlap = num(val);
                else if (key == "cutoff")  in.cutoff = num(val);
                else if (key == "mono")    in.mono = num(val) != 0;
                else if (key == "adsr") {
                    static const std::regex comma(",");
                    std::vector<double> v;
                    for (auto it = std::sregex_token_iterator(val.begin(), val.end(), comma, -1);
                         it != std::sregex_token_iterator(); ++it) v.push_back(num(it->str()));
                    if (v.size() != 4) throw CommandError("adsr=A,D,S,R");
                    in.env = {v[0], v[1], v[2], v[3]};
                }
                else throw CommandError("неизвестный параметр: " + key);
            }
        };

        cmds_["add"] = [this](const Args& a) {
            const auto i = static_cast<std::size_t>(num(need(a, 0, "трек")));
            if (i >= project_.tracks.size()) throw CommandError("нет такого трека");
            NoteEvent e;
            e.start  = num(need(a, 1, "start"));
            e.length = num(need(a, 2, "length"));
            const std::string pitch = need(a, 3, "нота");
            e.midi = std::isdigit(static_cast<unsigned char>(pitch[0]))
                   ? static_cast<int>(num(pitch)) : noteFromName(pitch);
            if (a.size() > 4) e.velocity = static_cast<float>(num(a[4]));
            if (a.size() > 5) e.legato = num(a[5]) != 0;
            project_.tracks[i].notes.push_back(e);
        };
        cmds_["del"] = [this](const Args& a) {
            const auto i = static_cast<std::size_t>(num(need(a, 0, "трек")));
            const auto j = static_cast<std::size_t>(num(need(a, 1, "индекс ноты")));
            if (i >= project_.tracks.size() || j >= project_.tracks[i].notes.size())
                throw CommandError("индекс вне диапазона");
            project_.tracks[i].notes.erase(project_.tracks[i].notes.begin() + j);
        };

        cmds_["play"] = [this](const Args&) {
            audio_->stop();
            std::atomic<double> prog{0.0};
            const auto t0 = std::chrono::steady_clock::now();
            auto fut = std::async(std::launch::async,
                                  [this, &prog] { return renderer_.render(project_, &prog); });
            while (fut.wait_for(std::chrono::milliseconds(30)) != std::future_status::ready)
                ui::renderProgress(prog.load());
            const AudioBuffer buf = fut.get();
            const auto dt = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - t0).count();
            ui::renderProgress(1.0);
            std::cout << "\nОтрендерено за " << dt << " мс, " << buf.duration() << " с, "
                      << buf.sampleRate << " Гц, стерео. Потоков ЦП: "
                      << std::thread::hardware_concurrency() << "\n";
            audio_->play(toPcm16(buf), buf.sampleRate, buf.channels);
            while (audio_->isPlaying()) {
                ui::progress(audio_->position(), audio_->duration(), project_);
                const int c = ui::keyHit();
                if (c == 'q' || c == 'Q' || c == 27) { audio_->stop(); break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            ui::progress(audio_->duration(), audio_->duration(), project_);
            std::cout << "\n";
            if (!audio_->lastError().empty()) std::cout << "Аудио: " << audio_->lastError() << "\n";
        };
        cmds_["stop"]   = [this](const Args&) { audio_->stop(); };
        cmds_["save"]   = [this](const Args& a) { saveProject(project_, need(a, 0, "файл"));
                                                  std::cout << "Сохранено.\n"; };
        cmds_["load"]   = [this](const Args& a) { audio_->stop(); project_ = loadProject(need(a, 0, "файл"));
                                                  ui::showProject(project_); };
        cmds_["export"] = [this](const Args& a) { writeWav(need(a, 0, "файл.wav"), renderer_.render(project_));
                                                  std::cout << "WAV записан.\n"; };
        cmds_["info"]   = [this](const Args&) {
            std::cout << "Устройство: " << audio_->name() << "\nЧастота: " << renderer_.sampleRate()
                      << " Гц\nПотоков ЦП: " << std::thread::hardware_concurrency()
                      << "\nНот всего: " << [this] { std::size_t s = 0;
                            for (const auto& t : project_.tracks) s += t.notes.size(); return s; }()
                      << "\n";
        };
    }

    Project project_;
    std::unique_ptr<IAudioBackend> audio_;
    Renderer renderer_;
    bool running_ = true;
    std::unordered_map<std::string, std::function<void(const Args&)>> cmds_;
};
} // namespace

int main(int argc, char** argv) {
    try {
        ui::init();
        Application app;
        if (argc > 1) std::cout << "Подсказка: load " << argv[1] << "\n";
        app.run();
    } catch (const std::exception& e) {
        std::cerr << "Критическая ошибка: " << e.what() << "\n";
        return 1;
    }
    return 0;
}