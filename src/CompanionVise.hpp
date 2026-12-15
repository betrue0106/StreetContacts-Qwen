#pragma once
#include "EncounterBridge.hpp"
#include "Home.hpp"
#include "SafePoint.hpp"
#include "Passenger.hpp"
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
inline bool catchUpSupported(const vise::Host& host) {
    auto match=[&](const char* name,Word expected) {
        Word actual{};
        return host.resolve_native_name(name,&actual)==VISE_OK && actual==expected;
    };
#define SC_CATCH(n) match(#n,vn::n)
    return SC_CATCH(ENTITY::SET_ENTITY_COORDS) && SC_CATCH(ENTITY::IS_ENTITY_ON_SCREEN) &&
        SC_CATCH(ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY) && SC_CATCH(ENTITY::IS_ENTITY_IN_WATER) &&
        SC_CATCH(ENTITY::IS_ENTITY_IN_AIR) && SC_CATCH(PED::IS_PED_RAGDOLL) && SC_CATCH(PED::IS_PED_ON_FOOT) &&
        SC_CATCH(PATH::IS_NAVMESH_LOADED_IN_AREA) && SC_CATCH(PATH::GET_SAFE_COORD_FOR_PED) &&
        SC_CATCH(CAMERA::IS_SPHERE_VISIBLE) && SC_CATCH(MISC::IS_POSITION_OCCUPIED);
#undef SC_CATCH
}
struct Delay {
    Ms since{}, last{}, cooldown{};
    float baseline{};
    bool tracking=false;
    bool due(Ms now,float gap) {
        if (!(gap>=18.f && gap<=75.f) || now<cooldown) { tracking=false; return false; }
        if (!tracking || now<last || now-last>1000 || gap<=baseline-1.f) {
            tracking=true;
            since=now;
            baseline=gap;
        }
        last=now;
        if(now-since<6000) return false;
        tracking=false;
        return true;
    }
};
class FootPort {
    const Inv& inv_;
    bool approachingHome_ = false;
    Delay delay_;
    Passenger passenger_;
    bool allowTravel_=false, interrupted_=false;
    float gap_=0;
    bool fast_=false;
    bool grounded(vise::NativeHandle h) const {
        return askBool(inv_,vn::PED::IS_PED_ON_FOOT,h)==1 &&
            askBool(inv_,vn::ENTITY::IS_ENTITY_IN_AIR,h)==0 &&
            askBool(inv_,vn::ENTITY::IS_ENTITY_IN_WATER,h)==0 &&
            askBool(inv_,vn::PED::IS_PED_RAGDOLL,h)==0 &&
            askBool(inv_,vn::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY,h)==1;
    }
    bool recover(const Binding& b) {
        const auto ped=handleOf(b.ref);
        if (!worldReady() || !grounded(player_) || !grounded(ped) ||
            askBool(inv_,vn::ENTITY::IS_ENTITY_ON_SCREEN,ped)!=0 ||
            inv_.try_call<bool>(vn::CAMERA::IS_SPHERE_VISIBLE,last_,1.8f).value_or(true) ||
            !b.appearance.matches(readAppearance(inv_,b.ref,b.appearance))) return false;
        const auto point=placement::find(inv_,player_,current_,9.f,&ped);
        if (!point) return false;
        // An ambiguous return must never trigger a second immediate relocation.
        delay_.cooldown=now+30000;
        if (!inv_.invoke_void(vn::ENTITY::SET_ENTITY_COORDS,ped,*point,false,false,false,false,0.f)) return false;
        gap_=delta(*point,current_);
        last_=*point;
        return true;
    }
    vise::NativeHandle player_{};
    vise::Vec3 last_{}, target_{}, current_{};
    std::uint64_t id_ = 0;
    Ref boundRef_{};
    bool owns(const Binding& b) const {
        return id_ && id_==b.encounter && boundRef_==b.ref;
    }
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
        if (!valid_ || !owns(b)) return false;
        constexpr int duration = 4500;
        const auto ped = handleOf(b.ref);
        fast_=!approachingHome_ && gap_>=12.f;
        const bool ok = kind == CommandKind::Hold
            ? inv_.invoke_void(vn::TASK::TASK_STAND_STILL, ped, duration)
            : inv_.invoke_void(vn::TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, ped, player_,
                               vise::Vec3{0.f, approachingHome_ ? -0.5f : -1.5f, 0.f}, fast_ ? 3.5f : 2.f, duration, 0.75f, true, false, false, false, false);
        task_.reset();
        if (ok) { issued_ = now; target_ = current_; task_ = kind; }
        return ok;
    }
