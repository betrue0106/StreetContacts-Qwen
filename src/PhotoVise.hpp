#pragma once
// detection photo (validee en jeu), portee sur VISE.
// LECTURE SEULE : memes 13 natives, memes arguments (Entity = 2 cellules, tampon de sortie 64 o aligne).
#include <vise_game.hpp>
#include "probe/TargetProbe.hpp"
#include "probe/Watch.hpp"
#include <cmath>
#include <cstdint>
namespace sc {
namespace nid {
constexpr std::uint64_t PlayerPed = 0x6471F11FF69D8A77ull;    // PLAYER_PED_ID
constexpr std::uint64_t PlayerIndex = 0x26A8372BB81C7A4Full;  // GET_PLAYER_INDEX
constexpr std::uint64_t FreeAim = 0xF47CF152597E83EEull;      // GET_ENTITY_PLAYER_IS_FREE_AIMING_AT (int, Any*)
constexpr std::uint64_t Exists = 0xD1F0E9882BD42914ull;       // DOES_ENTITY_EXIST
constexpr std::uint64_t IsPed = 0xD225B15A307E896Eull;        // IS_ENTITY_A_PED
constexpr std::uint64_t IsDead = 0x18AFB44582A4E077ull;       // IS_ENTITY_DEAD
constexpr std::uint64_t IsHuman = 0x566D8862467FF9E2ull;      // IS_PED_HUMAN
constexpr std::uint64_t IsPlayer = 0x73934974EDACB3CBull;     // IS_PED_A_PLAYER
constexpr std::uint64_t IsMale = 0x8B7745B99260A055ull;       // IS_PED_MALE
constexpr std::uint64_t Model = 0x6DEF2C9A2589560Cull;        // GET_ENTITY_MODEL
constexpr std::uint64_t Coords = 0x6C660BB25792A0F9ull;       // GET_ENTITY_COORDS (Entity, BOOL)
constexpr std::uint64_t LocalPhotos = 0x84E2FFF3873A9475ull;  // _GET_CURRENT_NUMBER_OF_LOCAL_PHOTOS
constexpr std::uint64_t PhoneTask = 0x7D0DA88AD501AD08ull;    // IS_PED_RUNNING_MOBILE_PHONE_TASK (Entity, BOOL)
}  // namespace nid
using Inv = vise::game::NativeInvoker;
inline vise::NativeHandle handleOf(const Ref& r) { return vise::NativeHandle{r.a, r.b}; }

// 1 / 0, ou -1 si l'appel n'a pas pu se faire (rien n'est alors suppose).
inline int askBool(const Inv& inv, std::uint64_t id, const vise::NativeHandle& e) {
    const auto v = inv.try_call<bool>(id, e);
    return v ? (*v ? 1 : 0) : -1;
}
inline bool finite3(const vise::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
inline vise::NativeHandle me(const Inv& inv) { return inv.call<vise::NativeHandle>(nid::PlayerPed); }

// Lecture "visee" : la cible au centre de l'ecran, tampon controle (rien au-dela des 16 premiers octets).
inline Result aimRead(const Inv& inv) {
    const vise::NativeHandle player = me(inv);
    if (!player.valid()) return {};
    const auto index = inv.try_call<std::int32_t>(nid::PlayerIndex);
    if (!index || *index < 0) return {};
    Output out{};
    const auto ok = inv.try_call<bool>(nid::FreeAim, *index, out.cells.data());
    if (!ok) return {};
    return out.decode(*ok, Ref{player.lo, player.hi});
}

// 1 = femme ou homme humain non joueur, vivant (out rempli) ; 0 = autre chose (objet, animal, joueur...).
inline int classify(const Inv& inv, const Ref& r, Seen& out) {
    const vise::NativeHandle e = handleOf(r);
    if (askBool(inv, nid::Exists, e) != 1 || askBool(inv, nid::IsPed, e) != 1) return 0;
    if (askBool(inv, nid::IsHuman, e) != 1 || askBool(inv, nid::IsPlayer, e) != 0 || askBool(inv, nid::IsDead, e) != 0)
        return 0;
    const int male = askBool(inv, nid::IsMale, e);
    if (male < 0) return 0;
    const auto model = inv.try_call<std::uint64_t>(nid::Model, e);
    if (!model || !*model) return 0;
    out = Seen{r, *model, male == 0};
    return 1;
}

inline double distanceTo(const Inv& inv, const Ref& r) {
    const vise::NativeHandle p = me(inv), e = handleOf(r);
    if (!p.valid() || askBool(inv, nid::Exists, e) != 1) return -1.0;
    const auto t = inv.try_call<vise::Vec3>(nid::Coords, e, false), q = inv.try_call<vise::Vec3>(nid::Coords, p, false);
    if (!t || !q || !finite3(*t) || !finite3(*q)) return -1.0;
    const double dx = double(t->x) - q->x, dy = double(t->y) - q->y, dz = double(t->z) - q->z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Toutes les 500 ms : nombre de photos et telephone sorti. tick() = true quand une photo vient d'etre comptee.
struct PhotoWatch {
    Every every{500};
    Watched photos, phone;
    bool phoneOut() const { return phone.known() && phone.value() == 1; }
    bool tick(const Inv& inv, Ms now) {
        if (!every.due(now)) return false;
        long long prev = 0;
        bool fresh = false;
        if (const auto n = inv.try_call<std::int32_t>(nid::LocalPhotos)) {
            const bool first = !photos.known();
            if (photos.update(*n, prev)) fresh = !first && *n > prev;
        }
        const vise::NativeHandle p = me(inv);
        if (p.valid())
            if (const auto t = inv.try_call<bool>(nid::PhoneTask, p, false)) phone.update(*t ? 1 : 0, prev);
        return fresh;
    }
};
}  // namespace sc
