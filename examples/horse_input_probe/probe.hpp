#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace hip {
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Ptr = std::uintptr_t;

enum Mode : unsigned { Idle, Watch, Vector, Digital, Run, Accel, Fast, ModeCount };
inline constexpr const char* labels[] = {"idle", "watch", "vector", "MoveUp", "Run", "Run+accel", "Standard+accel"};
constexpr U64 holdLimit(Mode m) { return m>=Run && m<=Fast ? 10000 : 5000; }
constexpr U64 maxFrame = 80;
inline Mode mode(U64 command) { return static_cast<Mode>(command & 255); }
inline U64 started(U64 command) { return command >> 8; }
inline bool current(U64 command, U64 now) { return command && now - started(command) < holdLimit(mode(command)); }

// A timeout, focus change or second key locks out activation until every key is released.
struct Button {
    bool wait = true;
    U64 command = 0;
    U64 update(unsigned mask, bool focused, U64 now) {
        if (!mask) { wait = !focused; return command = 0; }
        if (!focused || wait || (mask & (mask - 1)) || mask >= (1u << (ModeCount-1))) {
            wait = true;
            return command = 0;
        }
        unsigned selected = Watch;
        while ((mask >>= 1) != 0) ++selected;
        if (!command) command = (now << 8) | selected;
        if (selected != mode(command) || !current(command, now)) {
            wait = true;
            command = 0;
        }
        return command;
    }
};

struct Vec { float x = 0, y = 0; };
inline constexpr Vec forward{0, 1};
inline bool straight(Vec a) { return a.x == 0.f && a.y == 1.f; }
inline bool neutral(Vec a) { return std::abs(a.x) < 0.08f && std::abs(a.y) < 0.08f; }
enum Action : unsigned { Analog, Up, RunKey, Once, Press, Dash, AccKey, Brake, Vehicle, Count };
// Asset keys from the game's input map, verified against the game's lowercase name hash.
// The ASI never invokes the engine's allocating string hasher on a worker thread.
inline constexpr U32 keys[] = {0xf623030b, 0xe644ce16, 0x9d910fc4, 0x6e1dff47, 0xb5e8b03c,
                               0x14a5057c, 0xedd763dd, 0x377b9db8, 0xd20de77e};
inline constexpr const char* names[] = {"Analog","MoveUp","Run","Once","Press","Dash","Acc","Brake","Vehicle"};
inline Action find(U32 hash) {
    for (unsigned i=0; i<Count; ++i) if (keys[i]==hash) return static_cast<Action>(i);
    return Count;
}
enum State : char { Missing='-', Off='0', On='1', Masked='X', Unknown='?' };

