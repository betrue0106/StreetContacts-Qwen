#pragma once
// stockage JSON independant (aucune dependance a ViceHook, VISE ou au jeu).
// - Format versionne ; modeles 64 bits ecrits en hexadecimal (aucune perte de precision).
// - Ecriture : fichier .tmp complet, puis remplacement atomique avec copie .bak (ReplaceFileW).
// - Lecture : principal -> sinon .bak (le principal illisible est conserve en .corrupt) -> sinon erreur,
//   et dans ce cas plus aucune ecriture (les fichiers sont preserves).
// - Les references Entity ne sont JAMAIS ecrites.
#include <windows.h>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "Model.hpp"
namespace sc::store {

constexpr int kFormat = 1;

using Message = sc::Message;
struct Contact {
    std::string id;           // identifiant permanent genere par StreetContacts
    std::string name, phone;  // UTF-8
    std::uint64_t model = 0;  // cle de modele 64 bits
    long long metAt = 0;      // secondes Unix
    int look = 0;             // avatar / prenom pre-rendus
    std::string portrait;     // reserve (chemin d'une future photo), vide pour l'instant
    Meet meet;                // reserve : lieu, coordonnees, date dans le jeu
    std::vector<Message> messages;
};
struct Data {
    int format = kFormat;
    std::vector<Contact> contacts;
};

// ---------- ecriture JSON ----------
inline void putString(std::string& o, const std::string& s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"':
            o += "\\\"";
            break;
        case '\\':
            o += "\\\\";
            break;
        case '\n':
            o += "\\n";
            break;
        case '\r':
            o += "\\r";
            break;
        case '\t':
            o += "\\t";
            break;
        default:
            if (c < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", c);
                o += b;
            } else
                o += static_cast<char>(c);  // UTF-8 conserve tel quel
        }
    }
    o += '"';
}
inline std::string toJson(const Data& d) {
    std::string o =
        "{\n  \"app\": \"StreetContacts\",\n  \"format\": " + std::to_string(d.format) + ",\n  \"contacts\": [";
    for (size_t i = 0; i < d.contacts.size(); ++i) {
        const Contact& c = d.contacts[i];
        char model[24];
        std::snprintf(model, sizeof model, "0x%016llX", static_cast<unsigned long long>(c.model));
        o += i ? ",\n    {" : "\n    {";
        o += "\"id\": ";
        putString(o, c.id);
        o += ", \"name\": ";
        putString(o, c.name);
        o += ", \"phone\": ";
        putString(o, c.phone);
        o += ", \"model\": ";
        putString(o, model);
        o += ", \"met\": " + std::to_string(c.metAt);
        o += ", \"look\": " + std::to_string(c.look);
        o += ", \"portrait\": ";
        putString(o, c.portrait);
        o += ", \"place\": ";
        putString(o, c.meet.place);
        if (c.meet.hasPos) {
            o += ", \"pos\": [";
            for (double v : {c.meet.x, c.meet.y, c.meet.z}) {
                char buf[64];
                const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 17);
                if (!std::isfinite(v) || r.ec != std::errc{}) return {};
                o.append(buf, static_cast<size_t>(r.ptr - buf));
                o += ", ";
            }
            o.resize(o.size() - 2);
            o += "]";
        } else
            o += ", \"pos\": null";
        o += ", \"gameDate\": ";
        putString(o, c.meet.gameDate);
        if (c.meet.outfitKey.valid()) {
            o += ", \"outfitKey_1_0_2_1\": ";
            putString(o, c.meet.outfitKey.hex());
        }
        const auto look = c.meet.appearance;
        if (!look.empty()) {
            char encoded[20];
            std::snprintf(encoded, sizeof encoded, "0x%08X%08X", unsigned(look.outfit), unsigned(look.visual));
            o += ", \"appearance_1_0_2_1\": ";
            putString(o, encoded);
        }
        o += ", \"messages\": [";
        for (size_t j = 0; j < c.messages.size(); ++j) {
            const Message& m = c.messages[j];
            o += j ? ", {" : "{";
            o += std::string("\"from\": ") + (m.mine ? "\"me\"" : "\"her\"");
            o += ", \"at\": " + std::to_string(m.at) + ", \"text\": ";
            putString(o, m.text);
            o += "}";
        }
        o += "]}";
    }
    o += d.contacts.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return o;
}

