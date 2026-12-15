#pragma once
// Rencontre avec un contact (etape 2, lot 1) : logique pure, sans aucun appel au jeu.
// Contrat convenu avec Codex (coordination/ : proposition, C001, R001, C002).
//
// - Le controleur ne connait que l'ID permanent du contact (Contact::id). L'adaptateur du jeu garde lui-meme le lien
//   ID -> personnage ; aucune reference de personnage n'entre ici, rien n'est enregistre sur le disque.
// - Une seule rencontre a la fois. Chaque rencontre a un numero (encounter) jamais reutilise : tout compte rendu qui
//   porte un autre numero est ignore.
// - Un seul appelant : la boucle de script du plugin. Ordre d'un tour :
//       request()/contactRemoved()/setEnabled() ...  ->  tick(now)  ->  takeCommands()  ->  execution par l'adaptateur
//       ->  resolved()/ack()  ->  observe() (tour suivant)  ->  tick(now) ...
// - Resolve est synchrone : l'adaptateur rend sa Resolution avant le tick() suivant, sinon c'est une faute.
//   Un echec de Resolve garantit qu'aucune personne n'a ete prise.
// - Chaque ordre GoToPlayer / Follow / Hold / Release attend un Ack(encounter, seq). Forget est local : l'adaptateur
//   oublie son lien sans aucun appel au jeu, sans Ack.
// - Apres une prise de controle reussie, la sortie passe par Release OU Forget, jamais les deux, jamais aucun.
// - Aucun ordre n'est emis pendant une suspension (worldReady ou playerOk faux) ; les delais de progression y sont
//   geles. Release n'est emis que monde pret.
#include "Model.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace sc::companion {
using Ms = std::uint64_t;

enum class Phase : std::uint8_t {
    Idle,       // aucune rencontre
    Resolving,  // Resolve demande : l'adaptateur cherche la personne et en prend le controle
    Approach,   // elle rejoint le joueur
    Follow,     // elle suit (arretee pres du joueur ou en marche)
    Wait,       // elle attend sur place (consigne prioritaire)
    Releasing,  // elle est rendue au jeu (demandee, puis emise, puis confirmee)
};
enum class Mode : std::uint8_t { JoinMe, HomeMeet };
enum class Origin : std::uint8_t { Borrowed, Created };           // Borrowed : jamais supprimee, seulement relachee
enum class ReleaseMode : std::uint8_t { Normal, ResourcesOnly };  // ResourcesOnly : ne pas toucher a ses taches

enum class Reason : std::uint8_t {
    None,
    UserEnded,          // "Terminer la rencontre"
    UserCancelled,      // annulee avant la prise de controle
    ContactDeleted,     // la fiche a ete supprimee
    NotPresent,         // Resolve : la personne n'existe plus
    IdentityUncertain,  // Resolve : impossible de garantir que c'est elle
    Protected,          // une mission la controle
    Lost,               // trace perdue : Forget, jamais d'action sur le monde
    Dead,
    PlayerUnavailable,  // suspension plus longue que playerGrace
    ApproachTimeout,    // elle n'a pas rejoint le joueur a temps
    Stuck,              // aucun progres malgre les nouveaux essais
    CommandFailed,      // ordres refuses ou sans Ack, trop de fois
    ReleaseFailed,      // liberation refusee ou sans Ack : fonction coupee pour la session
    Fault,              // erreur d'integration ou inattendue : fonction coupee pour la session
    Shutdown,           // arret du plugin
    Disabled,           // reglage "rencontres" coupe
};

enum class IntentKind : std::uint8_t { Start, Follow, Wait, End };
struct Intent {
    IntentKind kind{};
    std::string contactId;
    Mode mode = Mode::JoinMe;
};
enum class Answer : std::uint8_t {
    Accepted,
    NoOp,          // deja dans cet etat (double appui)
    Busy,          // une autre rencontre est en cours, ou la liberation n'est pas finie
    WrongContact,  // Follow / Wait / End sur une fiche qui n'est pas la rencontre en cours
    NotReady,      // Follow / Wait avant la prise de controle (Resolve n'est pas retire)
    InvalidId,
    Disabled,
};

