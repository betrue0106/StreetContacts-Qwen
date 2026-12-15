#include "../src/EncounterBridge.hpp"
#include "../src/ContactCheck.hpp"
#include <cstdio>
#include <cstdlib>
using namespace sc::companion;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "L%d: %s\n", __LINE__, #x);                                                           \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)
struct World {
    Observation o{};
    unsigned acquired = 0;
    std::vector<Command> cmds;
    Reason acquire(const Binding& b) {
        ++acquired;
        CHECK(b.ref.a == 12 && b.ref.b == 34 && b.model == 56);
        return Reason::None;
    }
    Observation observe(const Binding& b) {
        o.encounter = b.encounter;
        return o;
    }
    bool execute(const Binding& b, const Command& c) {
        CHECK(o.worldReady && c.encounter == b.encounter && c.contactId == "anna");
        cmds.push_back(c);
        return true;
    }
};
int main() {
    sc::App a;
    CHECK(a.add({12, 34}, 56, "anna") == 0);
    sc::Contact old;
    old.id = "old";
    old.model = 56;
    CHECK(a.restore(old));
    a.sel = 1;
    World w;
    Bridge bridge(w);
    const Intent start{IntentKind::Start, "anna"};
    CHECK(bridge.request(start, 0) == Answer::Disabled);
    bridge.enable(true, 0);
    CHECK(bridge.request({IntentKind::Start, "old"}, 0) == Answer::Accepted);
    bridge.step(a, 0);
    CHECK(w.acquired == 0 && bridge.state().phase() == Phase::Idle);
    CHECK(bridge.request(start, 1) == Answer::Accepted);
    bridge.step(a, 1);
    w.o.worldReady = false;
    bridge.step(a, 2);
    CHECK(w.cmds.empty());
    w.o.worldReady = true;
    w.o.distance = 10;
    bridge.step(a, 500);
    CHECK(w.cmds.size() == 1 && w.cmds.back().kind == CommandKind::GoToPlayer);
    CHECK(bridge.request({IntentKind::Wait, "anna"}, 600) == Answer::Accepted);
    bridge.step(a, 601);
    CHECK(w.cmds.back().kind == CommandKind::Hold);
    w.o.distance = 45;
    bridge.step(a, 10000);
    CHECK(bridge.state().phase() == Phase::Wait);
    w.o.worldReady = false;
    bridge.step(sc::App{}, 10100);
    CHECK(w.cmds.size() == 2);
    w.o.worldReady = true;
    w.o.presence = Presence::Protected;
    bridge.step(sc::App{}, 10200);
    CHECK(w.cmds.size() == 3 && w.cmds.back().kind == CommandKind::Release);
    CHECK(w.cmds.back().releaseMode == ReleaseMode::ResourcesOnly);
    CHECK(bridge.state().phase() == Phase::Idle);
    CHECK(bridge.request(start, 11000) == Answer::Accepted);
    bridge.step(a, 11000);
    w.o.presence = Presence::Lost;
    bridge.step(a, 11100);
    CHECK(w.cmds.size() == 3 && bridge.state().phase() == Phase::Idle);
    CHECK(bridge.shutdown(12000));
    a.sel = 0;
    a.toggle();
    for (unsigned n = 0; n < 3; ++n) a.press(sc::Key::Enter, 15000);
    a.sel = 1;
    unsigned row = 10;
    CHECK(a.takeSend(row) && row == 0);
    std::puts("bridge OK");
}
