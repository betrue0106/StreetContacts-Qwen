#pragma once
#include "App.hpp"
#include "Companion.hpp"
#include <cmath>
#include <optional>

namespace sc::companion {
// Only the adapter keeps the live reference. Never resolve a person by model alone.
struct Binding {
    std::uint64_t encounter;
    Ref ref;
    Word model;
    Appearance appearance{};
    Mode mode=Mode::JoinMe;
    bool created=false;
};

// Port methods run synchronously on the script fiber. acquire must leave no ownership
// on failure. observe must check world readiness before touching the reference.
// execute must revalidate it and may only release resources owned by this encounter.
template <class Port>
class Bridge {
    Port& port_;
    bool unconfirmed_ = false;
    Controller control_;
    std::optional<Binding> bound_;
    static const Contact* find(const App& app, std::string_view id) {
        for (unsigned i = 0; i < app.count(); ++i)
            if (app.at(i).id == id) return &app.at(i);
        return nullptr;
    }
    void resolve(const App& app, const Command& cmd, Ms now) {
        const auto* c = find(app, cmd.contactId);
        Reason why = Reason::NotPresent;
        if constexpr (requires(Port& p) { p.worldReady(); }) {
            if (!port_.worldReady()) {
                control_.resolved({cmd.encounter, false, Origin::Borrowed, Reason::PlayerUnavailable}, now);
                return;
            }
        }
        if (bound_)
            why = Reason::Fault;
        else if (c && !c->persisted && c->model && (c->ref.a || c->ref.b)) {
            const Binding candidate{cmd.encounter, c->ref, c->model, c->meet.appearance,cmd.mode,c->recreated};
            why = port_.acquire(candidate);
            if (why == Reason::None) bound_ = candidate;
        }
        const auto origin = c && c->recreated ? Origin::Created : Origin::Borrowed;
        control_.resolved({cmd.encounter, why == Reason::None, origin, why}, now);
        if (why == Reason::Fault) control_.fault(now);
    }

public:
    explicit Bridge(Port& p) : port_(p) {}
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    const Controller& state() const { return control_; }
    void enable(bool on, Ms now) { control_.setEnabled(on, now); }
    Answer request(const Intent& intent, Ms now) { return control_.request(intent, now); }

    std::vector<Event> step(const App& app, Ms now) {
        if (control_.phase() != Phase::Idle && !find(app, control_.activeContact()))
            control_.contactRemoved(control_.activeContact(), now);
        bool ready = true, player = true;
        Presence presence = Presence::Present;
        if (bound_ && control_.encounter() == bound_->encounter) {
            if constexpr (requires(Port& p) { p.setTravelAllowed(false); }) {
                const auto phase=control_.phase();
                port_.setTravelAllowed(phase==Phase::Follow || phase==Phase::Approach);
            }
            auto o = port_.observe(*bound_);
            if (o.encounter != bound_->encounter || !o.worldReady) {
                o = Observation{bound_->encounter, false, false};
            } else if (o.presence == Presence::Present &&
                       (!std::isfinite(o.distance) || o.distance < 0 || !std::isfinite(o.playerMoved) ||
                        !std::isfinite(o.companionMoved) || o.companionMoved < 0 || o.playerMoved < 0)) {
                o.playerOk = false;
                o.reachable = false;
                o.companionMoved = o.playerMoved = o.distance = 0;
            }
            presence = o.presence;
            ready = o.worldReady;
            player = o.playerOk && !o.travelling;
            control_.observe(o, now);
        }
        control_.tick(now);
        // A queued movement can predate the current observation. Never dispatch it
        // during loading. End and Wait can still supersede it before resuming.
        if (ready && (player || control_.phase() == Phase::Releasing || control_.phase() == Phase::Idle)) {
            for (const auto& cmd : control_.takeCommands()) {
                if (cmd.kind == CommandKind::Resolve) {
                    resolve(app, cmd, now);
                    continue;
                }
                const bool matches = bound_ && bound_->encounter == cmd.encounter;
                if (cmd.kind == CommandKind::Forget) {
                    if (matches) bound_.reset();
                    continue;
                }
                auto safe = cmd;
                if (presence != Presence::Present) safe.releaseMode = ReleaseMode::ResourcesOnly;
                if (matches && presence == Presence::Lost) bound_.reset();
                const bool ok = bound_ && matches && port_.execute(*bound_, safe);
                if (ok && cmd.kind == CommandKind::Release) bound_.reset();
                control_.ack({cmd.encounter, cmd.seq, ok}, now);
                if (!ok && matches && cmd.kind == CommandKind::Release) {
                    unconfirmed_ = true;
                    bound_.reset();
                }
            }
        }
        if constexpr (requires(Port& p, const Binding& b) { p.renew(b); }) {
            const auto phase = control_.phase();
            if constexpr (requires(Port& p) { p.pauseRecovery(); }) {
                if (!ready || !player || !bound_ || (phase!=Phase::Approach && phase!=Phase::Follow))
                    port_.pauseRecovery();
            }
            if (ready && player && bound_ && (phase == Phase::Approach || phase == Phase::Wait || phase == Phase::Follow)
                && !port_.renew(*bound_)) control_.fault(now);
        }
        return control_.takeEvents();
    }
    // Called only while still on a safe script fiber. False requires a diagnostic.
    bool shutdown(Ms now) {
        const auto pending = control_.shutdown(now);
        for (const auto& cmd : pending) {
            if (!bound_ || bound_->encounter != cmd.encounter) continue;
            if (cmd.kind == CommandKind::Forget || (cmd.kind == CommandKind::Release && port_.execute(*bound_, cmd)))
                bound_.reset();
        }
        return !unconfirmed_ && !bound_;
    }
};
}  // namespace sc::companion
