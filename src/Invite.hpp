#pragma once
// Invitation par message (etape 2, lot 3) : logique pure, sans appel au jeu ni a l'interface.
// Elle ecrit des lignes de conversation (cles de traduction), demande au controleur de rencontre
// (Companion.hpp) de commencer ou de finir, et suit ses evenements pour tenir un statut lisible.
// Regle du proprietaire : aucune promesse de presence avant que le controleur l'ait confirmee.
#include "Companion.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sc::invite {
using companion::Ms;

enum class Status : std::uint8_t {
    None,       // aucune invitation pour cette fiche dans la session
    Sent,       // message envoye, reponse en attente
    Scheduled,  // rendez-vous accepte, attente de l'heure du jeu
    Checking,   // elle a dit oui sous reserve : le jeu verifie qu'elle est encore la
    Coming,     // le controleur a confirme : elle vient
    Together,   // elle est avec toi (suit ou attend)
    Declined,   // elle a dit non (fiche ancienne, hors de portee, fonction coupee...)
    Cancelled,  // tu as annule avant sa reponse
    Ended,      // la rencontre s'est terminee normalement
    Failed,     // elle n'a pas pu venir ou la rencontre s'est interrompue
};
// Statut "en cours" : une seule invitation active a la fois, comme une seule rencontre.
inline bool active(Status s) {
    return s == Status::Sent || s == Status::Scheduled || s == Status::Checking || s == Status::Coming ||
           s == Status::Together;
}

enum class Answer : std::uint8_t {
    Accepted,
    NoOp,      // deja invitee / rien a annuler
    Busy,      // une autre invitation ou rencontre est en cours
    ReadOnly,  // contacts.json verrouille : aucun message ne peut etre enregistre
    Disabled,  // reglage rencontres = 0 ou fonction coupee
    InvalidId,
    NoClock,      // rendez-vous demande mais heure du jeu illisible
    InvalidTime,  // delai hors limites (0 a 23 h 59)
};

// Ligne a ajouter a la conversation : le plugin traduit la cle au moment de l'ajout (comme recordSend),
// puis le texte est conserve tel quel dans contacts.json. minute >= 0 : heure du jeu a inserer (%s, "18:00").
struct Line {
    std::string contactId;
    bool mine = true;
    const char* key = "";
    int minute = -1;
};

struct Config {
    Ms replyDelay = 6000;  // elle repond 6 s apres l'invitation
};

// Eligibilite, evaluee par le plugin a chaque tour :
// now   : elle peut venir tout de suite (fiche de la session, fenetre de disponibilite, reglage actif, libre) ;
// later : un rendez-vous est possible (fiche de la session avec reference vivante, reglage actif, libre).
struct Eligibility {
    bool now = false, later = false;
};

inline constexpr int kDayMinutes = 24 * 60;
inline bool validMinute(std::optional<int> m) { return m && *m >= 0 && *m < kDayMinutes; }

class Inviter {
public:
    explicit Inviter(Config cfg = {}) : cfg_(cfg) {}

    // enabled : reglage actif et controleur non coupe ; readOnly : sauvegarde verrouillee ;
    // busy : une rencontre tourne deja (celle d'une autre fiche ou une liberation non finie).
    // inMinutes > 0 : rendez-vous dans ce nombre de minutes DU JEU ; gameMinute : heure du jeu (minutes depuis minuit).
    Answer invite(const std::string& id, Ms now, bool enabled, bool readOnly, bool busy, int inMinutes = 0,
                  std::optional<int> gameMinute = {}, bool home = false) {
        if (!validId(id)) return Answer::InvalidId;
        if (!enabled) return Answer::Disabled;
        if (readOnly) return Answer::ReadOnly;
        if (cur_ && active(cur_->status)) return cur_->id == id ? Answer::NoOp : Answer::Busy;
        if (busy) return Answer::Busy;
        if (inMinutes < 0 || inMinutes >= kDayMinutes) return Answer::InvalidTime;
        if (inMinutes > 0 && !validMinute(gameMinute)) return Answer::NoClock;
        remember();
        Entry e{id, Status::Sent, now};
        e.home = home;
        e.wait = inMinutes;
        if (inMinutes > 0) {
            e.target = (*gameMinute + inMinutes) % kDayMinutes;
            e.lastMinute = *gameMinute;
        }
        cur_ = e;
        lines_.push_back(inMinutes > 0 ? Line{id, true, home ? "home.ask.at" : "invite.me.at", e.target} : Line{id, true, home ? "home.ask" : "invite.me"});
        return Answer::Accepted;
    }

