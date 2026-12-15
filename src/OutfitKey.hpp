#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace sc {
// GTA VI 1.0.2.1. Order is the original byte order, not a decimal hash.
struct OutfitKey {
    std::array<std::uint8_t, 12> bytes{};
    bool operator==(const OutfitKey&) const = default;
    std::uint32_t table() const {
        return bytes[4] | (std::uint32_t(bytes[5]) << 8) | (std::uint32_t(bytes[6]) << 16) |
               (std::uint32_t(bytes[7]) << 24);
    }
    bool valid() const { return table() != 0 && table() != UINT32_MAX; }
    std::string hex() const {
        if (!valid()) return {};
        constexpr char alphabet[] = "0123456789abcdef";
        std::string text;
        for (auto v : bytes) {
            text += alphabet[v >> 4];
            text += alphabet[v & 15];
        }
        return text;
    }
    static std::optional<OutfitKey> parse(std::string_view text) {
        if (text.size() != 24) return {};
        OutfitKey k;
        for (std::size_t i = 0; i < k.bytes.size(); ++i) {
            const char* p = text.data() + i * 2;
            auto r = std::from_chars(p, p + 2, k.bytes[i], 16);
            if (r.ec != std::errc{} || r.ptr != p + 2) return {};
        }
        if (!k.valid()) return {};
        return k;
    }
};
}
