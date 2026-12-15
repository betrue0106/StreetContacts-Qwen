#pragma once
// Application "Contacts" : logique pure (aucune native, aucun dessin), testable hors jeu.
#include <array>
#include <string>
#include <vector>
#include "Model.hpp"
#include "Companion.hpp"
#include "Invite.hpp"
#include <optional>
#include <cstdint>
#include "probe/TargetProbe.hpp"
namespace sc {
using AppMs = std::uint64_t;

struct Contact {
    std::string id;          // identifiant permanent (fichier JSON)
    long long metAt = 0;     // secondes Unix
    bool persisted = false;  // charge depuis le disque : pas de reference Entity
    bool recreated = false;  // session only, owned by recreation service
    Ref ref{};               // reference de session uniquement, jamais ecrite
    Word model = 0;
    unsigned look = 0;  // index du prenom / de l'avatar (0..11)
    bool sent = false;  // message envoye
    AppMs sentAt = 0;
    std::vector<Message> messages;  // conversation conservee telle quelle
    // identite conservee independamment du rendu (avatar pre-rendu = look)
    std::string name, phone, portrait;
    Meet meet;
};

enum class Screen { List, Detail, Thread };
enum class Key { None, Up, Down, Enter, Back, Left, Right };

class App {
public:
    static constexpr unsigned kMax = 12;          // 12 prenoms/avatars prepares
    static constexpr AppMs kReplyDelay = 2500;    // la reponse arrive 2,5 s apres l'envoi
    static constexpr unsigned kVisible = 9;       // lignes visibles dans la liste
    static constexpr AppMs kConfirmDelay = 3000;  // "Confirmer la suppression" expire apres 3 s