// ---------- lecture JSON (sous-ensemble strict, sans exception) ----------
enum class Parsed { Ok, Bad, Newer };
class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}
    Parsed check(Data& out) {
        // Only a root member can declare the schema. Stop before decoding future data.
        Parser header(s_);
        bool newer = false;
        header.object([&](const std::string& k) {
            if (k != "format") return header.skip();
            header.ws();
            const size_t start = header.i_;
            while (header.i_ < s_.size() && s_[header.i_] >= '0' && s_[header.i_] <= '9') ++header.i_;
            const size_t len = header.i_ - start;
            if (!len || (len > 1 && s_[start] == '0')) return false;
            header.ws();
            if (header.i_ < s_.size() && s_[header.i_] != ',' && s_[header.i_] != '}') return false;
            const auto current = std::to_string(kFormat);
            newer = len > current.size() || (len == current.size() && s_.compare(start, len, current) > 0);
            return !newer;
        });
        if (newer) return Parsed::Newer;
        return parse(out) ? Parsed::Ok : Parsed::Bad;
    }
    bool parse(Data& out) {
        Data d;
        d.format = 0;
        bool sawContacts = false;
        if (!object([&](const std::string& k) {
                if (k == "format") {
                    long long v;
                    if (!integer(v) || v != kFormat) return false;
                    d.format = int(v);
                    return true;
                }
                if (k == "contacts") {
                    sawContacts = true;
                    return array([&] {
                        Contact c;
                        if (!contact(c)) return false;
                        d.contacts.push_back(std::move(c));
                        return true;
                    });
                }
                return skip();
            }))
            return false;
        ws();
        if (i_ != s_.size() || d.format < 1 || d.format > kFormat || !sawContacts) return false;
        out = std::move(d);
        return true;
    }

