// Invitation par message (etape 2, lot 3) : tests hors jeu, avec le vrai controleur de rencontre
// (Companion.hpp) branche comme le fera le plugin. Verifie surtout : aucune promesse avant confirmation.
#include "../src/Invite.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>
using namespace sc;
using namespace sc::invite;
namespace cp = sc::companion;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "Failure line %d: %s\n", __LINE__, #x);                                               \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)

// Le plugin : relaie les demandes de l'invitation au controleur et ses evenements a l'invitation.
struct Plugin {
    Inviter inv;
    cp::Controller ctl;
    std::vector<Line> said;  // conversation ecrite
    Ms t = 1000;
    bool eligible = true, later = true, resolveOk = true;
    std::optional<int> clock;  // heure du jeu simulee (minutes depuis minuit)
    Plugin() { ctl.setEnabled(true, 0); }
    bool busy() const { return ctl.phase() != cp::Phase::Idle; }
    Answer invite(const char* id) { return inv.invite(id, t, ctl.enabled(), false, busy()); }
    void pump() {
        inv.tick(t, {eligible, later}, clock);
        for (const auto& i : inv.takeIntents()) {
            const auto a = ctl.request(i, t);
            if (i.kind == cp::IntentKind::Start) inv.startAnswered(i.contactId, a, t);
        }
        ctl.tick(t);
        for (const auto& c : ctl.takeCommands()) {  // adaptateur simule : Resolve, puis Ack
            if (c.kind == cp::CommandKind::Resolve)
                ctl.resolved({c.encounter, resolveOk, cp::Origin::Borrowed,
                              resolveOk ? cp::Reason::None : cp::Reason::NotPresent},
                             t);
            else if (c.kind != cp::CommandKind::Forget)
                ctl.ack({c.encounter, c.seq, true}, t);
        }
        for (const auto& e : ctl.takeEvents()) inv.onEvent(e, t);
        for (auto& l : inv.takeLines()) said.push_back(l);
    }
    void run(Ms ms) {
        for (Ms end = t + ms; t < end;) {
            t += 250;
            pump();
        }
    }
    void see(float d, bool reachable) {
        if (ctl.phase() == cp::Phase::Idle || ctl.phase() == cp::Phase::Resolving) return;
        cp::Observation o{};
        o.encounter = ctl.encounter();
        o.distance = d;
        o.reachable = reachable;
        o.companionMoved = 0.6f;
        ctl.observe(o, t);
    }
    bool saidKey(const char* key, bool mine) const {
        for (const auto& l : said)
            if (!std::strcmp(l.key, key) && l.mine == mine) return true;
        return false;
    }
    std::size_t herLines() const {
        std::size_t n = 0;
        for (const auto& l : said) n += !l.mine;
        return n;
    }
};

