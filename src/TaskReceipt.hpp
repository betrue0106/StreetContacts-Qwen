#pragma once
#include "Recreation.hpp"
namespace sc::recreate {
// Layout 1.0.2.1: VISE ped_task_finished and ViceNET vhsStep.
// Copy while pinned. Never expose a pointer to a movable object.
struct Snapshot {
    Word tag{}, status{}, error{};
    Ref entity{};
    bool operator==(const Snapshot&) const = default;
};
template<class Read> inline std::optional<Snapshot> snapshot(Read read, Word owner, std::uint32_t h) {
    std::uint32_t n{}, stride{}, i=(h>>4)&0xffffff;
    Word table{};
    Snapshot s{};
    if ((h&0x8000000fu)!=0x80000002u || !owner ||
        !read(owner,0x1610,table) || !table || !read(owner,0x1618,n) || n>65536 || i>=n ||
        !read(owner,0x161c,stride) || stride<8 || stride>4096 ||
        !read(table,i*stride,s.tag) || !(s.tag>>56)) return {};
    Word p=s.tag&0x00ffffffffffffffULL;
    if (!p || !read(p,16,s.status)) return {};
    s.status=(s.status>>16)&255;
    if (s.status<5) return {};
    if (s.status==5 && (!read(p,32,s.error) || (!s.error &&
        (!read(p,40,s.entity.a) || !read(p,48,s.entity.b))))) return {};
    return s;
}
template<class Read> inline Stage resolve(Read read, Word owner, std::uint32_t h, Ref& out) {
    out={};
    const auto a=snapshot(read,owner,h);
    if (!a || a!=snapshot(read,owner,h)) return Stage::Pending;
    if (a->status!=5 || a->error || a->entity==Ref{}) return Stage::Failed;
    out=a->entity;
    return Stage::Completed;
}
}
