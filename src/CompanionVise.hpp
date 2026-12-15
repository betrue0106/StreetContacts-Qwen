#pragma once
#include "EncounterBridge.hpp"
#include "Home.hpp"
#include "PhotoVise.hpp"
#include "AppearanceVise.hpp"
#include <vise_natives.hpp>

namespace sc::companion {
// Experimental, opt-in. Argument layouts cross-checked against ViceNET 06eac589,
// plugin/third_party/vicehook/natives.h. No ownership flags, deletion or global task reset.
namespace vn = vise::natives;
inline bool supported(const vise::Host& host) {
    vise_target_image_info_v1 info{};
    info.size = sizeof(info);
    if (host.target_image(&info) != VISE_OK || !info.build.data || info.build.len > 96 ||
        std::string_view(info.build.data, info.build.len) != vn::kBuild) return false;
    auto match = [&](const char* name, Word expected) {
        Word actual{};
        return host.resolve_native_name(name, &actual) == VISE_OK && actual == expected;
    };
#define SC_CHECK_NATIVE(n) match(#n, vn::n)
    return SC_CHECK_NATIVE(TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY) && SC_CHECK_NATIVE(TASK::TASK_STAND_STILL) &&
           SC_CHECK_NATIVE(ENTITY::IS_ENTITY_A_MISSION_ENTITY) && SC_CHECK_NATIVE(ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY) &&
           SC_CHECK_NATIVE(PED::IS_PED_IN_ANY_VEHICLE) && SC_CHECK_NATIVE(DLC::GET_IS_LOADING_SCREEN_ACTIVE) &&
           SC_CHECK_NATIVE(ANIMSCENE::_IS_CUTSCENE_PLAYING) && SC_CHECK_NATIVE(STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
#undef SC_CHECK_NATIVE
}
class FootPort {
    const Inv& inv_;
    bool approachingHome_ = false;
    vise::NativeHandle player_{};
    vise::Vec3 last_{}, target_{}, current_{};
    std::uint64_t id_ = 0;
    Ms issued_ = 0;
    std::optional<CommandKind> task_;
    bool valid_ = false, previous_ = false;
    static float delta(vise::Vec3 a, vise::Vec3 b) {
        return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
    }
    bool onFoot(vise::NativeHandle p) const {
        return !inv_.try_call<bool>(vn::PED::IS_PED_IN_ANY_VEHICLE, p, false, false, false).value_or(true);
    }
    bool issue(const Binding& b, CommandKind kind) {
        if (!valid_ || b.encounter != id_) return false;
        constexpr int duration = 4500;
        const auto ped = handleOf(b.ref);
        const bool ok = kind == CommandKind::Hold
            ? inv_.invoke_void(vn::TASK::TASK_STAND_STILL, ped, duration)
            : inv_.invoke_void(vn::TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, ped, player_,
                               vise::Vec3{0.f, approachingHome_ ? -0.5f : -1.5f, 0.f}, 2.f, duration, 0.75f, true, false, false, false, false);
        task_.reset();
        if (ok) { issued_ = now; target_ = current_; task_ = kind; }
        return ok;
    }
public:
    explicit FootPort(const Inv& inv) : inv_(inv) {}
    Ms now = 0;
    std::optional<home::Point> destination;
    bool atHome() const {
        if (!destination || !worldReady()) return false;
        const auto p=me(inv_);
        if (!p.valid() || !onFoot(p) || askBool(inv_,nid::IsDead,p)!=0) return false;
        const auto v=inv_.try_call<vise::Vec3>(nid::Coords,p,false);
        return v && finite3(*v) && destination->distance({v->x,v->y,v->z})<=1.5f;
    }
    bool worldReady() const {
        return inv_.ready() && !inv_.try_call<bool>(vn::DLC::GET_IS_LOADING_SCREEN_ACTIVE).value_or(true) &&
            !inv_.try_call<bool>(vn::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS).value_or(true) &&
            !inv_.try_call<bool>(vn::ANIMSCENE::_IS_CUTSCENE_PLAYING).value_or(true);
    }
    Observation observe(const Binding& b) {
        Observation o{b.encounter, false, false};
        valid_ = false;
        if (!worldReady()) return o;
        o.worldReady = true;
        const auto p = me(inv_), e = handleOf(b.ref);
        if (!p.valid() || askBool(inv_, nid::IsDead, p) != 0 || !onFoot(p)) return o;
        if (previous_ && (player_.lo != p.lo || player_.hi != p.hi)) { o.presence = Presence::Lost; return o; }
        o.playerOk = true;
        Seen s{};
        if (!classify(inv_, b.ref, s) || !s.female || s.model != b.model) {
            o.presence = Presence::Lost;
            return o;
        }
        if (askBool(inv_, vn::ENTITY::IS_ENTITY_A_MISSION_ENTITY, e) != 0 || !onFoot(e)) {
            o.presence = Presence::Protected;
            return o;
        }
        const auto a = inv_.try_call<vise::Vec3>(nid::Coords, e, false);
        const auto q = inv_.try_call<vise::Vec3>(nid::Coords, p, false);
        if (!a || !q || !finite3(*a) || !finite3(*q)) { o.playerOk = false; return o; }
        o.distance = delta(*a, *q);
        if (approachingHome_) {
            if (!destination || destination->distance({q->x,q->y,q->z})>1.5f) {
                o.playerOk=false;
                return o;
            }
            o.distance=destination->distance({a->x,a->y,a->z});
        }
        o.companionMoved = previous_ ? delta(*a, last_) : 0;
        o.playerMoved = task_ ? delta(*q, target_) : 0;
        o.reachable = std::abs(a->z - q->z) < 1.8f &&
            inv_.try_call<bool>(vn::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY, e, p, 17, false).value_or(false);
        previous_ = true;
        player_ = p;
        current_ = *q;
        last_ = *a;
        valid_ = std::isfinite(o.distance) && o.distance <= 45.f;
        return o;
    }
    Reason acquire(const Binding& b) {
        reset();
        approachingHome_=b.mode==Mode::HomeMeet;
        if (approachingHome_ && !atHome()) return Reason::PlayerUnavailable;
        auto o = observe(b);
        if (o.presence == Presence::Protected) return Reason::Protected;
        if (!valid_ || !o.reachable || o.distance > 8.f) return Reason::IdentityUncertain;
        if (!b.appearance.empty() && !b.appearance.matches(readAppearance(inv_, b.ref, b.appearance)))
            return Reason::IdentityUncertain;
        id_ = b.encounter;
        return Reason::None;
    }
    bool execute(const Binding& b, const Command& cmd) {
        if (cmd.kind == CommandKind::Release) { reset(); return true; }
        const bool ok=issue(b, cmd.kind);
        if (ok && cmd.kind==CommandKind::Hold) approachingHome_=false;
        return ok;
    }
    bool renew(const Binding& b) {
        if (!valid_ || !task_ || now < issued_ || now - issued_ < 3600) return true;
        return issue(b, *task_);
    }
    void reset() { approachingHome_=false; id_ = 0; previous_ = valid_ = false; task_.reset(); }
};
}  // namespace sc::companion
