#pragma once
#include "Profile.h"
#include <array>
#include <span>

namespace diamond {
enum class SoundTrigger {Opening,Closing,Extraction,Insertion,MagazineRelease,MagazineSeated,MagazineGrab,DryFire,BoltRelease};
struct SoundCue {
    std::string id;
    FormKey descriptor;
    SoundTrigger trigger{};
    float progress{},gain{1};
    bool enabled{};
};
struct SoundProfile {FormKey weapon,magazine;std::string animation;std::vector<SoundCue> cues;};
std::vector<SoundProfile> loadSounds(const std::filesystem::path&);
std::vector<SoundProfile> parseSounds(std::string_view bytes);
void applyMissingSoundDefaults(SoundProfile&);
void validateSoundCoverage(const SlidePack&,std::span<const SoundProfile>);
class SoundCueGate {
public:
    void reset() noexcept {fired_.fill(false);}
    void mark(std::size_t index) noexcept {if(index<fired_.size())fired_[index]=true;}
    bool cross(std::size_t index,const SoundCue&,float before,float after) noexcept;
private:
    std::array<bool,64> fired_{};
};
}