// --- comptes rendus de l'adaptateur ---
struct Resolution {
    std::uint64_t encounter = 0;
    bool ok = false;
    Origin origin = Origin::Borrowed;
    Reason failure = Reason::None;  // NotPresent, IdentityUncertain, Protected...
};
enum class Presence : std::uint8_t { Present, Lost, Dead, Protected };
struct Observation {
    std::uint64_t encounter = 0;
    bool worldReady = true;  // ni chargement, ni cinematique, ni changement de personnage
    bool playerOk = true;    // joueur vivant et controlable
    Presence presence = Presence::Present;
    float distance = 0;        // passante <-> joueur (m), ignoree si elle n'est pas Present
    float playerMoved = 0;     // deplacement du joueur depuis le dernier ordre de deplacement (m)
    float companionMoved = 0;  // deplacement de la passante depuis l'observation precedente (m)
    bool reachable = false;    // acces reel au joueur confirme (chemin, etage, pas de mur)
    bool travelling = false;
    bool passengerConfirmed = false;
    bool resumeFoot = false;
};
struct Ack {
    std::uint64_t encounter = 0;
    std::uint32_t seq = 0;
    bool ok = false;
};

// --- ordres pour l'adaptateur ---
enum class CommandKind : std::uint8_t { Resolve, GoToPlayer, Follow, Hold, Release, Forget };
struct Command {
    CommandKind kind{};
    std::uint64_t encounter = 0;
    std::uint32_t seq = 0;  // a renvoyer dans l'Ack (sauf Resolve et Forget)
    std::string contactId;
    Origin origin = Origin::Borrowed;
    Mode mode = Mode::JoinMe;
    ReleaseMode releaseMode = ReleaseMode::Normal;
};

// --- evenements pour l'interface et le journal ---
enum class EventKind : std::uint8_t {
    Started,    // "Invitation envoyee"
    OnTheWay,   // "En chemin"
    WithYou,    // "Avec vous" : distance <= stopAt ET acces confirme
    Following,  // reprise du suivi apres une attente
    Waiting,    // "Elle t'attend"
    Ended,      // fin normale (reason dit pourquoi)
    Failed,     // echec (reason dit pourquoi) ; la fiche est toujours conservee
};
struct Event {
    EventKind kind{};
    std::uint64_t encounter = 0;
    std::string contactId;
    Reason reason = Reason::None;
};

struct Config {                   // valeurs de depart, a ajuster pendant les essais en jeu
    Ms approachTimeout = 90'000;  // temps actif maximum pour rejoindre le joueur
    Ms ackTimeout = 2'000;        // Ack d'un ordre de deplacement
    Ms releaseTimeout = 3'000;    // Ack de Release
    Ms orderSpacing = 1'500;      // ecart minimum entre deux ordres de deplacement ordinaires
    Ms stuckAfter = 6'000;        // fenetre sans progres avant un nouvel essai
    Ms retrySpacing = 10'000;     // ecart minimum entre deux nouveaux essais
    unsigned maxRetries = 3;      // nouveaux essais (blocage) / ordres refuses avant abandon
    Ms playerGrace = 15'000;      // suspension toleree avant de mettre fin a la rencontre
    float stopAt = 2.0f;          // arret pres du joueur
    float resumeAt = 3.5f;        // reprise de la marche
    float lostAt = 45.0f;         // au-dela, seul un vrai rapprochement compte comme progres
    float waitLeash = 45.0f;      // Wait : joueur plus loin que ca, la rencontre se termine (decision du proprietaire)
    float replanAfterMoved = 2.5f;  // le joueur a bouge : nouvel ordre vers lui
    float progressDistance = 1.0f;  // rapprochement qui compte comme progres
    float progressMoved = 0.5f;     // marche cumulee qui compte comme progres
};

class Controller {
public:
    explicit Controller(Config cfg = {}) : cfg_(cfg) {}

