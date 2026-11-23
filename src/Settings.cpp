#include "Settings.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace diamond {
namespace {
using S=configuration::Setting;
// Degrees about one axis of the chest (pouch) or panel (indicator) frame.
rock::api::Transform axisRotation(int axis,float degrees) {
    const auto half=degrees*std::numbers::pi_v<float>/360.f;
    Pose rotation;rotation.quaternion={0,0,0,std::cos(half)};rotation.quaternion[axis]=std::sin(half);
    return transform(rotation);
}
}
SettingValues defaultValues() noexcept {
    SettingValues values{};
    for(const auto& setting:configuration::kSettings)values[static_cast<std::size_t>(setting.id)]=setting.defaultValue;
    return values;
}
Rgb paletteColor(std::uint32_t index) noexcept {
    // configuration::kCounterColors order.
    constexpr std::array<Rgb,10> colors{{
        {.94f,.97f,.96f},{1.f,.71f,.24f},{.24f,1.f,.65f},{.38f,.78f,.85f},{.35f,.55f,1.f},
        {1.f,.3f,.25f},{1.f,.5f,.15f},{1.f,.92f,.3f},{1.f,.45f,.75f},{.7f,.45f,1.f}}};
    return colors[std::min<std::size_t>(index,colors.size()-1)];
}
bool lowAmmo(std::uint32_t rounds,std::uint32_t capacity,float lowFraction) noexcept {
    return capacity&&static_cast<float>(rounds)<=lowFraction*static_cast<float>(capacity);
}
Rgb fillColor(Rgb normal,std::uint32_t rounds,std::uint32_t capacity,float lowFraction) noexcept {
    if(!rounds)return paletteColor(5);
    return lowAmmo(rounds,capacity,lowFraction)?paletteColor(1):normal;
}
Config makeConfig(const SettingValues& values) {
    const auto value=[&](S id){return values[static_cast<std::size_t>(id)];};
    const auto on=[&](S id){return value(id)!=0;};
    const auto index=[&](S id){return static_cast<std::uint32_t>(value(id));};
    Config result;auto& pouch=result.pouch;
    rock::api::Transform base;const float basis[9]{0,0,1,1,0,0,0,1,0};std::copy_n(basis,9,base.rotate);
    auto adjustment=transform(Pose{});
    for(int axis=0;axis<3;++axis)adjustment=compose(axisRotation(axis,value(static_cast<S>(static_cast<int>(S::PouchRotationX)+axis))),adjustment);
    pouch.chestLocal=compose(adjustment,base);
    pouch.chestLocal.translate[0]=value(S::PouchUp);pouch.chestLocal.translate[1]=value(S::PouchForward);pouch.chestLocal.translate[2]=value(S::PouchLeft);
    pouch.chestLocal.scale=value(S::PouchScale);
    pouch.grabCenter={value(S::PickupCenterX),value(S::PickupCenterY),value(S::PickupCenterZ)};
    pouch.grabHalfExtents={value(S::PickupHalfWidth),value(S::PickupHalfHeight),value(S::PickupHalfDepth)};
    pouch.outline=static_cast<Visibility>(index(S::PickupOutline));
    pouch.enabled=on(S::PouchEnabled);pouch.haptics=on(S::Haptics);
    pouch.hapticIntensity=value(S::HapticIntensity);pouch.hapticInterval=value(S::HapticInterval);
    pouch.indicatorShow=static_cast<Visibility>(index(S::IndicatorShow));
    pouch.showStatus=on(S::IndicatorStatus);pouch.showMagazines=on(S::IndicatorMagazines);pouch.showRounds=on(S::IndicatorRounds);
    pouch.statusColors=on(S::IndicatorStatusColors);pouch.indicatorColor=index(S::IndicatorColor);
    pouch.indicatorSize=value(S::IndicatorSize);pouch.indicatorOpacity=value(S::IndicatorOpacity);
    pouch.indicatorOffset={value(S::IndicatorRight),value(S::IndicatorUp),value(S::IndicatorOutward)};
    for(int axis=0;axis<3;++axis)
        pouch.indicatorRotation=compose(axisRotation(axis,value(static_cast<S>(static_cast<int>(S::IndicatorTilt)+axis))),pouch.indicatorRotation);
    pouch.indicatorFacePlayer=on(S::IndicatorFacePlayer);
    auto& magazine=result.magazine;
    magazine.enabled=on(S::MagazineEnabled);magazine.showOn=static_cast<configuration::ShowOn>(index(S::MagazineShowOn));
    magazine.style=static_cast<configuration::CounterStyle>(index(S::MagazineStyle));
    magazine.capacity=on(S::MagazineCapacity);magazine.caliber=on(S::MagazineCaliber);magazine.color=paletteColor(index(S::MagazineColor));
    magazine.fillColors=on(S::MagazineFillColors);magazine.lowFraction=value(S::MagazineLowPercent)/100;
    magazine.width=value(S::MagazineSize);magazine.opacity=value(S::MagazineOpacity);magazine.height=value(S::MagazineHeight);
    magazine.hidePrompt=on(S::MagazineHidePrompt);
    auto& weapon=result.weapon;
    weapon.chamberCartridge=on(S::WeaponChamberCartridge);weapon.noMagazineLabel=on(S::WeaponNoMagazineLabel);
    weapon.reserve=static_cast<configuration::ReserveUnit>(index(S::WeaponReserve));
    weapon.fillColors=on(S::WeaponFillColors);weapon.lowFraction=value(S::WeaponLowPercent)/100;
    if(!validTransform(pouch.chestLocal)||!validTransform(pouch.indicatorRotation))throw std::runtime_error("Invalid DIAMOND pouch rotation");
    return result;
}
namespace {
bool withinPickup(const PouchConfig& config,const rock::api::Transform& world,const Point& hand,float margin) noexcept {
    if(!config.enabled||!validTransform(world))return false;
    const auto local=transformPoint(inverse(world),hand);
    for(int i=0;i<3;++i)if(!std::isfinite(local[i])||std::abs(local[i]-config.grabCenter[i])>config.grabHalfExtents[i]+margin)return false;
    return true;
}
}
bool insidePouch(const PouchConfig& config,const rock::api::Transform& world,const Point& hand) noexcept {
    return withinPickup(config,world,hand,0);
}
bool nearPouch(const PouchConfig& config,const rock::api::Transform& world,const Point& hand) noexcept {
    // The margin is in game units; the pickup box is in pouch-local units.
    return withinPickup(config,world,hand,world.scale>0?kNearPouchGame/world.scale:kNearPouchGame);
}
}
