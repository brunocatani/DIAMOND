#include <openvr.h>
#include <algorithm>

namespace diamond {
// Existing ROCK frame owner only. One-shot pulses require no timer/thread or
// stop command: the caller simply stops issuing them when availability ends.
void pulsePouchHaptic(float intensity,bool rightHand) noexcept {
    auto* system=vr::VRSystem();if(!system)return;
    const auto index=system->GetTrackedDeviceIndexForControllerRole(rightHand?vr::TrackedControllerRole_RightHand:vr::TrackedControllerRole_LeftHand);
    if(index==vr::k_unTrackedDeviceIndexInvalid||!system->IsTrackedDeviceConnected(index))return;
    const auto pulse=static_cast<unsigned short>(std::clamp(intensity,0.f,1.f)*3000.f);
    if(pulse)system->TriggerHapticPulse(index,0,pulse);
}
}
