#pragma once
// Localisation de l'interface. Le francais est integre (reference et repli) ; les autres langues sont lues dans
// plugins\StreetContacts\lang\<code>.lang, UTF-8, une ligne "cle = valeur" (# ou ; = commentaire,
// \n \t \\ = echappements). Une traduction est refusee (repli sur le francais, cle par cle) si :
// - la cle est inconnue, la valeur vide, trop longue ou en UTF-8 invalide ;
// - ses parametres %s %u %.0f... ne sont pas exactement ceux du francais (protection de snprintf) ;
// - pour un format de date (cle *.strftime), elle contient autre chose que %d %m %Y %y %H %I %M %p %b %B %a %A %%.
// Seule l'interface est traduite : les donnees enregistrees (noms, messages deja envoyes) restent telles quelles.
#include "Text.hpp"
#include <windows.h>
#include <cstdio>
#include <ctime>
#include <map>
#include <string>
#include <string_view>
#include <vector>
namespace sc::loc {

struct Entry {
    const char* key;
    const char* text;
};
// Catalogue de reference (francais). Toute chaine visible passe par une de ces cles.
inline constexpr Entry kFrench[] = {
    {"reconnect.prompt", "Ressemble à %s. Maj+F2 pour relier, F2 pour ajouter"},
    {"reconnect.ok", "Contact retrouvé pour cette partie"},
    {"reconnect.failed", "Correspondance incertaine, fiche inchangée"},
    {"meet.start", "Proposer une rencontre"},
    {"meet.wait", "Attends ici"},
    {"meet.follow", "Suis-moi"},
    {"meet.end", "Terminer la rencontre"},
    {"home.now", "Inviter chez moi"},
    {"home.at", "Chez moi à %s"},
    {"home.ask", "Tu passes chez moi maintenant ?"},
    {"home.ask.at", "Tu passes chez moi à %s ?"},
    {"home.arrived", "Je suis là, je t’attends."},
    {"home.required", "Rejoins ton domicile à pied pour recevoir ton contact."},
    {"home.here", "Arrivée au domicile"},
    {"home.saved", "Domicile enregistré"},
    {"home.failed", "Enregistrement du domicile impossible"},
    {"home.missing", "Aucun domicile valide"},
    {"home.distance", "Domicile à %.0f m"},
    {"home.unavailable", "Domicile indisponible"},
    {"meet.failed", "Rencontre indisponible"},
    {"meet.near", "Avec vous"},
    {"meet.coming", "En chemin"},
    {"meet.ended", "Rencontre terminée"},
    {"list.title", "Contacts"},
    {"list.empty.title", "Premier portrait"},
    {"list.empty.line1", "Cadre une passante de près,"},
    {"list.empty.line2", "prends la photo et confirme avec F2."},
    {"detail.date.strftime", "%d/%m/%Y"},
    {"detail.time.strftime", "%H:%M"},
    {"detail.date.unknown", "Date inconnue"},
    {"detail.messages", "Messages"},
    {"detail.delete", "Supprimer le contact"},
    {"detail.confirm", "Confirmer la suppression (%u s)"},
    {"thread.me.line1", "Salut, c’était sympa de"},
    {"thread.me.line2", "te rencontrer !"},
    {"thread.her.line1", "Haha oui, moi aussi !"},
    {"thread.her.line2", "À bientôt."},
    {"thread.read", "Lu"},
    {"thread.preview", "Salut, c’était sympa de te rencontrer !"},
    {"thread.send", "Envoyer"},
    {"hint.list", "↑ ↓   Parcourir      Entrée   Valider      Retour"},
    {"hint.detail", "← →   Contact      ↑ ↓   Choisir      Entrée   Valider"},
    {"hint.readonly", "Lecture seule      ← →   Contact"},
    {"toast.added", "%s ajoutée à tes contacts"},
    {"toast.duplicate", "Déjà dans tes contacts"},
    {"toast.full", "Contacts pleins (%u)"},
    {"toast.save.restored", "Sauvegarde des contacts rétablie"},
    {"toast.save.failed", "Contacts non sauvegardés, nouvel essai automatique"},
    {"toast.photo.ready", "Passante cadrée : F2 pour l'enregistrer"},
    {"message.me", "Salut, c'était sympa de te rencontrer !"},
    {"message.her", "Haha oui, moi aussi ! À bientôt."},
    {"invite.me", "Ça te dit qu'on se voie maintenant ?"},
    {"invite.me.at", "On se voit à %s ?"},
    {"invite.maybe", "Avec plaisir ! Je regarde si je suis encore dans le coin."},
    {"invite.coming", "J'arrive !"},
    {"invite.later", "Ok, à %s !"},
    {"invite.decline", "Pas maintenant, désolée. Une autre fois ?"},
    {"invite.gone", "Désolée, finalement je ne peux pas. Une autre fois !"},
    {"invite.cancel", "Laisse tomber, une autre fois !"},
    {"invite.status.sent", "Invitation envoyée"},
    {"invite.status.at", "Rendez-vous à %s"},
    {"invite.status.checking", "Elle regarde si elle peut venir"},
    {"invite.status.declined", "Pas disponible"},
    {"invite.status.cancelled", "Invitation annulée"},
    {"thread.invite", "Proposer de se voir maintenant"},
    {"thread.invite.at", "Proposer un rendez-vous à %s"},
    {"thread.cancel", "Annuler l'invitation"},
    {"hint.invite", "← →   Heure      Entrée   Envoyer      Retour"},
    {"meet.busy", "Termine d'abord la rencontre avec %s"},
    {"meet.disabled", "Rencontres désactivées"},
    {"meet.readonly", "Contacts en lecture seule"},
    {"meet.noclock", "Heure du jeu indisponible"},
};
inline constexpr size_t kMaxValue = 256;

inline const char* french(std::string_view key) {
    for (const Entry& e : kFrench)
        if (key == e.key) return e.text;
    return nullptr;
}

// Suite des conversions printf d'une chaine ("%.0f" -> 'f', "%s" -> 's'), "%%" ignore. false si mal formee.
inline bool printfSpecs(std::string_view s, std::string& out) {
    out.clear();
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (++i >= s.size()) return false;
        if (s[i] == '%') continue;
        while (i < s.size() && std::string_view("-+ #0").find(s[i]) != std::string_view::npos) ++i;
        while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) ++i;
        if (i >= s.size() || std::string_view("sdiufxXc").find(s[i]) == std::string_view::npos) return false;
        out += s[i];
    }
    return true;
}
inline bool strftimeOk(std::string_view s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (++i >= s.size() || std::string_view("dmYyHIMpbBaA%").find(s[i]) == std::string_view::npos) return false;
    }
    return true;
}
inline bool validUtf8(std::string_view s) {
    return s.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0) > 0;
}
// Une traduction peut-elle remplacer le francais pour cette cle ?
inline bool compatible(std::string_view key, std::string_view value) {
    const char* fr = french(key);
    if (!fr || value.empty() || value.size() > kMaxValue || !validUtf8(value)) return false;
    if (key.ends_with(".strftime")) return strftimeOk(value);
    std::string a, b;
    return printfSpecs(fr, a) && printfSpecs(value, b) && a == b;
}

