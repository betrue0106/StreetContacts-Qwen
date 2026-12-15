#pragma once
#include "App.hpp"
#include "PhotoVise.hpp"
#include <vise_natives.hpp>

namespace sc {
// Input is a mask: only re-read fields that were available at capture.
// The equipped outfit hash is not a preset identifier or a full outfit key.
inline Appearance readAppearance(const Inv& inv, Ref ref, Appearance mask) {
    const auto entity = handleOf(ref);
    auto sample = [&](Word hash) {
        const auto n = inv.try_call<std::uint32_t>(hash, entity).value_or(0);
        return n == UINT32_MAX ? 0u : n;
    };
    return {mask.outfit ? sample(vise::natives::PED::_GET_EQUIPPED_OUTFIT_FOR_PED) : 0u,
            mask.visual ? sample(vise::natives::ENTITY::_GET_ENTITY_APPEARANCE_HASH) : 0u};
}

// Called once on the script fiber after the photo has been confirmed.
// No native handles, addresses or names are persisted in the appearance field.
inline Appearance captureAppearance(const vise::Host& host, const Inv& inv, const Contact& c) {
    if (c.persisted || !c.model || !(c.ref.a || c.ref.b) || !inv.ready()) return {};
    vise_target_image_info_v1 info{};
    info.size = sizeof(info);
    if (host.target_image(&info) != VISE_OK || !info.build.data || info.build.len != 7 ||
        std::string_view(info.build.data, info.build.len) != "1.0.2.1") return {};
    Seen who{};
    if (!classify(inv, c.ref, who) || !who.female || who.model != c.model) return {};
    const double d = distanceTo(inv, c.ref);
    if (!std::isfinite(d) || d < 0 || d > 8) return {};
    const auto known = [&](const char* name, Word expected) -> std::uint32_t {
        Word actual{};
        return host.resolve_native_name(name, &actual) == VISE_OK && actual == expected ? 1u : 0u;
    };
    const Appearance mask{
        known("PED::_GET_EQUIPPED_OUTFIT_FOR_PED", vise::natives::PED::_GET_EQUIPPED_OUTFIT_FOR_PED),
        known("ENTITY::_GET_ENTITY_APPEARANCE_HASH", vise::natives::ENTITY::_GET_ENTITY_APPEARANCE_HASH)};
    return readAppearance(inv, c.ref, mask);
}
} // namespace sc
