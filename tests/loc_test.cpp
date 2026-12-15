// Localisation : catalogue, repli francais, fichiers .lang livres, parametres proteges, langue, reglages, UTF-16.
#include "../src/Loc.hpp"
#include "../src/Settings.hpp"
#include "../src/Persist.hpp"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <set>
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
using namespace sc;
int main() {
    // --- catalogue francais : cles uniques, parametres bien formes ---
    std::set<std::string> keys;
    for (const auto& e : loc::kFrench) {
        CHECK(keys.insert(e.key).second);
        std::string specs;
        CHECK(std::string_view(e.key).ends_with(".strftime") ? loc::strftimeOk(e.text)
                                                             : loc::printfSpecs(e.text, specs));
        CHECK(loc::compatible(e.key, e.text));  // le francais est compatible avec lui-meme
    }

    // --- repli : traduction > francais > cle ---
    loc::Catalog c;
    CHECK(c.tr("list.title") == "Contacts" && c.tr("cle.inconnue") == "cle.inconnue");
    CHECK(c.trf("toast.added", "Maya") == "Maya ajoutée à tes contacts");
    CHECK(c.trf("toast.full", 12u) == "Contacts pleins (12)");

    // --- lecture d'un .lang : BOM, CRLF, commentaires, echappements ---
    std::vector<std::string> rejected;
    const unsigned kept = c.parse("\xEF\xBB\xBF# commentaire\r\n; autre\r\n\r\n list.title =  Kontakte \r\n"
                                  "thread.send = Line\\nTwo\\\\\r\n"
                                  "toast.added = %s añadida\r\n",
                                  &rejected);
    CHECK(kept == 3 && rejected.empty());
    CHECK(c.tr("list.title") == "Kontakte" && c.tr("thread.send") == "Line\nTwo\\");
    CHECK(c.trf("toast.added", "Lina") == "Lina añadida");
    CHECK(c.tr("detail.delete") == "Supprimer le contact");  // non traduit : francais

    // --- traductions refusees (francais conserve) ---
    rejected.clear();
    loc::Catalog bad;
    const unsigned k2 = bad.parse("toast.added = %d added\n"        // %s attendu
                                  "toast.full = Full\n"             // %u manquant
                                  "detail.confirm = %u %u s\n"      // %u en trop
                                  "thread.send = Send %n\n"         // %n interdit
                                  "detail.date.strftime = %Y %Z\n"  // %Z non autorise
                                  "detail.messages = \xC3\x28\n"    // UTF-8 invalide
                                  "list.title =\n"                  // vide
                                  "pas.une.cle = Hello\n"           // cle inconnue
                                  "sans egal\n" +
                                      std::string("thread.read = ") + std::string(300, 'x') + "\n",  // trop long
                                  &rejected);
    CHECK(k2 == 0 && rejected.size() == 10);
    CHECK(bad.trf("toast.added", "Maya") == "Maya ajoutée à tes contacts");  // jamais "%d" avec une chaine
    CHECK(loc::compatible("detail.date.strftime", "%m/%d/%Y %I:%M %p") &&
          !loc::compatible("detail.date.strftime", "%"));
    CHECK(loc::compatible("toast.added", "100%% sûr : %s") && !loc::compatible("toast.added", "%s %s"));

    // --- fichiers .lang livres : complets, tous acceptes, fr.lang identique au francais integre ---
    const auto langDir = std::filesystem::path(SC_SOURCE_DIR) / "data" / "plugins" / "StreetContacts" / "lang";
    unsigned files = 0;
    for (const auto& f : std::filesystem::directory_iterator(langDir)) {
        if (f.path().extension() != ".lang") continue;
        ++files;
        loc::Catalog l;
        std::vector<std::string> r;
        CHECK(l.loadFile(f.path().wstring(), &r));
        if (!r.empty()) std::cerr << f.path().filename().string() << " refuse : " << r[0] << "\n";
        CHECK(r.empty() && l.size() == std::size(loc::kFrench));
        if (f.path().stem() == "fr")
            for (const auto& e : loc::kFrench) CHECK(l.tr(e.key) == e.text);
    }
    CHECK(parseSettings("rencontres = 1").encounters);
    CHECK(!parseSettings("").vehicles && parseSettings("vehicules = 1").vehicles);
    CHECK(!parseSettings("").catchUp && parseSettings("rattrapage = 1").catchUp);
    CHECK(!parseSettings("rencontres = invalid").encounters);
    CHECK(files >= 3);  // fr, en, es
    {
        loc::Catalog en;
        CHECK(en.loadFile((langDir / "en.lang").wstring()));
        CHECK(en.trf("detail.confirm", 2u) == "Confirm deletion (2 s)" &&
              en.tr("list.empty.title") == "First portrait");
    }
    CHECK(!c.loadFile(L"Z:\\nexiste\\pas.lang"));  // absent : false, rien ne change
    CHECK(c.tr("list.title") == "Kontakte");

    // --- choix de la langue ---
    CHECK(loc::fromLangId(MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH_CANADIAN)) == "fr");
    CHECK(loc::fromLangId(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)) == "en");
    CHECK(loc::fromLangId(MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH_MEXICAN)) == "es");
    CHECK(loc::fromLangId(MAKELANGID(LANG_PORTUGUESE, SUBLANG_PORTUGUESE_BRAZILIAN)) == "pt-BR");
    CHECK(loc::fromLangId(MAKELANGID(LANG_PORTUGUESE, SUBLANG_PORTUGUESE)) == "pt");
    CHECK(loc::fromLangId(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)) == "ja");
    CHECK(loc::fromLangId(MAKELANGID(LANG_GREEK, SUBLANG_DEFAULT)) == "en");  // sans equivalent : anglais
    const LANGID fr = MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH);
    CHECK(loc::choose("auto", MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH)) == "es" && loc::choose("", fr) == "fr");
    CHECK(loc::choose("en", fr) == "en" && loc::choose("pt-BR", fr) == "pt-BR");
    CHECK(loc::choose("..\\..\\x", fr) == "fr" && loc::choose("a/b", fr) == "fr");  // jamais un chemin

    // --- UTF-8 -> UTF-16 : accents, emoji (paire de substitution), japonais, octets invalides ---
    CHECK(utf16("Chlo\xC3\xA9") == L"Chlo\u00e9");
    CHECK(utf16("\xF0\x9F\x98\x80") == L"\U0001F600" && utf16("\xF0\x9F\x98\x80").size() == 2);
    CHECK(utf16("\xE3\x81\x95\xE3\x81\x8F\xE3\x82\x89") == L"\u3055\u304f\u3089");
    CHECK(utf16("a\xFF"
                "b") == L"a\uFFFD"
                        L"b" &&
          utf16("").empty());

    // --- reglages (settings.ini) ---
    CHECK(parseSettings("") == Settings{});
    Settings s = parseSettings("\xEF\xBB\xBF; c\r\nlangue = en ; commentaire\r\nvolume = 35\r\nmuet = oui\r\n");
    CHECK(s.lang == "en" && s.volume == 35 && s.mute);
    s = parseSettings("volume = 150\nvolume = abc\nmuet = peut-etre\nlangue =\n");
    CHECK(s.volume == 100 && !s.mute && s.lang == "auto");  // valeurs invalides : defauts
    CHECK(parseSettings("volume = 0\nmute = 1\nlanguage = es").volume == 0);
    CHECK(parseSettings(kSettingsTemplate) == Settings{});
    {
        const auto dir = std::filesystem::temp_directory_path() / ("sc_loc_" + std::to_string(GetCurrentProcessId()));
        std::filesystem::create_directories(dir);
        const auto ini = (dir / "settings.ini").wstring();
        bool created = false;
        CHECK(loadSettings(ini, &created) == Settings{} && created && std::filesystem::exists(ini));
        CHECK(loadSettings(ini, &created) == Settings{} && !created);  // relu, pas recree
        std::filesystem::remove_all(dir);
    }

    // --- les donnees enregistrees ne sont pas traduites apres coup ---
    {
        loc::Catalog en;
        CHECK(en.loadFile((langDir / "en.lang").wstring()));
        App a;
        a.add({1, 2}, 7, "sc-a", 1);
        nameNew(a, 0);
        recordSend(a, 0, 100, en.tr("message.me"), "x");
        CHECK(a.at(0).messages[0].text == "Hey, it was nice to meet you!");
        CHECK(toData(a).contacts[0].messages[0].text == "Hey, it was nice to meet you!" && a.at(0).name == "Maya");
    }
    std::cout << "loc OK\n";
    return 0;
}