    // Annuler : avant sa reponse ou pendant l'attente du rendez-vous, un simple message ;
    // apres son oui, on demande aussi la fin de la rencontre.
    Answer cancel(const std::string& id, Ms now) {
        if (!cur_ || cur_->id != id || !active(cur_->status)) return Answer::NoOp;
        lines_.push_back({id, true, "invite.cancel"});
        const auto unsent=std::erase_if(intents_,[&](const companion::Intent& i) {
            return i.kind==companion::IntentKind::Start && i.contactId==id;
        });
        if (!unsent && cur_->status != Status::Sent && cur_->status != Status::Scheduled)
            intents_.push_back({companion::IntentKind::End, id});
        finish(Status::Cancelled, now);
        return Answer::Accepted;
    }

    // La fiche a ete supprimee : on oublie l'invitation sans rien ecrire (le controleur gere sa rencontre).
    void contactRemoved(const std::string& id) {
        if (cur_ && cur_->id == id) cur_.reset();
        std::erase_if(past_, [&](const Entry& e) { return e.id == id; });
        std::erase_if(lines_, [&](const Line& l) { return l.contactId == id; });
        std::erase_if(intents_, [&](const companion::Intent& i) { return i.contactId == id; });
    }

    // Non eligible : elle decline poliment (ou s'excuse a l'heure du rendez-vous), sans rien promettre.
    // gameMinute : heure du jeu lue ce tour-ci (absente pendant un chargement : l'attente ne progresse pas).
    void tick(Ms now, Eligibility ok, std::optional<int> gameMinute = {}) {
        if (!cur_) return;
        if (cur_->status == Status::Scheduled) {
            if (!validMinute(gameMinute)) return;
            // minutes du jeu ecoulees depuis la derniere lecture ; un recul de l'horloge (plus de 12 h "en
            // avant" modulo 24 h) ne compte pas : on se recale sans avancer.
            const int step = (*gameMinute - cur_->lastMinute + kDayMinutes) % kDayMinutes;
            cur_->lastMinute = *gameMinute;
            if (step <= kDayMinutes / 2) cur_->elapsed += step;
            if (cur_->elapsed < cur_->wait) return;
            if (!ok.later) {
                lines_.push_back({cur_->id, false, "invite.gone"});
                finish(Status::Failed, now);
                return;
            }
            lines_.push_back({cur_->id, false, "invite.maybe"});
            startNow(now);
            return;
        }
        if (cur_->status != Status::Sent) return;
        if (now < cur_->since) cur_->since = now;  // horloge reelle qui recule
        if (now - cur_->since < cfg_.replyDelay) return;
        if (cur_->wait > 0) {  // rendez-vous : elle accepte l'heure, sans promettre d'etre la
            if (!ok.later) {
                lines_.push_back({cur_->id, false, "invite.decline"});
                finish(Status::Declined, now);
                return;
            }
            lines_.push_back({cur_->id, false, "invite.later", cur_->target});
            cur_->status = Status::Scheduled;
            cur_->since = now;
            return;
        }
        if (!ok.now) {
            lines_.push_back({cur_->id, false, "invite.decline"});
            finish(Status::Declined, now);
            return;
        }
        lines_.push_back({cur_->id, false, "invite.maybe"});  // "je regarde si je suis encore dans le coin"
        startNow(now);
    }
    // Reponse du controleur a la demande Start transmise par le plugin.
    void startAnswered(const std::string& id, companion::Answer a, Ms now) {
        if (!cur_ || cur_->id != id || cur_->status != Status::Checking) return;
        if (a == companion::Answer::Accepted || a == companion::Answer::NoOp) return;
        lines_.push_back({id, false, "invite.gone"});
        finish(Status::Failed, now);
    }

