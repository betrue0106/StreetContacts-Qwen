#pragma once
#include "OutfitReader.hpp"
#include "AppearanceVise.hpp"
#include <windows.h>
#include <cstring>

namespace sc::outfit {
// Only the matched local game image, on the VISE script fiber. No writes, hooks or scans.
// Build signatures from ViceNET 06eac589 (MIT, LICENSE-ViceNET.txt).
class Capture {
    Word base_ = 0;
public:
    Word verifiedBase() const { return base_; }
    struct Read {
        template<class T>
        bool operator()(Word base, Word offset, T& out) const {
            constexpr Word top = 0x7fffffffffffULL;
            if (base < 65536 || base > top - sizeof(T) || offset > top - sizeof(T) - base) return false;
            SIZE_T received = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(base + offset),
                                     &out, sizeof(T), &received) && received == sizeof(T);
        }
    };
private:
    static Word entityFor(Word base, const Ref& ref) noexcept {
        using Lookup = Word (*)(const Word*);
        alignas(16) Word pair[]{ref.a,ref.b};
        __try {
            return reinterpret_cast<Lookup>(base + 0x350170)(pair);
        } __except(EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }
public:
    bool enable(const vise::Host& host) {
        base_ = 0;
        vise_target_image_info_v1 info{};
        info.size = sizeof(info);
        if (host.target_image(&info) != VISE_OK || info.build.len != 7 || !info.build.data ||
            std::string_view(info.build.data,7) != "1.0.2.1" || info.coff_timestamp != 0x6AF783D4u ||
            info.image_size != 184995840 || !info.base_address) return false;
        constexpr std::array<unsigned char,24> lookup{0x56,0x48,0x83,0xec,0x20,0xe8,0x56,0x71,0x0e,0x00,0x48,0x85,
            0xc0,0x74,0x1e,0x48,0x89,0xc6,0x48,0x8b,0x00,0xba,0x14,0x96};
        constexpr std::array<unsigned char,24> ped{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x06,0x00,
            0x75,0x3a,0x81,0xe1,0xff,0xff,0x01,0x00,0x0f,0xaf,0x0d,0x91};
        std::array<unsigned char,24> bytes{};
        std::int32_t displacement{};
        const auto base = info.base_address;
        if (!Read{}(base,0x350170,bytes) || bytes != lookup ||
            !Read{}(base,0x4eda820,bytes) || bytes != ped ||
            !Read{}(base,0x4eda820 + 23,displacement) ||
            0x4eda820LL + 27 + displacement != 0xabbeeb8LL + 0x14) return false;
        base_ = base;
        return true;
    }
    OutfitKey sample(const Inv& inv, const Contact& c) const {
        if (!base_ || c.persisted || !c.model || !(c.ref.a || c.ref.b)) return {};
        Seen who{};
        if (!classify(inv,c.ref,who) || !who.female || who.model != c.model) return {};
        const auto d = distanceTo(inv,c.ref);
        if (!std::isfinite(d) || d < 0 || d > 8) return {};
        const Word ent = entityFor(base_,c.ref);
        const auto key = decode(Read{},base_ + 0xabbeeb8,ent);
        if (!key.valid() || entityFor(base_,c.ref)!=ent ||
            decode(Read{},base_ + 0xabbeeb8,ent) != key) return {};
        return key;
    }
};
}
