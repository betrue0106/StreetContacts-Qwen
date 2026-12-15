#pragma once
// Pont entre l'application (App) et le fichier JSON (Store). Aucune native, aucun ViceHook.
#include "App.hpp"
#include "Store.hpp"
#include <chrono>
#include <cstdio>
#include <random>
namespace sc {
inline const char* const kNames[App::kMax] = {"Maya", "Jade", "Lina", "Ines", "Chloe", "Sara",
                                              "Nora", "Lea",  "Zoe",  "Emma", "Rose",  "Alba"};
inline const char* const kMsgMe = "Salut, c'était sympa de te rencontrer !";
inline const char* const kMsgHer = "Haha oui, moi aussi ! À bientôt.";
inline std::string phoneOf(unsigned look) {
    char b[24];
    std::snprintf(b, sizeof b, "+1 305-555-01%02u", 42u + look);
    return b;
}
inline long long unixNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}
// Identifiant permanent : "sc-" + millisecondes Unix (hex) + 32 bits aleatoires.
inline std::string newId() {
    static std::mt19937 rng{std::random_device{}()};
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    char b[40];
    std::snprintf(b, sizeof b, "sc-%011llx-%08x", static_cast<unsigned long long>(ms), static_cast<unsigned>(rng()));
    return b;
}
inline store::Data toData(const App& a) {
    store::Data d;
    for (unsigned i = 0; i < a.count(); ++i) {
        const Contact& c = a.at(i);
        store::Contact s;
        s.id = c.id;
        s.name = c.name;
        s.phone = c.phone;
        s.portrait = c.portrait;
        s.meet = c.meet;
        s.model = c.model;
        s.metAt = c.metAt;
        s.look = int(c.look);
        s.messages = c.messages;
        d.contacts.push_back(std::move(s));
    }
    return d;
}
// Nouveau contact (photo) : prenom et numero fixes une fois pour toutes, d'apres l'avatar attribue.
inline void nameNew(App& a, unsigned i) {
    Contact& c = a.edit(i);
    c.name = kNames[c.look % App::kMax];
    c.phone = phoneOf(c.look);
}
// Apres un envoi dans l'application : la conversation recoit les deux messages horodates, dans la langue
// de l'interface au moment de l'envoi ; ensuite ils sont conserves tels quels (jamais retraduits).
inline void recordSend(App& a, unsigned i, long long now, const std::string& me = kMsgMe,
                       const std::string& her = kMsgHer) {
    Contact& c = a.edit(i);
    c.messages.push_back({true, me, now});
    c.messages.push_back({false, her, now + 3});
}
// ouverture. Un chargement incomplet (contacts non repris) verrouille le fichier en lecture seule.
struct OpenReport {
    store::LoadResult result;
    unsigned inFile = 0, loaded = 0;
    bool locked = false;
};
unsigned fromData(App& a, const store::Data& d);
inline OpenReport openStore(store::Store& s, App& a) {
    store::Data d;
    OpenReport r{s.load(d)};
    r.inFile = unsigned(d.contacts.size());
    r.loaded = fromData(a, d);
    if (r.loaded != r.inFile) s.lock();
    r.locked = s.locked();
    a.readOnly = r.locked;
    return r;
}

// enregistrement. La revision n'est marquee enregistree qu'apres reussite ;
// en cas d'echec, nouvel essai apres 2 s, puis 4, 8... jusqu'a 60 s.
class Saver {
public:
    enum class Step { Idle, Waiting, Saved, Failed, Locked };
    static constexpr AppMs kFirstDelay = 2000, kMaxDelay = 60000;
    explicit Saver(unsigned rev) : saved_(rev) {}
    Step step(AppMs now, const App& a, store::Store& s) {
        if (a.revision() == saved_) return Step::Idle;
        if (s.locked()) return Step::Locked;
        if (now < next_) return Step::Waiting;
        if (s.save(toData(a))) {
            saved_ = a.revision();
            delay_ = kFirstDelay;
            next_ = 0;
            return Step::Saved;
        }
        next_ = now + delay_;
        delay_ = delay_ * 2 > kMaxDelay ? kMaxDelay : delay_ * 2;
        return Step::Failed;
    }
    bool dirty(const App& a) const { return a.revision() != saved_; }

private:
    unsigned saved_;
    AppMs next_ = 0, delay_ = kFirstDelay;
};

// Renvoie le nombre de contacts repris.
inline unsigned fromData(App& a, const store::Data& d) {
    unsigned n = 0;
    for (const store::Contact& s : d.contacts) {
        Contact c;
        c.id = s.id;
        c.model = s.model;
        c.metAt = s.metAt;
        c.look = s.look < 0 ? App::kMax : unsigned(s.look);
        c.name = s.name;
        c.phone = s.phone;
        c.portrait = s.portrait;
        c.meet = s.meet;
        c.messages = s.messages;
        for (const Message& m : s.messages)
            if (m.mine) {
                c.sent = true;
                c.sentAt = 0;
            }
        n += a.restore(c) ? 1u : 0u;
    }
    return n;
}
}  // namespace sc
