#include "MagazineRest.h"
#include <cassert>
#include <map>
#include <vector>
using namespace diamond;using namespace rock::api;
std::map<std::uint32_t,collision::ObjectRestState> states;
std::vector<std::uint32_t> calls,cancels;
Status result=Status::Ok;
Status ROCK_CALL watch(OwnerToken owner,const collision::ObjectRestRequest* request,collision::ObjectRestState* state) noexcept {
    assert(owner==7&&request->size==sizeof(*request)&&request->version==1&&request->expectedBase);
    calls.push_back(request->reference.referenceFormId);*state=states[request->reference.referenceFormId];return result;
}
Status ROCK_CALL cancel(OwnerToken owner,std::uint32_t id) noexcept {assert(owner==7);cancels.push_back(id);return Status::Ok;}
int main() {
    core::Snapshot frame;frame.sample.frameIndex=30;frame.sample.worldGeneration=1;frame.sample.skeletonGeneration=2;frame.sample.providerGeneration=3;
    frame.providerReady=frame.frikSkeletonReady=true;frame.lifecycleFlags=static_cast<unsigned>(core::LifecycleFlag::PhysicsWriteAllowed);
    grab::HandInteractionState held;held.hand=Hand::Left;held.flags=9;held.phase=grab::HandInteractionPhase::Holding;
    held.targetFormId=10;held.heldBodyCount=1;held.gripSequence=5;held.frameIndex=30;held.worldGeneration=1;held.skeletonGeneration=2;held.providerGeneration=3;
    assert(heldMagazineReference(frame,Hand::Left,held)==10);
    for(auto phase:{grab::HandInteractionPhase::Selecting,grab::HandInteractionPhase::Pulling,grab::HandInteractionPhase::Releasing}) {
        held.phase=phase;assert(!heldMagazineReference(frame,Hand::Left,held));
    }
    held.phase=grab::HandInteractionPhase::Holding;assert(!heldMagazineReference(frame,Hand::Right,held));
    held.frameIndex=28;assert(!heldMagazineReference(frame,Hand::Left,held));held.frameIndex=30;
    ++held.worldGeneration;assert(!heldMagazineReference(frame,Hand::Left,held));--held.worldGeneration;
    held.heldBodyCount=0;assert(!heldMagazineReference(frame,Hand::Left,held));
    collision::Api api{};api.watchObjectRest=&watch;api.cancelObjectRest=&cancel;MagazineRest rest;
    std::array world{MagazineRounds{10,100,101,30,27},MagazineRounds{20,100,101,30,0}};
    states[10]=states[20]=collision::ObjectRestState::Watching;
    assert(rest.update(&api,7,frame,world,{0,10})==Status::Ok);
    assert(std::find(calls.begin(),calls.end(),10)==calls.end()&&std::find(cancels.begin(),cancels.end(),10)!=cancels.end());
    calls.clear();rest.update(&api,7,frame,world,{});assert(std::find(calls.begin(),calls.end(),10)!=calls.end());
    states[10]=states[20]=collision::ObjectRestState::Resting;rest.update(&api,7,frame,world,{});
    calls.clear();for(int i=0;i<20;++i)rest.update(&api,7,frame,world,{});assert(calls.empty());
    rest.update(&api,7,frame,world,{10,0});assert(cancels.back()==10);
    states[10]=collision::ObjectRestState::Watching;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    const auto previousCancels=cancels.size();
    frame.menuBlocking=true;rest.update(&api,7,frame,world,{});assert(cancels.size()==previousCancels);
    calls.clear();frame.menuBlocking=false;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    assert(std::find(calls.begin(),calls.end(),20)==calls.end()); // retired before the menu, never readmitted
    states[10]=collision::ObjectRestState::Resting;rest.update(&api,7,frame,world,{});calls.clear();
    for(int i=0;i<20;++i){frame.menuBlocking=true;rest.update(&api,7,frame,world,{});frame.menuBlocking=false;rest.update(&api,7,frame,world,{});}
    assert(calls.empty()&&cancels.size()==previousCancels);
    calls.clear();states[10]=collision::ObjectRestState::Watching;++frame.sample.worldGeneration;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    result=Status::CapacityFull;assert(rest.update(&api,7,frame,world,{})==Status::CapacityFull);
    result=Status::TargetUnavailable;rest.update(&api,7,frame,world,{});
    result=Status::Ok;states[10]=collision::ObjectRestState::Resting;rest.update(&api,7,frame,world,{});
    // Consuming a reference and later observing it again cannot reuse stale rest.
    rest.update(&api,7,frame,{},{});calls.clear();rest.update(&api,7,frame,world,{});assert(!calls.empty());
    calls.clear();rest.reset();rest.update(&api,7,frame,world,{});assert(!calls.empty());
    // Empty drops expire, never enter ROCK's physics retirement path.
    rest.suspend(&api,7);calls.clear();cancels.clear();
    std::array emptyWorld{MagazineRounds{20,100,101,30,0}};
    frame.deltaSeconds=0;rest.update(&api,7,frame,emptyWorld,{});
    const auto advance=[&](float seconds,std::array<std::uint32_t,2> targets={}) {
        frame.deltaSeconds=seconds;++frame.sample.frameIndex;
        rest.update(&api,7,frame,emptyWorld,targets);
    };
    assert(calls.empty()&&!rest.expired());
    advance(9);assert(!rest.expired());advance(1);assert(rest.expired()==20);
    // Regrab on the expiry frame wins, then a new drop gets a full timer.
    advance(0,{20,0});assert(!rest.expired());advance(0);advance(9);assert(!rest.expired());
    frame.menuBlocking=true;advance(50);assert(!rest.expired());
    frame.menuBlocking=false;advance(1);assert(rest.expired()==20);
    assert(calls.empty());
    // Refill preserves the magazine and returns it to normal retirement.
    emptyWorld[0].rounds=1;advance(1);assert(!rest.expired()&&!calls.empty());
    emptyWorld[0].rounds=0;advance(0);advance(9);assert(!rest.expired());
    ++frame.sample.worldGeneration;advance(1);assert(!rest.expired());
    advance(9);assert(!rest.expired());advance(1);assert(rest.expired()==20);
    // Consumption removes the timer; reused observation cannot expire early.
    rest.update(&api,7,frame,{},{});advance(0);assert(!rest.expired());
    advance(9);assert(!rest.expired());advance(1);assert(rest.expired()==20);
    rest.suspend(&api,7);
    std::array twoEmpty{MagazineRounds{20,100,101,30,0},MagazineRounds{21,100,101,30,0}};
    frame.deltaSeconds=0;++frame.sample.frameIndex;rest.update(&api,7,frame,twoEmpty,{});
    frame.deltaSeconds=10;++frame.sample.frameIndex;rest.update(&api,7,frame,twoEmpty,{});
    const auto firstExpired=rest.expired();assert(firstExpired);
    frame.deltaSeconds=0;++frame.sample.frameIndex;rest.update(&api,7,frame,twoEmpty,{});
    assert(rest.expired()&&rest.expired()!=firstExpired); // failed native deletion cannot starve another
}
