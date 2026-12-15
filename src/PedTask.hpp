#pragma once
#include "TaskReceipt.hpp"
#include "OutfitCapture.hpp"
#include <intrin.h>
#include <memory>
namespace sc::recreate {
// 1.0.2.1 only. ABI references: VISE core_dll.cpp, profiles/1.0.2.1.json,
// ViceNET 06eac589 (LICENSE-ViceNET.txt). No hooks or image writes.
class PedTask {
    outfit::Capture::Read read;
    Terminal terminal;
    Word base{}, owner{}, thread{}, block{};
    alignas(8) std::array<std::uint32_t,8> holder{};
    static constexpr Word pin=0x381a110, unpin=0x205d410;
    bool executable(Word addr) const {
        MEMORY_BASIC_INFORMATION m{};
        return base && addr>=base && addr-base<184995840 &&
            VirtualQuery(reinterpret_cast<void*>(addr),&m,sizeof m)==sizeof m &&
            m.State==MEM_COMMIT && !(m.Protect&PAGE_GUARD) &&
            (m.Protect&(PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
    }
    template<size_t N> bool match(Word off,const unsigned char (&bytes)[N]) const {
        unsigned char actual[N]{};
        return read(base,off,actual) && !std::memcmp(actual,bytes,N);
    }
    static Word program(Word fn,Word ctx) {
        __try { return reinterpret_cast<Word(*)(Word)>(fn)(ctx); }
        __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool call(Word off,Word task) {
        __try {
            reinterpret_cast<void(*)(void*,void*)>(base+off)(holder.data(),reinterpret_cast<void*>(task));
            return true;
        } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    int slot=-1;
    bool context(int i,bool bind) {
        Word b{},o{},t{},state{},vt{},fn{};
        std::uint32_t index{};
        if (!read(__readgsqword(0x58),8*i,b) || !read(b,0x1458,index) || index>=1024 ||
            !read(base,0xabc3c38+8*index,state) || state<65536 ||
            !read(b,0x1470,o) || o<65536 || !read(b,0x1478,t) || !read(t,0,vt) ||
            vt<base || vt-base>=184995840 || !read(vt,32,fn) || !executable(fn)) return false;
        if (!bind) return b==block && t==thread && owner==o;
        slot=i; block=b; owner=o; thread=t;
        return true;
    }
public:
    bool enable(const outfit::Capture& c) {
        base=c.verifiedBase();
        return executable(base+pin) && executable(base+unpin) &&
            match(pin,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x38,0x48,0x89,0xd7}) &&
            match(pin+64,{0x48,0x8b,0x98,0x78,0x14,0,0,0x48,0x85,0xdb,0x0f,0x94,0xc0,0x48,0x85,0xff}) &&
            match(unpin,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x83,0x39,0,0x48,0x89,0xce,0x0f,0x84,0xc4,0,0,0});
    }
    std::uint32_t token() {
        if (!base || holder[0]) return 0;
        int found=-1;
        for(int i=0;i<128;++i) if(context(i,true)) {
            if(found>=0) return 0;
            found=i;
        }
        Word vt{},fn{},table{};
        if(found<0 || !read(thread,0,vt) || !read(vt,32,fn) || !executable(fn)) return 0;
        Word prog=program(fn,thread);
        std::uint32_t count{};
        if(!read(prog,0x144,count) || count>64 || !read(prog,0x148,table)) return 0;
        struct Range { Word module,reserved; std::uint32_t first,end; };
        struct Record { Word prefix[2],hash,rest[14]; };
        static_assert(sizeof(Record)==136);
        using Batch=std::array<Record,64>;
        std::unique_ptr<Batch> storage(new(std::nothrow) Batch);
        if(!storage) return 0;
        auto& batch=*storage;
        unsigned budget=8192;
        for(unsigned i=0;i<count;++i) {
            Range r{};
            Word records{};
            if(!read(table,i*sizeof r,r) || r.end<=r.first || r.end-r.first>200000 ||
               !read(r.module,48,records)) continue;
            for(unsigned j=0;j<r.end-r.first;) {
                if(!budget--) return 0;
                unsigned n=r.end-r.first-j;
                if(n>=64) {
                    if(!read(records,j*sizeof(Record),batch)) break;
                    n=64;
                } else {
                    if(!read(records,j*sizeof(Record),batch[0])) break;
                    n=1;
                }
                for(unsigned k=0;k<n;++k)
                    if(batch[k].hash==0x50c400f33d4a0d55ULL && context(slot,false))
                        return r.first+j+k;
                j+=n;
            }
        }
        return 0;
    }
    bool retain(Word ptr) {
        Word probe{};
        return read(ptr,56,probe) && context(slot,false) && call(pin,ptr) &&
               (holder[0]&0x8000000fu)==0x80000002u;
    }
    Stage inspect(Ref& out) {
        if (!holder[0] || !context(slot,false)) return Stage::Pending;
        return terminal.inspect(read,owner,holder[0],out);
    }
    Cleanup release(Ref& late) {
        late={};
        if(!holder[0] || !context(slot,false)) return Cleanup::Pending;
        const auto state=terminal.finish(read,owner,holder[0],late,[this] {
            return context(slot,false) && call(unpin,0);
        });
        if(state==Cleanup::Complete) {
            holder={};
            terminal={};
        }
        return state;
    }
};
}
