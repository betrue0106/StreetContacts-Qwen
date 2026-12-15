// Rencontre (etape 2, lot 1) : machine a etats hors jeu. Un simulateur joue le role de l'adaptateur de Codex :
// il execute les ordres (Ack automatique ou non), fournit les observations et verifie les garanties du contrat.
#include "../src/Companion.hpp"
#include <algorithm>
#include <iostream>
#include <map>
#include <random>
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::cerr << "Failure line " << __LINE__ << ": " #x "\n";                                                  \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)
using namespace sc::companion;

namespace {
struct Sim {
    Controller c;
    Ms t = 1000;
    Observation obs{};
    bool sendObs = false, ackMoves = true, ackRelease = true;
    std::vector<Command> all;  // tous les ordres recus
    std::vector<Event> events;
    std::map<std::uint64_t, int> exits;  // Release + Forget par rencontre
    std::map<std::uint64_t, bool> held;  // prise de controle reussie
    explicit Sim(Config cfg = {}) : c(cfg) { c.setEnabled(true, t); }

    void record(const std::vector<Command>& v) {
        for (const Command& k : v) {
            all.push_back(k);
            if (k.kind == CommandKind::Release || k.kind == CommandKind::Forget) ++exits[k.encounter];
        }
    }
    // un tour de boucle : observation, tick, ordres, Ack
    std::vector<Command> step(Ms dt = 250) {
        t += dt;
        if (sendObs) {
            obs.encounter = c.encounter();
            c.observe(obs, t);
        }
        c.tick(t);
        std::vector<Command> v = c.takeCommands();
        record(v);
        for (const Command& k : v) {
            const bool move =
                k.kind == CommandKind::GoToPlayer || k.kind == CommandKind::Follow || k.kind == CommandKind::Hold;
            if ((move && ackMoves) || (k.kind == CommandKind::Release && ackRelease))
                c.ack({k.encounter, k.seq, true}, t);
        }
        for (Event& e : c.takeEvents()) events.push_back(e);
        obs.companionMoved = 0;
        return v;
    }
    // plusieurs tours ; renvoie tous les ordres recus
    std::vector<Command> run(Ms total, Ms dt = 250) {
        std::vector<Command> v;
        for (Ms done = 0; done < total; done += dt) {
            const auto s = step(dt);
            v.insert(v.end(), s.begin(), s.end());
        }
        return v;
    }
    Answer ask(IntentKind k, const std::string& id) {
        const Answer a = c.request({k, id}, t);
        for (Event& e : c.takeEvents()) events.push_back(e);
        return a;
    }
    void resolve(bool ok, Reason why = Reason::None) {
        const std::uint64_t enc = c.encounter();
        c.resolved({enc, ok, Origin::Borrowed, why}, t);
        if (ok && c.phase() != Phase::Idle) held[enc] = true;
        for (Event& e : c.takeEvents()) events.push_back(e);
    }
    void see(float distance, bool reachable = true, float moved = 0, float playerMoved = 0) {
        sendObs = true;
        obs.distance = distance;
        obs.reachable = reachable;
        obs.companionMoved = moved;
        obs.playerMoved = playerMoved;
        obs.presence = Presence::Present;
    }
    // invitation acceptee, prise de controle reussie, GoToPlayer recu : phase Approach
    std::uint64_t bring(const std::string& id, float distance = 12) {
        ask(IntentKind::Start, id);
        step();  // Resolve
        resolve(true);
        see(distance, false);
        step();  // GoToPlayer
        return c.encounter();
    }
    // chaque rencontre tenue sort par exactement un Release ou un Forget
    bool exclusive() const {
        for (const auto& [enc, h] : held)
            if (h && (exits.count(enc) == 0 || exits.at(enc) != 1)) return false;
        for (const auto& [enc, n] : exits)
            if (n > 1) return false;
        return true;
    }
    static int count(const std::vector<Command>& v, CommandKind k) {
        int n = 0;
        for (const Command& c : v) n += c.kind == k;
        return n;
    }
    bool hasEvent(EventKind k, Reason r = Reason::None) {
        for (Event& e : c.takeEvents()) events.push_back(e);  // y compris ceux d'un appel direct a c.ack()...
        for (const Event& e : events)
            if (e.kind == k && (r == Reason::None || e.reason == r)) return true;
        return false;
    }
};
}  // namespace