class Catalog {
public:
    // Lit le texte d'un fichier .lang ; renvoie le nombre de traductions retenues, rejected recoit les cles refusees.
    unsigned parse(std::string text, std::vector<std::string>* rejected = nullptr) {
        if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
        unsigned kept = 0;
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = trim(text.substr(pos, end - pos));
            pos = end + 1;
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) {
                if (rejected) rejected->push_back(line);
                continue;
            }
            const std::string key = trim(line.substr(0, eq)), value = unescape(trim(line.substr(eq + 1)));
            if (!compatible(key, value)) {
                if (rejected) rejected->push_back(key);
                continue;
            }
            s_[key] = value;
            ++kept;
        }
        return kept;
    }
    // Fichier absent ou illisible : false, le francais reste en place.
    bool loadFile(const std::wstring& path, std::vector<std::string>* rejected = nullptr) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
        std::string text;
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && text.size() < (256u << 10)) text.append(buf, n);
        std::fclose(f);
        return parse(std::move(text), rejected) > 0;
    }
    void clear() { s_.clear(); }
    size_t size() const { return s_.size(); }

    // Texte de la cle : traduction, sinon francais, sinon la cle elle-meme (jamais vide).
    std::string tr(std::string_view key) const {
        if (auto it = s_.find(std::string(key)); it != s_.end()) return it->second;
        if (const char* fr = french(key)) return fr;
        return std::string(key);
    }
    std::wstring wtr(std::string_view key) const { return utf16(tr(key)); }
    // Texte formate : les parametres de la traduction sont garantis identiques a ceux du francais.
    template <class... A>
    std::string trf(std::string_view key, A... args) const {
        const std::string f = tr(key);
        const int n = std::snprintf(nullptr, 0, f.c_str(), args...);
        if (n < 0) return f;
        std::string out(size_t(n), '\0');
        std::snprintf(out.data(), out.size() + 1, f.c_str(), args...);
        return out;
    }

