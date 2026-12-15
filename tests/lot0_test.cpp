#include "../src/probe/CompanionProbe.hpp"
#include <cstdio>
#include <string>
#include <cstdlib>

static unsigned calls, images;
static bool mixed;
static std::string journal;
static void check(bool ok) {
    if (!ok) {
        std::fputs(journal.c_str(), stderr);
        std::exit(1);
    }
}
static vise_status_t VISE_CALL image(void*, vise_target_image_info_v1* info) {
    ++images;
    check(info->size == sizeof(*info));
    info->build = mixed ? vise_str_view_t{"other", 5} : vise_str_view_t{"1.0.2.1!", 7};
    return VISE_OK;
}
static vise_status_t VISE_CALL resolve(void*, vise_str_view_t name, uint64_t* out) {
    ++calls;
    for (const auto& entry : sc::lot0::catalog) {
        if (std::string_view(name.data, name.len) != entry.name) continue;
        *out = entry.expected ? entry.expected : 1;
        if (mixed && calls == 1) *out ^= 1;
        if (mixed && calls == 2) *out = 0;
        if (mixed && calls == 3) return VISE_ERR_UNAVAILABLE;
        return VISE_OK;
    }
    return VISE_ERR_UNAVAILABLE;
}
static void run(const vise_host_api_v1& table) {
    journal.clear();
    calls = images = 0;
    sc::lot0::diagnose(vise::Host(&table), [](vise_log_level_t, const char* format, auto... args) {
        char line[512]{};
        std::snprintf(line, sizeof(line), format, args...);
        journal += line;
        journal += "\n";
    });
}
static bool contains(const char* s) { return journal.find(s) != std::string::npos; }
int main() {
    vise_host_api_v1 t{};
    t.size = sizeof(t);
    t.abi_major = VISE_ABI_MAJOR;
    t.abi_minor = VISE_ABI_MINOR;
    t.resolve_native_name = resolve;
    t.target_image = image;
    run(t);
    check(calls == 19 && images == 1 && contains("SDK=identique") && contains("concordants=18") &&
          contains("VISE::_CREATE_PED resolu"));
    mixed = true;
    run(t);
    check(contains("SDK=different") && contains("concordants=15 differents=1 non resolus=2"));
    t.size = offsetof(vise_host_api_v1, resolve_native_name);
    run(t);
    check(!calls && !images);
    t.size = sizeof(t);
    t.abi_minor = 0;
    run(t);
    check(!calls && !images);
    t.abi_minor = VISE_ABI_MINOR;
    t.target_image = nullptr;
    t.resolve_native_name = nullptr;
    run(t);
    check(!calls && !images && contains("non resolus=18"));
    ++t.abi_major;
    run(t);
    check(contains("ABI incompatible"));
    std::puts("Lot0 OK");
}
