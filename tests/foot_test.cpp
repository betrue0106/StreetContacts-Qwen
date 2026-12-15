#include "../src/CompanionVise.hpp"
#include "../src/GameClock.hpp"
#include "../src/OutfitCapture.hpp"
#include <bit>
#include <cstdio>
#include <cstdlib>
using namespace sc::companion;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failure line %d\n", __LINE__); std::exit(1); } } while(false)
static bool loading, protectedPed;
static bool driving, aboard, full, locked, race, openingDoor;
static unsigned entries, exits, seatReads;
static bool switched;
static float speed;
static float pedX=5.f;
static bool visible,occupied,navReady;
static unsigned relocations,fastOrders;
static int clockHour=23, clockMinute=59;
static bool rollover;
static unsigned follows, holds;
static bool changed, missing;
static vise_status_t VISE_CALL image(void*, vise_target_image_info_v1* info) {
    info->build = {"1.0.2.1",7};
    return VISE_OK;
}
static vise_status_t VISE_CALL lookup(void*, vise_str_view_t name, uint64_t* hash) {
    if (missing) return VISE_ERR_UNAVAILABLE;
    const std::string_view n(name.data, name.len);
    if (n=="PED::_GET_EQUIPPED_OUTFIT_FOR_PED") *hash=vn::PED::_GET_EQUIPPED_OUTFIT_FOR_PED;
    else if (n=="ENTITY::_GET_ENTITY_APPEARANCE_HASH") *hash=vn::ENTITY::_GET_ENTITY_APPEARANCE_HASH;
    else if (n=="CLOCK::GET_CLOCK_HOURS") *hash=vn::CLOCK::GET_CLOCK_HOURS;
    else if (n=="CLOCK::GET_CLOCK_MINUTES") *hash=vn::CLOCK::GET_CLOCK_MINUTES;
    else return VISE_ERR_UNAVAILABLE;
    return VISE_OK;
}
static vise_status_t VISE_CALL capability(void*, vise_str_view_t, int32_t* yes) {
    *yes = 1;
    return VISE_OK;
}
static vise_status_t VISE_CALL simulate(void*, uint64_t hash, vise_native_ctx_v1* ctx) {
    using namespace sc::nid;
    auto& out = ctx->returns;
    const auto& args = ctx->args;
    ctx->return_count = 1;
    switch (hash) {
    case vn::CLOCK::GET_CLOCK_HOURS: out[0]=clockHour; break;
    case vn::CLOCK::GET_CLOCK_MINUTES: out[0]=clockMinute; if (rollover) clockHour=0; break;
    case vn::DLC::GET_IS_LOADING_SCREEN_ACTIVE: out[0] = loading; break;
    case vn::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS:
    case vn::ANIMSCENE::_IS_CUTSCENE_PLAYING:
    case IsDead: case IsMale: case IsPlayer: out[0] = 0; break;
    case vn::PED::IS_PED_IN_ANY_VEHICLE: out[0]=args[0]==7 ? driving : aboard; break;
    case vn::PED::GET_VEHICLE_PED_IS_USING: out[0]=(switched && args[0]==7)?32:30; out[1]=31; ctx->return_count=2; break;
    case vn::PED::IS_PED_GETTING_INTO_A_VEHICLE: out[0]=openingDoor; break;
    case vn::VEHICLE::GET_VEHICLE_CLASS: out[0]=1; break;
    case vn::VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS: out[0]=locked?2:1; break;
    case vn::VEHICLE::IS_VEHICLE_DRIVEABLE: out[0]=1; break;
    case vn::VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS: out[0]=2; break;
    case vn::VEHICLE::IS_VEHICLE_SEAT_FREE:
        CHECK(args[2]<2);
        out[0]=!full && args[2]==1 && (!race || ++seatReads==1);
        break;
    case vn::VEHICLE::GET_PED_IN_VEHICLE_SEAT:
        CHECK(args[2]==1);
        out[0]=aboard?1:0; out[1]=aboard?2:0; ctx->return_count=2; break;
    case vn::ENTITY::GET_ENTITY_SPEED: out[0]=std::bit_cast<uint32_t>(speed); break;
    case vn::TASK::TASK_ENTER_VEHICLE:
        CHECK(!loading && driving && !aboard && !full && !locked && !race && speed==0);
        CHECK(ctx->arg_count==8 && args[0]==1 && args[1]==2 && args[2]==30 && args[3]==31);
        CHECK(uint32_t(args[4])==UINT32_MAX && args[5]==1 && args[7]==1);
        ++entries; break;
    case vn::TASK::TASK_LEAVE_ANY_VEHICLE:
        CHECK((!driving || switched) && aboard && speed==0 && ctx->arg_count==4 && args[0]==1 && args[1]==2);
        ++exits; break;
    case PlayerPed: out[0] = 7; out[1] = 8; ctx->return_count = 2; break;
    case Exists: case IsPed: case IsHuman:
    case vn::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY: out[0] = 1; break;
    case Model: out[0] = 99; break;
    case vn::PED::_GET_EQUIPPED_OUTFIT_FOR_PED:
        CHECK(!missing && ctx->arg_count == 2 && args[0]==1 && args[1]==2);
        out[0]=0xf0000088u; break;
    case vn::ENTITY::_GET_ENTITY_APPEARANCE_HASH:
        CHECK(!missing && ctx->arg_count==2);
        out[0]=changed ? 888 : 777; break;
    case vn::ENTITY::IS_ENTITY_A_MISSION_ENTITY: out[0] = protectedPed; break;
    case vn::ENTITY::IS_ENTITY_ON_SCREEN: out[0]=visible; break;
    case vn::ENTITY::IS_ENTITY_IN_WATER:
    case vn::ENTITY::IS_ENTITY_IN_AIR:
    case vn::PED::IS_PED_RAGDOLL:
    case vn::CAMERA::IS_SPHERE_VISIBLE: out[0]=0; break;
    case vn::PED::IS_PED_ON_FOOT:
    case vn::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY: out[0]=1; break;
    case vn::PATH::GET_SAFE_COORD_FOR_PED: {
        CHECK(ctx->arg_count==5);
        auto* point=reinterpret_cast<float*>(args[3]);
        point[0]=std::bit_cast<float>(uint32_t(args[0]));
        point[1]=std::bit_cast<float>(uint32_t(args[0]>>32));
        point[2]=0;
        out[0]=1;
        break;
    }
    case vn::PATH::IS_NAVMESH_LOADED_IN_AREA: out[0]=navReady; break;
    case vn::MISC::IS_POSITION_OCCUPIED: out[0]=occupied; break;
    case vn::ENTITY::SET_ENTITY_COORDS:
        CHECK(ctx->arg_count==9 && args[0]==1 && args[1]==2);
        CHECK(!loading && !protectedPed && !visible && !occupied && navReady);
        CHECK(std::bit_cast<float>(uint32_t(args[2]>>32))==-9.f);
        ++relocations;
        break;
    case Coords:
        out[0] = std::bit_cast<uint32_t>(args[0] == 7 ? 0.f : pedX);
        out[1] = 0;
        ctx->return_count = 2;
        break;
    case vn::TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY:
        CHECK(!loading && !protectedPed && ctx->arg_count == 14);
        CHECK(args[0]==1 && args[1]==2 && args[2]==7 && args[3]==8 && args[7]==4500);
        if(std::bit_cast<float>(uint32_t(args[6]))==3.5f) ++fastOrders;
        if (pedX==5.f && holds==1)
            CHECK(std::bit_cast<float>(uint32_t(args[4]>>32))==-0.5f);
        ++follows;
        break;
    case vn::TASK::TASK_STAND_STILL:
        CHECK(!loading && !protectedPed && ctx->arg_count==3 && (args[2]==4500 || args[2]==750));
        ++holds;
        break;
    default: CHECK(false);
    }
    return VISE_OK;
}
int main() {
    vise_host_api_v1 api{};
    api.size = sizeof(api);
    api.abi_major = VISE_ABI_MAJOR;
    api.abi_minor = VISE_ABI_MINOR;
    api.query_capability = capability;
    api.invoke_native = simulate;
    api.target_image = image;
    api.resolve_native_name = lookup;
    const vise::Host host(&api);
    CHECK(!supported(host));
    sc::Inv inv(host);
    CHECK(!sc::outfit::Capture{}.enable(host));
    CHECK(sc::clockAvailable(host));
    CHECK(sc::gameMinuteOfDay(inv)==1439);
    rollover=true;
    CHECK(!sc::gameMinuteOfDay(inv));
    rollover=false;
    clockMinute=60;
    CHECK(!sc::gameMinuteOfDay(inv));
    clockMinute=0;
    CHECK(sc::gameMinuteOfDay(inv)==0);
    missing=true;
    CHECK(!sc::clockAvailable(host));
    missing=false;
    FootPort port(inv);
    Bridge bridge(port);
    sc::App app;
    CHECK(app.add({1,2},99,"anna")==0);
    missing=true;
    CHECK(sc::captureAppearance(host,inv,app.at(0)).empty());
    missing=false;
    const auto sample=sc::captureAppearance(host,inv,app.at(0));
    CHECK(sample.outfit==0xf0000088u && sample.visual==777);
    app.edit(0).meet.appearance=sample;
    auto restored=app.at(0);
    restored.persisted=true;
    CHECK(sc::captureAppearance(host,inv,restored).empty());
    changed=true;
    CHECK(port.acquire({91,{1,2},99,sample})==Reason::IdentityUncertain);
    CHECK(!follows && !holds);
    changed=false;
    bridge.enable(true,0);
    const Intent start{IntentKind::Start,"anna"};
    loading=true;
    CHECK(bridge.request(start,1)==Answer::Accepted);
    bridge.step(app,1);
    CHECK(bridge.state().phase()==Phase::Idle);
    loading=false;
    CHECK(bridge.request(start,2)==Answer::Accepted);
    bridge.step(app,2);
    CHECK(bridge.state().phase()==Phase::Approach);
    for(unsigned t=250;t<=4000;t+=250) bridge.step(app,port.now=t);
    CHECK(follows==2 && !holds);
    CHECK(bridge.request({IntentKind::Wait,"anna"},4100)==Answer::Accepted);
    bridge.step(app,port.now=4100);
    CHECK(holds==1);
    protectedPed=true;
    bridge.step(app,port.now=8200);
    CHECK(bridge.state().phase()==Phase::Idle && holds==1 && follows==2);
    protectedPed=false;
    const Intent homeStart{IntentKind::Start,"anna",Mode::HomeMeet};
    CHECK(bridge.request(homeStart,8300)==Answer::Accepted);
    bridge.step(app,port.now=8300);
    CHECK(bridge.state().phase()==Phase::Idle);
    port.destination=sc::home::Point{1,0,0};
    CHECK(bridge.request(homeStart,8400)==Answer::Accepted);
    bridge.step(app,port.now=8400);
    bridge.step(app,port.now=8650);
    CHECK(bridge.state().phase()==Phase::Approach);
    pedX=2.5f;
    bridge.step(app,port.now=8900);
    CHECK(bridge.state().phase()==Phase::Wait && holds==2);
    CHECK(bridge.shutdown(9300));
    port.catchUp=true;
    for(unsigned scenario=0;scenario<7;++scenario) {
        port.reset();
        pedX=5.f;
        const Binding b{99,{1,2},99,sample,Mode::JoinMe,scenario!=0};
        CHECK(port.acquire(b)==Reason::None);
        visible=scenario==1;
        occupied=scenario==2;
        navReady=scenario!=3;
        Command move{};
        move.encounter=b.encounter;
        move.kind=scenario==4 ? CommandKind::Hold : CommandKind::Follow;
        port.now=10000;
        CHECK(port.execute(b,move));
        pedX=25.f;
        changed=scenario==5;
        for(unsigned t=10000;t<=23000;t+=250) {
            port.now=t;
            CHECK(port.observe(b).playerOk);
            CHECK(port.renew(b));
            if(t<16000) CHECK(!relocations);
        }
        changed=false;
        CHECK(relocations==(scenario==6 ? 1u : 0u));
    }
    CHECK(fastOrders>0);
    // Real bridge path: an interrupted interval does not count towards recovery.
    Bridge recovery(port);
    recovery.enable(true,24000);
    app.edit(0).recreated=true;
    pedX=5.f;
    CHECK(recovery.request(start,24001)==Answer::Accepted);
    recovery.step(app,port.now=24001);
    recovery.step(app,port.now=24250);
    pedX=27.f;
    for(unsigned t=24500;t<=35000;t+=250) {
        loading=t==28500;
        recovery.step(app,port.now=t);
        if(t<34750) CHECK(relocations==1);
    }
    CHECK(relocations==2);
    CHECK(recovery.shutdown(35500));
    Delay delay{};
    for(unsigned t=0;t<=10000;t+=250) CHECK(!delay.due(t,40.f-float(t)/1000));
    CHECK(!delay.due(20000,30.f));
    CHECK(!delay.due(20100,17.f));
    port.vehicles=true;
    Bridge ride(port);
    ride.enable(true,36000);
    pedX=5.f;
    CHECK(ride.request(start,36000)==Answer::Accepted);
    auto stepRide=[&](unsigned t){ride.step(app,port.now=t);};
    stepRide(36000);
    stepRide(36250);
    const auto onFootOrders=follows;
    driving=true;
    locked=true; stepRide(36500);
    locked=false; speed=3.f; stepRide(36750);
    speed=0; full=true; stepRide(37000);
    full=false; race=true; stepRide(38000);
    CHECK(!entries && seatReads==2);
    race=false; stepRide(39000); stepRide(39500);
    CHECK(entries==1 && follows==onFootOrders);
    aboard=true;
    speed=15.f;
    for(unsigned t=40000;t<=65000;t+=250) stepRide(t);
    CHECK(ride.state().phase()==Phase::Follow && entries==1 && !exits && follows==onFootOrders);
    driving=false; stepRide(65250);
    CHECK(!exits);
    speed=0; stepRide(65500); stepRide(65750);
    CHECK(exits==1 && follows==onFootOrders);
    aboard=false; stepRide(66000);
    CHECK(follows==onFootOrders+1 && exits==1 && entries==1);
    CHECK(ride.shutdown(66250));
    Passenger cancel;
    driving=true;
    const vise::NativeHandle driver{7,8},passenger{1,2};
    CHECK(cancel.update(inv,driver,passenger,67000)==Passenger::Result::Travel);
    CHECK(entries==2);
    driving=false;
    CHECK(cancel.update(inv,driver,passenger,67250)==Passenger::Result::Walk);
    CHECK(exits==1 && !cancel.riding());
    for(unsigned scenario=0;scenario<5;++scenario) {
        Bridge ending(port);
        const auto startTime=70000+scenario*4000;
        ending.enable(true,startTime);
        driving=false;
        CHECK(ending.request(start,startTime)==Answer::Accepted);
        ending.step(app,port.now=startTime);
        ending.step(app,port.now=startTime+250);
        driving=true;
        const auto before=entries;
        ending.step(app,port.now=startTime+500);
        CHECK(entries==before+1);
        const auto held=holds;
        protectedPed=scenario==1;
        openingDoor=scenario==2;
        changed=scenario==3;
        loading=scenario==4;
        CHECK(ending.request({IntentKind::End,"anna"},startTime+750)==Answer::Accepted);
        ending.step(app,port.now=startTime+750);
        if(loading) {
            CHECK(holds==held);
            loading=false;
            ending.step(app,port.now=startTime+1000);
        }
        CHECK(ending.state().phase()==Phase::Idle);
        CHECK(holds==held+unsigned(scenario==0 || scenario==4));
        CHECK(exits==1 && entries==before+1);
        protectedPed=openingDoor=changed=false;
    }
    driving=false;
    Bridge resume(port);
    resume.enable(true,92000);
    CHECK(resume.request(start,92000)==Answer::Accepted);
    resume.step(app,port.now=92000);
    resume.step(app,port.now=92250);
    const auto walking=follows;
    driving=full=true;
    resume.step(app,port.now=92500);
    driving=full=false;
    resume.step(app,port.now=92750);
    CHECK(follows==walking+1);
    driving=true;
    resume.step(app,port.now=93000);
    aboard=true;
    resume.step(app,port.now=93250);
    switched=true;
    speed=12.f;
    resume.step(app,port.now=93500);
    CHECK(exits==1);
    speed=0;
    resume.step(app,port.now=93750);
    resume.step(app,port.now=94000);
    CHECK(exits==2);
    CHECK(resume.shutdown(94250));
    driving=switched=aboard=false;
    const Binding oldBinding{201,{1,2},99,sample},newBinding{202,{1,2},99,sample};
    const auto sent=follows;
    CHECK(port.acquire(oldBinding)==Reason::None);
    Command release{};
    release.kind=CommandKind::Release;
    release.encounter=201;
    CHECK(port.execute(oldBinding,release));
    Command follow{};
    follow.kind=CommandKind::Follow;
    follow.encounter=201;
    CHECK(!port.execute(oldBinding,follow));
    CHECK(port.acquire(newBinding)==Reason::None);
    CHECK(!port.execute(newBinding,release) && !port.execute(oldBinding,release));
    CHECK(!port.execute(newBinding,follow));
    follow.encounter=202;
    CHECK(!port.execute({202,{3,4},99,sample},follow));
    CHECK(port.execute(newBinding,follow) && follows==sent+1);
    release.encounter=202;
    CHECK(port.execute(newBinding,release) && !port.execute(newBinding,follow));
    std::puts("FootPort OK");
}
