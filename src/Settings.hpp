#pragma once
// Reglages de l'utilisateur : plugins\StreetContacts\settings.ini (UTF-8, "cle = valeur").
// Fichier separe de contacts.json : on peut le modifier a la main sans risquer les contacts.
// Absent -> cree avec les valeurs par defaut et des commentaires. Valeur invalide -> valeur par defaut.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <string>
namespace sc {
struct Settings {
    std::string lang = "auto";  // auto (langue de Windows), fr, en, es...
    int volume = 100;           // 0 a 100
    bool mute = false;
    bool encounters = false;
    bool outfitCapture = false;
    bool respawn = false;
    bool catchUp = false;
    bool vehicles = false;
    bool operator==(const Settings&) const = default;
};

inline constexpr const char* kSettingsTemplate =
    "; StreetContacts : reglages (modifier puis relancer le jeu)\n"
    "; langue : auto (langue de Windows), fr, en, es... Fichier de traduction : lang\\<langue>.lang\n"
    "langue = auto\n"
    "; volume des sons, de 0 a 100\n"
    "volume = 100\n"
    "; muet : 1 = aucun son, 0 = sons actifs\n"
    "muet = 0\n"
    "; rencontres experimentales a pied, 1 pour activer\n"
    "rencontres = 0\n"
    "; lecture experimentale de la cle de tenue (1.0.2.1)\n"
    "capture_tenue = 0\n"
    "; recreation experimentale 1.0.2.1, exige rencontres et capture_tenue\n"
    "recreation = 0\n"
    "; rattrapage hors champ des contacts recrees uniquement\n"
    "rattrapage = 0\n"
    "; passager experimental en voiture, exige rencontres\n"
    "vehicules = 0\n";

inline std::string settingsTrim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline Settings parseSettings(std::string text) {
    Settings s;
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = settingsTrim(text.substr(pos, end - pos));
        pos = end + 1;
        if (const size_t c = line.find_first_of(";#"); c != std::string::npos) line = settingsTrim(line.substr(0, c));
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = settingsTrim(line.substr(0, eq)), v = settingsTrim(line.substr(eq + 1));
        if (k == "vehicules") s.vehicles = v == "1";
        if (k == "rattrapage") s.catchUp = v == "1";
        if (k == "recreation") s.respawn = v == "1";
        if (k == "capture_tenue") s.outfitCapture = v == "1";
        else if (k == "rencontres") s.encounters = v == "1";
        else if (k == "langue" || k == "language") {
            if (!v.empty() && v.size() <= 8) s.lang = v;
        } else if (k == "volume") {
            char* stop = nullptr;
            const long n = std::strtol(v.c_str(), &stop, 10);
            if (!v.empty() && stop && *stop == '\0' && n >= 0 && n <= 100) s.volume = int(n);
        } else if (k == "muet" || k == "mute") {
            if (v == "1" || v == "oui" || v == "true") s.mute = true;
            if (v == "0" || v == "non" || v == "false") s.mute = false;
        }
    }
    return s;
}
// Lit le fichier ; s'il n'existe pas, l'ecrit avec les valeurs par defaut (created = true).
inline Settings loadSettings(const std::wstring& path, bool* created = nullptr) {
    if (created) *created = false;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") == 0 && f) {
        std::string text;
        char buf[1024];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && text.size() < (64u << 10)) text.append(buf, n);
        std::fclose(f);
        return parseSettings(std::move(text));
    }
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && _wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        std::fputs(kSettingsTemplate, f);
        std::fclose(f);
        if (created) *created = true;
    }
    return Settings{};
}
}  // namespace sc