int main() {
    {
        sc::invite::Inviter home;
        CHECK(home.invite("sc-a",0,true,false,false,0,{},true)==Answer::Accepted);
        home.tick(6000,{true,true});
        CHECK(home.takeIntents().size()==1);
        home.takeLines();
        using E=sc::companion::EventKind;
        home.onEvent({E::OnTheWay,11,"sc-a"},6100);
        home.takeLines();
        home.onEvent({E::WithYou,11,"sc-a"},6200);
        home.onEvent({E::WithYou,11,"sc-a"},6250);
        const auto lines=home.takeLines();
        CHECK(lines.size()==1 && !lines[0].mine && !std::strcmp(lines[0].key,"home.arrived"));
    }
    {
        sc::invite::Inviter i;
        CHECK(i.invite("sc-a",0,true,false,false)==Answer::Accepted);
        i.tick(6000,{true,true});
        CHECK(i.status("sc-a")==Status::Checking);
        CHECK(i.cancel("sc-a",6001)==Answer::Accepted);
        CHECK(i.takeIntents().empty() && i.status("sc-a")==Status::Cancelled);
    }
    // --- parcours complet : invitation, oui sous reserve, confirmation, arrivee, fin ---
    {
        Plugin p;
        CHECK(p.invite("sc-a") == Answer::Accepted);
        p.pump();
        CHECK(p.said.size() == 1 && p.said[0].mine && !std::strcmp(p.said[0].key, "invite.me"));
        CHECK(p.inv.status("sc-a") == Status::Sent && !p.busy());  // aucun ordre avant sa reponse
        p.run(5'500);
        CHECK(p.inv.status("sc-a") == Status::Sent && p.herLines() == 0);
        p.run(500);
        // sa reponse ne promet rien ; la prise de controle est demandee et confirmee dans le meme tour
        CHECK(p.saidKey("invite.maybe", false));
        CHECK(p.saidKey("invite.coming", false) && p.inv.status("sc-a") == Status::Coming);
        // "invite.coming" vient toujours APRES "invite.maybe"
        std::size_t maybe = 99, coming = 99;
        for (std::size_t i = 0; i < p.said.size(); ++i) {
            if (!std::strcmp(p.said[i].key, "invite.maybe")) maybe = i;
            if (!std::strcmp(p.said[i].key, "invite.coming")) coming = i;
        }
        CHECK(maybe < coming);
        p.see(1.5f, true);
        p.pump();
        CHECK(p.inv.status("sc-a") == Status::Together);
        CHECK(p.ctl.request({cp::IntentKind::End, "sc-a"}, p.t) == cp::Answer::Accepted);  // bouton "Terminer"
        p.run(500);
        CHECK(p.inv.status("sc-a") == Status::Ended && !p.busy() && p.inv.activeContact().empty());
        CHECK(p.said.size() == 3);  // pas de message invente a la fin
    }

    // --- aucune promesse de presence : elle n'est plus la (Resolve refuse) ---
    {
        Plugin p;
        p.resolveOk = false;
        p.invite("sc-a");
        p.run(6'500);
        CHECK(p.saidKey("invite.maybe", false) && p.saidKey("invite.gone", false));
        CHECK(!p.saidKey("invite.coming", false) && p.inv.status("sc-a") == Status::Failed);
        CHECK(!p.busy());
    }

    // --- non eligible au moment de la reponse : refus poli, aucune demande au controleur ---
    {
        Plugin p;
        p.eligible = false;
        p.invite("sc-a");
        p.run(7'000);
        CHECK(p.saidKey("invite.decline", false) && p.herLines() == 1);
        CHECK(p.inv.status("sc-a") == Status::Declined && p.ctl.encounter() == 0 && p.ctl.phase() == cp::Phase::Idle);
    }

    // --- annulation avant sa reponse : rien n'est demande au jeu, elle ne repond pas ---
    {
        Plugin p;
        p.invite("sc-a");
        p.run(2'000);
        CHECK(p.inv.cancel("sc-a", p.t) == Answer::Accepted);
        CHECK(p.inv.cancel("sc-a", p.t) == Answer::NoOp);
        p.run(10'000);
        CHECK(p.inv.status("sc-a") == Status::Cancelled && p.herLines() == 0 && p.ctl.encounter() == 0);
        CHECK(p.saidKey("invite.cancel", true));
        CHECK(p.invite("sc-a") == Answer::Accepted);  // on peut reinviter ensuite
    }

    // --- annulation pendant qu'elle vient : la rencontre est terminee (Release) ---
    {
        Plugin p;
        p.invite("sc-a");
        p.run(6'000);
        CHECK(p.inv.status("sc-a") == Status::Coming && p.busy());
        CHECK(p.inv.cancel("sc-a", p.t) == Answer::Accepted && p.inv.status("sc-a") == Status::Cancelled);
        p.run(500);
        CHECK(!p.busy());
        CHECK(p.inv.status("sc-a") == Status::Cancelled);  // l'evenement Ended n'ecrase pas l'annulation
    }

    // --- une seule invitation a la fois ; rencontre d'une autre fiche en cours ---
    {
        Plugin p;
        CHECK(p.invite("sc-a") == Answer::Accepted);
        CHECK(p.invite("sc-a") == Answer::NoOp);
        CHECK(p.invite("sc-b") == Answer::Busy);
        p.run(6'000);
        CHECK(p.invite("sc-b") == Answer::Busy);  // sc-a vient
        p.ctl.request({cp::IntentKind::End, "sc-a"}, p.t);
        p.run(500);
        CHECK(p.invite("sc-b") == Answer::Accepted);
        CHECK(p.inv.status("sc-a") == Status::Ended && p.inv.status("sc-b") == Status::Sent);  // historique garde

        Plugin q;  // rencontre lancee depuis le bouton de fiche (sans invitation) : invitation refusee
        q.ctl.request({cp::IntentKind::Start, "sc-c"}, q.t);
        CHECK(q.invite("sc-a") == Answer::Busy);
    }

    // --- reglage, lecture seule, identifiant ---
    {
        Inviter i;
        CHECK(i.invite("sc-a", 0, false, false, false) == Answer::Disabled);
        CHECK(i.invite("sc-a", 0, true, true, false) == Answer::ReadOnly);
        CHECK(i.invite("../x", 0, true, false, false) == Answer::InvalidId);
        CHECK(i.invite("", 0, true, false, false) == Answer::InvalidId);
        CHECK(i.takeLines().empty() && i.takeIntents().empty());
    }

    // --- controleur refusant Start (coupe entre-temps) : excuse, pas de promesse ---
    {
        Plugin p;
        p.invite("sc-a");
        p.run(2'000);
        p.ctl.setEnabled(false, p.t);
        p.run(5'000);
        CHECK(p.saidKey("invite.gone", false) && !p.saidKey("invite.coming", false));
        CHECK(p.inv.status("sc-a") == Status::Failed);
    }

    // --- interruption apres son arrivee : statut Failed, aucun message invente ---
    {
        Plugin p;
        p.invite("sc-a");
        p.run(6'000);
        const auto before = p.said.size();
        cp::Observation o{};
        o.encounter = p.ctl.encounter();
        o.presence = cp::Presence::Lost;
        p.ctl.observe(o, p.t);
        p.pump();
        CHECK(p.inv.status("sc-a") == Status::Failed && p.said.size() == before && !p.busy());
    }

    // --- fiche supprimee : tout est oublie, rien n'est ecrit pour elle ---
    {
        Plugin p;
        p.invite("sc-a");
        p.inv.contactRemoved("sc-a");
        CHECK(p.inv.status("sc-a") == Status::None && p.inv.takeLines().empty());
        p.run(10'000);
        CHECK(p.ctl.encounter() == 0 && p.invite("sc-b") == Answer::Accepted);
    }

    // --- evenements d'une autre fiche ou tardifs : ignores ---
    {
        Inviter i;
        i.invite("sc-a", 0, true, false, false);
        i.onEvent({cp::EventKind::OnTheWay, 9, "sc-b"}, 10);
        i.onEvent({cp::EventKind::OnTheWay, 9, "sc-a"}, 10);  // avant sa reponse : pas de "j'arrive"
        CHECK(i.status("sc-a") == Status::Sent);
        i.startAnswered("sc-a", cp::Answer::Busy, 10);  // pas en verification : ignore
        CHECK(i.status("sc-a") == Status::Sent);
        i.tick(100'000, {true, true});
        i.onEvent({cp::EventKind::Ended, 9, "sc-a"}, 100'001);
        CHECK(i.status("sc-a") == Status::Ended);
        i.onEvent({cp::EventKind::OnTheWay, 9, "sc-a"}, 100'002);  // tardif
        CHECK(i.status("sc-a") == Status::Ended);
    }

    // --- horloge qui recule : la reponse n'arrive ni trop tot ni jamais ---
    {
        Inviter i;
        i.invite("sc-a", 10'000, true, false, false);
        i.tick(4'000, {true, true});  // recul
        i.tick(9'000, {true, true});
        CHECK(i.status("sc-a") == Status::Sent);
        i.tick(10'000, {true, true});
        CHECK(i.status("sc-a") == Status::Checking);
    }

    // --- rendez-vous a une heure du jeu : 15 h -> "a 18 h", attente, puis meme parcours sans promesse ---
    {
        Plugin p;
        p.clock = 15 * 60;
        CHECK(p.inv.invite("sc-a", p.t, true, false, false, 180, p.clock) == Answer::Accepted);
        p.pump();
        CHECK(p.said.size() == 1 && !std::strcmp(p.said[0].key, "invite.me.at") && p.said[0].minute == 18 * 60);
        p.run(6'000);
        CHECK(p.saidKey("invite.later", false) && p.said.back().minute == 18 * 60);
        CHECK(p.inv.status("sc-a") == Status::Scheduled && p.inv.appointment("sc-a") == 18 * 60 && !p.busy());
        for (int m = 15 * 60; m < 18 * 60 - 1; m += 7) {  // le temps du jeu passe : aucune demande au jeu
            p.clock = m;
            p.pump();
        }
        CHECK(p.inv.status("sc-a") == Status::Scheduled && p.ctl.encounter() == 0);
        p.clock.reset();  // chargement : heure illisible, l'attente ne progresse pas
        p.run(10'000);
        CHECK(p.inv.status("sc-a") == Status::Scheduled);
        p.clock = 18 * 60;
        p.pump();
        CHECK(p.saidKey("invite.maybe", false) && p.saidKey("invite.coming", false));
        CHECK(p.inv.status("sc-a") == Status::Coming && p.busy());
    }

    // --- rendez-vous : passage de minuit, saut de temps (sommeil), recul de l'horloge ---
    {
        Inviter i;
        CHECK(i.invite("sc-a", 0, true, false, false, 120, 23 * 60) == Answer::Accepted);  // 23 h -> 1 h
        i.tick(10'000, {true, true}, 23 * 60);
        CHECK(i.status("sc-a") == Status::Scheduled && i.appointment("sc-a") == 60);
        i.tick(10'001, {true, true}, 23 * 60 + 50);
        i.tick(10'002, {true, true}, 10);  // minuit passe : 1 h 10 ecoulee
        CHECK(i.status("sc-a") == Status::Scheduled);
        i.tick(10'003, {true, true}, 5);  // l'horloge recule de 5 min : ignore, pas d'avance
        CHECK(i.status("sc-a") == Status::Scheduled);
        i.tick(10'004, {true, true}, 60);  // 55 min de plus : 2 h 05 ecoulees
        CHECK(i.status("sc-a") == Status::Checking);

        Inviter s;  // sommeil de 8 h : le rendez-vous est atteint d'un coup
        s.invite("sc-a", 0, true, false, false, 60, 20 * 60);
        s.tick(10'000, {true, true}, 20 * 60);
        s.tick(10'001, {true, true}, 4 * 60);
        CHECK(s.status("sc-a") == Status::Checking);

        Inviter b;  // l'horloge recule de 10 h (chargement d'une sauvegarde) : aucune avance
        b.invite("sc-a", 0, true, false, false, 60, 20 * 60);
        b.tick(10'000, {true, true}, 20 * 60);
        b.tick(10'001, {true, true}, 10 * 60);
        b.tick(10'002, {true, true}, 10 * 60 + 30);
        CHECK(b.status("sc-a") == Status::Scheduled);
        b.tick(10'003, {true, true}, 11 * 60);
        CHECK(b.status("sc-a") == Status::Checking);
    }

    // --- rendez-vous : refus, absence a l'heure dite, annulation, heure illisible ---
    {
        Inviter i;
        CHECK(i.invite("sc-a", 0, true, false, false, 60) == Answer::NoClock);
        CHECK(i.invite("sc-a", 0, true, false, false, 60, 1440) == Answer::NoClock);
        CHECK(i.invite("sc-a", 0, true, false, false, -5, 600) == Answer::InvalidTime);
        CHECK(i.invite("sc-a", 0, true, false, false, 1440, 600) == Answer::InvalidTime);
        CHECK(i.takeLines().empty());

        Inviter d;  // pas de rendez-vous possible (fiche relue du disque) : refus poli a la reponse
        d.invite("sc-a", 0, true, false, false, 60, 600);
        d.tick(6'000, {true, false}, 600);
        CHECK(d.status("sc-a") == Status::Declined && d.takeIntents().empty());

        Inviter g;  // a l'heure dite elle n'est plus disponible : excuse, aucune demande au jeu
        g.invite("sc-a", 0, true, false, false, 30, 600);
        g.tick(6'000, {true, true}, 600);
        g.tick(6'001, {true, false}, 630);
        CHECK(g.status("sc-a") == Status::Failed && g.takeIntents().empty());
        bool gone = false;
        for (const auto& l : g.takeLines()) gone = gone || (!l.mine && !std::strcmp(l.key, "invite.gone"));
        CHECK(gone);

        Inviter c;  // annulation pendant l'attente : pas de fin de rencontre a demander
        c.invite("sc-a", 0, true, false, false, 30, 600);
        c.tick(6'000, {true, true}, 600);
        CHECK(c.invite("sc-b", 6'001, true, false, false) == Answer::Busy);  // une invitation a la fois
        CHECK(c.cancel("sc-a", 6'001) == Answer::Accepted && c.takeIntents().empty());
        c.tick(6'002, {true, true}, 700);
        CHECK(c.status("sc-a") == Status::Cancelled && c.appointment("sc-a") == -1);
    }

    // --- lot 8 : bout en bout aleatoire (graine fixe) : invitation + controleur + adaptateur simule ---
    {
        std::mt19937 rng(8152026);
        auto chance = [&](int pct) { return int(rng() % 100) < pct; };
        const char* ids[] = {"sc-a", "sc-b", "sc-c"};
        unsigned comings = 0, endings = 0, schedules = 0;
        for (int game = 0; game < 200; ++game) {
            Inviter inv;
            cp::Controller ctl;
            ctl.setEnabled(true, 0);
            Ms t = 1000;
            std::optional<int> clock = int(rng() % 1440);
            std::set<std::string> removed;
            std::vector<cp::Command> late;  // ordres executes dont l'Ack arrivera plus tard (ou jamais)
            for (int step = 0; step < 2000; ++step) {
                t += chance(2) ? 4000 : 250;
                if (clock && chance(30)) clock = (*clock + int(rng() % 20)) % 1440;
                if (chance(1)) clock = chance(50) ? std::optional<int>{} : std::optional<int>(int(rng() % 1440));
                const std::string id = ids[rng() % 3];
                // actions du joueur
                if (chance(3) && !removed.count(id))
                    inv.invite(id, t, ctl.enabled(), false, ctl.phase() != cp::Phase::Idle,
                               chance(40) ? 60 * int(1 + rng() % 3) : 0, clock);
                if (chance(1)) inv.cancel(id, t);
                if (chance(1) && ctl.phase() != cp::Phase::Idle) {
                    const cp::IntentKind k[] = {cp::IntentKind::Follow, cp::IntentKind::Wait, cp::IntentKind::End};
                    ctl.request({k[rng() % 3], ctl.activeContact()}, t);
                }
                if (chance(1) && chance(30) && !removed.count(id)) {  // suppression definitive de la fiche
                    removed.insert(id);
                    inv.contactRemoved(id);
                    ctl.contactRemoved(id, t);
                }
                // eligibilite comme dans le plugin : libre, fiche presente
                const auto active = inv.activeContact();
                Eligibility ok;
                if (!active.empty() && !removed.count(active) && ctl.enabled() && ctl.phase() == cp::Phase::Idle) {
                    ok.later = chance(80);
                    ok.now = ok.later && chance(70);
                }
                inv.tick(t, ok, clock);
                for (const auto& i : inv.takeIntents()) {
                    const auto a = ctl.request(i, t);
                    if (i.kind == cp::IntentKind::Start) inv.startAnswered(i.contactId, a, t);
                }
                // monde observe
                if (ctl.phase() != cp::Phase::Idle && ctl.phase() != cp::Phase::Resolving) {
                    cp::Observation o{};
                    o.encounter = ctl.encounter();
                    o.worldReady = !chance(5);
                    o.playerOk = !chance(3);
                    o.distance = float(rng() % 60);
                    o.reachable = chance(70);
                    o.companionMoved = chance(60) ? 0.6f : 0.f;
                    o.presence = chance(1) ? cp::Presence(1 + rng() % 3) : cp::Presence::Present;
                    ctl.observe(o, t);
                }
                ctl.tick(t);
                for (const auto& c : ctl.takeCommands()) {
                    if (c.kind == cp::CommandKind::Resolve) {
                        const bool good = chance(75);
                        ctl.resolved(
                            {c.encounter, good, cp::Origin::Borrowed, good ? cp::Reason::None : cp::Reason::NotPresent},
                            t);
                    } else if (c.kind != cp::CommandKind::Forget) {
                        if (chance(85))
                            ctl.ack({c.encounter, c.seq, !chance(3)}, t);
                        else if (chance(50))
                            late.push_back(c);
                    }
                }
                if (!late.empty() && chance(20)) {
                    const auto c = late[rng() % late.size()];
                    ctl.ack({c.encounter, c.seq, true}, t);
                }
                std::set<std::string> onTheWay;
                for (const auto& e : ctl.takeEvents()) {
                    if (e.kind == cp::EventKind::OnTheWay) onTheWay.insert(e.contactId);
                    inv.onEvent(e, t);
                }
                for (const auto& l : inv.takeLines()) {
                    CHECK(!removed.count(l.contactId));  // jamais de message pour une fiche supprimee
                    if (!std::strcmp(l.key, "invite.coming")) {
                        CHECK(onTheWay.count(l.contactId));  // aucune promesse sans confirmation du controleur
                        ++comings;
                    }
                    if (!std::strcmp(l.key, "invite.later")) ++schedules;
                    if (!std::strcmp(l.key, "invite.me.at")) CHECK(l.minute >= 0);
                }
                // coherence des statuts avec la rencontre
                const auto cur = inv.activeContact();
                if (!cur.empty()) {
                    const auto s = inv.status(cur);
                    if (s == Status::Checking || s == Status::Coming || s == Status::Together) {
                        CHECK(ctl.phase() != cp::Phase::Idle && ctl.activeContact() == cur);
                    }
                }
                if (ctl.phase() != cp::Phase::Idle && ctl.phase() != cp::Phase::Releasing && !cur.empty())
                    CHECK(ctl.activeContact() == cur);  // le controleur ne sert que l'invitation en cours
            }
            // fin : arret du plugin, tout est rendu
            for (const auto& c : ctl.shutdown(t)) (void)c;
            CHECK(ctl.phase() == cp::Phase::Idle);
            endings += inv.activeContact().empty() ? 1u : 0u;
        }
        CHECK(comings > 100 && schedules > 50 && endings > 0);  // le hasard a bien exerce les parcours
    }

    std::puts("invite OK");
    return 0;
}