private:
    const std::string& s_;
    size_t i_ = 0;
    int depth_ = 0;
    void ws() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) ++i_;
    }
    bool eat(char c) {
        ws();
        if (i_ < s_.size() && s_[i_] == c) {
            ++i_;
            return true;
        }
        return false;
    }
    bool peek(char c) {
        ws();
        return i_ < s_.size() && s_[i_] == c;
    }
    template <class F>
    bool object(F field) {
        if (++depth_ > 32 || !eat('{')) return false;
        if (eat('}')) {
            --depth_;
            return true;
        }
        do {
            std::string k;
            if (!str(k) || !eat(':') || !field(k)) return false;
        } while (eat(','));
        --depth_;
        return eat('}');
    }
    template <class F>
    bool array(F item) {
        if (++depth_ > 32 || !eat('[')) return false;
        if (eat(']')) {
            --depth_;
            return true;
        }
        do {
            if (!item()) return false;
        } while (eat(','));
        --depth_;
        return eat(']');
    }
    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80)
            o += char(cp);
        else if (cp < 0x800) {
            o += char(0xC0 | (cp >> 6));
            o += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            o += char(0xE0 | (cp >> 12));
            o += char(0x80 | ((cp >> 6) & 0x3F));
            o += char(0x80 | (cp & 0x3F));
        } else {
            o += char(0xF0 | (cp >> 18));
            o += char(0x80 | ((cp >> 12) & 0x3F));
            o += char(0x80 | ((cp >> 6) & 0x3F));
            o += char(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& v) {
        if (i_ + 4 > s_.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s_[i_++];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= unsigned(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }
    bool str(std::string& o) {
        if (!eat('"')) return false;
        o.clear();
        while (i_ < s_.size()) {
            const char c = s_[i_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                o += c;
                continue;
            }
            if (i_ >= s_.size()) return false;
            const char e = s_[i_++];
            switch (e) {
            case '"':
                o += '"';
                break;
            case '\\':
                o += '\\';
                break;
            case '/':
                o += '/';
                break;
            case 'n':
                o += '\n';
                break;
            case 'r':
                o += '\r';
                break;
            case 't':
                o += '\t';
                break;
            case 'b':
                o += '\b';
                break;
            case 'f':
                o += '\f';
                break;
            case 'u': {
                unsigned cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned lo;
                    if (i_ + 1 >= s_.size() || s_[i_] != '\\' || s_[i_ + 1] != 'u') return false;
                    i_ += 2;
                    if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(o, cp);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }
    bool integer(long long& v) {
        ws();
        const size_t start = i_;
        if (i_ < s_.size() && s_[i_] == '-') ++i_;
        const size_t digits = i_;
        while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        if (i_ == digits || i_ - digits > 18 || (i_ - digits > 1 && s_[digits] == '0')) return false;
        v = std::stoll(s_.substr(start, i_ - start));
        return true;
    }
    bool number(double& v) {
        ws();
        const size_t start = i_;
        while (i_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[i_])) || s_[i_] == '-' || s_[i_] == '+' ||
                                  s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E'))
            ++i_;
        if (i_ == start || i_ - start > 40) return false;
        const char* end = s_.data() + i_;
        const auto r = std::from_chars(s_.data() + start, end, v);
        return r.ec == std::errc{} && r.ptr == end && std::isfinite(v);
    }
    bool hex64(const std::string& t, std::uint64_t& v) {
        if (t.size() != 18 || t[0] != '0' || (t[1] != 'x' && t[1] != 'X')) return false;
        v = 0;
        for (size_t k = 2; k < t.size(); ++k) {
            const char c = t[k];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= std::uint64_t(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= std::uint64_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= std::uint64_t(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }
    bool skip() {  // valeur inconnue (champ ajoute par une version future)
        ws();
        if (i_ >= s_.size()) return false;
        const char c = s_[i_];
        if (c == '"') {
            std::string t;
            return str(t);
        }
        if (c == '{') return object([&](const std::string&) { return skip(); });
        if (c == '[') return array([&] { return skip(); });
        if (c == 't' && s_.compare(i_, 4, "true") == 0) {
            i_ += 4;
            return true;
        }
        if (c == 'f' && s_.compare(i_, 5, "false") == 0) {
            i_ += 5;
            return true;
        }
        if (c == 'n' && s_.compare(i_, 4, "null") == 0) {
            i_ += 4;
            return true;
        }
        auto take = [&](char ch) {
            if (i_ >= s_.size() || s_[i_] != ch) return false;
            ++i_;
            return true;
        };
        auto digits = [&]() {
            const size_t start = i_;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
            return i_ > start;
        };
        take('-');
        if (!take('0') && !digits()) return false;
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return false;
        }
        return true;
    }
    bool message(Message& m) {
        bool from = false, text = false;
        return object([&](const std::string& k) {
                   if (k == "from") {
                       std::string f;
                       if (!str(f) || (f != "me" && f != "her")) return false;
                       m.mine = f == "me";
                       from = true;
                       return true;
                   }
                   if (k == "at") return integer(m.at);
                   if (k == "text") {
                       text = true;
                       return str(m.text);
                   }
                   return skip();
               }) &&
               from && text;
    }
    bool contact(Contact& c) {
        bool id = false, model = false, appearance = false;
        return object([&](const std::string& k) {
                   if (k == "id") {
                       id = true;
                       return str(c.id) && !c.id.empty();
                   }
                   if (k == "name") return str(c.name);
                   if (k == "phone") return str(c.phone);
                   if (k == "model") {
                       std::string t;
                       model = true;
                       return str(t) && hex64(t, c.model);
                   }
                   if (k == "met") return integer(c.metAt);
                   if (k == "look") {
                       long long v;
                       if (!integer(v) || v < 0 || v > 1000) return false;
                       c.look = int(v);
                       return true;
                   }
                   if (k == "portrait") return str(c.portrait);
                   if (k == "place") return str(c.meet.place);
                   if (k == "gameDate") return str(c.meet.gameDate);
                   if (k == "outfitKey_1_0_2_1") {
                       std::string encoded;
                       if (c.meet.outfitKey.valid() || !str(encoded)) return false;
                       const auto key = OutfitKey::parse(encoded);
                       if (!key) return false;
                       c.meet.outfitKey = *key;
                       return true;
                   }
                   if (k == "appearance_1_0_2_1") {
                       if (appearance) return false;
                       appearance = true;
                       std::string encoded;
                       std::uint64_t bits = 0;
                       if (!str(encoded) || !hex64(encoded, bits)) return false;
                       c.meet.appearance = {std::uint32_t(bits >> 32), std::uint32_t(bits)};
                       return true;
                   }
                   if (k == "pos") {
                       ws();
                       if (s_.compare(i_, 4, "null") == 0) {
                           i_ += 4;
                           c.meet.hasPos = false;
                           return true;
                       }
                       double v[3];
                       int n = 0;
                       if (!array([&] {
                               if (n >= 3 || !number(v[n])) return false;
                               ++n;
                               return true;
                           }) ||
                           n != 3)
                           return false;
                       c.meet.hasPos = true;
                       c.meet.x = v[0];
                       c.meet.y = v[1];
                       c.meet.z = v[2];
                       return true;
                   }
                   if (k == "messages")
                       return array([&] {
                           Message m;
                           if (!message(m)) return false;
                           c.messages.push_back(std::move(m));
                           return true;
                       });
                   return skip();
               }) &&
               id && model;
    }
};

// ---------- fichiers ----------
inline bool readFile(const std::wstring& p, std::string& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), L"rb") || !f) return false;
    out.clear();
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
        out.append(buf, n);
        if (out.size() > (8u << 20)) {
            std::fclose(f);
            return false;
        }  // 8 Mo : refus
    }
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}
inline bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

enum class Presence { Missing, File, Error };
inline Presence probePath(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) ? Presence::Error : Presence::File;
    const DWORD err = GetLastError();
    return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) ? Presence::Missing : Presence::Error;
}