    bool readOnly = false;
    bool open = false;
    Screen screen = Screen::List;
    unsigned sel = 0, scroll = 0, button = 0;
    bool confirmDelete = false;
    enum class Actions { Basic, Invite, Walking, Waiting, Ending };
    std::string recentId, activeId;
    bool recreationAvailable = false;
    bool canRestore(const Contact& c) const {
        return recreationAvailable && !readOnly && c.persisted && c.ref == Ref{} && c.model &&
               validId(c.id) && c.meet.outfitKey.valid();
    }
    companion::Phase meeting = companion::Phase::Idle;
    std::optional<companion::Intent> pending;
    Actions actions() const {
        if (sel >= n_) return Actions::Basic;
        const auto& c = c_[sel];
        if (meeting == companion::Phase::Idle)
            return canRestore(c) || (!readOnly && !c.persisted && !recentId.empty() && recentId == c.id)
                ? Actions::Invite : Actions::Basic;
        if (activeId != c.id) return Actions::Basic;
        if (meeting == companion::Phase::Releasing) return Actions::Ending;
        return meeting == companion::Phase::Wait ? Actions::Waiting : Actions::Walking;
    }
    void syncMeeting(std::string recent, const companion::Controller& ctrl, bool canRecreate = false) {
        const auto old = actions();
        recreationAvailable = ctrl.enabled() && canRecreate;
        recentId = ctrl.enabled() ? std::move(recent) : std::string{};
        activeId = ctrl.activeContact();
        meeting = ctrl.phase();
        if (actions() != old) {
            button = 0;
            confirmDelete = false;
        }
    }
    // --- invitations (lot 3) : l'application ne fait que demander ; le plugin decide et ecrit les messages ---
    struct InviteAsk {
        bool cancel = false;
        std::string id;
        bool home = false;
        int inMinutes = 0;  // 0 : maintenant ; sinon rendez-vous dans N minutes du jeu
    };
    bool hasHome = false;
    static constexpr unsigned homeStart = 4;
    static constexpr int kWhen[] = {0, 60, 120, 180, 0, 60, 120, 180};  // maintenant, dans 1 h, 2 h, 3 h (heure du jeu)
    std::optional<InviteAsk> inviteAsk;
    void invitationAccepted(const std::string& id, AppMs now) {
        for (unsigned i=0;i<n_;++i) if(c_[i].id==id && !c_[i].sent) {
            c_[i].sent=true;
            c_[i].sentAt=now;
            ++rev_;
            return;
        }
    }
    bool invitesOn = false;            // reglage rencontres actif et controleur disponible
    std::optional<int> gameMinute;     // heure du jeu (minutes depuis minuit), absente si illisible
    unsigned when = 0;                 // choix courant dans kWhen
    enum class ThreadAction { None, Send, Invite, Cancel };
    invite::Status inviteStatus(unsigned i) const { return i < n_ ? status_[i] : invite::Status::None; }
    int appointment(unsigned i) const { return i < n_ ? appt_[i] : -1; }
    void syncInvite(const invite::Inviter& inv, bool on, std::optional<int> minute, bool homeSet = false) {
        hasHome = homeSet;
        invitesOn = on;
        gameMinute = invite::validMinute(minute) ? minute : std::nullopt;
        for (unsigned i = 0; i < n_; ++i) {
            status_[i] = inv.status(c_[i].id);
            appt_[i] = inv.appointment(c_[i].id);
        }
        fixWhen();
    }
    // Delais proposes pour la fiche courante : "maintenant" seulement juste apres la rencontre (fenetre de
    // disponibilite), les rendez-vous seulement si l'heure du jeu est lisible.
    bool whenAllowed(unsigned w) const {
        if (sel >= n_ || w >= std::size(kWhen) || (w >= homeStart && !hasHome)) return false;
        return kWhen[w] == 0 ? (recentId == c_[sel].id || canRestore(c_[sel])) : gameMinute.has_value();
    }
    ThreadAction threadAction() const {
        if (sel >= n_ || readOnly) return ThreadAction::None;
        const auto& c = c_[sel];
        if (invite::active(status_[sel])) return ThreadAction::Cancel;
        const bool live = c.ref.a || c.ref.b || canRestore(c);
        if (invitesOn && live && meeting == companion::Phase::Idle && whenAllowed(when)) return ThreadAction::Invite;
        return c.sent ? ThreadAction::None : ThreadAction::Send;
    }
    static constexpr std::size_t kThreadRows = 4;
    // une ligne de bulles en moins quand un bouton d'action occupe le bas de l'ecran
    std::size_t threadRows() const { return threadAction() == ThreadAction::None ? kThreadRows : kThreadRows - 1; }
    std::size_t threadOffset = 0;
    std::size_t visibleMessages(AppMs now) const {
        if (sel >= n_) return 0;
        const auto& c = c_[sel];
        const auto n = c.messages.size();
        // Only the most recent incoming reply of a live exchange is delayed.
        return n && !c.messages.back().mine && c.sent && c.sentAt && !replied(sel, now) ? n - 1 : n;
    }

    unsigned count() const { return n_; }
    const Contact& at(unsigned i) const { return c_[i]; }

