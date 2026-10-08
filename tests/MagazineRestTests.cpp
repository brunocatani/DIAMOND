#include "MagazineRest.h"
#include <cassert>
#include <map>
#include <vector>
using namespace diamond;using namespace rock::api;
std::map<std::uint32_t,object_rest::State> states;
std::vector<std::uint32_t> calls,cancels;
Status result=Status::Ok;
Status ROCK_CALL watch(OwnerToken owner,const object_rest::RequestV1* request,object_rest::State* state) noexcept {
    assert(owner==7&&request->size==sizeof(*request)&&request->version==1&&request->expectedBase);
    calls.push_back(request->reference.referenceFormId);*state=states[request->reference.referenceFormId];return result;
}
Status ROCK_CALL cancel(OwnerToken owner,std::uint32_t id) noexcept {assert(owner==7);cancels.push_back(id);return Status::Ok;}
int main() {
    core::SnapshotV1 frame;frame.frameIndex=30;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    frame.providerReady=frame.frikSkeletonReady=true;frame.lifecycleFlags=static_cast<unsigned>(core::LifecycleFlag::PhysicsWriteAllowed);
    grab::HandInteractionStateV1 held;held.hand=Hand::Left;held.flags=9;held.phase=grab::HandInteractionPhaseV1::Holding;
    held.targetFormId=10;held.heldBodyCount=1;held.gripSequence=5;held.frameIndex=30;held.worldGeneration=1;held.skeletonGeneration=2;held.providerGeneration=3;
    assert(heldMagazineReference(frame,Hand::Left,held)==10);
    for(auto phase:{grab::HandInteractionPhaseV1::Selecting,grab::HandInteractionPhaseV1::Pulling,grab::HandInteractionPhaseV1::Releasing}) {
        held.phase=phase;assert(!heldMagazineReference(frame,Hand::Left,held));
    }
    held.phase=grab::HandInteractionPhaseV1::Holding;assert(!heldMagazineReference(frame,Hand::Right,held));
    held.frameIndex=28;assert(!heldMagazineReference(frame,Hand::Left,held));held.frameIndex=30;
    ++held.worldGeneration;assert(!heldMagazineReference(frame,Hand::Left,held));--held.worldGeneration;
    held.heldBodyCount=0;assert(!heldMagazineReference(frame,Hand::Left,held));
    object_rest::ApiV1 api{sizeof(api),1,&watch,&cancel};MagazineRest rest;
    std::array world{MagazineRounds{10,100,101,30,27},MagazineRounds{20,100,101,30,0}};
    states[10]=states[20]=object_rest::State::Watching;
    assert(rest.update(&api,7,frame,world,{0,10})==Status::Ok);
    assert(std::find(calls.begin(),calls.end(),10)==calls.end()&&cancels.back()==10);
    calls.clear();rest.update(&api,7,frame,world,{});assert(std::find(calls.begin(),calls.end(),10)!=calls.end());
    states[10]=states[20]=object_rest::State::Resting;rest.update(&api,7,frame,world,{});
    calls.clear();for(int i=0;i<20;++i)rest.update(&api,7,frame,world,{});assert(calls.empty());
    rest.update(&api,7,frame,world,{10,0});assert(cancels.back()==10);
    states[10]=object_rest::State::Watching;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    const auto previousCancels=cancels.size();
    frame.menuBlocking=true;rest.update(&api,7,frame,world,{});assert(cancels.size()==previousCancels);
    calls.clear();frame.menuBlocking=false;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    assert(std::find(calls.begin(),calls.end(),20)==calls.end()); // retired before the menu, never readmitted
    states[10]=object_rest::State::Resting;rest.update(&api,7,frame,world,{});calls.clear();
    for(int i=0;i<20;++i){frame.menuBlocking=true;rest.update(&api,7,frame,world,{});frame.menuBlocking=false;rest.update(&api,7,frame,world,{});}
    assert(calls.empty()&&cancels.size()==previousCancels);
    calls.clear();states[10]=object_rest::State::Watching;++frame.worldGeneration;rest.update(&api,7,frame,world,{});assert(!calls.empty());
    result=Status::CapacityFull;assert(rest.update(&api,7,frame,world,{})==Status::CapacityFull);
    result=Status::TargetUnavailable;rest.update(&api,7,frame,world,{});
    result=Status::Ok;states[10]=object_rest::State::Resting;rest.update(&api,7,frame,world,{});
    // Consuming a reference and later observing it again cannot reuse stale rest.
    rest.update(&api,7,frame,{},{});calls.clear();rest.update(&api,7,frame,world,{});assert(!calls.empty());
    calls.clear();rest.reset();rest.update(&api,7,frame,world,{});assert(!calls.empty());
}
