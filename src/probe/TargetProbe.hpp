#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace sc {
using Word = std::uint64_t;
struct Ref {
    Word a, b;
    bool operator==(const Ref& other) const { return a == other.a && b == other.b; }
};
using Result = std::optional<Ref>;
struct alignas(16) Output {
    std::array<Word, 8> cells{};
    Result decode(bool ok, Ref player) const {
        // Reject unexpected nonzero data. This does not bound native writes.
        if (!ok || !(player.a || player.b) || !(cells[0] || cells[1])) return {};
        for (unsigned i = 2; i < 8; i++)
            if (cells[i]) return {};
        Ref r{cells[0], cells[1]};
        if (r == player) return {};
        return r;
    }
};
static_assert(sizeof(Output) == 64);
}  // namespace sc