    // Ajout depuis une photo. Renvoie l'index, ou -1 (deja present) / -2 (plein).
    int add(const Ref& r, Word model, std::string id = {}, long long metAt = 0) {
        for (unsigned i = 0; i < n_; ++i)
            if (!c_[i].persisted && c_[i].ref == r && c_[i].model == model) return -1;
        if (readOnly) return -3;
        if (n_ == kMax) return -2;
        Contact c;
        c.ref = r;
        c.model = model;
        c.look = freeLook();
        c.id = std::move(id);
        c.metAt = metAt;
        c_[n_] = c;
        ++rev_;
        return static_cast<int>(n_++);
    }
    // Contact relu depuis le disque (sans reference). false si plein, identifiant invalide ou deja present
    // (le contact refuse rend le fichier "lecture seule" : il n'est jamais reecrit, donc rien n'est perdu).
    bool restore(const Contact& c) {
        if (n_ == kMax || !validId(c.id)) return false;
        bool lookTaken = c.look >= kMax;
        for (unsigned i = 0; i < n_; ++i) {
            if (c_[i].id == c.id) return false;
            lookTaken = lookTaken || c_[i].look == c.look;
        }
        c_[n_] = c;
        c_[n_].persisted = true;
        c_[n_].recreated = false;
        c_[n_].ref = Ref{};
        if (lookTaken) c_[n_].look = freeLook();
        ++n_;
        return true;
    }
    // compteur incremente a chaque changement a enregistrer (ajout, envoi, suppression)
    unsigned revision() const { return rev_; }
    // vrai une fois apres un envoi : l'appelant ajoute les messages horodates
    bool takeSend(unsigned& index) {
        if (!pendingSend_) return false;
        pendingSend_ = false;
        if (!pendingId_.empty()) {
            for (unsigned i = 0; i < n_; ++i) {
                if (c_[i].id == pendingId_) { index = i; return true; }
            }
            return false;
        }
        if (pendingRow_ >= n_ || !(c_[pendingRow_].ref == pendingRef_)) return false;
        index = pendingRow_;
        return true;
    }
    Contact& edit(unsigned i) { return c_[i]; }
    void touch() { ++rev_; }

    void toggle() {
        open = !open;
        screen = Screen::List;
        button = 0;
        confirmDelete = false;
        clampSel();
    }
    void close() { open = false; }

    // A appeler a chaque tick : la demande de confirmation de suppression expire.
    void tick(AppMs now) {
        if (confirmDelete && (now < confirmAt_ || now - confirmAt_ >= kConfirmDelay)) confirmDelete = false;
    }
    // Secondes restantes avant l'expiration de la confirmation (arrondi superieur), 0 si aucune.
    unsigned confirmLeft(AppMs now) const {
        if (!confirmDelete || now < confirmAt_ || now - confirmAt_ >= kConfirmDelay) return 0;
        return unsigned((kConfirmDelay - (now - confirmAt_) + 999) / 1000);
    }

    // Une touche ; renvoie true si l'application l'a utilisee.
    bool press(Key k, AppMs now) {
        if (!open || k == Key::None) return false;
        tick(now);
        switch (screen) {
        case Screen::List:
            if (k == Key::Back) {
                open = false;
                return true;
            }
            if (!n_) return true;
            if (k == Key::Up && sel > 0) --sel;
            if (k == Key::Down && sel + 1 < n_) ++sel;
            if (k == Key::Enter) {
                screen = Screen::Detail;
                button = 0;
                confirmDelete = false;
            }
            fixScroll();
            return true;
        case Screen::Detail: {
            threadOffset = 0;
            if (k == Key::Back) {
                screen = Screen::List;
                return true;
            }
            if (k == Key::Left || k == Key::Right) {  // contact precedent / suivant (sans boucler)
                if (k == Key::Left && sel > 0) --sel;
                if (k == Key::Right && sel + 1 < n_) ++sel;
                button = 0;
                confirmDelete = false;
                fixScroll();
                return true;
            }
            const auto layout = actions();
            const bool active = layout == Actions::Walking || layout == Actions::Waiting;
            const unsigned last = layout == Actions::Basic ? 1u : layout == Actions::Ending ? 0u : 2u;
            if (readOnly && !active) {
                if (k == Key::Enter && c_[sel].sent) screen = Screen::Thread;
                return true;
            }
            if (k == Key::Up || k == Key::Down) {
                if (k == Key::Up && button) --button;
                if (k == Key::Down && button < last) ++button;
                confirmDelete = false;
            }
            if (k == Key::Enter) {
                if (button == 0)
                    screen = Screen::Thread;
                else if (layout == Actions::Invite && button == 1) {
                    // raccourci : ouvre la conversation avec l'invitation "maintenant" selectionnee, sans rien envoyer
                    screen = Screen::Thread;
                    when = 0;
                    fixWhen();
                    button = 0;
                } else if (active) {
                    using Kind = companion::IntentKind;
                    const auto kind = button == 2 ? Kind::End : layout == Actions::Waiting ? Kind::Follow : Kind::Wait;
                    pending = companion::Intent{kind, c_[sel].id};
                    button = 0;
                } else if (layout == Actions::Ending || readOnly) return true;
                else if (!confirmDelete) {
                    confirmDelete = true;
                    confirmAt_ = now;
                } else {
                    remove(sel);
                    screen = Screen::List;
                    confirmDelete = false;
                    ++rev_;
                }
            }
            return true;
        }
        case Screen::Thread: {
            const auto count = visibleMessages(now);
            const auto rows = threadRows();
            if (k == Key::Up && count > rows && threadOffset < count - rows) ++threadOffset;
            if (k == Key::Down && threadOffset) --threadOffset;
            if (k == Key::Back) {
                screen = Screen::Detail;
                return true;
            }
            const auto action = threadAction();
            if ((k == Key::Left || k == Key::Right) && action == ThreadAction::Invite) {
                stepWhen(k == Key::Right);
                return true;
            }
            if (k == Key::Enter && action == ThreadAction::Cancel) {
                inviteAsk = InviteAsk{true, c_[sel].id};
                return true;
            }
            if (k == Key::Enter && action == ThreadAction::Invite) {
                inviteAsk = InviteAsk{false, c_[sel].id, when >= homeStart, kWhen[when]};
                threadOffset = 0;
                return true;
            }
            if (k == Key::Enter && action == ThreadAction::Send) {
                c_[sel].sent = true;
                c_[sel].sentAt = now;
                ++rev_;
                threadOffset = 0;
                pendingId_ = c_[sel].id;
                pendingRow_ = sel;
                pendingRef_ = c_[sel].ref;
                pendingSend_ = true;
            }
            return true;
        }
        }
        return true;
    }