    // Evenements du controleur (meme numero de rencontre que la demande Start, filtres par fiche).
    void onEvent(const companion::Event& e, Ms now) {
        using K = companion::EventKind;
        if (!cur_ || cur_->id != e.contactId || !active(cur_->status)) return;
        switch (e.kind) {
        case K::Started:
            break;
        case K::OnTheWay:
            if (cur_->status == Status::Checking) {
                lines_.push_back({e.contactId, false, "invite.coming"});  // premiere promesse : apres confirmation
                cur_->status = Status::Coming;
            }
            break;
        case K::WithYou:
            if (cur_->home && cur_->status==Status::Coming)
                lines_.push_back({e.contactId,false,"home.arrived"});
            [[fallthrough]];
        case K::Following:
        case K::Waiting:
            if (cur_->status == Status::Coming || cur_->status == Status::Together) cur_->status = Status::Together;
            break;
        case K::Ended:
            finish(Status::Ended, now);
            break;
        case K::Failed:
            // Avant son arrivee : elle s'excuse. Apres : la rencontre s'est interrompue, sans message invente.
            if (cur_->status == Status::Checking) lines_.push_back({e.contactId, false, "invite.gone"});
            finish(Status::Failed, now);
            break;
        }
    }

    std::vector<Line> takeLines() { return std::exchange(lines_, {}); }
    std::vector<companion::Intent> takeIntents() { return std::exchange(intents_, {}); }

    Status status(const std::string& id) const {
        if (cur_ && cur_->id == id) return cur_->status;
        for (const Entry& e : past_)
            if (e.id == id) return e.status;
        return Status::None;
    }
    // Fiche de l'invitation en cours (vide si aucune).
    // Heure du rendez-vous (minutes depuis minuit) pour cette fiche, -1 s'il n'y en a pas.
    int appointment(const std::string& id) const {
        return cur_ && cur_->id == id && cur_->status == Status::Scheduled ? cur_->target : -1;
    }
    bool atHome() const { return cur_ && active(cur_->status) && cur_->home; }
    std::string activeContact() const { return cur_ && active(cur_->status) ? cur_->id : std::string{}; }
    const Config& config() const { return cfg_; }

private:
    struct Entry {
        std::string id;
        Status status = Status::None;
        Ms since = 0;
        bool home = false;
        int wait = 0, target = -1, lastMinute = 0, elapsed = 0;  // rendez-vous : minutes du jeu
    };
    Config cfg_;
    std::optional<Entry> cur_;
    std::vector<Entry> past_;  // dernier statut de chaque fiche, pour l'affichage (session seulement)
    std::vector<Line> lines_;
    std::vector<companion::Intent> intents_;

    void startNow(Ms now) {
        intents_.push_back({companion::IntentKind::Start, cur_->id, cur_->home ? companion::Mode::HomeMeet : companion::Mode::JoinMe});
        cur_->status = Status::Checking;
        cur_->since = now;
    }
    void finish(Status s, Ms now) {
        cur_->status = s;
        cur_->since = now;
    }
    void remember() {
        if (!cur_) return;
        std::erase_if(past_, [&](const Entry& e) { return e.id == cur_->id; });
        past_.push_back(*cur_);
        if (past_.size() > 64) past_.erase(past_.begin());
        cur_.reset();
    }
};
}  // namespace sc::invite
