#pragma once
#include "PhotoVise.hpp"
#include <vise_natives.hpp>
#include <optional>
namespace sc::placement {
namespace sn=vise::natives;
inline std::optional<vise::Vec3> find(const Inv& inv, vise::NativeHandle player, vise::Vec3 pos,
                                      float radius, const vise::NativeHandle* ped=nullptr) {
        for(auto offset : {vise::Vec3{0,-radius,0},vise::Vec3{0,radius,0},vise::Vec3{-radius,0,0},vise::Vec3{radius,0,0}}) {
            vise::Vec3 nearPoint{pos.x+offset.x,pos.y+offset.y,pos.z};
            alignas(16) float out[16]{NAN,NAN,NAN,NAN,NAN};
            if(!inv.try_call<bool>(sn::PATH::GET_SAFE_COORD_FOR_PED,nearPoint,true,out+0,0).value_or(false)) continue;
            const vise::Vec3 v{out[0],out[1],out[2]};
            if(!finite3(v) || std::abs(v.z-pos.z)>1.5f ||
               std::hypot(v.x-nearPoint.x,v.y-nearPoint.y)>1.5f ||
               inv.try_call<bool>(sn::CAMERA::IS_SPHERE_VISIBLE,v,1.8f).value_or(true) ||
               inv.try_call<bool>(sn::MISC::IS_POSITION_OCCUPIED,v,1.2f,false,true,true,false,false,player,false).value_or(true)) continue;
            if (ped && !inv.try_call<bool>(sn::PATH::IS_NAVMESH_LOADED_IN_AREA,v,*ped).value_or(false)) continue;
            return v;
        }
        return {};
    }
}
