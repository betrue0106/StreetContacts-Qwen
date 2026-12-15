#pragma once
#include "Recreation.hpp"
#include <bit>
#include <cmath>

namespace sc::recreate {
// Layout for 1.0.2.1, VISE ped_spawn.cpp production path and
// ViceNET 06eac589 vhsStart (MIT, LICENSE-ViceNET.txt).
struct Placement { float x,y,z,heading; };
// Only corroborates the exact task result. Never search for a nearby ped.
struct SpawnContext {
    Ref player{};
    Placement point{};
    bool samePlayer(Ref current) const {
        return player!=Ref{} && current==player;
    }
    bool plausible(float x,float y,float z) const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
            std::hypot(x-point.x,y-point.y)<=2.f && std::abs(z-point.z)<=1.5f;
    }
};
// Only the post-creation checks use this shorter deadline. The global
// 15-second deadline still bounds model loading and the async task.
struct VerificationWindow {
    std::optional<Word> first;
    bool open(Word now) {
        if(!first) first=now;
        return now>=*first && now-*first<2000;
    }
};
using Packet = std::array<Word,14>;
inline std::optional<Packet> packet(const Request& req, Placement p, std::uint32_t programToken) {
    if (!programToken || !req.token || !req.model || !req.key.valid() ||
        !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
        !std::isfinite(p.heading)) return {};
    auto bits=[](float f)->Word { return std::bit_cast<std::uint32_t>(f); };
    Packet cells{req.model,bits(p.x)|(bits(p.y)<<32),bits(p.z),bits(p.heading),
                 1,0,1,0,0,0,1,0,0,programToken};
    for (unsigned i=0;i<12;++i)
        cells[8+i/8] |= Word(req.key.bytes[i]) << (8*(i%8));
    return cells;
}
}