    bool replied(unsigned i, AppMs now) const {
        return c_[i].sent && now >= c_[i].sentAt && now - c_[i].sentAt >= kReplyDelay;
    }

private:
    std::array<Contact, kMax> c_{};
    unsigned n_ = 0, rev_ = 0;
    bool pendingSend_ = false;
    std::string pendingId_;
    unsigned pendingRow_ = 0;
    Ref pendingRef_{};
    AppMs confirmAt_ = 0;
    std::array<invite::Status, kMax> status_{};
    std::array<int, kMax> appt_ = [] {
        std::array<int, kMax> a{};
        a.fill(-1);
        return a;
    }();

    // Garde un delai autorise pour la fiche courante (le premier possible si le choix ne l'est plus).
    void fixWhen() {
        if (whenAllowed(when)) return;
        for (unsigned w = 0; w < std::size(kWhen); ++w)
            if (whenAllowed(w)) {
                when = w;
                return;
            }
        when = 0;
    }
    void stepWhen(bool forward) {
        const unsigned n = unsigned(std::size(kWhen));
        for (unsigned s = 1; s < n; ++s) {
            const unsigned w = forward ? (when + s) % n : (when + n - s) % n;
            if (whenAllowed(w)) {
                when = w;
                return;
            }
        }
    }

    unsigned freeLook() const {
        for (unsigned l = 0; l < kMax; ++l) {
            bool used = false;
            for (unsigned i = 0; i < n_; ++i) used = used || c_[i].look == l;
            if (!used) return l;
        }
        return 0;
    }
    void remove(unsigned i) {
        for (unsigned j = i; j + 1 < n_; ++j) c_[j] = c_[j + 1];
        --n_;
        clampSel();
    }
    void clampSel() {
        if (sel >= n_) sel = n_ ? n_ - 1 : 0;
        fixScroll();
    }
    void fixScroll() {
        if (sel < scroll) scroll = sel;
        if (sel >= scroll + kVisible) scroll = sel - kVisible + 1;
    }
};
}  // namespace sc
