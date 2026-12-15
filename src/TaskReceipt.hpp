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
// Retain the first stable terminal result until the holder is released.
// A changed terminal result is ambiguous even if both reads now agree.
struct Terminal {
    std::optional<Snapshot> first;
    bool conflict=false, released=false;
    template<class Read> Stage inspect(Read read, Word owner, std::uint32_t h, Ref& out) {
        out={};
        if (conflict || released) return Stage::Failed;
        const auto a=snapshot(read,owner,h);
        if (!a || a!=snapshot(read,owner,h)) return Stage::Pending;
        if (first && *first!=*a) {
            conflict=true;
            return Stage::Failed;
        }
        first=a;
        if (a->status!=5 || a->error || a->entity==Ref{}) return Stage::Failed;
        out=a->entity;
        return Stage::Completed;
    }
    template<class Read,class Release>
    Cleanup finish(Read read,Word owner,std::uint32_t h,Ref& out,Release release) {
        if (released) { out={}; return Cleanup::Complete; }
        const auto stage=inspect(read,owner,h,out);
        if (stage==Stage::Pending) return Cleanup::Pending;
        if (conflict || !release()) {
            conflict=true;
            out={};
            return Cleanup::Failed;
        }
        released=true;
        return Cleanup::Complete;
    }
};
template<class Read> inline Stage resolve(Read read, Word owner, std::uint32_t h, Ref& out) {
    return Terminal{}.inspect(read,owner,h,out);
}
}