    // ---------------------------------------------------------------- demandes du joueur
    Answer request(const Intent& in, Ms now) {
        (void)now;
        if (!validId(in.contactId)) return Answer::InvalidId;
        if (in.kind == IntentKind::Start) {
            if (!enabled()) return Answer::Disabled;
            if (phase_ == Phase::Idle) {
                mode_ = in.mode;
                begin(in.contactId);
                return Answer::Accepted;
            }
            if (phase_ == Phase::Releasing) return Answer::Busy;
            return in.contactId == contact_ ? Answer::NoOp : Answer::Busy;
        }
        if (phase_ == Phase::Idle || in.contactId != contact_) return Answer::WrongContact;
        switch (in.kind) {
        case IntentKind::End:
            if (phase_ == Phase::Releasing) return Answer::NoOp;
            if (phase_ == Phase::Resolving) {
                if (cancel_ != Reason::None) return Answer::NoOp;
                cancelResolve(Reason::UserCancelled);
                return Answer::Accepted;
            }
            beginRelease(Reason::UserEnded, ReleaseMode::Normal);
            return Answer::Accepted;
        case IntentKind::Wait:
            if (inVehicle_) return Answer::NotReady;
            if (mode_==Mode::HomeMeet && phase_==Phase::Approach) return Answer::NotReady;
            if (phase_ == Phase::Resolving) return Answer::NotReady;
            if (phase_ == Phase::Releasing || phase_ == Phase::Wait) return Answer::NoOp;
            purgeMoves();
            needRetry_ = false;
            phase_ = Phase::Wait;
            near_ = false;
            moveOrDefer(CommandKind::Hold, now);
            event(EventKind::Waiting);
            return Answer::Accepted;
        case IntentKind::Follow:
            if (phase_ == Phase::Resolving) return Answer::NotReady;
            if (phase_ != Phase::Wait) return Answer::NoOp;
            mode_=Mode::JoinMe;
            purgeMoves();  // un Hold encore en file ou differe n'a plus lieu d'etre
            phase_ = Phase::Follow;
            near_ = hasObs_ && obs_.presence == Presence::Present && obs_.distance <= cfg_.stopAt && obs_.reachable;
            order_ = CommandKind::Follow;
            retries_ = failures_ = 0;
            if (!near_) moveOrDefer(CommandKind::Follow, now);
            resetWindow();
            event(EventKind::Following);
            return Answer::Accepted;
        case IntentKind::Start:
            break;
        }
        return Answer::NoOp;
    }

    // La fiche a ete supprimee dans l'application.
    void contactRemoved(std::string_view id, Ms now) {
        (void)now;
        if (phase_ == Phase::Idle || id != contact_ || phase_ == Phase::Releasing) return;
        if (phase_ == Phase::Resolving)
            cancelResolve(Reason::ContactDeleted);
        else
            beginRelease(Reason::ContactDeleted, ReleaseMode::Normal);
    }

    // ---------------------------------------------------------------- comptes rendus
    void resolved(const Resolution& r, Ms now) {
        if (phase_ != Phase::Resolving || r.encounter != encounter_ || !resolveTaken_) return;  // perime ou doublon
        resolveTaken_ = false;
        if (!r.ok) {
            finish(r.failure == Reason::None ? Reason::NotPresent : r.failure);
            return;
        }
        origin_ = r.origin;
        if (cancel_ != Reason::None) {  // annulee pendant la resolution : on rend tout de suite
            beginRelease(cancel_, ReleaseMode::Normal);
            return;
        }
        phase_ = Phase::Approach;
        order_ = CommandKind::GoToPlayer;
        approachMs_ = 0;
        queueMove(CommandKind::GoToPlayer, now);
        resetWindow();
        event(EventKind::OnTheWay);
    }

    void observe(const Observation& o, Ms now) {
        (void)now;
        if (o.encounter != encounter_ || phase_ == Phase::Idle || phase_ == Phase::Resolving) return;
        if (!hasObs_) windowDist_ = o.distance;  // premiere observation : point de depart de la fenetre de progres
        obs_ = o;
        hasObs_ = true;
        if (o.companionMoved > 0) windowMoved_ += o.companionMoved;
        switch (o.presence) {
        case Presence::Present:
            break;
        case Presence::Lost:
            if (releaseTaken()) return;  // Release deja execute : son Ack decidera
            forget(phase_ == Phase::Releasing ? endReason_ : Reason::Lost);
            break;
        case Presence::Dead:
        case Presence::Protected: {
            const Reason why = o.presence == Presence::Dead ? Reason::Dead : Reason::Protected;
            if (phase_ == Phase::Releasing) {
                if (!releaseTaken()) setReleaseMode(ReleaseMode::ResourcesOnly);  // y compris l'ordre deja en file
            } else
                beginRelease(why, ReleaseMode::ResourcesOnly);
            break;
        }
        }
    }

