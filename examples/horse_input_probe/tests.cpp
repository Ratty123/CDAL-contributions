#include "probe.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using namespace hip;
#define CHECK(q) do { if (!(q)) { std::fprintf(stderr,"check failed at %d: %s\n",__LINE__,#q); std::exit(1); } } while (0)
void buttons() {
    Button b;
    CHECK(!b.update(2,true,100));  // Don't inherit a held key at startup.
    CHECK(!b.update(0,true,120));
    for (unsigned i=Watch;i<ModeCount;++i) {
        const auto key=1u<<(i-Watch);
        const auto t=b.update(key,true,200);
        CHECK(mode(t)==i && started(t)==200);
        const U64 maxHold=i>=Run ? 10000 : 5000;
        CHECK(b.update(key,true,200+maxHold-1)==t);
        CHECK(!b.update(key,true,200+maxHold));
        CHECK(!b.update(key,true,200+maxHold+1));
        CHECK(!b.update(0,true,200+maxHold+5));
    }
    CHECK(b.update(4,true,7000));
    CHECK(!b.update(4,false,7001));
    CHECK(!b.update(4,true,7002));
    b.update(0,true,7003);
    CHECK(!b.update(3,true,7004));
    CHECK(!b.update(1,true,7005));
    b.update(0,true,7006);
    CHECK(b.update(1,true,7007));
    CHECK(!b.update(2,true,7008));
    CHECK(!b.update(0,true,7009));
    CHECK(!current(0,0));
}
void controls() {
    Sample sample;
    sample.matched=sample.reached=sample.read=true;
    sample.accept=1; sample.control=8; sample.movement=sample.suppress=0;
    sample.states[Analog]=sample.states[Brake]=Off;
    CHECK(!canDrive(sample,8,Watch,true));
    CHECK(canDrive(sample,8,Vector,false));
    CHECK(canDrive(sample,8,Run,true));
    CHECK(!canDrive(sample,8,Run,false));
    CHECK(!canDrive(sample,7,Vector,true));
    auto deny=[](const Sample& f){ CHECK(!canDrive(f,8,Vector,true)); };
    auto f=sample;
    f.accept=0; deny(f); f=sample;
    f.matched=false; deny(f); f=sample;
    f.movement=1; deny(f); f=sample;
    f.suppress=1; deny(f); f=sample;
    f.reached=false; deny(f); f=sample;
    // 0.1.0 live failure: only the synchronous after-read site fires.
    f.read=false; f.accept=-1; f.states.fill(Unknown);
    CHECK(canDrive(f,8,Vector,false) && canDrive(f,8,Run,true));
    f.control=-1; deny(f); f.control=8;
    f.reached=false; deny(f); f.reached=true;
    f.observed=forward; deny(f); f.observed={};
    f.provider=Provider::Base; f.accept=0; deny(f);
    f.accept=1; f.states[Brake]=Off; CHECK(canDrive(f,8,Vector,false));
    f.states[Brake]=On; deny(f);
    f=sample; f.matched=false; f.mount=true; CHECK(canDrive(f,8,Vector,false));
    f.suppress=1; deny(f); f=sample;
    f.native=forward; deny(f); f=sample;
    f.observed={-1,0}; deny(f); f=sample;
    f.states[Analog]=Masked; deny(f); f=sample;
    f.states[Brake]=On; deny(f); f=sample;
    f.states[Brake]=Unknown; deny(f);
    CHECK(straight(forward) && !straight({0,0}) && !straight({1,0}));
}
void seats() {
    std::array<unsigned char,8192> mem{};
    auto put=[&](Ptr p, auto n){ std::memcpy(mem.data()+p,&n,sizeof(n)); };
    auto get=[&](Ptr p, auto& n) {
        if (p>mem.size()-sizeof(n)) return false;
        std::memcpy(&n,mem.data()+p,sizeof(n)); return true;
    };
    constexpr Ptr player=64,mount=512,cp=1024,mp=2048,vehicle=3072,seat=4096,ride=5120,input=6144;
    constexpr Ptr components=104,key=96;
    auto valid=[&](){return paired(player,mount,input,components,key,get);};
    CHECK(!valid());
    put(player+key,12u); put(mount+key,17u);
    put(player+components,cp); put(cp+layout::vehicle,ride); put(ride+layout::ridingLink,seat);
    put(seat+layout::mountKey,17u); put(seat+layout::seat,0u);
    put(mount+components,mp); put(mp+layout::inputSlot,input); put(mp+layout::vehicle,vehicle);
    put(vehicle+layout::seatsEnabled,1u); put(vehicle+layout::driverKey,12u);
    CHECK(valid());
    CHECK(!paired(player,mount,input+8,components,key,get));
    put(seat+layout::seat,1u); CHECK(!valid()); put(seat+layout::seat,0u);
    put(vehicle+layout::driverKey,13u); CHECK(!valid()); put(vehicle+layout::driverKey,12u);
    put(seat+layout::mountKey,18u); CHECK(!valid()); put(seat+layout::mountKey,17u);
    put(vehicle+layout::seatsEnabled,0u); CHECK(!valid());
}
void actions() {
    for (unsigned i=0;i<Count;++i) {
        const auto a=static_cast<Action>(i);
        CHECK(find(keys[i])==a);
        for (unsigned r=0;r<Routes;++r) {
            const auto via=static_cast<Route>(r);
            CHECK(!request(Watch,a,via,true,1));
            CHECK(!request(Vector,a,via,true,1));
            CHECK(request(Digital,a,via,false,20)==(a==Up && (r==Chart || r==Movement || r==OtherGame)));
            const bool run=a==RunKey && (r==Chart || r==Movement);
            const bool accel=a==AccKey && r==Movement;
            CHECK(request(Run,a,via,true,20)==run);
            CHECK(request(Accel,a,via,false,20)==(run || accel));
            CHECK(request(Fast,a,via,true,0)==(run || accel || (r==Chart && a==Once)));
            CHECK(request(Fast,a,via,false,200)==(run || accel || (r==Chart && a==Press)));
        }
    }
    Pulse pulse{321,567,22};
    CHECK(!pulse.ready(321,22,566));
    CHECK(!pulse.ready(321,22,1066) && pulse.ready(321,22,1067));
    CHECK(pulse.ready(322,22,567) && pulse.ready(321,23,567));
    CHECK(find(0)==Count);
    CHECK(!request(Fast,Press,Chart,false,199));
}
void table(Provider provider) {
    std::array<unsigned char,4096> mem{};
    auto put=[&](Ptr p, auto n){ std::memcpy(mem.data()+p,&n,sizeof(n)); };
    auto get=[&](Ptr p, auto& n) {
        if (p>mem.size()-sizeof(n)) return false;
        std::memcpy(&n,mem.data()+p,sizeof(n)); return true;
    };
    constexpr Ptr ctx=64,row=640,items=1024,cell=1536,action=2048;
    const bool layer=provider==Provider::Layered;
    const auto count=layer ? layout::layerCount : layout::bucketCount;
    put(ctx+count,1u); put(ctx+(layer ? layout::layerSize : layout::size),2u);
    put(ctx+(layer ? layout::layerBuckets : layout::buckets),row);
    put(ctx+(layer ? layout::layerNodes : layout::nodes),items);
    put(row,2u); put(row+8,keys[Analog]); put(row+16,keys[Up]); put(row+20,1u);
    put(items+8,cell); put(cell+layout::nodeKey,keys[Up]); put(cell+layout::nodeAction,action);
    auto state=[&](){return inspect(ctx,keys[Up],get,provider);};
    CHECK(state()==Off && inspect(ctx,keys[Brake],get,provider)==Missing);
    CHECK(inspect(ctx,keys[Up],get,Provider::Unknown)==Unknown);
    CHECK(inspect(ctx,keys[Up],get,layer ? Provider::Base : Provider::Layered)==Unknown);
    put(action+(layer ? layout::layerActive : layout::activeFlag),1u); CHECK(state()==On);
    put(action+(layer ? layout::layerMask : layout::maskFlag),1u); CHECK(state()==Masked);
    put(cell+layout::nodeKey,keys[RunKey]); CHECK(state()==Unknown);
    put(cell+layout::nodeKey,keys[Up]); put(row+20,2u); CHECK(state()==Unknown);
    put(row+20,1u); put(row,32u); CHECK(state()==Unknown);
    put(row,2u); put(items+8,Ptr{8192}); CHECK(state()==Unknown);
    put(ctx+count,0u); CHECK(state()==Unknown);
}
}
int main() {
    buttons(); controls(); actions(); table(Provider::Base); table(Provider::Layered); seats();
    std::puts("PASS hotkeys, safeguards, actions, timed acceleration, base and layered input tables");
}
