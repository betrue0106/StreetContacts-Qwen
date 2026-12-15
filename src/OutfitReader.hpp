#pragma once
// Read-only outfit decoder. Layout based on ViceNET 06eac589, MIT (LICENSE-ViceNET.txt).
#include "OutfitKey.hpp"
#include <cstddef>

namespace sc::outfit {
// Reader must refuse any incomplete read. Nothing retained points into the game.
template<class Read>
OutfitKey decode(Read read, std::uint64_t record, std::uint64_t entity) {
    using U = std::uint64_t;
    U archetype{}, indexTable{}, storage{};
    std::uint32_t slot{}, width{}, table{};
    if (!entity || !record || !read(entity,0x9c,slot) || ((slot >> 17) & 31u) != 3 ||
        !read(entity,0x20,archetype) || !read(archetype,0x21c,table) || !table ||
        !read(record,0x14,width) || width < 8 || width >= 4096 ||
        !read(record,0x20,indexTable) || !read(record,0x30,storage)) return {};
    const U row = U(slot & 0x1ffffu) * width + 7;
    OutfitKey result;
    for (U element : {2u,4u}) {
        std::uint32_t index{};
        if (element == 2) {
            std::uint16_t narrowIndex{};
            if (!read(indexTable,row * element,narrowIndex) || narrowIndex == UINT16_MAX) continue;
            index = narrowIndex;
        } else if (!read(indexTable,row * element,index) || index == UINT32_MAX) continue;
        for (U size : {16u,24u,32u}) {
            U pool{}, link{};
            std::uint32_t stride{};
            if (!read(storage,7 * size,pool) || !read(storage,7 * size + 8,stride) ||
                stride < 0x160 || stride > 65536 || !read(pool,U(index)*stride + 0x158,link)) continue;
            for (int indirect = 0; indirect < 2; ++indirect) {
                U data = link;
                if (indirect && !read(link,0,data)) continue;
                OutfitKey k;
                if (!read(data,0x3e0,k.bytes) || !k.valid() || k.table()!=table) continue;
                if (result.valid() && result != k) return {};
                result = k;
            }
        }
    }
    return result;
}
}  // namespace sc::outfit

