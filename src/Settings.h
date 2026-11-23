#pragma once
#include "AmmoPouch.h"
#include <DIAMOND/Configuration.h>
#include <array>

namespace diamond {
    using Rgb=std::array<float,3>;
    // The magazine counter over a magazine of DIAMOND's.
    struct MagazineCounterConfig {
        bool enabled{true};
        configuration::ShowOn showOn{configuration::ShowOn::Held};
        configuration::CounterStyle style{configuration::CounterStyle::Hud};
        bool capacity{true},caliber{true},fillColors{true},hidePrompt{true};
        Rgb color{1,1,1};
        float lowFraction{.25f},width{4.5f},opacity{.55f},height{1.5f};
    };
    // What DIAMOND puts on ROCK's weapon counter while its reload is bound.
    struct WeaponCounterConfig {
        bool chamberCartridge{true},noMagazineLabel{true},fillColors{true};
        configuration::ReserveUnit reserve{configuration::ReserveUnit::Rounds};
        float lowFraction{.25f};
    };
    struct Config {
        PouchConfig pouch;
        MagazineCounterConfig magazine;
        WeaponCounterConfig weapon;
    };
    using SettingValues=std::array<float,configuration::kSettingCount>;
    // values[Setting], each within its metadata's range.
    Config makeConfig(const SettingValues& values);
    SettingValues defaultValues() noexcept;
    // configuration::kCounterColors[index]; kIndicatorColors is the same list after Theme.
    Rgb paletteColor(std::uint32_t index) noexcept;
    // Amber when rounds are at or below lowFraction of capacity, red when none remain.
    Rgb fillColor(Rgb normal,std::uint32_t rounds,std::uint32_t capacity,float lowFraction) noexcept;
    bool lowAmmo(std::uint32_t rounds,std::uint32_t capacity,float lowFraction) noexcept;
    // The drawing hand is within this many game units of the pickup area.
    inline constexpr float kNearPouchGame=15;
    bool nearPouch(const PouchConfig&,const rock::api::Transform& pouchWorld,const Point& handWorld) noexcept;
}