int main() {
    // --- etat initial : coupe, identifiants verifies ---
    {
        Controller c;
        CHECK(!c.enabled() && c.phase() == Phase::Idle && c.encounter() == 0);
        CHECK(c.request({IntentKind::Start, "sc-a"}, 0) == Answer::Disabled);
        c.setEnabled(true, 0);
        CHECK(c.request({IntentKind::Start, "../x"}, 0) == Answer::InvalidId);
        CHECK(c.request({IntentKind::Start, ""}, 0) == Answer::InvalidId);
        CHECK(c.request({IntentKind::End, "sc-a"}, 0) == Answer::WrongContact);
        CHECK(c.takeCommands().empty());
    }

    // --- parcours complet : invitation, approche, avec vous, attente (meme a > 45 m), suivi, fin ---
    {
        Sim s;
        CHECK(s.ask(IntentKind::Start, "sc-a") == Answer::Accepted && s.hasEvent(EventKind::Started));
        CHECK(s.c.phase() == Phase::Resolving && s.c.activeContact() == "sc-a");
        auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Resolve && v[0].contactId == "sc-a");
        s.resolve(true);
        CHECK(s.c.phase() == Phase::Approach && s.hasEvent(EventKind::OnTheWay));
        s.see(12, false, 1.0f);
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::GoToPlayer);
        for (int i = 0; i < 20; ++i) {  // elle avance
            s.see(12.0f - float(i) * 0.5f, false, 0.5f);
            CHECK(s.step().empty());
        }
        s.see(1.8f, true);
        v = s.step();
        CHECK(Sim::count(v, CommandKind::Hold) == 1 && s.c.phase() == Phase::Follow && s.hasEvent(EventKind::WithYou));
        CHECK(s.ask(IntentKind::Wait, "sc-a") == Answer::Accepted && s.hasEvent(EventKind::Waiting));
        CHECK(s.ask(IntentKind::Wait, "sc-a") == Answer::NoOp);
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Hold && s.c.phase() == Phase::Wait);
        s.see(40, false);  // le joueur s'eloigne (dans la laisse de 45 m) : elle attend
        CHECK(s.run(60'000).empty() && s.c.phase() == Phase::Wait);
        CHECK(s.ask(IntentKind::Follow, "sc-a") == Answer::Accepted && s.hasEvent(EventKind::Following));
        s.see(10, false, 1.0f);
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Follow && s.c.phase() == Phase::Follow);
        CHECK(s.ask(IntentKind::Follow, "sc-a") == Answer::NoOp);
        CHECK(s.ask(IntentKind::End, "sc-a") == Answer::Accepted && s.c.phase() == Phase::Releasing);
        CHECK(s.ask(IntentKind::End, "sc-a") == Answer::NoOp);
        CHECK(s.ask(IntentKind::Start, "sc-a") == Answer::Busy);  // liberation pas finie
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && v[0].releaseMode == ReleaseMode::Normal);
        CHECK(s.c.phase() == Phase::Idle && s.c.encounter() == 0 && s.hasEvent(EventKind::Ended, Reason::UserEnded));
        CHECK(s.exclusive());
        CHECK(s.ask(IntentKind::Start, "sc-a") == Answer::Accepted);  // nouvelle rencontre possible
    }

    // --- "Avec vous" seulement avec un acces confirme ; pres mais inaccessible n'est pas un blocage ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(1.5f, false);
        CHECK(s.run(30'000).empty() && s.c.phase() == Phase::Approach && !s.hasEvent(EventKind::WithYou));
        s.see(1.5f, true);
        s.step();
        CHECK(s.c.phase() == Phase::Follow && s.hasEvent(EventKind::WithYou));
    }

    // --- doubles appuis, autre fiche, fiche qui n'est pas la rencontre ---
    {
        Sim s;
        s.bring("sc-a");
        CHECK(s.ask(IntentKind::Start, "sc-a") == Answer::NoOp);
        CHECK(s.ask(IntentKind::Start, "sc-b") == Answer::Busy);
        CHECK(s.ask(IntentKind::Wait, "sc-b") == Answer::WrongContact);
        CHECK(s.ask(IntentKind::Follow, "sc-b") == Answer::WrongContact);
        CHECK(s.ask(IntentKind::End, "sc-b") == Answer::WrongContact);
        CHECK(s.c.activeContact() == "sc-a" && s.c.phase() == Phase::Approach);
        CHECK(s.ask(IntentKind::Follow, "sc-a") == Answer::NoOp);  // deja en route
    }

    // --- Wait/Follow avant la prise de controle : refuses, Resolve conserve ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        CHECK(s.ask(IntentKind::Wait, "sc-a") == Answer::NotReady);
        CHECK(s.ask(IntentKind::Follow, "sc-a") == Answer::NotReady);
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Resolve);
        s.resolve(true);
        CHECK(s.c.phase() == Phase::Approach);
    }

    // --- annulation avant que Resolve soit pris : rien n'est emis ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        CHECK(s.ask(IntentKind::End, "sc-a") == Answer::Accepted);
        CHECK(s.step().empty() && s.c.phase() == Phase::Idle && s.hasEvent(EventKind::Ended, Reason::UserCancelled));
    }

    // --- annulation pendant la resolution : succes => Release immediat, jamais de GoToPlayer ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        s.step();  // Resolve pris
        CHECK(s.ask(IntentKind::End, "sc-a") == Answer::Accepted);
        CHECK(s.ask(IntentKind::End, "sc-a") == Answer::NoOp);
        s.resolve(true);
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release);
        CHECK(s.c.phase() == Phase::Idle && s.hasEvent(EventKind::Ended, Reason::UserCancelled) && s.exclusive());
        CHECK(Sim::count(s.all, CommandKind::GoToPlayer) == 0);
        // ... et un echec de resolution apres annulation : rien a rendre
        Sim f;
        f.ask(IntentKind::Start, "sc-a");
        f.step();
        f.ask(IntentKind::End, "sc-a");
        f.resolve(false, Reason::NotPresent);
        CHECK(f.step().empty() && f.c.phase() == Phase::Idle && f.hasEvent(EventKind::Failed, Reason::NotPresent));
    }

    // --- echecs de resolution : la raison de l'adaptateur est gardee ---
    for (Reason r : {Reason::NotPresent, Reason::IdentityUncertain, Reason::Protected}) {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        s.step();
        s.resolve(false, r);
        CHECK(s.c.phase() == Phase::Idle && s.hasEvent(EventKind::Failed, r) && s.step().empty());
    }

    // --- A annulee puis B active : aucun compte rendu de A n'atteint B ---
    {
        Sim s;
        const std::uint64_t a = s.bring("sc-a");
        s.ackRelease = false;
        s.ask(IntentKind::End, "sc-a");
        const auto rel = s.step();
        CHECK(rel.size() == 1 && rel[0].kind == CommandKind::Release);
        s.c.ack({a, rel[0].seq, true}, s.t);
        CHECK(s.c.phase() == Phase::Idle);
        s.ackRelease = true;
        s.sendObs = false;
        s.ask(IntentKind::Start, "sc-b");
        const std::uint64_t b = s.c.encounter();
        CHECK(b != a);
        s.c.ack({a, rel[0].seq, false}, s.t);                                 // Ack de A
        s.c.resolved({a, false, Origin::Borrowed, Reason::NotPresent}, s.t);  // Resolution de A
        Observation lost;
        lost.encounter = a;
        lost.presence = Presence::Lost;
        s.c.observe(lost, s.t);  // observation de A
        CHECK(s.c.phase() == Phase::Resolving && s.c.activeContact() == "sc-b" && !s.c.broken());
        s.step();
        s.resolve(true);
        CHECK(s.c.phase() == Phase::Approach && s.c.encounter() == b);
    }

    // --- Resolve pris sans Resolution avant le tick suivant : faute, liberation, fonction coupee ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        s.step();  // Resolve pris, l'adaptateur ne repond pas
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && s.hasEvent(EventKind::Failed, Reason::Fault));
        CHECK(s.c.broken() && !s.c.enabled() && s.ask(IntentKind::Start, "sc-a") == Answer::Disabled);
        s.c.setEnabled(true, s.t);
        CHECK(!s.c.enabled());  // coupee jusqu'au prochain lancement
    }

    // --- ordres en file annules : un deplacement non pris disparait devant End / Wait ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        s.step();
        s.resolve(true);  // GoToPlayer en file, pas encore pris
        s.ask(IntentKind::End, "sc-a");
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && s.exclusive());

        Sim w;
        w.ask(IntentKind::Start, "sc-a");
        w.step();
        w.resolve(true);
        w.ask(IntentKind::Wait, "sc-a");  // GoToPlayer en file remplace par Hold
        const auto x = w.step();
        CHECK(x.size() == 1 && x[0].kind == CommandKind::Hold);
    }

    // --- Ack perime de la meme rencontre : ignore ; seul le dernier ordre compte ---
    {
        Sim s;
        s.ackMoves = false;
        s.bring("sc-a", 20);
        const std::uint32_t first = s.all.back().seq;  // GoToPlayer non acquitte
        s.see(20, false, 1.0f, 3.0f);                  // le joueur a bouge : nouvel ordre
        auto v = s.run(1500);
        CHECK(Sim::count(v, CommandKind::GoToPlayer) == 1);
        const std::uint32_t second = s.all.back().seq;
        CHECK(second > first);
        s.c.ack({s.c.encounter(), first, false}, s.t);  // vieux refus : ignore
        s.c.ack({s.c.encounter(), second, true}, s.t);
        s.see(20, false, 1.0f, 0);
        CHECK(s.run(5000).empty());                     // aucun echec compte, aucun nouvel essai
        s.c.ack({s.c.encounter(), second, true}, s.t);  // doublon : sans effet
        CHECK(s.c.phase() == Phase::Approach);
    }

    // --- Ack negatif ou absent sur un deplacement : nouvel essai espace, puis abandon ---
    {
        Sim s;
        s.ackMoves = false;
        s.bring("sc-a", 20);
        s.see(20, false, 1.0f);
        int orders = 0;
        for (int i = 0; i < 600 && s.c.phase() == Phase::Approach; ++i) {  // aucun Ack : 2 s puis essai a 10 s
            const auto v = s.step();
            orders += Sim::count(v, CommandKind::GoToPlayer);
            s.obs.companionMoved = 1.0f;
        }
        CHECK(orders == 3);  // 3 nouveaux essais, puis le 4e echec abandonne
        CHECK(s.hasEvent(EventKind::Failed, Reason::CommandFailed) && s.exclusive());
    }

    // --- echec de Release : refus, puis absence d'Ack ---
    {
        Sim s;
        s.bring("sc-a");
        s.ackRelease = false;
        s.ask(IntentKind::End, "sc-a");
        const auto v = s.step();
        s.c.ack({v[0].encounter, v[0].seq, false}, s.t);
        CHECK(s.c.phase() == Phase::Idle && s.c.broken() && s.hasEvent(EventKind::Failed, Reason::ReleaseFailed));
        CHECK(s.ask(IntentKind::Start, "sc-b") == Answer::Disabled);

        Sim n;
        n.bring("sc-a");
        n.ackRelease = false;
        n.ask(IntentKind::End, "sc-a");
        n.step();
        n.run(2'750);
        CHECK(n.c.phase() == Phase::Releasing);
        n.run(500);
        CHECK(n.c.phase() == Phase::Idle && n.c.broken() && n.hasEvent(EventKind::Failed, Reason::ReleaseFailed));
    }

    // --- liberation demandee pendant que le monde n'est pas pret : emise seulement au retour ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(1.5f, true);
        s.step();
        s.ackRelease = false;
        s.obs.worldReady = false;
        s.step();
        s.ask(IntentKind::End, "sc-a");
        CHECK(s.run(60'000).empty() && s.c.phase() == Phase::Releasing);  // aucun appel, aucun delai ecoule
        s.obs.worldReady = true;
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release);
        s.obs.worldReady = false;  // le delai de l'Ack est gele pendant une nouvelle suspension
        s.run(30'000);
        CHECK(s.c.phase() == Phase::Releasing && !s.c.broken());
        s.c.ack({v[0].encounter, v[0].seq, true}, s.t);
        CHECK(s.c.phase() == Phase::Idle && s.hasEvent(EventKind::Ended, Reason::UserEnded) && s.exclusive());
    }

    // --- suspension longue : rien avant playerGrace, puis fin ; monde absent => toujours aucun appel ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(1.5f, true);
        s.step();
        s.obs.playerOk = false;  // joueur indisponible, monde pret
        CHECK(s.run(14'000).empty() && s.c.phase() == Phase::Follow);
        const auto v = s.run(1'500);
        CHECK(Sim::count(v, CommandKind::Release) == 1 && s.hasEvent(EventKind::Failed, Reason::PlayerUnavailable));

        Sim w;
        w.bring("sc-a");
        w.see(1.5f, true);
        w.step();
        w.obs.worldReady = false;
        CHECK(w.run(120'000).empty() && w.c.phase() == Phase::Releasing);  // fin decidee, rien emis
        w.obs.worldReady = true;
        CHECK(Sim::count(w.step(), CommandKind::Release) == 1 && w.exclusive());
    }

    // --- delais de progression geles pendant une suspension ---
    {
        Sim s;
        s.bring("sc-a", 20);
        s.see(20, false);
        s.run(4'750);  // 5 s sans progres (avec le tour de bring)
        s.obs.worldReady = false;
        CHECK(s.run(10'000).empty());
        s.obs.worldReady = true;
        CHECK(s.run(750).empty());  // 5,75 s actives : pas encore de blocage
        CHECK(Sim::count(s.run(500), CommandKind::GoToPlayer) == 1);
    }

    // --- blocage : nouveaux essais espaces, jamais de teleportation, puis abandon ---
    {
        Sim s;
        s.bring("sc-a", 20);
        s.see(20, false);
        const auto v = s.run(60'000);
        CHECK(Sim::count(v, CommandKind::GoToPlayer) == 3 && Sim::count(v, CommandKind::Release) == 1);
        CHECK(s.hasEvent(EventKind::Failed, Reason::Stuck) && s.c.phase() == Phase::Idle && s.exclusive());
    }

    // --- marche a distance constante : pas un blocage ; au-dela de 45 m, seul un rapprochement compte ---
    {
        Sim s;
        s.bring("sc-a", 20);
        for (int i = 0; i < 320; ++i) {  // 80 s (sous approachTimeout = 90 s)
            s.see(20, false, 1.0f);
            CHECK(s.step().empty());
        }
        CHECK(s.c.phase() == Phase::Approach);
        Sim far;
        far.bring("sc-a", 50);
        for (int i = 0; i < 240 && far.c.phase() != Phase::Idle; ++i) {
            far.see(50, false, 1.0f);
            far.step();
        }
        CHECK(far.hasEvent(EventKind::Failed, Reason::Stuck) && far.exclusive());
        Sim back;  // de loin, mais elle se rapproche : pas un blocage
        back.bring("sc-a", 80);
        for (int i = 0; i < 200; ++i) {
            back.see(80.0f - float(i) * 0.3f, false, 0.3f);
            CHECK(back.step().empty());
        }
    }

    // --- temps d'approche maximum ---
    {
        Config cfg;
        cfg.approachTimeout = 20'000;
        Sim s(cfg);
        s.bring("sc-a", 30);
        for (int i = 0; i < 100 && s.c.phase() != Phase::Idle; ++i) {
            s.see(30, false, 1.0f);
            s.step();
        }
        CHECK(s.hasEvent(EventKind::Failed, Reason::ApproachTimeout));
    }

    // --- suivi : hysteresis 2 m / 3,5 m, ecart minimum entre ordres ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(1.5f, true);
        s.step();
        CHECK(s.c.phase() == Phase::Follow);
        s.see(3.0f, true);
        CHECK(s.run(5'000).empty());  // entre les deux seuils : rien
        s.see(4.0f, false, 1.0f);
        auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Follow);
        s.see(1.9f, true);
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Hold);
        s.see(4.0f, false, 1.0f);
        CHECK(s.run(1'000).empty());  // < 1,5 s depuis le dernier ordre
        CHECK(Sim::count(s.run(750), CommandKind::Follow) == 1);
    }

    // --- le joueur bouge : nouvel ordre vers lui, au plus toutes les 1,5 s ---
    {
        Sim s;
        s.bring("sc-a", 15);
        int n = 0;
        for (int i = 0; i < 40; ++i) {  // 10 s, le joueur bouge sans cesse
            s.see(15, false, 1.0f, 3.0f);
            n += Sim::count(s.step(), CommandKind::GoToPlayer);
        }
        CHECK(n >= 5 && n <= 7);
    }

    // --- perte, mort, mission ---
    {
        Sim s;
        s.bring("sc-a");
        s.obs.presence = Presence::Lost;
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Forget && s.hasEvent(EventKind::Failed, Reason::Lost));
        CHECK(Sim::count(s.all, CommandKind::Release) == 0 && s.exclusive() && s.c.phase() == Phase::Idle);
    }
    for (Presence p : {Presence::Dead, Presence::Protected}) {
        Sim s;
        s.bring("sc-a");
        s.obs.presence = p;
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && v[0].releaseMode == ReleaseMode::ResourcesOnly);
        CHECK(s.hasEvent(EventKind::Failed, p == Presence::Dead ? Reason::Dead : Reason::Protected) && s.exclusive());
    }
    {  // perte pendant une liberation pas encore emise : Forget seul, jamais Release
        Sim s;
        s.bring("sc-a");
        s.obs.worldReady = false;
        s.step();
        s.ask(IntentKind::End, "sc-a");
        s.step();
        s.obs.worldReady = true;
        s.obs.presence = Presence::Lost;
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Forget && s.exclusive());
        CHECK(s.hasEvent(EventKind::Ended, Reason::UserEnded));
    }
    {  // mort pendant une liberation pas encore emise : ResourcesOnly
        Sim s;
        s.bring("sc-a");
        s.obs.worldReady = false;
        s.step();
        s.ask(IntentKind::End, "sc-a");
        s.obs.presence = Presence::Dead;
        s.step();
        s.obs.worldReady = true;
        s.obs.presence = Presence::Dead;
        const auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && v[0].releaseMode == ReleaseMode::ResourcesOnly);
    }

    // --- C004/C005 : Wait puis Follow pendant une suspension : aucun ordre avant la reprise, derniere demande gagne
    // ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(10, false, 1.0f);
        s.step();
        s.obs.worldReady = false;
        s.step();
        CHECK(s.ask(IntentKind::Wait, "sc-a") == Answer::Accepted && s.c.phase() == Phase::Wait);
        CHECK(s.run(5'000).empty());  // suspendu : Hold differe
        CHECK(s.ask(IntentKind::Follow, "sc-a") == Answer::Accepted && s.c.phase() == Phase::Follow);
        CHECK(s.run(5'000).empty());  // suspendu : Follow differe, le Hold a disparu
        s.obs.worldReady = true;
        s.see(10, false, 1.0f);
        auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Follow);
        CHECK(s.run(1'000).empty());  // une seule fois

        s.obs.playerOk = false;  // meme chose quand seul le joueur est indisponible
        s.step();
        s.ask(IntentKind::Wait, "sc-a");
        s.ask(IntentKind::Follow, "sc-a");
        s.ask(IntentKind::Wait, "sc-a");
        CHECK(s.run(3'000).empty());
        s.obs.playerOk = true;
        s.see(10, false, 1.0f);
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Hold && s.c.phase() == Phase::Wait);

        s.obs.worldReady = false;  // Follow differe pres du joueur : aucun ordre
        s.see(1.5f, true);
        s.obs.worldReady = false;
        s.step();
        s.ask(IntentKind::Follow, "sc-a");
        s.obs.worldReady = true;
        CHECK(s.run(2'000).empty() && s.c.phase() == Phase::Follow);

        s.obs.worldReady = false;  // ordre differe puis End pendant la suspension : seul Release, a la reprise
        s.see(10, false);
        s.obs.worldReady = false;
        s.step();
        s.ask(IntentKind::Wait, "sc-a");
        s.ask(IntentKind::End, "sc-a");
        CHECK(s.run(3'000).empty());
        s.obs.worldReady = true;
        v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && s.exclusive());
    }

    // --- C004/C005 : ordres en attente avant une perte de reference ---
    {
        Sim s;  // deplacement en file, puis perte : Forget seul
        s.ask(IntentKind::Start, "sc-a");
        s.step();
        s.resolve(true);  // GoToPlayer en file
        s.see(10, false);
        s.obs.presence = Presence::Lost;
        auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Forget && s.exclusive());
        CHECK(s.hasEvent(EventKind::Failed, Reason::Lost));

        Sim r;  // Release en file (pas encore pris), puis perte : Forget remplace Release
        r.bring("sc-a");
        r.ask(IntentKind::End, "sc-a");  // Release mis en file tout de suite
        r.obs.presence = Presence::Lost;
        v = r.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Forget && r.exclusive() && !r.c.broken());
        CHECK(r.hasEvent(EventKind::Ended, Reason::UserEnded));

        Sim d;  // Release en file, puis mort : l'ordre en file passe en ResourcesOnly
        d.bring("sc-a");
        d.ask(IntentKind::End, "sc-a");
        d.obs.presence = Presence::Dead;
        v = d.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && v[0].releaseMode == ReleaseMode::ResourcesOnly);
        CHECK(d.exclusive());

        Sim p;  // Release deja pris (sans Ack), puis perte : on attend l'Ack, aucun Forget en plus
        p.bring("sc-a");
        p.ackRelease = false;
        p.ask(IntentKind::End, "sc-a");
        v = p.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release);
        p.obs.presence = Presence::Lost;
        CHECK(p.step().empty() && p.c.phase() == Phase::Releasing);
        p.c.ack({v[0].encounter, v[0].seq, true}, p.t);
        CHECK(p.c.phase() == Phase::Idle && p.exclusive() && p.hasEvent(EventKind::Ended, Reason::UserEnded));

        Sim w;  // ordre differe (suspension), puis perte : Forget seul, l'ordre differe est abandonne
        w.bring("sc-a");
        w.obs.worldReady = false;
        w.step();
        w.ask(IntentKind::Wait, "sc-a");
        w.obs.worldReady = true;
        w.obs.presence = Presence::Lost;
        v = w.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Forget && w.exclusive());
    }

    // --- laisse d'attente : joueur a plus de 45 m pendant Wait -> fin de la rencontre (decision du proprietaire) ---
    {
        Sim s;
        s.bring("sc-a");
        s.ask(IntentKind::Wait, "sc-a");
        s.step();
        s.see(45, false);
        CHECK(s.run(5'000).empty() && s.c.phase() == Phase::Wait);  // 45 m pile : encore dans la laisse
        s.obs.worldReady = false;  // suspendu : pas de decision sur une position douteuse
        s.see(80, false);
        s.obs.worldReady = false;
        CHECK(s.run(3'000).empty() && s.c.phase() == Phase::Wait);
        s.obs.worldReady = true;
        s.see(45.5f, false);
        auto v = s.step();
        CHECK(v.size() == 1 && v[0].kind == CommandKind::Release && v[0].releaseMode == ReleaseMode::Normal);
        CHECK(s.c.phase() == Phase::Idle && s.exclusive() && s.hasEvent(EventKind::Failed, Reason::Lost));
    }

    // --- fiche supprimee a chaque etape ---
    {
        Sim s;
        s.ask(IntentKind::Start, "sc-a");
        s.c.contactRemoved("sc-a", s.t);
        CHECK(s.step().empty() && s.hasEvent(EventKind::Ended, Reason::ContactDeleted));

        Sim r;  // pendant la resolution
        r.ask(IntentKind::Start, "sc-a");
        r.step();
        r.c.contactRemoved("sc-a", r.t);
        r.resolve(true);
        CHECK(Sim::count(r.step(), CommandKind::Release) == 1 && r.hasEvent(EventKind::Ended, Reason::ContactDeleted));

        for (int phase = 0; phase < 3; ++phase) {  // Approach, Follow, Wait
            Sim f;
            f.bring("sc-a");
            if (phase >= 1) {
                f.see(1.5f, true);
                f.step();
            }
            if (phase == 2) {
                f.ask(IntentKind::Wait, "sc-a");
                f.step();
            }
            f.c.contactRemoved("sc-b", f.t);  // une autre fiche : aucun effet
            CHECK(f.c.phase() != Phase::Releasing);
            f.c.contactRemoved("sc-a", f.t);
            CHECK(Sim::count(f.step(), CommandKind::Release) == 1);
            CHECK(f.hasEvent(EventKind::Ended, Reason::ContactDeleted) && f.exclusive());
        }
        Sim l;  // pendant une liberation : rien de plus
        l.bring("sc-a");
        l.ackRelease = false;
        l.ask(IntentKind::End, "sc-a");
        l.step();
        l.c.contactRemoved("sc-a", l.t);
        CHECK(l.step().empty() && l.c.phase() == Phase::Releasing);
    }

    // --- faute pendant la rencontre, reglage coupe, arret du plugin ---
    {
        Sim s;
        s.bring("sc-a");
        s.c.fault(s.t);
        CHECK(Sim::count(s.step(), CommandKind::Release) == 1 && s.hasEvent(EventKind::Failed, Reason::Fault));
        CHECK(s.ask(IntentKind::Start, "sc-a") == Answer::Disabled && s.exclusive());

        Sim d;
        d.bring("sc-a");
        d.c.setEnabled(false, d.t);
        CHECK(Sim::count(d.step(), CommandKind::Release) == 1 && d.hasEvent(EventKind::Ended, Reason::Disabled));
        CHECK(d.ask(IntentKind::Start, "sc-a") == Answer::Disabled);
        d.c.setEnabled(true, d.t);
        CHECK(d.ask(IntentKind::Start, "sc-a") == Answer::Accepted);  // pas une faute : reactivable

        Sim x;
        x.bring("sc-a");
        x.see(1.5f, true);
        x.step();
        auto out = x.c.shutdown(x.t);
        x.record(out);
        for (Event& e : x.c.takeEvents()) x.events.push_back(e);
        CHECK(out.size() == 1 && out[0].kind == CommandKind::Release && x.c.phase() == Phase::Idle && !x.c.enabled());
        CHECK(x.hasEvent(EventKind::Ended, Reason::Shutdown) && x.exclusive());
        CHECK(x.c.shutdown(x.t).empty());  // deux fois : rien

        Sim y;  // arret avant que Resolve soit pris : rien a rendre
        y.ask(IntentKind::Start, "sc-a");
        CHECK(y.c.shutdown(y.t).empty() && y.c.phase() == Phase::Idle);

        Sim z;  // arret avec un Release demande mais pas emis (monde pas pret)
        z.bring("sc-a");
        z.obs.worldReady = false;
        z.step();
        z.ask(IntentKind::End, "sc-a");
        z.step();
        out = z.c.shutdown(z.t);
        CHECK(out.size() == 1 && out[0].kind == CommandKind::Release);
    }

    // --- horloge qui recule : aucun delai ne s'ecoule, rien ne casse ---
    {
        Sim s;
        s.bring("sc-a", 20);
        s.see(20, false);
        s.t = 100;  // recul
        CHECK(s.run(5'000).empty());
        s.t = 50;
        CHECK(s.run(1'000).empty() && s.c.phase() == Phase::Approach);
    }

    // --- 1 000 tours stables : aucun ordre repete ---
    {
        Sim s;
        s.bring("sc-a");
        s.see(1.5f, true);
        s.step();
        CHECK(s.run(250'000).empty());  // pres du joueur
        std::vector<Command> v;
        for (int i = 0; i < 1000; ++i) {  // ils marchent ensemble a distance constante
            s.see(10, false, 1.0f);
            const auto x = s.step();
            v.insert(v.end(), x.begin(), x.end());
        }
        CHECK(Sim::count(v, CommandKind::Follow) == 1 && v.size() == 1);
    }

    // --- robustesse : sequences aleatoires (graine fixe), garanties verifiees a chaque tour ---
    {
        std::mt19937 rng(20261215);
        auto chance = [&](int percent) { return int(rng() % 100) < percent; };
        const char* ids[] = {"sc-a", "sc-b", "sc-c"};
        unsigned held = 0, started = 0, ordersSeen = 0;
        for (int game = 0; game < 300; ++game) {
            Controller c;
            c.setEnabled(true, 0);
            Ms t = 1000;
            Observation o{};
            o.distance = 10;
            std::map<std::uint64_t, int> exits, resolves;
            std::map<std::uint64_t, bool> taken;  // prise de controle reussie
            std::uint64_t lastEncounter = 0;
            std::vector<Command> pending;  // ordres executes sans Ack encore rendu
            auto execute = [&](const std::vector<Command>& cmds, bool sentObs, const Observation& seen) -> int {
                int moves = 0;
                for (const Command& k : cmds) {
                    ++ordersSeen;
                    if (k.encounter != lastEncounter) return __LINE__;  // jamais un ordre d'une autre rencontre
                    const bool move = k.kind == CommandKind::GoToPlayer || k.kind == CommandKind::Follow ||
                                      k.kind == CommandKind::Hold;
                    if (move) {
                        ++moves;
                        if (sentObs && (!seen.worldReady || !seen.playerOk)) return __LINE__;  // pendant une suspension
                    }
                    if (k.kind == CommandKind::Release && sentObs && !seen.worldReady) return __LINE__;
                    if (k.kind == CommandKind::Release || k.kind == CommandKind::Forget)
                        if (++exits[k.encounter] > 1) return __LINE__;  // jamais deux sorties
                    if (k.kind == CommandKind::Resolve) {
                        if (++resolves[k.encounter] > 1) return __LINE__;
                        const bool ok = chance(70);
                        c.resolved({k.encounter, ok, Origin::Borrowed, ok ? Reason::None : Reason::NotPresent}, t);
                        if (ok && c.phase() != Phase::Idle) taken[k.encounter] = true;
                        if (ok && c.phase() == Phase::Releasing) taken[k.encounter] = true;
                    } else if (k.kind == CommandKind::Release) {
                        if (chance(98))
                            c.ack({k.encounter, k.seq, true}, t);
                        else if (chance(50))
                            c.ack({k.encounter, k.seq, false}, t);  // liberation refusee (rare) ; sinon Ack perdu
                    } else if (k.kind != CommandKind::Forget) {
                        if (chance(85))
                            c.ack({k.encounter, k.seq, !chance(5)}, t);  // Ack immediat (parfois refuse)
                        else if (chance(50))
                            pending.push_back(k);  // Ack tardif
                        // sinon : Ack perdu
                    }
                }
                return moves > 1 ? __LINE__ : 0;  // au plus un ordre de deplacement par tour
            };
            for (int step = 0; step < 3000; ++step) {
                t += chance(3) ? 5000 : 250;
                if (chance(1)) t -= 400;  // horloge qui recule parfois
                // demandes du joueur
                if (chance(4)) {
                    const IntentKind kinds[] = {IntentKind::Start, IntentKind::Follow, IntentKind::Wait,
                                                IntentKind::End};
                    const Answer a = c.request({kinds[rng() % 4], ids[rng() % 3]}, t);
                    if (a == Answer::Accepted && c.phase() == Phase::Resolving && c.encounter() != lastEncounter) {
                        lastEncounter = c.encounter();
                        ++started;
                    }
                }
                if (chance(1)) c.contactRemoved(ids[rng() % 3], t);
                if (chance(1)) c.setEnabled(!chance(30), t);
                // Ack tardifs (parfois perimes)
                if (!pending.empty() && chance(30)) {
                    const Command k = pending[rng() % pending.size()];
                    c.ack({k.encounter, k.seq, !chance(10)}, t);
                }
                // monde
                if (chance(5)) o.worldReady = !o.worldReady || chance(70);
                if (chance(5)) o.playerOk = !o.playerOk || chance(80);
                o.distance = std::max(0.0f, o.distance + float(int(rng() % 7) - 3) * 0.7f);
                if (chance(2)) o.distance = float(rng() % 80);
                o.reachable = chance(70);
                o.companionMoved = chance(60) ? 0.6f : 0.0f;
                o.playerMoved = chance(10) ? 3.0f : 0.0f;
                o.presence = chance(1) ? Presence(1 + rng() % 3) : Presence::Present;
                const bool active = c.phase() != Phase::Idle && c.phase() != Phase::Resolving;
                Observation seen = o;
                seen.encounter = chance(2) ? c.encounter() + 7 : c.encounter();  // parfois une observation perimee
                const bool sentObs = active && seen.encounter == c.encounter();
                if (active) c.observe(seen, t);
                c.tick(t);
                const int bad = execute(c.takeCommands(), sentObs, seen);
                if (bad) {
                    std::cerr << "robustesse : partie " << game << ", tour " << step << ", ligne " << bad << "\n";
                    return 1;
                }
                for (const Event& e : c.takeEvents()) CHECK(e.encounter != 0 && !e.contactId.empty());
                // etat coherent
                CHECK((c.phase() == Phase::Idle) == (c.encounter() == 0));
                CHECK((c.phase() == Phase::Idle) == c.activeContact().empty());
                if (c.broken()) CHECK(c.request({IntentKind::Start, "sc-a"}, t) == Answer::Disabled);
            }
            // fin : monde pret, joueur present, puis arret du plugin ; toute rencontre tenue est sortie une fois
            o = Observation{};
            for (int i = 0; i < 100 && c.phase() != Phase::Idle; ++i) {
                t += 250;
                if (c.phase() != Phase::Resolving) {
                    Observation seen = o;
                    seen.encounter = c.encounter();
                    c.observe(seen, t);
                }
                c.tick(t);
                for (const Command& k : c.takeCommands()) {
                    if (k.kind == CommandKind::Release || k.kind == CommandKind::Forget) ++exits[k.encounter];
                    if (k.kind == CommandKind::Resolve) {
                        c.resolved({k.encounter, true}, t);
                        taken[k.encounter] = true;
                    } else if (k.kind != CommandKind::Forget)
                        c.ack({k.encounter, k.seq, true}, t);
                }
                c.request({IntentKind::End, c.activeContact().empty() ? "sc-a" : c.activeContact()}, t);
            }
            for (const Command& k : c.shutdown(t))
                if (k.kind == CommandKind::Release || k.kind == CommandKind::Forget) ++exits[k.encounter];
            CHECK(c.phase() == Phase::Idle && c.takeCommands().empty());
            for (const auto& [enc, h] : taken) {
                ++held;
                // tenue : exactement une sortie, sauf si la liberation a echoue (ReleaseFailed : fonction coupee)
                CHECK(exits[enc] == 1 || (exits[enc] == 0 && c.broken()));
                CHECK(exits[enc] <= 1);
            }
        }
        CHECK(started > 1000 && held > 300 && ordersSeen > 10000);  // le hasard a bien exerce le controleur
    }

    std::cout << "companion OK\n";
    return 0;
}
