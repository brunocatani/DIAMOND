#include "PalmSample.h"
#include <cassert>

int main() {
    using namespace diamond;using namespace rock::api;
    const auto identity=transform(Pose{});auto palm=identity;palm.translate[1]=3;
    // ROCK suppresses dominant-hand collision while the firing grip is held.
    // That does not invalidate its current palm transform for visual use.
    core::Snapshot frame;frame.sample.frameIndex=77;frame.sample.worldGeneration=1;frame.sample.skeletonGeneration=2;frame.sample.providerGeneration=3;
    Sample publication;publication.frameIndex=77;publication.worldGeneration=1;publication.skeletonGeneration=2;publication.providerGeneration=3;
    using Flag=collision::PlayerColliderFlag;
    collision::PlayerColliderDescriptor collider;collider.hand=Hand::Right;collider.frameIndex=77;collider.transform=palm;
    collider.flags=static_cast<unsigned>(Flag::Valid)|static_cast<unsigned>(Flag::PrimaryPalmAnchor)|static_cast<unsigned>(Flag::TransformValid)|
        static_cast<unsigned>(Flag::LifecycleAllowed)|static_cast<unsigned>(Flag::CollisionSuppressed)|static_cast<unsigned>(Flag::FilterKnown);
    std::array colliders{collider};
    assert(!palmSample(colliders,publication,frame,Hand::Right)); // pouch eligibility is unchanged
    const auto visual=palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual);assert(visual);
    colliders[0].flags&=~static_cast<unsigned>(Flag::LifecycleAllowed);
    assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));colliders[0]=collider;
    --colliders[0].frameIndex;assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));colliders[0]=collider;
    ++publication.skeletonGeneration;assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));--publication.skeletonGeneration;
    const std::array duplicate{collider,collider};assert(!palmSample(duplicate,publication,frame,Hand::Right,PalmSampleUse::Visual));
}