    void ack(const Ack& a, Ms now) {
        if (a.encounter != encounter_ || !awaiting_ || a.seq != awaitSeq_) return;  // perime, doublon, autre rencontre
        awaiting_ = false;
        if (awaitKind_ == CommandKind::Release) {
            if (a.ok)
                finish(endReason_);
            else
                releaseFailed();
            return;
        }
        if (a.ok)
            failures_ = 0;
        else
            moveFailed(now);
    }

    // Erreur inattendue cote jeu : la passante est rendue, puis la fonction est coupee pour la session.
    void fault(Ms now) {
        (void)now;
        broken_ = true;
        stopActive(Reason::Fault);
    }

    // Reglage "rencontres". Coupe pendant une rencontre : elle est rendue au jeu.
    void setEnabled(bool on, Ms now) {
        (void)now;
        enabled_ = on;
        if (!on) stopActive(Reason::Disabled);
    }

    // ---------------------------------------------------------------- tour de boucle
    void tick(Ms now) {
        const Ms dt = started_ && now > last_ ? now - last_ : 0;  // horloge qui recule : 0
        last_ = now;
        started_ = true;
        if (phase_ == Phase::Idle) return;
        if (phase_ == Phase::Resolving) {
            if (resolveTaken_) {  // Resolve pris mais aucune Resolution : faute d'integration
                resolveTaken_ = false;
                broken_ = true;
                beginRelease(Reason::Fault, ReleaseMode::Normal);  // l'adaptateur relache s'il tient quelqu'un
            }
            return;
        }
        const bool ready = !hasObs_ || obs_.worldReady;
        const bool suspended = hasObs_ && (!obs_.worldReady || !obs_.playerOk);

        if (phase_ == Phase::Releasing) {
            if (!releaseEmitted_) {
                if (ready) queueRelease();
            } else if (!releaseTaken()) {
                if (!ready) unqueueRelease();  // en file mais pas encore pris : attendre la reprise
            } else if (ready) {
                ackMs_ += dt;
                if (ackMs_ >= cfg_.releaseTimeout) releaseFailed();
            }
            return;
        }
        if (awaiting_ && ready) {  // Ack d'un ordre de deplacement
            ackMs_ += dt;
            if (ackMs_ >= cfg_.ackTimeout) {
                awaiting_ = false;
                moveFailed(now);
                if (phase_ == Phase::Releasing) return;
            }
        }
        if (suspended) {
            deferQueuedMove();  // un ordre mis en file avant la suspension ne part pas pendant celle-ci
            suspendedMs_ += dt;
            if (suspendedMs_ >= cfg_.playerGrace) beginRelease(Reason::PlayerUnavailable, ReleaseMode::Normal);
            return;
        }
        suspendedMs_ = 0;
        if (hasObs_ && obs_.travelling) {
            purgeMoves();
            inVehicle_=true;
            if (phase_==Phase::Approach && obs_.passengerConfirmed) {
                phase_=Phase::Follow;
                order_=CommandKind::Follow;
                event(EventKind::WithYou);
            }
            resetWindow();
            return;
        }
        if (inVehicle_ || (hasObs_ && obs_.resumeFoot && phase_!=Phase::Wait)) {
            purgeMoves();
            inVehicle_=false;
            retries_=failures_=0;
            near_=needRetry_=retried_=false;
            resetWindow();
            if (obs_.distance>cfg_.stopAt || !obs_.reachable) {
                queueMove(order_,now);
                return;
            }
        }
        if (hasDeferred_) {  // ordre demande pendant la suspension : emis a la reprise
            hasDeferred_ = false;
            queueMove(deferred_, now);
            resetWindow();
            return;
        }
        if (!hasObs_) return;
        if (phase_ == Phase::Wait) {  // Wait : seule regle, la laisse
            if (obs_.presence == Presence::Present && obs_.distance > cfg_.waitLeash)
                beginRelease(Reason::Lost, ReleaseMode::Normal);
            return;
        }

        const float d = obs_.distance;
        if (phase_ == Phase::Approach) {
            approachMs_ += dt;
            if (approachMs_ >= cfg_.approachTimeout) {
                beginRelease(Reason::ApproachTimeout, ReleaseMode::Normal);
                return;
            }
            if (d <= cfg_.stopAt && obs_.reachable) {
                phase_ = mode_==Mode::HomeMeet ? Phase::Wait : Phase::Follow;
                order_ = CommandKind::Follow;
                near_ = true;
                needRetry_ = false;
                retries_ = 0;
                queueMove(CommandKind::Hold, now);  // arrivee : pas d'ecart minimum
                event(EventKind::WithYou);
                return;
            }
        } else if (near_) {  // Follow, arretee pres du joueur
            if (d > cfg_.resumeAt && spaced(now)) {
                near_ = false;
                queueMove(CommandKind::Follow, now);
                resetWindow();
            }
            return;
        } else if (d <= cfg_.stopAt && obs_.reachable) {  // Follow, en marche, arrivee
            near_ = true;
            needRetry_ = false;
            queueMove(CommandKind::Hold, now);
            return;
        }

        // en marche (Approach, ou Follow loin du joueur)
        if (needRetry_ && elapsed(now, lastOrderAt_) >= cfg_.retrySpacing) {
            needRetry_ = false;
            queueMove(order_, now);
            resetWindow();
            return;
        }
        if (obs_.playerMoved >= cfg_.replanAfterMoved && spaced(now)) {
            queueMove(order_, now);
            obs_.playerMoved = 0;  // l'adaptateur repart de 0 apres un ordre
        }
        if (d <= cfg_.stopAt) {  // assez pres mais acces non confirme : ce n'est pas un blocage
            resetWindow();
            return;
        }
        windowMs_ += dt;
        const bool closer = windowDist_ - d >= cfg_.progressDistance;
        const bool walking = windowMoved_ >= cfg_.progressMoved && d <= cfg_.lostAt;
        if (closer || walking) {
            resetWindow();
            return;
        }
        if (windowMs_ >= cfg_.stuckAfter) {
            if (retries_ >= cfg_.maxRetries) {
                beginRelease(Reason::Stuck, ReleaseMode::Normal);
                return;
            }
            if (!retried_ || elapsed(now, lastRetryAt_) >= cfg_.retrySpacing) {
                ++retries_;
                retried_ = true;
                lastRetryAt_ = now;
                queueMove(order_, now);
                resetWindow();
            }
        }
    }

