#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include "probe.hpp"
#include <atomic>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <filesystem>
#include <string>

namespace {
using namespace hip;
namespace ids = cdal::ids;
namespace input = ids::ClientInputActorComponent;
using ReadVector = const float* (*)(void*, U32);
using ReadActive = bool (*)(void*, U32);
// The native callback consumes RCX and a descriptor slot in RDX. Preserve both
// remaining integer argument registers for other members of the CDAL chain.
using KeyCheck = unsigned char (*)(void*, void*, Ptr, Ptr);

HINSTANCE moduleHandle{};
const cdal::hooks::Options options{"HorseInputProbe",0};
struct Api {
    Ptr world{}, manager{}, controlled{}, actorKey{}, blocked{}, accept{}, contextVtable{};
    int expected{};
    Ptr components{}, movement{}, recordSite{}, image{};
    Ptr layerVectorAddress{}, layerActiveAddress{};
    cdal::hooks::FunctionHook<ReadVector> vector, layerVector;
    cdal::hooks::FunctionHook<ReadActive> layerActive;
    cdal::hooks::FunctionHook<ReadActive> active;
    cdal::hooks::FunctionHook<KeyCheck> keyed;
    cdal::hooks::MidHook gate, after, stored, worker;
    cdal::Feature layered{options.owner, "Layered action and vector readers"};
    cdal::Feature acceleration{options.owner, "Movement worker scope"};
    cdal::Feature steering{options.owner, "Forward test"};
    cdal::Feature actions{options.owner, "Action test"};
} api;
std::atomic<U64> command{}, edge{};
bool actionsReady=false;
FILE* output=nullptr;
template<class... Args> void emit(const char* fmt, Args... args) {
    std::fprintf(output,fmt,args...);
    std::fputc('\n',output);
    std::fflush(output);
}

struct Counts { unsigned queries[Routes]{}, yes{}, changes{}, rejected{}; };
struct Interval {
    U64 token{};
    Sample samples[3]{};
    unsigned vectorCalls{}, activeCalls{}, layerVectors{}, layerChecks{}, contextMiss{}, keyed[Count]{};
    unsigned workerOwners[3]{}, workerMiss{}, mountChanges[Count]{}, mountChecks[Count]{}, mountPassed[Count]{};
    unsigned missingIntent{}, staleIntent{}, wrongContext{}, unavailable{}, restricted{};
    unsigned frames[3]{}, attempts{}, applied{}, accepted{}, gates{}, reads{}, redirects{}, busy{};
    unsigned keyedOther{}, keyedMatched{}, keyedSuppressed{};
    U32 otherKey{};
    int otherBand=-1, localBand=-1;
    unsigned matchedInput{}, differentInput{};
    std::array<unsigned,Count> activeFrames{};
    Counts actions[Count]{};
};
SRWLOCK reportLock=SRWLOCK_INIT;
Interval aggregate;
std::atomic<unsigned> contention{};
// Disk I/O runs on the worker. A contended diagnostic sample must never stall the game.
template<class F> void record(U64 token,F update) noexcept {
    if (!TryAcquireSRWLockExclusive(&reportLock)) { ++contention; return; }
    if (token && token==aggregate.token) update(aggregate);
    ReleaseSRWLockExclusive(&reportLock);
}
Interval take(U64 next) {
    AcquireSRWLockExclusive(&reportLock);
    Interval old=aggregate;
    aggregate=Interval{};
    aggregate.token=next;
    ReleaseSRWLockExclusive(&reportLock);
    old.busy=contention.exchange(0);
    return old;
}

template<class T> bool load(Ptr address,T& dest) noexcept {
    if (address<65536) return false;
    __try { std::memcpy(&dest,reinterpret_cast<const void*>(address),sizeof(T)); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
const auto readField=[](Ptr p, auto& dest) noexcept { return load(p,dest); };
int byteAt(Ptr p) noexcept {
    unsigned char b{};
    return load(p,b) ? b : -1;
}
Ptr controlledActor() noexcept {
    Ptr world{},mgr{},actor{};
    if (!load(api.world,world) || !world || !load(world+api.manager,mgr) || !mgr ||
        !load(mgr+api.controlled,actor)) return 0;
    return actor;
}
bool focused() noexcept {
    DWORD process{};
    HWND window=GetForegroundWindow();
    return window && GetWindowThreadProcessId(window,&process) && process==GetCurrentProcessId();
}
bool stillHeld(U64 token) noexcept {
    if (token!=command.load() || !current(token,GetTickCount64()) || !focused()) return false;
    for (unsigned i=Watch;i<ModeCount;++i) {
        const bool held=(GetAsyncKeyState(VK_F2+static_cast<int>(i)-Watch)&0x8000)!=0;
        if (held!=(i==mode(token))) return false;
    }
    return true;
}
struct Turn {
    U64 token{}, tick{};
    // TLS values only match identities. Never dereference a saved game pointer on the worker.
    Ptr comp{}, owner{}, context{};
    Sample f;
};
thread_local Turn frame;
struct Intent {
    U64 token{}, tick{};
    Ptr comp{}, owner{}, context{};
    bool first{};
};
// Delivery and movement can run on different threads. Publish two small
// receipts. The saved addresses are identity checks only. The game supplies
// the actor and component anew on the thread evaluating the action.
// No game access, logging or nested locking inside these critical sections.
struct Delivered {
    SRWLOCK lock=SRWLOCK_INIT;
    Intent intents[2]{};
    Pulse pulses[2]{};

    void clear(Ptr comp) noexcept {
        AcquireSRWLockExclusive(&lock);
        for (auto& i:intents) if (i.comp==comp) i={};
        ReleaseSRWLockExclusive(&lock);
    }
    void publish(unsigned slot,Intent value) noexcept {
        AcquireSRWLockExclusive(&lock);
        intents[slot]=value;
        ReleaseSRWLockExclusive(&lock);
    }
    unsigned lookup(U64 t,Ptr actor) noexcept {
        AcquireSRWLockShared(&lock);
        const unsigned slot=actor && intents[0].token==t && actor==intents[0].owner ? 0u :
                            actor && intents[1].token==t && actor==intents[1].owner ? 1u : 2u;
        ReleaseSRWLockShared(&lock);
        return slot;
    }
    Intent snapshot(unsigned slot) noexcept {
        AcquireSRWLockShared(&lock);
        const auto value=intents[slot];
        ReleaseSRWLockShared(&lock);
        return value;
    }
    bool confirm(unsigned slot,const Intent& seen,bool pulse,U64 now,bool& cooling) noexcept {
        AcquireSRWLockExclusive(&lock);
        const auto& live=intents[slot];
        bool ok=live.token==seen.token && live.tick==seen.tick && live.owner==seen.owner &&
                live.comp==seen.comp && live.context==seen.context;
        if (ok && pulse) {
            cooling=!pulses[slot].ready(live.token,live.owner,now);
            ok=!cooling;
            if (ok) pulses[slot]={live.token,now,live.owner};
        }
        ReleaseSRWLockExclusive(&lock);
        return ok;
    }
} delivered;
std::atomic<U64> mountEdge{};
struct LastSample { U64 token{}, tick{}; Ptr comp{}; };
thread_local LastSample lastLocal;
struct Caller {
    bool chart{}, matched{};
    unsigned slot{};
    U32 hash{};
    Ptr owner{}, comp{};
};
thread_local Caller caller;
struct WorkerSample { U64 token{}, tick{}; Ptr owner{}; unsigned slot=2; };
thread_local WorkerSample movement;

// Called at the native movement record update, before the acceleration
// checks. Do not infer the actor from the globally shared input context.
void onWorker(cdal_context& c) noexcept {
    const auto t=command.load();
    if (!t) return;
    movement={};
    Ptr actor{};
    if (c.rdi && c.rcx==c.rdi && load(c.rdi+layout::movementOwner,actor) && actor)
        movement={t,GetTickCount64(),actor,delivered.lookup(t,actor)};
    record(t,[](Interval& stats){ ++stats.workerOwners[movement.slot]; });
}

Provider identifyContext(Ptr ctx) noexcept {
    Ptr table{},active{},vector{};
    if (!ctx || !load(ctx,table) || !table) return Provider::Unknown;
    if (table==api.contextVtable) return Provider::Base;
    if (api.layerActiveAddress && api.layerVectorAddress &&
        load(table+layout::activeSlot,active) && active==api.layerActiveAddress &&
        load(table+layout::vectorSlot,vector) && vector==api.layerVectorAddress)
        return Provider::Layered;
    return Provider::Unknown;
}

// This is the same context selection used just before the vector copy.
// It is only an optional source of known masks. Never call through an
// unrecognized table or treat an unrecognized object as InputContext.
Ptr defaultContext() noexcept {
    Ptr world{},devices{},contexts{},list{},ctx{};
    U32 count{};
    return load(api.world,world) && world && load(world+layout::worldInput,devices) && devices &&
           load(devices+layout::contexts,contexts) && contexts &&
           load(contexts+layout::contextCount,count) && count &&
           load(contexts+layout::contextList,list) && list &&
           load(list+layout::firstContext,ctx) && identifyContext(ctx)!=Provider::Unknown ? ctx : 0;
}
void sampleContext(Turn& turn,Ptr ctx) noexcept {
    auto& f=turn.f;
    turn.context=ctx;
    f.provider=identifyContext(ctx);
    f.accept=byteAt(ctx+api.accept);
    for (unsigned i=0;i<Count;++i) f.states[i]=inspect(ctx,keys[i],readField,f.provider);
}
bool permitted(Ptr owner,Ptr comp,bool mount) noexcept {
    const auto actor=controlledActor();
    Ptr currentOwner{};
    if (!actor || !owner || !comp || !load(comp+layout::owner,currentOwner) || currentOwner!=owner ||
        byteAt(comp+api.blocked)!=0 || byteAt(comp+api.blocked+1)!=0) return false;
    return mount ? paired(actor,owner,comp,api.components,api.actorKey,readField) : actor==owner;
}

void identify(Turn& turn, Ptr comp) noexcept {
    auto& f=turn.f;
    turn.comp=comp;
    const auto actor=controlledActor();
    if (actor) load(actor+api.actorKey,f.controlled);
    if (comp && load(comp+layout::owner,turn.owner) && turn.owner) {
        load(turn.owner+api.actorKey,f.owner);
        f.matched=actor && actor==turn.owner;
        f.mount=!f.matched && paired(actor,turn.owner,comp,api.components,api.actorKey,readField);
    }
    f.movement=byteAt(comp+api.blocked);
    f.suppress=byteAt(comp+api.blocked+1);
}
void onGate(cdal_context& c) noexcept {
    const U64 t=command.load();
    if (!t) return;
    delivered.clear(c.rdi);
    frame={};
    frame.token=t;
    frame.tick=GetTickCount64();
    identify(frame,c.rdi);
    frame.f.control=static_cast<int>(c.rbx & 255);
    record(t,[](Interval& stats){ ++stats.gates; });
}
const float* observeVector(void* self,U32 hash,const float* value,Provider reader) noexcept {
    const U64 t=command.load();
    if (!t) return value;
    record(t,[&](Interval& stats){
        ++stats.vectorCalls;
        stats.layerVectors+=reader==Provider::Layered;
        stats.reads+=hash==keys[Analog];
    });
    if (hash!=keys[Analog] || frame.token!=t || !frame.comp || frame.f.read ||
        GetTickCount64()-frame.tick>maxFrame) return value;
    const auto ctx=reinterpret_cast<Ptr>(self);
    if (identifyContext(ctx)!=reader || !load(reinterpret_cast<Ptr>(value),frame.f.native)) return value;
    frame.f.read=true;
    sampleContext(frame,ctx);
    return value;
}
const float* onVector(void* self,U32 hash) {
    return observeVector(self,hash,api.vector.original()(self,hash),Provider::Base);
}
const float* onLayerVector(void* self,U32 hash) {
    return observeVector(self,hash,api.layerVector.original()(self,hash),Provider::Layered);
}
void onAfter(cdal_context& c) noexcept {
    const U64 t=command.load();
    if (!t) return;
    if (frame.token!=t || frame.comp!=c.rdi) {
        frame={}; frame.token=t; frame.tick=GetTickCount64(); identify(frame,c.rdi);
    }
    auto& f=frame.f;
    f.reached=load(c.rax,f.observed);
    if (f.provider==Provider::Unknown) {
        if (const auto ctx=defaultContext()) sampleContext(frame,ctx);
        else record(t,[](Interval& stats){ ++stats.contextMiss; });
    }
    if (const auto why=refusal(f,api.expected,mode(t),actionsReady)) { f.result=why; return; }
    if (GetTickCount64()-frame.tick>maxFrame) { f.result="stale"; return; }
    if (!stillHeld(t)) { f.result="released"; return; }
    if (!permitted(frame.owner,frame.comp,f.mount)) { f.result="owner-changed"; return; }
    f.result=f.mount ? "mount-forward" : "player-forward";
    // The following native instruction copies both floats. Its borrowed source
    // can be a shared constant. Redirect the result for this single read only.
    c.rax=reinterpret_cast<Ptr>(&forward);
    f.applied=true;
}
void onStored(cdal_context& c) noexcept {
    const U64 t=command.load();
    if (!t) return;
    delivered.clear(c.rdi);
    if (frame.token!=t || frame.comp!=c.rdi) {
        frame={}; frame.token=t; frame.tick=GetTickCount64(); identify(frame,c.rdi);
    }
    auto& f=frame.f;
    f.valid=load(c.rdi+layout::raw,f.stored) && load(c.rdi+layout::processed,f.prev);
    f.prevBand=byteAt(c.rdi+layout::band);
    const auto now=GetTickCount64();
    if (f.matched) lastLocal={t,now,c.rdi};
    const bool accepted=f.applied && f.valid && straight(f.stored);
    if (accepted && mode(t)>Vector && now-frame.tick<=maxFrame && current(t,now)) {
        f.first=(f.mount ? mountEdge : edge).exchange(t)!=t;
        delivered.publish(f.mount ? 1u : 0u,{t,now,c.rdi,frame.owner,frame.context,f.first});
    }
    record(t,[&](Interval& stats){
        const unsigned which=f.matched ? 0u : f.mount ? 1u : 2u;
        stats.samples[which]=f;
        if (f.matched) for (unsigned j=0;j<Count;++j) stats.activeFrames[j]+=f.states[j]==On;
        ++stats.frames[which];
        stats.attempts+=f.reached;
        stats.applied+=f.applied;
        stats.accepted+=accepted;
        stats.redirects+=f.read && f.reached &&
            (f.observed.x!=f.native.x || f.observed.y!=f.native.y);
    });
    frame={};
}
unsigned char onKeyed(void* self,void* slot,Ptr r8,Ptr r9) {
    const U64 t=command.load();
    if (!t) return api.keyed.original()(self,slot,r8,r9);
    const auto previous=caller;
    caller={true,false};
    Ptr descriptor{},actor{},components{},inputComp{};
    U32 hash{};
    if (load(reinterpret_cast<Ptr>(slot),descriptor) && descriptor &&
        load(descriptor+layout::descriptorHash,hash) && find(hash)!=Count &&
        load(reinterpret_cast<Ptr>(self)+layout::owner,actor) && actor &&
        load(actor+api.components,components) && components &&
        load(components+layout::inputSlot,inputComp) && inputComp) {
        const bool local=actor==controlledActor();
        const bool mount=!local && paired(controlledActor(),actor,inputComp,api.components,api.actorKey,readField);
        caller.slot=mount ? 1u : 0u;
        caller.hash=hash;
        caller.owner=actor;
        caller.comp=inputComp;
        caller.matched=local || mount;
        U32 key{};
        load(actor+api.actorKey,key);
        const int band=byteAt(inputComp+layout::band);
        const int suppress=byteAt(inputComp+api.blocked+1);
        const bool compare=lastLocal.token==t && GetTickCount64()-lastLocal.tick<=maxFrame;
        record(t,[&](Interval& stats){
            ++stats.keyed[find(hash)];
            if (local) { ++stats.keyedMatched; stats.localBand=band; }
            if (compare) {
                if (inputComp==lastLocal.comp) ++stats.matchedInput;
                else ++stats.differentInput;
            }
            if (!local) { ++stats.keyedOther; stats.otherKey=key; stats.otherBand=band; }
            stats.keyedSuppressed+=suppress==1;
        });
    }
    const auto result=api.keyed.original()(self,slot,r8,r9);
    if (caller.matched && caller.slot==1) {
        const auto a=find(caller.hash);
        if (a!=Count) record(t,[&](Interval& stats){
            ++stats.mountChecks[a];
            stats.mountPassed[a]+=result==0;
        });
    }
    caller=previous;
    return result;
}
// The movement worker has no public callable prototype. Classify its existing
// calls using x64 unwind metadata. Unknown or chained callers stay observational.
Route origin(Ptr ret) noexcept {
    if (caller.chart) return caller.matched ? Chart : DifferentOwner;
    DWORD64 image{};
    const auto info=RtlLookupFunctionEntry(ret,&image,nullptr);
    if (!info || image!=api.image) return Unscoped;
    if (image+info->BeginAddress!=api.movement) return OtherGame;
    // Earlier virtual calls in the same worker have no matching record yet.
    return api.recordSite && ret>api.recordSite ? Movement : Unscoped;
}
bool respond(void* self,U32 hash,bool real,Ptr ret,Provider reader) noexcept {
    const U64 t=command.load();
    if (!t) return real;
    const auto a=find(hash);
    auto countReader=[&](Interval& stats){
        ++stats.activeCalls;
        stats.layerChecks+=reader==Provider::Layered;
    };
    if (a==Count) {
        record(t,countReader);
        return real;
    }
    const auto where=origin(ret);
    const auto now=GetTickCount64();
    const auto ctx=reinterpret_cast<Ptr>(self);
    const bool worker=where==Movement;
    const unsigned slot=caller.chart ? caller.slot : worker && movement.slot==1 ? 1u : 0u;
    const auto intent=delivered.snapshot(slot);
    const bool workerMatch=movement.token==t && now-movement.tick<=maxFrame && movement.slot==slot &&
                           movement.owner && movement.owner==intent.owner;
    const bool matching=caller.chart ? caller.matched && caller.hash==hash &&
                        caller.owner==intent.owner && caller.comp==intent.comp &&
                        (!intent.context || ctx==intent.context) :
                        ctx && ctx==intent.context && (!worker || workerMatch);
    // The timer is claimed only after the native guards pass. A rejected
    // request cannot spend an edge or start a cooldown.
    const bool asked=!real && request(mode(t),a,where,intent.first,now-started(t));
    bool add=false, cooling=false;
    enum Reason { None, NoIntent, Stale, Mismatch, NotOff, Blocked } reason=None;
    if (asked) {
        if (intent.token!=t) reason=NoIntent;
        else if (now-intent.tick>maxFrame) reason=Stale;
        else if (!matching || identifyContext(ctx)!=reader) reason=Mismatch;
        else if (inspect(ctx,hash,readField,reader)!=Off) reason=NotOff;
        else {
            reason=Blocked;
            Ptr parts{},comp{};
            const Ptr actor=caller.chart ? caller.owner : worker ? movement.owner : controlledActor();
            const auto brake=inspect(ctx,keys[Brake],readField,reader);
            if (actor && actor==intent.owner && load(actor+api.components,parts) && parts &&
                load(parts+layout::inputSlot,comp) && comp && comp==intent.comp && permitted(actor,comp,slot==1) &&
                (brake==Off || brake==Missing) && byteAt(ctx+api.accept)==1 && stillHeld(t)) {
                add=delivered.confirm(slot,intent,a==AccKey,now,cooling);
                reason=add || cooling ? None : Stale;
            }
        }
    }
    record(t,[&](Interval& stats){
        countReader(stats);
        stats.workerMiss+=worker && !workerMatch;
        stats.missingIntent+=reason==NoIntent;
        stats.staleIntent+=reason==Stale;
        stats.wrongContext+=reason==Mismatch;
        stats.unavailable+=reason==NotOff;
        stats.restricted+=reason==Blocked;
        stats.mountChanges[a]+=add && slot==1;
        auto& c=stats.actions[a];
        ++c.queries[where]; c.yes+=real; c.changes+=add; c.rejected+=asked && !add && !cooling;
    });
    return real || add;
}

bool onActive(void* self,U32 hash) {
    const Ptr ret=reinterpret_cast<Ptr>(_ReturnAddress());
    return respond(self,hash,api.active.original()(self,hash),ret,Provider::Base);
}
bool onLayerActive(void* self,U32 hash) {
    const Ptr ret=reinterpret_cast<Ptr>(_ReturnAddress());
    return respond(self,hash,api.layerActive.original()(self,hash),ret,Provider::Layered);
}

bool installSteering() {
    std::string missing,err;
    auto& feature=api.steering;
    if (!feature.require({ids::WorldSystem::sInstance,ids::WorldSystem::ActorManager,
                          ids::ClientActorManager::ControlledActor,ids::Actor::Key,ids::Actor::Components,
                          input::MoveBlocked,input::PlayerInputMode,input::ControlGateBranch,
                          ids::InputContext::vftable,ids::InputContext::AcceptEvents,
                          ids::InputContext::ReadActionVector,input::MoveVectorAfterRead,
                          ids::Unclassified::ProperHorseControlsSiteD},&missing)) {
        emit("Forward off on CDAL %s - %s",cdal::build().c_str(),missing.c_str());
        return false;
    }
    api.world=cdal::address(ids::WorldSystem::sInstance);
    api.contextVtable=cdal::address(ids::InputContext::vftable);
    api.manager=cdal::value(ids::WorldSystem::ActorManager).value_or(0);
    api.controlled=cdal::value(ids::ClientActorManager::ControlledActor).value_or(0);
    api.actorKey=cdal::value(ids::Actor::Key).value_or(0);
    api.components=cdal::value(ids::Actor::Components).value_or(0);
    api.blocked=cdal::value(input::MoveBlocked).value_or(0);
    api.accept=cdal::value(ids::InputContext::AcceptEvents).value_or(0);
    const auto expected=cdal::value(input::PlayerInputMode).value_or(0);
    auto off=[&](){
        api.after.reset(); api.stored.reset(); api.gate.reset(); api.vector.reset();
        emit("Forward hook off on CDAL %s - %s",cdal::build().c_str(),err.c_str());
        feature.off(err);
        return false;
    };
    if (!api.world || !api.contextVtable || !api.manager || !api.controlled || !api.actorKey ||
        !api.components || !api.blocked || !api.accept || !expected || expected>255) {
        err="Incomplete input layout"; return off();
    }
    api.expected=static_cast<int>(expected);
    if (!api.vector.install(ids::InputContext::ReadActionVector,&onVector,{"HorseInputProbe", 0},&err)) return off();
    api.gate=cdal::hooks::MidHook::create(input::ControlGateBranch,onGate,{"HorseInputProbe", 0},&err);
    if (!api.gate) return off();
    api.stored=cdal::hooks::MidHook::create(ids::Unclassified::ProperHorseControlsSiteD,onStored,{"HorseInputProbe", 0},&err);
    if (!api.stored) return off();
    api.after=cdal::hooks::MidHook::create(input::MoveVectorAfterRead,onAfter,{"HorseInputProbe", 0},&err);
    if (!api.after) return off();
    return true;
}
bool installActions() {
    std::string missing,err;
    auto& feature=api.actions;
    if (!feature.require({ids::Actor::Components,ids::InputContext::IsActionActive,
                          ids::Unclassified::KeyedWorldLookup,ids::NormalMovementMethod::UpdateWorker,
                          ids::WorldSystem::sInstance,ids::WorldSystem::ActorManager,
                          ids::ClientActorManager::ControlledActor,ids::Actor::Key,
                          ids::InputContext::vftable,ids::InputContext::AcceptEvents,
                          input::MoveBlocked},&missing)) {
        emit("Actions off on CDAL %s - %s",cdal::build().c_str(),missing.c_str());
        return false;
    }
    api.movement=cdal::address(ids::NormalMovementMethod::UpdateWorker);
    api.image=reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
    if (!api.components || !api.image || !api.movement) err="Missing actor or movement data";
    else if (api.keyed.install(ids::Unclassified::KeyedWorldLookup,&onKeyed,{"HorseInputProbe", 0},&err) &&
             api.active.install(ids::InputContext::IsActionActive,&onActive,{"HorseInputProbe", 0},&err)) return true;
    api.keyed.reset();
    emit("Actions hook off on CDAL %s - %s",cdal::build().c_str(),err.c_str());
    feature.off(err);
    return false;
}
// These legacy names describe the original call sites. In the layered
// input vtable the two targets exclusively implement the active and vector
// readers. Verify BOTH slots on the actual receiver before using its layout.
bool installLayered() {
    std::string missing,err;
    auto& feature=api.layered;
    if (!feature.require({ids::RadialCursor::CheckActionB,
                          ids::Unclassified::KeepTwoHandedWeaponSelectedFunctionE,
                          ids::WorldSystem::sInstance,ids::WorldSystem::ActorManager,
                          ids::ClientActorManager::ControlledActor,ids::Actor::Key,ids::Actor::Components,
                          ids::InputContext::vftable,ids::InputContext::AcceptEvents,input::MoveBlocked,
                          ids::Unclassified::KeyedWorldLookup,ids::NormalMovementMethod::UpdateWorker},&missing)) {
        emit("Layered input off on CDAL %s - %s",cdal::build().c_str(),missing.c_str());
        return false;
    }
    api.layerVectorAddress=cdal::address(ids::RadialCursor::CheckActionB);
    api.layerActiveAddress=cdal::address(ids::Unclassified::KeepTwoHandedWeaponSelectedFunctionE);
    if (!api.layerVectorAddress || !api.layerActiveAddress) err="Missing layered input readers";
    else if (api.layerVector.install(ids::RadialCursor::CheckActionB,&onLayerVector,{"HorseInputProbe", 0},&err) &&
             api.layerActive.install(ids::Unclassified::KeepTwoHandedWeaponSelectedFunctionE,
                                     &onLayerActive,{"HorseInputProbe", 0},&err)) return true;
    api.layerVector.reset();
    api.layerVectorAddress=api.layerActiveAddress=0;
    emit("Layered hooks off on CDAL %s - %s",cdal::build().c_str(),err.c_str());
    feature.off(err);
    return false;
}

bool installWorker() {
    std::string missing,err;
    auto& feature=api.acceleration;
    if (!feature.require({ids::NormalMovementMethod::UpdateMovementRecordCall,
                          ids::NormalMovementMethod::UpdateWorker},&missing)) {
        emit("Worker scope off on CDAL %s - %s",cdal::build().c_str(),missing.c_str());
        return false;
    }
    api.recordSite=cdal::address(ids::NormalMovementMethod::UpdateMovementRecordCall);
    api.worker=cdal::hooks::MidHook::create(ids::NormalMovementMethod::UpdateMovementRecordCall,
                                           onWorker,{"HorseInputProbe", 0},&err);
    if (api.worker) return true;
    api.recordSite=0;
    emit("Worker scope hook off on CDAL %s - %s",cdal::build().c_str(),err.c_str());
    feature.off(err);
    return false;
}
void printReport(const Interval& data,U64 now) {
    if (!data.token) return;
    emit("+%llums %s gate=%u analogReads=%u afterRead=%u changedBefore=%u redirected=%u storedForward=%u dropped=%u",
         now-started(data.token),labels[mode(data.token)],data.gates,data.reads,data.attempts,
         data.redirects,data.applied,data.accepted,data.busy);
    emit("  vectorCalls=%u activeCalls=%u contextMiss=%u baseVectors=%u baseChecks=%u layerVectors=%u layerChecks=%u",
         data.vectorCalls,data.activeCalls,data.contextMiss,data.vectorCalls-data.layerVectors,
         data.activeCalls-data.layerChecks,data.layerVectors,data.layerChecks);
    emit("  movement player=%u mount=%u other=%u missedOwner=%u",
         data.workerOwners[0],data.workerOwners[1],data.workerOwners[2],data.workerMiss);
    if (data.missingIntent || data.staleIntent || data.wrongContext || data.unavailable || data.restricted)
        emit("  refused noForward=%u stale=%u mismatch=%u unavailable=%u restricted=%u",
             data.missingIntent,data.staleIntent,data.wrongContext,data.unavailable,data.restricted);
    for (unsigned i=0;i<3;++i) {
        if (!data.frames[i]) continue;
        const auto& f=data.samples[i];
        char states[Count+1]{};
        for (unsigned j=0;j<Count;++j) states[j]=static_cast<char>(f.states[j]);
        emit("  %s n=%u owner=%u controlled=%u mode=%d blocked=%d suppress=%d accepts=%d states=%s"
             " read=%d after=%d valid=%d native=(%.3f,%.3f) seen=(%.3f,%.3f) stored=(%.3f,%.3f)"
             " prevProcessed=(%.3f,%.3f) prevBand=%d context=%s result=%s",
            i==0 ? "local" : i==1 ? "mount" : "other",data.frames[i],f.owner,f.controlled,f.control,f.movement,f.suppress,
            f.accept,states,f.read,f.reached,f.valid,f.native.x,f.native.y,f.observed.x,f.observed.y,
            f.stored.x,f.stored.y,f.prev.x,f.prev.y,f.prevBand,
            f.provider==Provider::Layered ? "layered" : f.provider==Provider::Base ? "base" : "unknown",f.result);
    }
    emit("  chart local=%u localBand=%d other=%u lastOtherOwner=%u lastOtherBand=%d suppressed=%u"
         " sameInput=%u differentInput=%u",data.keyedMatched,data.localBand,data.keyedOther,
         data.otherKey,data.otherBand,data.keyedSuppressed,data.matchedInput,data.differentInput);
    for (unsigned j=0;j<Count;++j) {
        const auto& a=data.actions[j];
        const auto& q=a.queries;
        if (!(q[Chart]+q[Movement]+q[OtherGame]+q[DifferentOwner]+q[Unscoped]+data.activeFrames[j]+data.keyed[j]+data.mountChecks[j])) continue;
        emit("  %s activeFrames=%u condition=%u chart=%u worker=%u otherGame=%u otherOwner=%u unknown=%u active=%u supplied=%u refused=%u mountSupplied=%u mountChecks=%u mountPassed=%u",
             names[j],data.activeFrames[j],data.keyed[j],q[Chart],q[Movement],q[OtherGame],q[DifferentOwner],q[Unscoped],a.yes,a.changes,a.rejected,
             data.mountChanges[j],data.mountChecks[j],data.mountPassed[j]);
    }
}
void monitor() {
    Button button;
    U64 previous=0,last=0;
    for (;;) {
        const auto now=GetTickCount64();
        unsigned keysDown=0;
        const bool front=focused();
        if (front) for (unsigned i=0;i<ModeCount-1;++i)
            if (GetAsyncKeyState(VK_F2+static_cast<int>(i))&0x8000) keysDown|=1u<<i;
        const U64 t=button.update(keysDown,front,now);
        if (t!=previous) {
            command.store(0);
            if (previous) {
                printReport(take(0),now);
                emit("END %s",labels[mode(previous)]);
            }
            if (t) {
                take(t);
                emit("BEGIN %s F%u%s",labels[mode(t)],static_cast<unsigned>(mode(t))+1,!actionsReady && mode(t)>Vector ? " (disabled)" : "");
                command.store(t);
            }
            previous=t;
            last=now;
        } else if (t && now-last>=250) {
            printReport(take(t),now);
            last=now;
        }
        Sleep(t ? 12 : 32);
    }
}
bool in_game_process() {
    wchar_t path[MAX_PATH*4];
    const DWORD n=GetModuleFileNameW(nullptr,path,MAX_PATH*4);
    if (!n || n>=MAX_PATH*4) return false;
    const wchar_t* name=path+n;
    while (name>path && name[-1]!=L'\\' && name[-1]!=L'/') --name;
    return CompareStringOrdinal(name,-1,L"CrimsonDesert.exe",-1,TRUE)==CSTR_EQUAL;
}
DWORD WINAPI start(LPVOID) {
    Sleep(15000);
    wchar_t path[MAX_PATH*4];
    const DWORD n=GetModuleFileNameW(moduleHandle,path,MAX_PATH*4);
    if (!n || n>=MAX_PATH*4) return 0;
    const auto file=std::filesystem::path(path).parent_path()/L"HorseInputProbe.log";
    // Keep the preceding trial through a restart and allow live readers.
    output=_wfsopen(file.c_str(),L"a",_SH_DENYWR);
    if (!output) return 0;
    SYSTEMTIME when{};
    GetLocalTime(&when);
    emit("\nHorseInputProbe 0.2.0 x64  %04d-%02d-%02d %02d:%02d:%02d  pid=%lu",
         when.wYear,when.wMonth,when.wDay,when.wHour,when.wMinute,when.wSecond,GetCurrentProcessId());
    if (!cdal::init()) {
        emit("CDAL not available - %s",cdal::last_error().c_str());
        fclose(output); return 0;
    }
    emit("CDAL %s",cdal::build().c_str());
    if (!installSteering()) { fclose(output); return 0; }
    actionsReady=installActions();
    const bool layered=installLayered();
    const bool worker=actionsReady && installWorker();
    emit("Ready - input mode %d, actions %s, layered %s, worker %s.",api.expected,
         actionsReady?"on":"off",layered?"on":"off",worker?"on":"off");
    emit("Hold F2 watch, F3 forward, F4 +MoveUp (5s). F5 +Run, F6 +Run and Acc, F7 +Standard and Acc (10s).");
    emit("states order Analog MoveUp Run Once Press Dash Acc Brake Vehicle. 0 inactive, 1 active, X masked, - absent, ? unknown.");
    emit("condition counts chart checks. chart/worker/otherGame/otherOwner/unknown count native active queries. supplied counts changes, mountSupplied is a subset.");
    emit("mountPassed counts native mount action checks returning success, including physical input. It cannot confirm gait.");
    emit("read=0 means no matching vector sample. seen is the live movement pair. mount requires reciprocal seat-0 keys.");
    monitor();
    return 0;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if (reason==DLL_PROCESS_ATTACH && in_game_process()) {
        moduleHandle=module;
        if (HANDLE t=CreateThread(nullptr,0,start,nullptr,0,nullptr)) CloseHandle(t);
    }
    return TRUE;
}
