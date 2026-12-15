#pragma once
// Sons de l'application : plugins\StreetContacts\glass\<nom>.wav, lus une fois au demarrage puis joues depuis la
// memoire (SND_MEMORY). Chaque fichier est verifie (RIFF/WAVE, chunk fmt PCM 8 ou 16 bits, chunk data) :
// absent, invalide ou muet -> un son de remplacement est synthetise et la raison est journalisee.
// Volume 0-100 applique aux echantillons (le volume du jeu et de Windows n'est pas touche) ; muet -> rien.
// Un seul son a la fois (limite de PlaySound) : un son plus important interrompt un son moins important,
// l'inverse est ignore tant que le premier joue ; a importance egale, le plus recent remplace l'ancien.
#include "Text.hpp"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
namespace sc::sound {

struct Pcm {
    unsigned channels{}, rate{}, bits{};
    std::vector<uint8_t> data;  // echantillons bruts
    unsigned peak{};            // amplitude maximale, ramenee sur 16 bits (0..32768)
    unsigned millis() const {
        const unsigned frame = channels * bits / 8;
        return frame && rate ? unsigned(uint64_t(data.size() / frame) * 1000 / rate) : 0;
    }
};
inline constexpr unsigned kSilentPeak = 64;     // en dessous : fichier juge muet
inline constexpr size_t kMaxFile = 4u << 20;    // 4 Mo : au-dela, refuse
inline constexpr unsigned kMaxMillis = 10'000;  // 10 s : au-dela, refuse (bloquerait les autres sons)

inline uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

// Lit un WAV en memoire. Renvoie "" si valide, sinon la raison (pour le journal).
inline std::string parse(const std::vector<uint8_t>& f, Pcm& out) {
    out = {};
    if (f.size() < 12 || std::memcmp(f.data(), "RIFF", 4) || std::memcmp(f.data() + 8, "WAVE", 4))
        return "pas un fichier RIFF/WAVE";
    bool fmt = false;
    size_t pos = 12;
    while (pos + 8 <= f.size()) {
        const uint32_t len = le32(&f[pos + 4]);
        const size_t body = pos + 8;
        if (len > f.size() - body) return "chunk tronque";
        if (!std::memcmp(&f[pos], "fmt ", 4)) {
            if (len < 16) return "chunk fmt trop court";
            const uint16_t tag = le16(&f[body]);
            out.channels = le16(&f[body + 2]);
            out.rate = le32(&f[body + 4]);
            out.bits = le16(&f[body + 14]);
            if (tag != 1) return "format non PCM (" + std::to_string(tag) + ")";
            if (out.channels < 1 || out.channels > 2 || out.rate < 8000 || out.rate > 96000 ||
                (out.bits != 8 && out.bits != 16))
                return "PCM non pris en charge (" + std::to_string(out.channels) + " canaux, " +
                       std::to_string(out.rate) + " Hz, " + std::to_string(out.bits) + " bits)";
            fmt = true;
        } else if (!std::memcmp(&f[pos], "data", 4)) {
            if (!fmt) return "chunk data avant fmt";
            const size_t frame = out.channels * out.bits / 8;
            out.data.assign(f.begin() + body, f.begin() + body + (len - len % frame));
            if (out.data.empty()) return "aucun echantillon";
            if (out.millis() > kMaxMillis) return "trop long (" + std::to_string(out.millis()) + " ms)";
            for (size_t i = 0; i < out.data.size(); i += out.bits / 8) {
                const int s = out.bits == 16 ? int16_t(le16(&out.data[i])) : (int(out.data[i]) - 128) * 256;
                out.peak = std::max(out.peak, unsigned(std::abs(s)));
            }
            return out.peak < kSilentPeak ? "muet" : "";
        }
        pos = body + len + (len & 1);  // les chunks sont alignes sur 2 octets
    }
    return fmt ? "chunk data absent" : "chunk fmt absent";
}

// Fichier WAV complet (en-tete 44 octets) avec le volume applique (0-100).
inline std::vector<uint8_t> build(const Pcm& p, int volume) {
    const uint32_t n = uint32_t(p.data.size());
    std::vector<uint8_t> w(44 + n);
    auto put32 = [&](size_t at, uint32_t v) {
        for (int i = 0; i < 4; ++i) w[at + i] = uint8_t(v >> (8 * i));
    };
    auto put16 = [&](size_t at, unsigned v) {
        w[at] = uint8_t(v);
        w[at + 1] = uint8_t(v >> 8);
    };
    std::memcpy(&w[0], "RIFF", 4);
    put32(4, 36 + n);
    std::memcpy(&w[8], "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, p.channels);
    put32(24, p.rate);
    put32(28, p.rate * p.channels * p.bits / 8);
    put16(32, p.channels * p.bits / 8);
    put16(34, p.bits);
    std::memcpy(&w[36], "data", 4);
    put32(40, n);
    const int v = std::clamp(volume, 0, 100);
    for (uint32_t i = 0; i < n; i += p.bits / 8) {
        if (p.bits == 16)
            put16(44 + i, uint16_t(int16_t(int(int16_t(le16(&p.data[i]))) * v / 100)));
        else
            w[44 + i] = uint8_t(128 + (int(p.data[i]) - 128) * v / 100);
    }
    return w;
}

// Son de remplacement : bip court (16 bits, mono, 44,1 kHz) avec attaque et extinction douces.
inline Pcm synth(double hz, unsigned ms, int amplitude = 6000) {
    Pcm p{1, 44100, 16, {}, unsigned(amplitude)};
    const unsigned n = p.rate * ms / 1000;
    p.data.resize(size_t(n) * 2);
    for (unsigned i = 0; i < n; ++i) {
        const double t = double(i) / p.rate, env = std::min(1.0, std::min(i, n - i) / (0.005 * p.rate));
        const int16_t s = int16_t(amplitude * env * std::sin(2 * 3.14159265358979 * hz * t));
        p.data[2 * i] = uint8_t(s);
        p.data[2 * i + 1] = uint8_t(uint16_t(s) >> 8);
    }
    return p;
}

// Politique de lecture, sans appel systeme (testable) : faut-il jouer ce son maintenant ?
class Arbiter {
public:
    bool allow(int priority, unsigned millis, unsigned long long now) {
        if (now < until_ && priority < playing_) return false;  // un son plus important joue encore
        playing_ = priority;
        until_ = now + millis;
        return true;
    }
    void reset() { until_ = 0; }

private:
    int playing_ = 0;
    unsigned long long until_ = 0;
};

struct Def {
    const char* name;
    int priority;
    double fallbackHz;
    unsigned fallbackMs;
};
// Importance : ouverture > reponse = enregistrement > deplacement dans les listes.
inline constexpr Def kSounds[] = {
    {"open", 3, 880, 180},
    {"reply", 2, 660, 200},
    {"select", 2, 990, 120},
    {"tick", 1, 1320, 40},
};

class Player {
public:
    using Log = void (*)(bool warning, const char* text);
    // dir : dossier des .wav. Recharge tout ; journalise chaque fichier refuse.
    void load(const std::wstring& dir, int volume, bool mute, Log log = nullptr) {
        stop();
        sounds_.clear();
        mute_ = mute || volume <= 0;
        for (const Def& d : kSounds) {
            Pcm p;
            std::vector<uint8_t> file;
            std::string why = readFile(dir + L"\\" + utf16(d.name) + L".wav", file) ? parse(file, p) : "fichier absent";
            if (!why.empty()) {
                p = synth(d.fallbackHz, d.fallbackMs);
                if (log) {
                    char msg[160];
                    std::snprintf(msg, sizeof msg, "son %s.wav : %s, son de remplacement", d.name, why.c_str());
                    log(true, msg);
                }
            }
            sounds_[d.name] = {d.priority, p.millis(), build(p, volume), why.empty()};
        }
    }
    // Joue le son (asynchrone). false : muet, inconnu ou ecarte par un son plus important.
    bool play(const char* name, unsigned long long now) {
        auto it = sounds_.find(name);
        if (mute_ || it == sounds_.end() || !arbiter_.allow(it->second.priority, it->second.millis, now)) return false;
        return PlaySoundW(reinterpret_cast<LPCWSTR>(it->second.wav.data()), nullptr,
                          SND_MEMORY | SND_ASYNC | SND_NODEFAULT) != FALSE;
    }
    // A appeler avant de liberer les sons : PlaySound lit encore la memoire du son en cours.
    void stop() {
        PlaySoundW(nullptr, nullptr, 0);
        arbiter_.reset();
    }
    ~Player() {
        if (!sounds_.empty()) stop();
    }
    bool fromFile(const char* name) const {
        auto it = sounds_.find(name);
        return it != sounds_.end() && it->second.fromFile;
    }
    const std::vector<uint8_t>* wav(const char* name) const {
        auto it = sounds_.find(name);
        return it == sounds_.end() ? nullptr : &it->second.wav;
    }

private:
    struct Loaded {
        int priority;
        unsigned millis;
        std::vector<uint8_t> wav;
        bool fromFile;
    };
    std::map<std::string, Loaded> sounds_;
    Arbiter arbiter_;
    bool mute_ = false;
    static bool readFile(const std::wstring& path, std::vector<uint8_t>& out) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        bool ok = GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= LONGLONG(kMaxFile);
        if (ok) {
            out.resize(size_t(size.QuadPart));
            DWORD got = 0;
            ok = ReadFile(h, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
        }
        CloseHandle(h);
        return ok;
    }
};
}  // namespace sc::sound