enum class Provider { Unknown, Base, Layered };
// The same virtual slots have two implementations. The hash buckets have
// the same format, but the context headers and action records differ.
// Bound the walk, match the key twice and treat every invalid read as unknown.
namespace layout {
constexpr Ptr bucketCount=0x70, size=0x74, buckets=0x80, nodes=0x88, bucketStride=256;
constexpr Ptr entries=8, nodeKey=4, nodeAction=8, activeFlag=0x1c, maskFlag=0x1d;
constexpr Ptr layerCount=0x1b0, layerSize=0x1b4, layerBuckets=0x1c0, layerNodes=0x1c8;
constexpr Ptr layerActive=0x5e, layerMask=0x78, activeSlot=0x40, vectorSlot=0x48;
constexpr Ptr movementOwner=0x20;
// Shared movement and seat fields observed in the native controller and vehicle checks.
constexpr Ptr vehicle=0x48, ridingLink=0x18, mountKey=0x10, seat=0x14, seatsEnabled=0xeb, driverKey=0x48;
constexpr Ptr worldInput=0xd8, contexts=0x20, contextCount=0x28, contextList=0x20, firstContext=0x10;
constexpr Ptr owner=8, raw=0x48, processed=0x38, band=0x94, inputSlot=0x1b0, descriptorHash=8;
}
template<class Read> State inspect(Ptr ctx, U32 key, Read read, Provider provider) noexcept {
    if (provider==Provider::Unknown) return Unknown;
    const bool layer=provider==Provider::Layered;
    using namespace layout;
    U32 groups{}, n{}, entriesHere{}, k{}, index{};
    Ptr data{}, list{}, node{}, action{};
    if (!ctx || !read(ctx+(layer ? layerCount : bucketCount),groups) || !read(ctx+(layer ? layerSize : size),n) || !n || !groups ||
        n>65536 || groups>65536 || !read(ctx+(layer ? layerBuckets : buckets),data) || !data || !read(ctx+(layer ? layerNodes : nodes),list) || !list)
        return Unknown;
    const Ptr row=data+(key%groups)*bucketStride;
    if (!read(row,entriesHere) || entriesHere>(bucketStride-entries)/8 || entriesHere>n) return Unknown;
    for (unsigned i=0; i<entriesHere; ++i) {
        const Ptr at=row+entries+8*i;
        if (!read(at,k)) return Unknown;
        if (k!=key) continue;
        if (!read(at+4,index) || index>=n || !read(list+index*sizeof(Ptr),node) || !node ||
            !read(node+nodeKey,k) || k!=key || !read(node+nodeAction,action) || !action) return Unknown;
        unsigned char blocked{}, active{};
        if (!read(action+(layer ? layerMask : maskFlag),blocked) || !read(action+(layer ? layerActive : activeFlag),active)) return Unknown;
        return blocked ? Masked : active ? On : Off;
    }
    return Missing;
}
// Two input owners can receive the same physical movement. Never treat a
// second update as a mount on that evidence alone. Require a reciprocal pair.
template<class Read> bool paired(Ptr player, Ptr mount, Ptr input, Ptr components, Ptr key, Read read) noexcept {
    using namespace layout;
    if (!player || !mount || !input || !components || !key || player==mount) return false;
    Ptr riderParts{},ride{},link{},mountParts{},vehiclePtr{},bound{};
    U32 rider{},target{},linked{},driver{};
    unsigned char seatNo{},enabled{};
    return read(player+key,rider) && rider && read(mount+key,target) && target && target!=rider &&
           read(player+components,riderParts) && riderParts && read(riderParts+vehicle,ride) && ride &&
           read(ride+ridingLink,link) && link && read(link+mountKey,linked) && linked==target &&
           read(link+seat,seatNo) && seatNo==0 && read(mount+components,mountParts) && mountParts &&
           read(mountParts+inputSlot,bound) && bound==input &&
           read(mountParts+vehicle,vehiclePtr) && vehiclePtr &&
           read(vehiclePtr+seatsEnabled,enabled) && enabled &&
           read(vehiclePtr+driverKey,driver) && driver==rider;
}

struct Sample {
    U32 owner{}, controlled{};
    int control=-1, movement=-1, suppress=-1, accept=-1, prevBand=-1;
    Vec native{}, observed{}, stored{}, prev{};
    bool mount{};
    Provider provider=Provider::Unknown;
    const char* result="no-move-read";
    bool matched{}, read{}, reached{}, applied{}, valid{}, first{};
    std::array<State,Count> states{};
    Sample() { states.fill(Unknown); }
};
// The synchronous result at MoveVectorAfterRead is sufficient to steer.
// Some live input paths reach that site without a matching 408 callback.
// Keep known native restrictions, including any earlier non-neutral vector.
inline const char* refusal(const Sample& f, int expected, Mode m, bool actions) {
    if (m<Vector || m>=ModeCount) return "observe";
    if (m>Vector && !actions) return "actions-off";
    if (!f.matched && !f.mount) return "unrelated-owner";
    if (f.control!=expected) return "mode";
    if (f.movement!=0 || f.suppress!=0) return "blocked";
    if (!f.reached) return "unreadable-vector";
    if (!neutral(f.observed) || (f.read && !neutral(f.native))) return "steering-in-use";
    if (f.provider!=Provider::Unknown || f.read) {
        if (f.accept!=1) return "input-inactive";
        if (f.states[Analog]==Masked) return "analog-masked";
        if (f.states[Brake]==On || f.states[Brake]==Masked) return "brake";
        if (f.states[Brake]==Unknown) return "brake-unreadable";
    }
    return nullptr;
}
inline bool canDrive(const Sample& f, int expected, Mode m, bool actions) {
    return refusal(f,expected,m,actions)==nullptr;
}
enum Route : unsigned { Chart, Movement, OtherGame, DifferentOwner, Unscoped, Routes };
// Consume a pulse only on the first eligible request from this actor's
// movement worker. It may ask much later than the initial forward sample.
struct Pulse {
    U64 token{}, last{};
    Ptr owner{};
    bool ready(U64 t, Ptr actor, U64 now) const noexcept {
        return t!=token || owner!=actor || (now>=last && now-last>=500);
    }
};
inline bool request(Mode m, Action a, Route route, bool first, U64 elapsed) {
    if (m==Digital && a==Up) return route==Chart || route==Movement || route==OtherGame;
    if (route!=Chart && route!=Movement) return false;
    if (m<Run || m>Fast) return false;
    if (a==RunKey) return true;
    if (route==Movement) return (m==Accel || m==Fast) && a==AccKey;
    return m==Fast && ((a==Once && first) || (a==Press && elapsed>=200));
}
} // namespace hip
