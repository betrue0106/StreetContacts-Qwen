#pragma once
#include <vise.hpp>
#include <vise_natives.hpp>
#include <cstdint>
#include <string_view>

namespace sc::lot0 {
struct Entry {
    const char* name;
    std::uint64_t expected;
};
inline constexpr Entry catalog[] = {
    {"ENTITY::DOES_ENTITY_EXIST", vise::natives::ENTITY::DOES_ENTITY_EXIST},
    {"ENTITY::GET_ENTITY_MODEL", vise::natives::ENTITY::GET_ENTITY_MODEL},
    {"ENTITY::IS_ENTITY_A_MISSION_ENTITY", vise::natives::ENTITY::IS_ENTITY_A_MISSION_ENTITY},
    {"ENTITY::IS_ENTITY_DEAD", vise::natives::ENTITY::IS_ENTITY_DEAD},
    {"ENTITY::SET_ENTITY_AS_MISSION_ENTITY", vise::natives::ENTITY::SET_ENTITY_AS_MISSION_ENTITY},
    {"ENTITY::SET_PED_AS_NO_LONGER_NEEDED", vise::natives::ENTITY::SET_PED_AS_NO_LONGER_NEEDED},
    {"ENTITY::_GET_ENTITY_APPEARANCE_HASH", vise::natives::ENTITY::_GET_ENTITY_APPEARANCE_HASH},
    {"TASK::TASK_GO_TO_ENTITY", vise::natives::TASK::TASK_GO_TO_ENTITY},
    {"TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY", vise::natives::TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY},
    {"TASK::TASK_FOLLOW_NAV_MESH_TO_COORD", vise::natives::TASK::TASK_FOLLOW_NAV_MESH_TO_COORD},
    {"TASK::TASK_STAND_STILL", vise::natives::TASK::TASK_STAND_STILL},
    {"TASK::CLEAR_PED_TASKS", vise::natives::TASK::CLEAR_PED_TASKS},
    {"TASK::GET_SCRIPT_TASK_STATUS", vise::natives::TASK::GET_SCRIPT_TASK_STATUS},
    {"MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION",
     vise::natives::MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION},
    {"MISC::_FORCE_APPLY_OUTFIT_FROM_COLLECTION_TO_PED",
     vise::natives::MISC::_FORCE_APPLY_OUTFIT_FROM_COLLECTION_TO_PED},
    {"DLC::GET_IS_LOADING_SCREEN_ACTIVE", vise::natives::DLC::GET_IS_LOADING_SCREEN_ACTIVE},
    {"ANIMSCENE::_IS_CUTSCENE_PLAYING", vise::natives::ANIMSCENE::_IS_CUTSCENE_PLAYING},
    {"STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS", vise::natives::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS},
    {"VISE::_CREATE_PED", 0},  // Extension sans constante locale. Ne jamais l'invoquer ici.
};

// Une fois dans la fibre. La resolution d'un nom ne valide ni la signature ni le comportement.
template <class Log>
void diagnose(const vise::Host& host, Log log) {
    const auto* api = host.get();
    if (!api || api->size < offsetof(vise_host_api_v1, ctx) || api->abi_major != VISE_ABI_MAJOR) {
        log(VISE_LOG_WARN, "[Lot0] ABI incompatible ou table incomplete");
        return;
    }
    log(VISE_LOG_INFO, "[Lot0] ABI SDK=%d.%d hote=%u.%u cible SDK=%s version runtime=non determinee", VISE_ABI_MAJOR,
        VISE_ABI_MINOR, unsigned(api->abi_major), unsigned(api->abi_minor), vise::natives::kBuild);
    if (api->abi_minor >= 2) {
        vise_target_image_info_v1 info{};
        info.size = sizeof(info);
        const auto status = host.target_image(&info);
        if (status == VISE_OK && info.build.data && info.build.len && info.build.len <= 96) {
            const std::string_view build(info.build.data, info.build.len);
            const bool same = build == vise::natives::kBuild;
            log(same ? VISE_LOG_INFO : VISE_LOG_WARN, "[Lot0] jeu=%.*s comparaison SDK=%s", int(build.size()),
                build.data(), same ? "identique" : "different");
        } else {
            log(VISE_LOG_WARN, "[Lot0] build jeu inconnu (statut %d)", int(status));
        }
    } else {
        log(VISE_LOG_WARN, "[Lot0] target_image indisponible");
    }
    if (api->abi_minor < 1) {
        log(VISE_LOG_WARN, "[Lot0] resolution indisponible");
        return;
    }
    unsigned matched = 0, different = 0, unresolved = 0;
    for (const auto& entry : catalog) {
        std::uint64_t hash = 0;
        const auto status = host.resolve_native_name(entry.name, &hash);
        if (status != VISE_OK || !hash) {
            if (entry.expected) ++unresolved;
            log(VISE_LOG_WARN, "[Lot0] %s non resolu (statut %d)", entry.name, int(status));
        } else if (!entry.expected) {
            log(VISE_LOG_INFO, "[Lot0] %s resolu sans reference SDK", entry.name);
        } else if (hash != entry.expected) {
            ++different;
            log(VISE_LOG_WARN, "[Lot0] %s identifiant different du SDK", entry.name);
        } else {
            ++matched;
        }
    }
    log(VISE_LOG_INFO,
        "[Lot0] catalogue hors extension : concordants=%u differents=%u non resolus=%u. Aucune native executee par la "
        "sonde.",
        matched, different, unresolved);
}
}  // namespace sc::lot0