private:
    std::map<std::string, std::string> s_;
    static std::string trim(const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    }
    static std::string unescape(const std::string& s) {
        std::string o;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] != '\\' || i + 1 == s.size()) {
                o += s[i];
                continue;
            }
            const char e = s[++i];
            o += e == 'n' ? '\n' : e == 't' ? '\t' : e;
        }
        return o;
    }
};

// Catalogue de l'interface : charge une fois au demarrage du plugin, en lecture seule ensuite.
inline Catalog& ui() {
    static Catalog c;
    return c;
}

// Code de langue d'apres la langue d'affichage de Windows. Langue sans equivalent connu : anglais.
inline std::string fromLangId(LANGID id) {
    switch (PRIMARYLANGID(id)) {
    case LANG_FRENCH:
        return "fr";
    case LANG_ENGLISH:
        return "en";
    case LANG_SPANISH:
        return "es";
    case LANG_ITALIAN:
        return "it";
    case LANG_GERMAN:
        return "de";
    case LANG_PORTUGUESE:
        return SUBLANGID(id) == SUBLANG_PORTUGUESE_BRAZILIAN ? "pt-BR" : "pt";
    case LANG_JAPANESE:
        return "ja";
    case LANG_CHINESE:
        return "zh";
    case LANG_KOREAN:
        return "ko";
    case LANG_DUTCH:
        return "nl";
    case LANG_POLISH:
        return "pl";
    case LANG_RUSSIAN:
        return "ru";
    default:
        return "en";
    }
}
// Code de langue sur (sert de nom de fichier) : lettres, chiffres et '-' seulement.
inline bool validLang(std::string_view code) {
    if (code.empty() || code.size() > 8) return false;
    for (char c : code)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}
// Choix de la langue : reglage explicite, sinon Windows. Charge lang\<code>.lang ; le francais n'a pas besoin de
// fichier.
inline std::string choose(const std::string& setting, LANGID windows) {
    const std::string code = setting.empty() || setting == "auto" ? fromLangId(windows) : setting;
    return validLang(code) ? code : "fr";
}
}  // namespace sc::loc
namespace sc {
inline std::string tr(std::string_view key) { return loc::ui().tr(key); }
inline std::wstring wtr(std::string_view key) { return loc::ui().wtr(key); }
template <class... A>
std::string trf(std::string_view key, A... args) {
    return loc::ui().trf(key, args...);
}
// Heure du jeu (minutes depuis minuit) au format horaire de la langue ("18:00", "6:00 PM").
inline std::string gameClock(int minute) {
    if (minute < 0 || minute >= 24 * 60) return {};
    std::tm t{};
    t.tm_hour = minute / 60;
    t.tm_min = minute % 60;
    t.tm_mday = 1;
    t.tm_year = 100;
    char out[32] = {};
    if (!std::strftime(out, sizeof out, tr("detail.time.strftime").c_str(), &t)) {
        std::snprintf(out, sizeof out, "%02d:%02d", t.tm_hour, t.tm_min);
    }
    return out;
}
}  // namespace sc