enum class LoadResult { Empty, Ok, RestoredFromBackup, Unreadable, Newer };

class Store {
public:
    explicit Store(std::wstring path) : path_(std::move(path)) {}
    const std::wstring& path() const { return path_; }
    bool locked() const { return locked_; }  // true : plus aucune ecriture (fichiers preserves)
    void lock() { locked_ = true; }          // ex. chargement incomplet : ne jamais reecrire le fichier

    LoadResult load(Data& out) {
        std::string text;
        out = Data{};
        const Presence mainState = probePath(path_), bakState = probePath(path_ + L".bak");
        if (mainState == Presence::Error || bakState == Presence::Error) {
            lock();
            return LoadResult::Unreadable;
        }
        const bool hasMain = mainState == Presence::File, hasBak = bakState == Presence::File;
        if (!hasMain && !hasBak) return LoadResult::Empty;
        Parsed pm = Parsed::Bad;
        if (hasMain) {
            if (!readFile(path_, text)) {
                lock();
                return LoadResult::Unreadable;
            }
            Data d;
            pm = Parser(text).check(d);
            if (pm == Parsed::Ok) {
                out = std::move(d);
                // ReplaceFileW would otherwise overwrite a newer backup.
                if (hasBak) {
                    if (!readFile(path_ + L".bak", text)) {
                        lock();
                        return LoadResult::Unreadable;
                    }
                    Data backup;
                    if (Parser(text).check(backup) == Parsed::Newer) {
                        lock();
                        return LoadResult::Newer;
                    }
                }
                return LoadResult::Ok;
            }
            if (pm == Parsed::Newer) {
                locked_ = true;
                return LoadResult::Newer;
            }  // version plus recente : on n'y touche pas
        }
        if (hasBak && readFile(path_ + L".bak", text)) {
            Data d;
            const Parsed pb = Parser(text).check(d);
            if (pb == Parsed::Newer) {
                locked_ = true;
                return LoadResult::Newer;
            }
            if (pb == Parsed::Ok) {
                out = std::move(d);
                // le principal illisible est mis de cote (.corrupt) ; il ne doit jamais devenir le prochain .bak.
                // Si la mise a l'ecart echoue, plus aucune ecriture : le .bak sain doit survivre.
                if (hasMain && !archiveBroken()) lock();
                return LoadResult::RestoredFromBackup;
            }
        }
        locked_ = true;
        return LoadResult::Unreadable;
    }

    // Ecrit tout le fichier ; le principal n'est remplace qu'une fois le .tmp complet et vide sur disque.
    bool save(const Data& d) {
        if (locked_ || d.format != kFormat) return false;
        const std::string text = toJson(d);
        if (text.empty() || text.size() > (8u << 20)) return false;
        const std::wstring tmp = path_ + L".tmp";
        HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const BOOL ok = WriteFile(h, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size() &&
                        FlushFileBuffers(h);
        CloseHandle(h);
        if (!ok) {
            DeleteFileW(tmp.c_str());
            return false;
        }
        if (exists(path_)) {
            if (!ReplaceFileW(path_.c_str(), tmp.c_str(), (path_ + L".bak").c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS,
                              nullptr, nullptr))
                return false;
        } else if (!MoveFileExW(tmp.c_str(), path_.c_str(), MOVEFILE_WRITE_THROUGH)) {
            return false;
        }
        return true;
    }

private:
    bool archiveBroken() const {
        // Keep the original .corrupt. Subsequent archives use UTC epoch milliseconds.
        const std::wstring base = path_ + L".corrupt";
        const auto stamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        const auto prefix = base + L"-" + std::to_wstring(stamp);
        for (unsigned n = 0; n < 64; ++n) {
            const auto dst = n == 0 ? base : prefix + L"-" + std::to_wstring(n);
            const auto state = probePath(dst);
            if (state == Presence::File) continue;
            if (state == Presence::Error) return false;
            // Same directory, never replace an existing archive.
            if (MoveFileExW(path_.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
            const DWORD err = GetLastError();
            if (err != ERROR_ALREADY_EXISTS && err != ERROR_FILE_EXISTS) return false;
        }
        return false;
    }
    std::wstring path_;
    bool locked_ = false;
};
}  // namespace sc::store
