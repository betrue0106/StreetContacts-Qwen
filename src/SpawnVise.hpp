#pragma once
#include "SpawnPacket.hpp"
#include <tuple>
#include <unordered_map>
#include "PedTask.hpp"
#include <vise_natives.hpp>

namespace sc::recreate {
namespace sn=vise::natives;
class SpawnVise final : public Provider {
    const Inv& inv_;
    const outfit::Capture& capture_;
    PedTask task_;
    Word active_{};
    Request req_{};
    SpawnContext context_{};
    // Keep only session references. Never select, delete or move a bystander.
    std::unordered_map<std::string,Ref> previous_;
    bool enabled_=false, dispatched_=false, uncertain_=false;
    std::optional<Placement> place() const {
        const auto player=me(inv_);
        if(!player.valid() || askBool(inv_,nid::IsDead,player)!=0 ||
           askBool(inv_,sn::PED::IS_PED_ON_FOOT,player)!=1 ||
           askBool(inv_,sn::ENTITY::IS_ENTITY_IN_AIR,player)!=0) return {};
        const auto pos=inv_.try_call<vise::Vec3>(nid::Coords,player,false);
        if(!pos || !finite3(*pos)) return {};
        for(auto offset : {vise::Vec3{0,-5,0},vise::Vec3{0,5,0},vise::Vec3{-5,0,0},vise::Vec3{5,0,0}}) {
            vise::Vec3 nearPoint{pos->x+offset.x,pos->y+offset.y,pos->z};
            alignas(16) float out[16]{NAN,NAN,NAN,NAN,NAN};
            if(!inv_.try_call<bool>(sn::PATH::GET_SAFE_COORD_FOR_PED,nearPoint,true,out+0,0).value_or(false)) continue;
            const vise::Vec3 v{out[0],out[1],out[2]};
            if(!finite3(v) || std::abs(v.z-pos->z)>1.5f ||
               std::hypot(v.x-nearPoint.x,v.y-nearPoint.y)>1.5f ||
               inv_.try_call<bool>(sn::CAMERA::IS_SPHERE_VISIBLE,v,1.8f).value_or(true) ||
               inv_.try_call<bool>(sn::MISC::IS_POSITION_OCCUPIED,v,1.2f,false,true,true,false,false,player,false).value_or(true)) continue;
            return Placement{v.x,v.y,v.z,0};
        }
        return {};
    }
    Cleanup release(Word task, Word token, bool first) {
        if (!active_ || task!=active_ || token!=active_) return Cleanup::Failed;
        if(first) return Cleanup::Pending;
        if(dispatched_ && !uncertain_) {
            Ref late{};
            const auto outcome=task_.release(late);
            if(outcome==Cleanup::Pending) return Cleanup::Pending;
            if(outcome==Cleanup::Failed) uncertain_=true;
            else if(late!=Ref{}) previous_[req_.id]=late;
        }
        const bool ok=inv_.invoke_void(sn::STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED,req_.model);
        active_=0;
        dispatched_=false;
        return ok && !uncertain_ ? Cleanup::Complete : Cleanup::Failed;
    }
public:
    SpawnVise(const Inv& inv,const outfit::Capture& capture):inv_(inv),capture_(capture){}
    bool enable(const vise::Host& host) {
        Word hash{};
        enabled_=host.resolve_native_name("PED::_CREATE_PED_OUTFIT_VARIANT",&hash)==VISE_OK &&
            hash==sn::PED::_CREATE_PED_OUTFIT_VARIANT && task_.enable(capture_);
        return enabled_;
    }
    std::optional<Word> submit(const Request& request) override {
        if(!enabled_ || active_ || uncertain_ || !request.token || !request.key.valid() ||
           !inv_.try_call<bool>(sn::STREAMING::IS_MODEL_A_PED,request.model).value_or(false)) return {};
        const auto old=previous_.find(request.id);
        if(old!=previous_.end()) {
            if(askBool(inv_,nid::Exists,handleOf(old->second))!=0) return {};
            previous_.erase(old);
        }
        const auto player=me(inv_);
        if(!player.valid()) return {};
        context_={{player.lo,player.hi},{}};
        req_=request;
        if(!inv_.invoke_void(sn::STREAMING::REQUEST_MODEL,request.model,false)) return {};
        active_=request.token;
        return active_;
    }
    Receipt poll(Word task) override {
        Receipt r{active_,task,Stage::Failed};
        if(!active_ || task!=active_ || uncertain_) return r;
        const auto current=me(inv_);
        if(!current.valid()) { r.stage=Stage::Pending; return r; }
        if(!context_.samePlayer({current.lo,current.hi})) return r;
        if(!dispatched_) {
            r.stage=Stage::Pending;
            if(!inv_.try_call<bool>(sn::STREAMING::HAS_MODEL_LOADED,req_.model).value_or(false)) return r;
            const auto point=place();
            if(!point) return r;
            const auto cells=packet(req_,*point,task_.token());
            if(!cells) { r.stage=Stage::Failed; return r; }
            context_.point=*point;
            dispatched_=true;
            const auto raw=std::apply([&](auto... args){
                return inv_.try_call<Word>(sn::PED::_CREATE_PED_OUTFIT_VARIANT,args...);
            },*cells);
            if(!raw || !task_.retain(*raw)) { uncertain_=true; r.stage=Stage::Failed; }
            return r;
        }
        r.stage=task_.inspect(r.created);
        if (r.stage!=Stage::Completed || r.created==Ref{}) return r;
        Seen seen{};
        if (!classify(inv_,r.created,seen)) { r.stage=Stage::Pending; return r; }
        if (!seen.female || seen.model!=req_.model) { r.stage=Stage::Failed; return r; }
        const auto pos=inv_.try_call<vise::Vec3>(nid::Coords,handleOf(r.created),false);
        if (!pos || !context_.plausible(pos->x,pos->y,pos->z)) { r.stage=Stage::Pending; return r; }
        Contact c{};
        c.ref=r.created;
        c.model=seen.model;
        c.persisted=false;
        r.key=capture_.sample(inv_,c);
        if (!r.key.valid()) { r.stage=Stage::Pending; return r; }
        r.inspected=c.ref;
        r.model=c.model;
        return r;
    }
    Cleanup close(Word task, Word token) override { return release(task,token,true); }
    Cleanup checkCleanup(Word task, Word token) override { return release(task,token,false); }
};
}
