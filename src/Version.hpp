#pragma once
// Version unique du mod : la seule ligne a changer a chaque version.
// Le plugin (fill_info, journaux) et les tests la lisent ici ; CMakeLists.txt la relit aussi.
namespace sc {
inline constexpr const char* kVersion = "5.4.1";
inline constexpr const char* kLogTag = "[StreetContacts] ";
}  // namespace sc
