#pragma once
#include "SlideMotion.h"
#include <ROCK/Collision.h>
#include <ROCK/Core.h>
#include <optional>

namespace diamond {
enum class PalmSampleUse { Pickup, Visual };
// The provider constructs this anchor from the wrist and finger bases; its
// translation is in the palm. Never replace missing evidence with the wrist.
inline std::optional<rock::api::Transform> palmSample(std::span<const rock::api::collision::PlayerColliderDescriptorV1> colliders,
    const rock::api::SampleV1& publication,const rock::api::core::SnapshotV1& frame,rock::api::Hand hand,
    PalmSampleUse use=PalmSampleUse::Pickup) noexcept {
    using namespace rock::api::collision;
    if(publication.frameIndex!=frame.frameIndex||publication.worldGeneration!=frame.worldGeneration||
        publication.skeletonGeneration!=frame.skeletonGeneration||publication.providerGeneration!=frame.providerGeneration)return {};
    // A weapon's firing palm intentionally has contacts suppressed. Its live
    // target is still a valid visual anchor; collision enablement is not pose
    // validity. Pickup keeps its original enabled-collider requirement.
    const auto required=static_cast<unsigned>(PlayerColliderFlagV1::Valid)|
        static_cast<unsigned>(use==PalmSampleUse::Pickup?PlayerColliderFlagV1::Enabled:PlayerColliderFlagV1::LifecycleAllowed)|
        static_cast<unsigned>(PlayerColliderFlagV1::PrimaryPalmAnchor)|static_cast<unsigned>(PlayerColliderFlagV1::TransformValid);
    std::optional<rock::api::Transform> result;
    for(const auto& collider:colliders)if(collider.kind==PlayerColliderKindV1::Hand&&collider.hand==hand&&(collider.flags&required)==required) {
        if(result||collider.frameIndex!=frame.frameIndex||!validTransform(collider.transform))return {};
        result=collider.transform;
    }
    return result;
}
}