    // Ordres a executer, dans l'ordre. Resolve doit recevoir sa Resolution avant le prochain tick().
    std::vector<Command> takeCommands() {
        for (const Command& c : queue_) {
            if (c.kind == CommandKind::Resolve) resolveTaken_ = true;
            if (c.kind == CommandKind::Resolve || c.kind == CommandKind::Forget) continue;
            awaiting_ = true;  // le plus recent remplace : un Ack plus ancien sera ignore
            awaitSeq_ = c.seq;
            awaitKind_ = c.kind;
            ackMs_ = 0;
        }
        std::vector<Command> out;
        out.swap(queue_);
        return out;
    }
    std::vector<Event> takeEvents() {
        std::vector<Event> out;
        out.swap(events_);
        return out;
    }

    // Arret du plugin : ordres de liberation restants (a executer si la boucle de script tourne encore, sinon a
    // journaliser), puis Idle et fonction coupee. Rien n'est promis dans un callback de fermeture.
    std::vector<Command> shutdown(Ms now) {
        (void)now;
        purgeMoves();
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                    [](const Command& c) { return c.kind == CommandKind::Resolve; }),
                     queue_.end());
        enabled_ = false;
        if (phase_ != Phase::Idle) {
            const bool held = phase_ == Phase::Approach || phase_ == Phase::Follow || phase_ == Phase::Wait ||
                              (phase_ == Phase::Resolving && resolveTaken_) ||
                              (phase_ == Phase::Releasing && !releaseEmitted_);
            if (held) {
                if (phase_ != Phase::Releasing) {
                    endReason_ = Reason::Shutdown;
                    releaseMode_ = ReleaseMode::Normal;
                }
                queue_.push_back(make(CommandKind::Release));
            }
            finish(phase_ == Phase::Releasing ? endReason_ : Reason::Shutdown);
        }
        std::vector<Command> out;
        out.swap(queue_);
        awaiting_ = false;
        return out;
    }

    // ---------------------------------------------------------------- questions (sans effet)
    Phase phase() const { return phase_; }
    const std::string& activeContact() const { return contact_; }
    Phase phaseFor(std::string_view id) const { return phase_ != Phase::Idle && id == contact_ ? phase_ : Phase::Idle; }
    std::uint64_t encounter() const { return phase_ == Phase::Idle ? 0 : encounter_; }
    bool enabled() const { return enabled_ && !broken_; }
    bool broken() const { return broken_; }
    const Config& config() const { return cfg_; }

