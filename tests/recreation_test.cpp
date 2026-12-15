#include "../src/OutfitReader.hpp"
#include "../src/SpawnPacket.hpp"
#include "../src/TaskReceipt.hpp"
#include "../src/Persist.hpp"
#include "../src/Invite.hpp"
#include "../src/EncounterBridge.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace sc;
using namespace sc::recreate;
#define CHECK(x) do { if(!(x)) {std::fprintf(stderr,"L%d: %s\n",__LINE__,#x); std::exit(1);} } while(false)

struct Fake : Provider {
    unsigned submitted=0, closed=0, polls=0;
    Word lastToken{};
    Receipt reply{};
    std::optional<Word> submit(const Request& req) override {
        ++submitted; lastToken=req.token;
        reply={req.token,88,Stage::Completed,{90,91},{90,91},req.model,req.key};
        return 88;
    }
    Receipt poll(Word task) override { CHECK(task==88); ++polls; return reply; }
    Cleanup cleanup = Cleanup::Complete;
    unsigned checks = 0;
    std::uint64_t closing = 0;
    Cleanup close(Word task, std::uint64_t token) override {
        CHECK(task==88 && token==lastToken); ++closed; closing=token; return cleanup;
    }
    Cleanup checkCleanup(Word task, std::uint64_t token) override {
        CHECK(task==88 && token==closing); ++checks; return cleanup;
    }
};
namespace cp = sc::companion;
struct TestPort {
    unsigned releases = 0;
    cp::Reason acquire(const cp::Binding& b) {
        CHECK((b.ref == Ref{90,91}) && b.model==44);
        return cp::Reason::None;
    }
    cp::Observation observe(const cp::Binding& b) {
        return {b.encounter,true,true,cp::Presence::Present,1.5f,0.f,0.f,true};
    }
    bool execute(const cp::Binding&, const cp::Command& cmd) {
        CHECK(cmd.origin==cp::Origin::Created);
        if (cmd.kind==cp::CommandKind::Release) ++releases;
        return true;
    }
};
int main(){
    const auto key = OutfitKey::parse("010203045566778809aAbBcC");
    CHECK(key && key->hex()=="010203045566778809aabbcc");
    CHECK(!OutfitKey::parse("ff") && !OutfitKey::parse("010203040000000009aabbcc"));
    CHECK(!OutfitKey::parse("010203045566778809aabbcz"));
    for (unsigned mode=0; mode<12; ++mode) {
        std::array<unsigned char,8192> arena{};
        auto put=[&](size_t pos, auto value){std::memcpy(arena.data()+pos,&value,sizeof value);};
        auto read=[&](Word p, Word off, auto& value) {
            if (!p || p>=arena.size() || off>arena.size()-p || sizeof value>arena.size()-p-off) return false;
            std::memcpy(&value,arena.data()+p+off,sizeof value);
            return true;
        };
        put(512+0x9c,3u<<17); put(512+0x20,Word{1024}); put(1024+0x21c,key->table());
        put(64+0x14,10u); put(64+0x20,Word{2048}); put(64+0x30,Word{2560});
        std::memset(arena.data()+2048,0xff,64);
        if(mode&1)put(2048+7*2,uint16_t(0));else put(2048+7*4,0u);
        const auto off=2560+7*(16+8*((mode/2)%3));
        put(off,Word{3072});put(off+8,512u);
        put(3072+0x158,Word(mode>=6?4608:4096)); put(4096,Word{4608});
        put(4608+0x3e0,key->bytes);
        CHECK(outfit::decode(read,64,512)==*key);
        put(1024+0x21c,5u);
        CHECK(!outfit::decode(read,64,512).valid());
    }
    {
        std::array<unsigned char,8192> mem{};
        auto put=[&](size_t pos,auto val){std::memcpy(mem.data()+pos,&val,sizeof val);};
        auto read=[&](Word p,Word off,auto& out){
            if(p>=mem.size() || off>mem.size()-p || sizeof out>mem.size()-p-off) return false;
            std::memcpy(&out,mem.data()+p+off,sizeof out);
            return true;
        };
        put(64+0x1610,Word{512}); put(64+0x1618,2u); put(64+0x161c,8u);
        put(520,Word{0x0100000000000400ULL});
        put(1064,Word{22}); put(1072,Word{33});
        constexpr auto h=0x80000012u;
        Ref out{};
        CHECK(resolve(read,64,h,out)==Stage::Pending);
        put(1040,5u<<16);
        CHECK(resolve(read,64,h,out)==Stage::Completed && (out==Ref{22,33}));
        CHECK(resolve(read,64,h+16,out)==Stage::Pending && out==Ref{});
        CHECK(resolve(read,64,h+1,out)==Stage::Pending);
        auto moving=[&](Word p,Word off,auto& val){
            bool ok=read(p,off,val);
            if(p==1024 && off==48) put(1072,Word{44});
            return ok;
        };
        CHECK(resolve(moving,64,h,out)==Stage::Pending && out==Ref{});
        Terminal stable,changed,reused,failed;
        unsigned releases=0;
        auto release=[&]{ ++releases; return true; };
        for(auto* t : {&stable,&changed,&reused,&failed})
            CHECK(t->inspect(read,64,h,out)==Stage::Completed && (out==Ref{22,44}));
        put(1040,4u<<16);
        CHECK(stable.finish(read,64,h,out,release)==Cleanup::Pending && releases==0);
        put(1040,5u<<16);
        CHECK(stable.finish(read,64,h,out,release)==Cleanup::Complete && releases==1);
        CHECK(stable.finish(read,64,h,out,release)==Cleanup::Complete && releases==1 && out==Ref{});
        CHECK(failed.finish(read,64,h,out,[]{return false;})==Cleanup::Failed);
        CHECK(failed.finish(read,64,h,out,release)==Cleanup::Failed && releases==1);
        put(1072,Word{55});
        CHECK(changed.finish(read,64,h,out,release)==Cleanup::Failed && out==Ref{});
        put(1072,Word{44});
        CHECK(changed.finish(read,64,h,out,release)==Cleanup::Failed && releases==1);
        put(520,Word{0x0200000000000400ULL});
        CHECK(reused.finish(read,64,h,out,release)==Cleanup::Failed && releases==1);
        put(1056,1u);
        CHECK(resolve(read,64,h,out)==Stage::Failed && out==Ref{});
        put(520,Word{1024});
        CHECK(resolve(read,64,h,out)==Stage::Pending);
    }
    App a;
    CHECK(a.add({11,22},44,"anna")==0);
    CHECK(a.add({12,23},44,"iris")==1);
    a.edit(0).meet.outfitKey=*key;
    recordSend(a,0,100);
    const auto json=store::toJson(toData(a));
    CHECK(json.find(key->hex())!=std::string::npos);
    store::Data d;
    CHECK(store::Parser(json).parse(d));
    App b;
    CHECK(fromData(b,d)==2 && b.at(0).persisted && b.at(0).ref==Ref{});
    CHECK(b.at(0).meet.outfitKey==*key && !b.at(1).meet.outfitKey.valid());
    CHECK(!Service{}.eligible(b.at(0)));
    {
        Fake delayed;
        Service wait(&delayed);
        CHECK(wait.begin(b.at(0),0,false));
        CHECK(wait.tick(b,14999,false)==Progress::Pending);
        CHECK(wait.tick(b,15000,true)==Progress::Failed);
        CHECK(wait.begin(b.at(0),16000,false));
        wait.close(b);
        CHECK(!delayed.submitted && !delayed.closed);
        CHECK(wait.begin(b.at(0),17000,false));
        CHECK(wait.tick(b,18000,true)==Progress::Pending);
        CHECK(wait.tick(b,18001,true)==Progress::Ready);
        wait.close(b);
        CHECK(delayed.submitted==1 && delayed.closed==1);
    }
    Request req{77,b.at(0).id,44,*key};
    const Placement point{1,-2,3,90};
    VerificationWindow verify;
    CHECK(verify.open(0) && verify.open(1999) && !verify.open(2000));
    verify={};
    CHECK(verify.open(12345) && !verify.open(12344));
    const SpawnContext context{{11,12},point};
    CHECK(context.samePlayer({11,12}) && !context.samePlayer({11,13}));
    CHECK(!context.samePlayer({}) && !SpawnContext{}.samePlayer({}));
    CHECK(context.plausible(1,-2,3) && context.plausible(3,-2,4.5f));
    CHECK(!context.plausible(3.1f,-2,3) && !context.plausible(1,-2,4.6f));
    CHECK(!context.plausible(NAN,-2,3) && !context.plausible(1,-2,INFINITY));
    CHECK(!packet(req,point,0));
    CHECK(!packet(req,{1,NAN,3,90},55));
    const Packet expected{44,0xc00000003f800000ULL,0x40400000,0x42b40000,
        1,0,1,0,0x8877665504030201ULL,0xccbbaa09,1,0,0,55};
    CHECK(packet(req,point,55)==expected);
    // A reply arriving after cancellation cannot attach to a later request,
    // even if the backend recycles its task number for the same contact.
    {
        Fake recycled;
        Service session(&recycled);
        CHECK(session.begin(b.at(0),100));
        const auto cancelled=recycled.reply;
        recycled.cleanup=Cleanup::Pending;
        session.close(b);
        CHECK(session.tick(b,101,true)==Progress::Idle && recycled.polls==0);
        CHECK(!session.begin(b.at(0),102));
        recycled.cleanup=Cleanup::Complete;
        session.drain(true);
        CHECK(session.begin(b.at(0),103));
        auto current=recycled.reply;
        recycled.reply=cancelled;
        CHECK(session.tick(b,104,true)==Progress::Pending && b.at(0).ref==Ref{});
        current.created=current.inspected=Ref{92,93};
        recycled.reply=current;
        CHECK(session.tick(b,105,true)==Progress::Ready && b.at(0).ref==current.created);
        session.close(b);
        CHECK(recycled.closed==2 && store::toJson(toData(b))==json);
    }
    for(int delay : {0,60}) {
        invite::Inviter home;
        CHECK(home.invite("anna",100,true,false,false,delay,1410,true)==invite::Answer::Accepted);
        home.tick(6100,{true,true},1410);
        if(delay) {
            CHECK(home.appointment("anna")==30 && home.takeIntents().empty());
            home.tick(6200,{true,true},30);
        }
        const auto actionsHome=home.takeIntents();
        CHECK(actionsHome.size()==1 && actionsHome[0].mode==cp::Mode::HomeMeet);
        CHECK(home.atHome() && home.cancel("anna",6300)==invite::Answer::Accepted && !home.atHome());
    }
    Fake f;
    Service s(&f);
    CHECK(!s.begin(b.at(1),5));
    companion::Controller controller;
    controller.setEnabled(true,0);
    b.toggle();
    b.press(Key::Enter,0);
    b.syncMeeting("",controller);
    CHECK(b.actions()==App::Actions::Basic);
    b.syncMeeting("",controller,s.available());
    CHECK(b.actions()==App::Actions::Invite);
    invite::Inviter inv;
    b.syncInvite(inv,true,{});
    CHECK(b.threadAction()==App::ThreadAction::Invite);
    CHECK(inv.invite("anna",1,true,false,false)==invite::Answer::Accepted);
    inv.tick(6001,{s.eligible(b.at(0)),true});
    CHECK(inv.takeIntents().size()==1 && inv.status("anna")==invite::Status::Checking);
    CHECK(s.begin(b.at(0),6001) && !s.begin(b.at(0),6002));
    CHECK(s.tick(b,6002,false)==Progress::Pending && f.polls==0);
    const auto stale=f.reply;
    CHECK(inv.cancel("anna",6100)==invite::Answer::Accepted);
    s.close(b);
    CHECK(s.begin(b.at(0),7000));
    const auto valid=f.reply;
    f.reply=stale;
    CHECK(s.tick(b,7001,true)==Progress::Pending);
    f.reply=valid;
    CHECK(s.tick(b,7002,true)==Progress::Ready);
    CHECK(!b.at(0).persisted && b.at(0).ref==valid.created && b.at(1).persisted);
    CHECK(s.tick(b,7003,true)==Progress::Idle);
    CHECK(store::toJson(toData(b))==json);
    s.close(b); s.close(b);
    CHECK(b.at(0).persisted && b.at(0).ref==Ref{} && f.closed==2);
    for(int i=0;i<8;i++){
        App current=b;
        CHECK(s.begin(current.at(0),9000));
        if(i==0)f.reply.inspected={1,1};
        if(i==1)f.reply.key.bytes[11]^=1;
        if(i==2)f.reply.model++;
        if(i==3)current.readOnly=true;
        if(i==4)current=App{};
        if(i==5)f.reply.stage=Stage::Failed;
        if(i==6)f.reply.created=f.reply.inspected={};
        CHECK(s.tick(current,i==7?24000:9001,true)==Progress::Failed && !s.busy());
        CHECK(f.closed==f.submitted);
    }
    // Clock crosses midnight, old contact accepted, creation verified before any approach.
    invite::Inviter appointment;
    TestPort world;
    cp::Bridge meetings(world);
    meetings.enable(true,0);
    CHECK(appointment.invite("anna",100,true,false,false,60,1410)==invite::Answer::Accepted);
    appointment.tick(6100,{false,true},1410);
    CHECK(appointment.status("anna")==invite::Status::Scheduled);
    appointment.tick(6200,{false,true},30);
    const auto actions=appointment.takeIntents();
    CHECK(actions.size()==1 && actions.front().kind==cp::IntentKind::Start);
    CHECK(s.begin(b.at(0),6200));
    CHECK(s.tick(b,6300,true)==Progress::Ready);
    CHECK(b.at(0).recreated && store::toJson(toData(b))==json);
    const auto answer=meetings.request(actions.front(),6300);
    appointment.startAnswered("anna",answer,6300);
    CHECK(appointment.status("anna")==invite::Status::Checking);
    auto step=[&](AppMs t) {
        for(const auto& e:meetings.step(b,t)) appointment.onEvent(e,t);
    };
    step(6300);
    CHECK(appointment.status("anna")==invite::Status::Coming);
    step(6550);
    CHECK(appointment.status("anna")==invite::Status::Together);
    CHECK(meetings.request({cp::IntentKind::End,"anna"},7100)==cp::Answer::Accepted);
    step(7100);
    CHECK(appointment.status("anna")==invite::Status::Ended && world.releases==1);
    s.close(b);
    CHECK(!b.at(0).recreated && b.at(0).persisted && f.closed==f.submitted);
    CHECK(store::toJson(toData(b))==json);
    // A timed-out job may still produce an entity. Do not retry until confirmed closed.
    f.cleanup=Cleanup::Pending;
    CHECK(s.begin(b.at(0),10000));
    CHECK(s.tick(b,25000,false)==Progress::Failed && s.draining());
    s.close(b);
    CHECK(!s.begin(b.at(0),25001) && f.closed==f.submitted);
    s.drain(false);
    CHECK(!f.checks);
    s.drain(true);
    CHECK(f.checks==1 && s.draining() && !s.available());
    f.cleanup=Cleanup::Complete;
    s.drain(true);
    CHECK(s.available() && !s.draining() && s.begin(b.at(0),26000));
    f.cleanup=Cleanup::Pending;
    s.close(b);
    f.cleanup=Cleanup::Failed;
    s.drain(true);
    CHECK(s.faulted() && !s.available() && !s.begin(b.at(0),30000));
    CHECK(f.closed==f.submitted && store::toJson(toData(b))==json);
    std::puts("recreation OK");
}
