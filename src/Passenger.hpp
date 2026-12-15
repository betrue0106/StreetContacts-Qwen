#pragma once
#include "PhotoVise.hpp"
#include <vise_natives.hpp>

namespace sc::companion {
namespace car = vise::natives;
// VISE 1.0.2.1 signatures checked against ViceNET 06eac589, natives.h.
// Only an acknowledged passenger seat can authorize an exit.
inline bool vehicleSupported(const vise::Host& host) {
    auto has=[&](const char* name,Word expected) {
        Word actual{};
        return host.resolve_native_name(name,&actual)==VISE_OK && actual==expected;
    };
#define SC_VEH(n) has(#n,car::n)
    return SC_VEH(PED::GET_VEHICLE_PED_IS_USING) && SC_VEH(PED::IS_PED_GETTING_INTO_A_VEHICLE) &&
        SC_VEH(VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS) && SC_VEH(VEHICLE::IS_VEHICLE_SEAT_FREE) &&
        SC_VEH(VEHICLE::GET_PED_IN_VEHICLE_SEAT) && SC_VEH(VEHICLE::IS_VEHICLE_DRIVEABLE) &&
        SC_VEH(VEHICLE::GET_VEHICLE_CLASS) && SC_VEH(VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS) &&
        SC_VEH(ENTITY::GET_ENTITY_SPEED) && SC_VEH(TASK::TASK_ENTER_VEHICLE) &&
        SC_VEH(TASK::TASK_LEAVE_ANY_VEHICLE) && SC_VEH(PED::IS_PED_ON_FOOT);
#undef SC_VEH
}
class Passenger {
    using H=vise::NativeHandle;
    enum class State { Foot, Boarding, Riding, Exiting };
    State state=State::Foot;
    H vehicle{};
    int seat=-1;
    Word since{},retry{};
    unsigned attempts=0;
    static bool same(H a,H b) { return a.valid() && a.lo==b.lo && a.hi==b.hi; }
    static bool stopped(const Inv& inv,H v) {
        const auto speed=inv.try_call<float>(car::ENTITY::GET_ENTITY_SPEED,v);
        return speed && *speed>=0.f && *speed<=0.35f;
    }
    static bool free(const Inv& inv,H v,int s) {
        if(!inv.try_call<bool>(car::VEHICLE::IS_VEHICLE_SEAT_FREE,v,s).value_or(false)) return false;
        const auto occupant=inv.try_call<H>(car::VEHICLE::GET_PED_IN_VEHICLE_SEAT,v,s);
        return occupant && !occupant->valid();
    }
public:
    enum class Result { Walk, Pause, Travel, Stop };
    bool boarding() const { return state==State::Boarding; }
    bool stopApproach(const Inv& inv,H ped) const {
        // Never interrupt a door animation or order someone out of a moving car.
        if(!boarding() || inv.try_call<bool>(car::PED::IS_PED_IN_ANY_VEHICLE,ped,false,false,false).value_or(true) ||
           askBool(inv,car::PED::IS_PED_ON_FOOT,ped)!=1 ||
           askBool(inv,car::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped)!=0) return false;
        return inv.invoke_void(car::TASK::TASK_STAND_STILL,ped,750);
    }
    bool riding() const { return state==State::Riding; }
    Result update(const Inv& inv,H player,H ped,Word now) {
        const auto inside=[&](H h){return inv.try_call<bool>(car::PED::IS_PED_IN_ANY_VEHICLE,h,false,false,false);};
        const auto usingCar=[&](H h){return inv.try_call<H>(car::PED::GET_VEHICLE_PED_IS_USING,h,false).value_or(H{});};
        const auto a=inside(player),b=inside(ped);
        if(!a || !b) return Result::Pause;
        const H current=*a ? usingCar(player) : H{};
        if(*a && !current.valid()) return Result::Pause;
        if(*b) {
            if(state==State::Foot) return Result::Stop;
            const auto actual=usingCar(ped);
            if(!actual.valid() || askBool(inv,nid::Exists,actual)!=1) return Result::Pause;
            if(!same(actual,vehicle)) return Result::Stop;
            if(state==State::Exiting) return now>=since && now-since<10000 ? Result::Travel : Result::Stop;
            const auto occupied=inv.try_call<H>(car::VEHICLE::GET_PED_IN_VEHICLE_SEAT,vehicle,seat);
            if(!occupied || !same(*occupied,ped)) return Result::Pause;
            state=State::Riding;
            attempts=0;
            if(same(current,vehicle)) return Result::Travel;
            if(!*a && askBool(inv,car::PED::IS_PED_ON_FOOT,player)!=1) return Result::Pause;
            if(!stopped(inv,vehicle)) return Result::Pause;
            if(!same(usingCar(ped),vehicle) || !stopped(inv,vehicle)) return Result::Pause;
            if(!inv.invoke_void(car::TASK::TASK_LEAVE_ANY_VEHICLE,ped,0,0)) return Result::Stop;
            state=State::Exiting;
            since=now;
            return Result::Travel;
        }
        if(state==State::Boarding) {
            bool cancel=now<since || now-since>=12000 || !same(current,vehicle);
            if(!cancel) {
                if(askBool(inv,nid::Exists,vehicle)!=1) return Result::Pause;
                const auto occupant=inv.try_call<H>(car::VEHICLE::GET_PED_IN_VEHICLE_SEAT,vehicle,seat);
                cancel=!occupant || (occupant->valid() && !same(*occupant,ped)) || !stopped(inv,vehicle);
            }
            if(cancel) {
                if(askBool(inv,car::PED::IS_PED_ON_FOOT,ped)!=1 ||
                   askBool(inv,car::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped)!=0) return Result::Pause;
                if(!inv.invoke_void(car::TASK::TASK_STAND_STILL,ped,750)) return Result::Stop;
                state=State::Foot;
                retry=now+3000;
            } else return Result::Travel;
        }
        if(state!=State::Foot) {
            if(askBool(inv,car::PED::IS_PED_ON_FOOT,ped)!=1) return Result::Pause;
            state=State::Foot;
            retry=now+1000;
        }
        if(!*a) { attempts=0; retry=0; return Result::Walk; }
        if(attempts>=2 && same(current,vehicle)) return Result::Pause;
        if(now<retry || askBool(inv,nid::Exists,current)!=1 || !stopped(inv,current) ||
           askBool(inv,car::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped)!=0 ||
           askBool(inv,car::PED::IS_PED_ON_FOOT,ped)!=1) return Result::Pause;
        const int cls=inv.try_call<int>(car::VEHICLE::GET_VEHICLE_CLASS,current).value_or(-1);
        const int lock=inv.try_call<int>(car::VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS,current).value_or(-1);
        if(cls<0 || cls>12 || cls==8 || (lock!=0 && lock!=1) ||
           !inv.try_call<bool>(car::VEHICLE::IS_VEHICLE_DRIVEABLE,current,false,false).value_or(false)) return Result::Pause;
        const auto pos=inv.try_call<vise::Vec3>(nid::Coords,current,false);
        const auto at=inv.try_call<vise::Vec3>(nid::Coords,ped,false);
        if(!pos || !at || !finite3(*pos) || !finite3(*at) || std::abs(pos->z-at->z)>2.f ||
           std::hypot(pos->x-at->x,pos->y-at->y)>15.f) return Result::Pause;
        const int count=inv.try_call<int>(car::VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS,current).value_or(0);
        if(count<1 || count>15) return Result::Pause;
        retry=now+1000;
        for(int i=0;i<count;++i) {
            if(!free(inv,current,i)) continue;
            if(!same(current,usingCar(player)) || !stopped(inv,current) || !free(inv,current,i)) return Result::Pause;
            if(!inv.invoke_void(car::TASK::TASK_ENTER_VEHICLE,ped,current,-1,i,1.4f,1)) return Result::Stop;
            if(!same(current,vehicle)) attempts=0;
            ++attempts;
            state=State::Boarding;
            vehicle=current;
            seat=i;
            since=now;
            return Result::Travel;
        }
        return Result::Pause;
    }
};
}