private:
    Config cfg_;
    bool enabled_ = false, broken_ = false;
    Phase phase_ = Phase::Idle;
    std::string contact_;
    std::uint64_t encounter_ = 0, counter_ = 0;
    std::uint32_t seq_ = 0;
    Origin origin_ = Origin::Borrowed;
    std::vector<Command> queue_;
    std::vector<Event> events_;
    bool resolveTaken_ = false;
    Reason cancel_ = Reason::None;  // annulation arrivee pendant la resolution
    bool releaseEmitted_ = false;
    ReleaseMode releaseMode_ = ReleaseMode::Normal;
    Reason endReason_ = Reason::None;
    CommandKind order_ = CommandKind::GoToPlayer;  // ordre de marche courant (GoToPlayer ou Follow)
    bool near_ = false, needRetry_ = false, retried_ = false;
    bool awaiting_ = false;
    std::uint32_t awaitSeq_ = 0;
    CommandKind awaitKind_ = CommandKind::Hold;
    unsigned failures_ = 0, retries_ = 0;
    Observation obs_{};
    bool hasObs_ = false, started_ = false;
    bool hasDeferred_ = false;  // ordre Wait/Follow demande pendant une suspension
    CommandKind deferred_ = CommandKind::Hold;
    Ms last_ = 0, ackMs_ = 0, approachMs_ = 0, suspendedMs_ = 0, windowMs_ = 0, lastOrderAt_ = 0, lastRetryAt_ = 0;
    float windowDist_ = 0, windowMoved_ = 0;

    static Ms elapsed(Ms now, Ms then) { return now > then ? now - then : 0; }
    bool spaced(Ms now) const { return elapsed(now, lastOrderAt_) >= cfg_.orderSpacing; }
    static bool isMove(CommandKind k) {
        return k == CommandKind::GoToPlayer || k == CommandKind::Follow || k == CommandKind::Hold;
    }

    bool inVehicle_ = false;
    Mode mode_ = Mode::JoinMe;
    void begin(const std::string& id) {
        inVehicle_=false;
        encounter_ = ++counter_;
        contact_ = id;
        seq_ = 0;
        origin_ = Origin::Borrowed;
        resolveTaken_ = releaseEmitted_ = near_ = needRetry_ = retried_ = awaiting_ = hasObs_ = false;
        cancel_ = endReason_ = Reason::None;
        releaseMode_ = ReleaseMode::Normal;
        failures_ = retries_ = 0;
        obs_ = {};
        ackMs_ = approachMs_ = suspendedMs_ = windowMs_ = 0;
        phase_ = Phase::Resolving;
        queue_.push_back(make(CommandKind::Resolve));
        event(EventKind::Started);
    }
    Command make(CommandKind k) {
        Command c;
        c.kind = k;
        c.encounter = encounter_;
        c.seq = ++seq_;
        c.contactId = contact_;
        c.origin = origin_;
        c.mode = mode_;
        c.releaseMode = releaseMode_;
        return c;
    }
    void event(EventKind k, Reason r = Reason::None) { events_.push_back({k, encounter_, contact_, r}); }
    bool suspended() const { return hasObs_ && (!obs_.worldReady || !obs_.playerOk); }
    // Release deja pris par l'adaptateur (execute, en attente d'Ack) : plus rien ne peut le remplacer.
    bool releaseTaken() const { return awaiting_ && awaitKind_ == CommandKind::Release; }
    void setReleaseMode(ReleaseMode m) {
        releaseMode_ = m;
        for (Command& c : queue_)
            if (c.kind == CommandKind::Release) c.releaseMode = m;
    }
    // Aucun ordre pendant une suspension : la derniere demande du joueur est gardee pour la reprise.
    void moveOrDefer(CommandKind k, Ms now) {
        if (!suspended()) {
            queueMove(k, now);
            return;
        }
        purgeMoves();
        hasDeferred_ = true;
        deferred_ = k;
        if (k != CommandKind::Hold) order_ = k;
    }
    void deferQueuedMove() {
        for (auto it = queue_.rbegin(); it != queue_.rend(); ++it)
            if (isMove(it->kind)) {
                const CommandKind k = it->kind;
                purgeMoves();
                hasDeferred_ = true;
                deferred_ = k;
                return;
            }
    }
    void unqueueRelease() {
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                    [](const Command& c) { return c.kind == CommandKind::Release; }),
                     queue_.end());
        releaseEmitted_ = false;
    }
    void purgeMoves() {
        hasDeferred_ = false;
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [](const Command& c) { return isMove(c.kind); }),
                     queue_.end());
        if (awaiting_ && isMove(awaitKind_)) awaiting_ = false;  // l'Ack d'un deplacement perime sera ignore
    }
    void queueMove(CommandKind k, Ms now) {
        purgeMoves();  // un ordre non encore pris est remplace par le plus recent
        if (k != CommandKind::Hold) order_ = k;
        queue_.push_back(make(k));
        lastOrderAt_ = now;
    }
    void resetWindow() {
        windowMs_ = 0;
        windowDist_ = hasObs_ ? obs_.distance : 0;
        windowMoved_ = 0;
    }
    void moveFailed(Ms now) {
        (void)now;
        if (++failures_ > cfg_.maxRetries)
            beginRelease(Reason::CommandFailed, ReleaseMode::Normal);
        else if (phase_ != Phase::Wait)
            needRetry_ = true;  // meme ordre, apres retrySpacing
    }
    void cancelResolve(Reason why) {
        if (resolveTaken_) {  // Resolve en cours d'execution : la Resolution decidera (Release si succes)
            cancel_ = why;
            return;
        }
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                    [](const Command& c) { return c.kind == CommandKind::Resolve; }),
                     queue_.end());
        finish(why);  // rien n'a ete pris
    }
    // Fin d'une rencontre dont la personne est (peut-etre) tenue : Release emis des que le monde est pret.
    void beginRelease(Reason why, ReleaseMode mode) {
        purgeMoves();
        needRetry_ = false;
        phase_ = Phase::Releasing;
        endReason_ = why;
        releaseMode_ = mode;
        releaseEmitted_ = false;
        if (!hasObs_ || obs_.worldReady) queueRelease();
    }
    void queueRelease() {
        queue_.push_back(make(CommandKind::Release));
        releaseEmitted_ = true;
    }
    void stopActive(Reason why) {
        switch (phase_) {
        case Phase::Idle:
        case Phase::Releasing:
            return;
        case Phase::Resolving:
            cancelResolve(why);
            return;
        default:
            beginRelease(why, ReleaseMode::Normal);
            return;
        }
    }
    void forget(Reason why) {
        purgeMoves();
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                    [](const Command& c) { return c.kind == CommandKind::Release; }),
                     queue_.end());
        queue_.push_back(make(CommandKind::Forget));
        awaiting_ = false;
        finish(why);
    }
    void releaseFailed() {
        broken_ = true;
        awaiting_ = false;
        finish(Reason::ReleaseFailed);
    }
    void finish(Reason why) {
        const bool normal = why == Reason::UserEnded || why == Reason::UserCancelled || why == Reason::ContactDeleted ||
                            why == Reason::Shutdown || why == Reason::Disabled;
        event(normal ? EventKind::Ended : EventKind::Failed, why);
        purgeMoves();
        phase_ = Phase::Idle;
        contact_.clear();
        awaiting_ = resolveTaken_ = needRetry_ = near_ = hasObs_ = false;
        cancel_ = Reason::None;
    }
};
}  // namespace sc::companion