public:
    explicit FootPort(const Inv& inv) : inv_(inv) {}
    bool vehicles=false;
    void setTravelAllowed(bool allow) { allowTravel_=allow; }
    bool catchUp=false;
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
        const bool travel=vehicles && allowTravel_ && id_==b.encounter && id_ && !approachingHome_;
        if (!p.valid() || askBool(inv_, nid::IsDead, p) != 0 || (!travel && !onFoot(p))) return o;
        if (previous_ && (player_.lo != p.lo || player_.hi != p.hi)) { o.presence = Presence::Lost; return o; }
        o.playerOk = true;
        Seen s{};
        if (!classify(inv_, b.ref, s) || !s.female || s.model != b.model) {
            o.presence = Presence::Lost;
            return o;
        }
        if (askBool(inv_, vn::ENTITY::IS_ENTITY_A_MISSION_ENTITY, e) != 0 || (!travel && !onFoot(e))) {
            o.presence = Presence::Protected;
            return o;
        }
        if (travel) {
            const auto outcome=passenger_.update(inv_,p,e,now);
            if (outcome!=Passenger::Result::Walk) {
                interrupted_=true;
                task_.reset();
                delay_.tracking=false;
                o.travelling=outcome==Passenger::Result::Travel;
                o.playerOk=o.travelling;
                o.passengerConfirmed=o.travelling && passenger_.riding();
                if(outcome==Passenger::Result::Stop) o.presence=Presence::Protected;
                return o;
            }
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
        o.resumeFoot=interrupted_;
        interrupted_=false;
        gap_=o.distance;
        valid_ = std::isfinite(o.distance) && o.distance <= (catchUp && b.created ? 75.f : 45.f);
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
        boundRef_=b.ref;
        return Reason::None;
    }
    bool execute(const Binding& b, const Command& cmd) {
        // An old command must not move or release the next encounter.
        if (!owns(b) || cmd.encounter!=id_) return false;
        if (cmd.kind == CommandKind::Release) {
            if (cmd.releaseMode==ReleaseMode::Normal && passenger_.boarding() &&
                worldReady()) {
                Seen s{};
                if (classify(inv_,b.ref,s) && s.female && s.model==b.model &&
                    askBool(inv_,vn::ENTITY::IS_ENTITY_A_MISSION_ENTITY,handleOf(b.ref))==0 &&
                    (b.appearance.empty() || b.appearance.matches(readAppearance(inv_,b.ref,b.appearance))))
                    passenger_.stopApproach(inv_,handleOf(b.ref));
            }
            reset();
            return true;
        }
        if (cmd.kind!=CommandKind::GoToPlayer && cmd.kind!=CommandKind::Follow && cmd.kind!=CommandKind::Hold)
            return false;
        const bool ok=issue(b, cmd.kind);
        if (ok && cmd.kind==CommandKind::Hold) approachingHome_=false;
        return ok;
    }
    bool renew(const Binding& b) {
        if (!owns(b)) return false;
        if (!valid_ || !task_ || now < issued_) { delay_.tracking=false; return true; }
        if (*task_==CommandKind::Hold || !catchUp || !b.created || b.mode!=Mode::JoinMe ||
            b.appearance.empty() || b.encounter!=id_) delay_.tracking=false;
        else if (delay_.due(now,gap_) && recover(b)) return issue(b,*task_);
        const bool changeSpeed=*task_!=CommandKind::Hold && !approachingHome_ &&
            (fast_ ? gap_<8.f : gap_>=12.f);
        if (now-issued_ < (changeSpeed ? 1500u : 3600u)) return true;
        return issue(b, *task_);
    }
    void pauseRecovery() { delay_.tracking=false; }
    void reset() { passenger_={}; interrupted_=allowTravel_=false; delay_={}; fast_=false; approachingHome_=false; id_ = 0; boundRef_={}; previous_ = valid_ = false; task_.reset(); }
};
}  // namespace sc::companion
