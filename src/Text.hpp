#pragma once
// Conversion UTF-8 -> UTF-16 unique (textes GDI+, chemins Windows). Octets invalides -> U+FFFD.
#include <windows.h>
#include <string>
namespace sc {
inline std::wstring utf16(const std::string& u8) {
    if (u8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), int(u8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), int(u8.size()), w.data(), n);
    return w;
}
}  // namespace sc
