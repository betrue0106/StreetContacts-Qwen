// Sons : lecture et verification des WAV, sons de remplacement, volume, muet, priorites. Ne joue aucun son
// (sauf Player::play en mode muet, qui ne doit rien jouer).
#include "../src/Sound.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::cerr << "Failure line " << __LINE__ << ": " #x "\n";                                                  \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)
#ifndef SC_SOURCE_DIR
#define SC_SOURCE_DIR ".."
#endif
using namespace sc::sound;
namespace fs = std::filesystem;
static std::vector<uint8_t> readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void writeAll(const fs::path& p, const std::vector<uint8_t>& b) {
    std::ofstream(p, std::ios::binary).write((const char*)b.data(), std::streamsize(b.size()));
}
static int logged = 0;
int main() {
    // --- les 4 sons livres sont valides, audibles et courts ---
    const fs::path glass = fs::path(SC_SOURCE_DIR) / "data" / "plugins" / "StreetContacts" / "glass";
    for (const Def& d : kSounds) {
        Pcm p;
        const std::string why = parse(readAll(glass / (std::string(d.name) + ".wav")), p);
        if (!why.empty()) std::cerr << d.name << ".wav : " << why << "\n";
        CHECK(why.empty() && p.peak >= kSilentPeak && p.millis() > 0 && p.millis() < 1000);
    }

    // --- aller-retour : build() produit un WAV que parse() relit a l'identique (volume 100) ---
    const Pcm beep = synth(1000, 50);
    CHECK(beep.millis() == 50 && beep.data.size() == 44100 * 50 / 1000 * 2);
    Pcm back;
    CHECK(parse(build(beep, 100), back).empty() && back.data == beep.data && back.rate == 44100 && back.bits == 16);
    CHECK(back.peak > 5000 && back.peak <= 6000);

    // --- volume : echantillons proportionnels, 0 = silence ; 8 bits centre sur 128 ---
    Pcm half;
    CHECK(parse(build(beep, 50), half) == "" && half.peak >= back.peak / 2 - 1 && half.peak <= back.peak / 2 + 1);
    Pcm none;
    CHECK(parse(build(beep, 0), none) == "muet");
    CHECK(parse(build(beep, 250), half).empty() && half.data == beep.data);  // borne a 100
    Pcm eight{1, 22050, 8, {128, 255, 0, 192}, 0};
    const auto w8 = build(eight, 50);
    CHECK(w8.size() == 48 && w8[44] == 128 && w8[45] == 191 && w8[46] == 64 && w8[47] == 160);

    // --- fichiers refuses, avec une raison ---
    auto wav = build(beep, 100);
    Pcm p;
    CHECK(parse({}, p) == "pas un fichier RIFF/WAVE");
    auto bad = wav;
    std::memcpy(&bad[8], "AVI ", 4);
    CHECK(parse(bad, p) == "pas un fichier RIFF/WAVE");
    bad = wav;
    bad[20] = 3;  // IEEE float
    CHECK(parse(bad, p) == "format non PCM (3)");
    bad = wav;
    bad[34] = 24;
    CHECK(parse(bad, p).starts_with("PCM non pris en charge"));
    bad = wav;
    bad.resize(100);  // data annonce plus long que le fichier
    CHECK(parse(bad, p) == "chunk tronque");
    bad = std::vector<uint8_t>(wav.begin(), wav.begin() + 36);  // fmt sans data
    bad[4] = 28;
    CHECK(parse(bad, p) == "chunk data absent");
    CHECK(parse(build(synth(1000, 20, 10), 100), p) == "muet");
    Pcm longOne = synth(200, 11'000);
    CHECK(parse(build(longOne, 100), p).starts_with("trop long"));
    {  // chunk inconnu de taille impaire avant fmt : saute avec l'octet d'alignement
        std::vector<uint8_t> x(wav.begin(), wav.begin() + 12);
        const uint8_t list[] = {'L', 'I', 'S', 'T', 3, 0, 0, 0, 'a', 'b', 'c', 0};
        x.insert(x.end(), std::begin(list), std::end(list));
        x.insert(x.end(), wav.begin() + 12, wav.end());
        CHECK(parse(x, p).empty() && p.data == beep.data);
    }

    // --- priorites : plus important interrompt, moins important ignore tant que l'autre joue ---
    Arbiter a;
    CHECK(a.allow(3, 180, 1000));   // open
    CHECK(!a.allow(1, 40, 1050));   // tick pendant open : ignore
    CHECK(!a.allow(2, 120, 1100));  // select pendant open : ignore
    CHECK(a.allow(3, 180, 1150));   // open encore : remplace
    CHECK(a.allow(1, 40, 1330));    // open termine (1150 + 180) : tick joue
    CHECK(a.allow(1, 40, 1340));    // tick sur tick : le plus recent remplace
    CHECK(a.allow(2, 120, 1350));   // select interrompt tick
    a.reset();
    CHECK(a.allow(1, 40, 1360));

    // --- lecteur : dossier avec fichiers absents / casses / muets -> remplacement journalise ---
    const fs::path dir = fs::temp_directory_path() / ("sc_snd_" + std::to_string(GetCurrentProcessId()) + "_\xC3\xA9");
    fs::create_directories(dir);
    fs::copy_file(glass / "open.wav", dir / "open.wav");
    writeAll(dir / "reply.wav", {'R', 'I', 'F', 'F'});
    writeAll(dir / "tick.wav", build(synth(1000, 20, 10), 100));
    {
        Player pl;
        pl.load(dir.wstring(), 100, true, [](bool warning, const char*) { logged += warning; });
        CHECK(logged == 3);  // reply invalide, select absent, tick muet
        CHECK(pl.fromFile("open") && !pl.fromFile("reply") && !pl.fromFile("select") && !pl.fromFile("tick"));
        CHECK(*pl.wav("open") == build(
                                     [&] {
                                         Pcm o;
                                         parse(readAll(glass / "open.wav"), o);
                                         return o;
                                     }(),
                                     100));
        Pcm r;
        CHECK(parse(*pl.wav("reply"), r).empty() && r.peak >= kSilentPeak);  // remplacement audible
        CHECK(!pl.play("open", 0) && !pl.play("inconnu", 0));                // muet : rien ne joue
        pl.load(dir.wstring(), 0, false);                                    // volume 0 = muet
        CHECK(!pl.play("open", 0));
        pl.load(dir.wstring(), 40, false);
        Pcm v;
        CHECK(parse(*pl.wav("open"), v).empty());
        Pcm full;
        parse(readAll(glass / "open.wav"), full);
        CHECK(v.peak <= full.peak * 40 / 100 + 1 && v.peak + 1 >= full.peak * 40 / 100);
    }
    fs::remove_all(dir);
    std::cout << "sound OK\n";
    return 0;
}
