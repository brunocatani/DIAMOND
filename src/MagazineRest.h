#pragma once
#include "MagazineAmmo.h"
#include <ROCK/Core.h>
#include <ROCK/Grab.h>
#include <ROCK/Collision.h>

namespace diamond {
inline std::uint32_t heldMagazineReference(const rock::api::core::Snapshot& frame,
    rock::api::Hand side,const rock::api::grab::HandInteractionState& held) noexcept {
    using Phase=rock::api::grab::HandInteractionPhase;
    return held.hand==side && (held.flags&9)==9 && (held.phase==Phase::Holding||held.phase==Phase::StashCandidate||held.phase==Phase::ConsumeCandidate) &&
        held.targetFormId && held.heldBodyCount && held.gripSequence && held.frameIndex<=frame.sample.frameIndex &&
        frame.sample.frameIndex-held.frameIndex<=1 && held.worldGeneration==frame.sample.worldGeneration &&
        held.skeletonGeneration==frame.sample.skeletonGeneration && held.providerGeneration==frame.sample.providerGeneration?held.targetFormId:0;
}
// Resting IDs are only a runtime acknowledgement cache, never ammunition or
// persisted identity. Loading/lifecycle changes resubmit the real references.
class MagazineRest {
public:
    void reset() noexcept {reset_=true;}
    void suspend(const rock::api::collision::Api* api,rock::api::OwnerToken owner) noexcept {
        if(active_&&api)api->cancelObjectRest(owner,0);
        active_=false;restedCount_=cursor_=cleanup_=emptyCount_=emptyCleanup_=0;held_={};reset_=false;
        elapsed_=0;expired_=0;lastFrame_=0;
    }
    std::uint32_t expired() const noexcept {return expired_;}
    rock::api::Status update(const rock::api::collision::Api* api,rock::api::OwnerToken owner,
        const rock::api::core::Snapshot& frame,std::span<const MagazineRounds> world,std::array<std::uint32_t,2> held) noexcept {
        using namespace rock::api;
        expired_=0;
        if(!api)return Status::NotReady;
        if(!frame.providerReady||!frame.frikSkeletonReady) {suspend(api,owner);return Status::Ok;}
        if(reset_||world_!=frame.sample.worldGeneration||skeleton_!=frame.sample.skeletonGeneration||provider_!=frame.sample.providerGeneration) {
            suspend(api,owner);world_=frame.sample.worldGeneration;skeleton_=frame.sample.skeletonGeneration;provider_=frame.sample.providerGeneration;
        }
        // A menu pauses observation; it does not undo a native retirement or
        // discard its acknowledgement. Generations above still invalidate it.
        if(frame.menuBlocking||frame.configBlocking||
           !(frame.lifecycleFlags&static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)))return Status::Ok;
        active_=true;
        if(lastFrame_!=frame.sample.frameIndex&&std::isfinite(frame.deltaSeconds)&&frame.deltaSeconds>0)
            elapsed_+=frame.deltaSeconds;
        lastFrame_=frame.sample.frameIndex;
        const auto find=[&](std::uint32_t id)->const MagazineRounds* {
            const auto it=std::lower_bound(world.begin(),world.end(),id,[](const auto& value,auto ref){return value.reference<ref;});
            return it!=world.end()&&it->reference==id?&*it:nullptr;
        };
        Status issue=Status::Ok;
        const auto forgetEmpty=[&](std::uint32_t id) {
            const auto end=empty_.begin()+emptyCount_;
            const auto pos=std::lower_bound(empty_.begin(),end,id,[](const auto& a,auto ref){return a.reference<ref;});
            if(pos!=end&&pos->reference==id){std::move(pos+1,end,pos);--emptyCount_;}
        };
        // Held/targeted magazines never expire. A subsequent drop gets ten
        // fresh seconds. Consumed or refilled records lose their timer too.
        for(auto id:held)if(id)forgetEmpty(id);
        for(unsigned work=0;work<4&&emptyCount_;++work) {
            if(emptyCleanup_>=emptyCount_)emptyCleanup_=0;
            const auto id=empty_[emptyCleanup_].reference;const auto* value=find(id);
            if(!value||value->rounds)forgetEmpty(id);
            else {
                if(elapsed_>=empty_[emptyCleanup_].deadline)expired_=id;
                ++emptyCleanup_;
                // An unloaded reference may need retries. Rotate past it so
                // it cannot prevent other expired magazines from disappearing.
                if(expired_)break;
            }
        }
        // Consumed magazines disappear from the authoritative ledger. Reclaim
        // their acknowledgement slots without scanning the entire cache.
        for(unsigned work=0;work<4&&restedCount_;++work) {
            if(cleanup_>=restedCount_)cleanup_=0;
            if(find(rested_[cleanup_]))++cleanup_;
            else {std::move(rested_.begin()+cleanup_+1,rested_.begin()+restedCount_,rested_.begin()+cleanup_);--restedCount_;}
        }
        const auto request=[&](const MagazineRounds* value) {
            if(!value || value->reference==held[0] || value->reference==held[1])return;
            if(!value->rounds) {
                const auto end=empty_.begin()+emptyCount_;
                const auto pos=std::lower_bound(empty_.begin(),end,value->reference,[](const auto& a,auto ref){return a.reference<ref;});
                if(pos!=end&&pos->reference==value->reference) {
                    if(elapsed_>=pos->deadline&&!expired_)expired_=value->reference;
                }else {
                    if(emptyCount_==empty_.size()){issue=Status::CapacityFull;return;}
                    std::move_backward(pos,end,end+1);*pos={value->reference,elapsed_+10.0};++emptyCount_;
                    api->cancelObjectRest(owner,value->reference);
                }
                return;
            }
            forgetEmpty(value->reference);
            const auto end=rested_.begin()+restedCount_,pos=std::lower_bound(rested_.begin(),end,value->reference);
            if(pos!=end&&*pos==value->reference)return;
            collision::ObjectRestRequest target;target.reference.referenceFormId=value->reference;
            target.reference.worldGeneration=frame.sample.worldGeneration;target.reference.skeletonGeneration=frame.sample.skeletonGeneration;
            target.reference.providerGeneration=frame.sample.providerGeneration;
            target.expectedBase=value->rounds?value->fullForm:value->emptyForm;
            collision::ObjectRestState state{};const auto status=api->watchObjectRest(owner,&target,&state);
            if(status==Status::Ok&&state==collision::ObjectRestState::Resting) {
                if(restedCount_==rested_.size()){issue=Status::CapacityFull;return;}
                std::move_backward(pos,end,end+1);*pos=value->reference;++restedCount_;
            }else if(status!=Status::Ok&&status!=Status::RequestQueued&&status!=Status::NotReady&&status!=Status::TargetUnavailable&&status!=Status::Busy)issue=status;
        };
        for(unsigned i=0;i<2;++i)if(held[i]&&held[i]!=held_[i]&&find(held[i])) {
            const auto end=rested_.begin()+restedCount_,pos=std::lower_bound(rested_.begin(),end,held[i]);
            if(pos!=end&&*pos==held[i]){std::move(pos+1,end,pos);--restedCount_;}
            api->cancelObjectRest(owner,held[i]);
        }
        for(auto previous:held_)if(previous!=held[0]&&previous!=held[1])request(find(previous));
        held_=held;
        // Fresh engine references sort at the end. Give the newest drop an
        // immediate attempt; older/unloaded records get a bounded round robin.
        if(!world.empty())request(&world.back());
        for(unsigned work=0;work<4&&!world.empty();++work){if(cursor_>=world.size())cursor_=0;request(&world[cursor_++]);}
        return issue;
    }
private:
    struct Empty {std::uint32_t reference{};double deadline{};};
    std::array<Empty,MagazineAmmo::kWorldLimit> empty_{};
    std::size_t emptyCount_{},emptyCleanup_{};
    double elapsed_{};
    std::uint64_t lastFrame_{};
    std::uint32_t expired_{};
    std::array<std::uint32_t,MagazineAmmo::kWorldLimit> rested_{};
    std::array<std::uint32_t,2> held_{};
    std::size_t restedCount_{},cursor_{},cleanup_{};
    std::uint32_t world_{},skeleton_{},provider_{};
    bool active_{},reset_{};
};
}
