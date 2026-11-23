#include "Configuration.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <stdexcept>

namespace diamond {
namespace {
namespace settings=RPS::Settings;
namespace config=configuration;
using S=config::Setting;

std::string numberText(float value) {
    std::array<char,32> text{};
    const auto written=std::to_chars(text.data(),text.data()+text.size(),value);
    return settings::normalizeValue(settings::ValueType::Float,std::string_view(text.data(),static_cast<std::size_t>(written.ptr-text.data()))).value_or("0.0");
}
settings::ValueType typeOf(const config::Metadata& metadata) {
    return metadata.type==config::Type::Toggle?settings::ValueType::Boolean:
        metadata.type==config::Type::Choice?settings::ValueType::String:settings::ValueType::Float;
}
std::string textOf(const config::Metadata& metadata,float value) {
    switch(metadata.type) {
    case config::Type::Toggle:return value!=0?"true":"false";
    case config::Type::Choice:return metadata.choices[static_cast<std::size_t>(value)];
    default:return numberText(value);
    }
}
bool sameText(std::string_view a,std::string_view b) {
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](char x,char y){
        return (x>='A'&&x<='Z'?x+32:x)==(y>='A'&&y<='Z'?y+32:y);});
}
// The file's text for one option, as a value within its range; nullopt keeps the default.
std::optional<float> valueOf(const config::Metadata& metadata,std::string_view text) {
    switch(metadata.type) {
    case config::Type::Toggle:return text=="true"?1.f:text=="false"?0.f:std::optional<float>{};
    case config::Type::Choice:
        for(std::uint32_t i=0;i<metadata.choiceCount;++i)if(sameText(text,metadata.choices[i]))return static_cast<float>(i);
        return {};
    default: {
        float parsed{};const auto result=std::from_chars(text.data(),text.data()+text.size(),parsed);
        if(result.ec!=std::errc{}||!std::isfinite(parsed))return {};
        return std::clamp(parsed,metadata.minimum,metadata.maximum);
    }
    }
}
bool validValue(const config::Metadata& metadata,float value) {
    if(!std::isfinite(value)||value<metadata.minimum||value>metadata.maximum)return false;
    return metadata.type==config::Type::Number||value==std::floor(value);
}

// DIAMOND.ini's keys before DIAMOND.toml, with the defaults that INI wrote.
struct Legacy {const char* section;const char* oldKey;S id;const char* oldDefault;};
constexpr std::array kLegacy{
    Legacy{"Pouch","bEnabled",S::PouchEnabled,"true"},Legacy{"Pouch","fUpGame",S::PouchUp,"6.7656"},
    Legacy{"Pouch","fForwardGame",S::PouchForward,"9.8"},Legacy{"Pouch","fLeftGame",S::PouchLeft,"7.8844"},
    Legacy{"Pouch","fRotationXDegrees",S::PouchRotationX,"0.0"},Legacy{"Pouch","fRotationYDegrees",S::PouchRotationY,"0.0"},
    Legacy{"Pouch","fRotationZDegrees",S::PouchRotationZ,"0.0"},Legacy{"Pouch","fScale",S::PouchScale,"0.8"},
    Legacy{"GrabArea","fCenterX",S::PickupCenterX,"0.0"},Legacy{"GrabArea","fCenterY",S::PickupCenterY,"4.0"},
    Legacy{"GrabArea","fCenterZ",S::PickupCenterZ,"3.0"},Legacy{"GrabArea","fHalfWidth",S::PickupHalfWidth,"4.0"},
    Legacy{"GrabArea","fHalfHeight",S::PickupHalfHeight,"3.0"},Legacy{"GrabArea","fHalfDepth",S::PickupHalfDepth,"3.0"},
    Legacy{"Feedback","bHaptics",S::Haptics,"true"},Legacy{"Feedback","fHapticIntensity",S::HapticIntensity,"0.35"},
    Legacy{"Feedback","fHapticIntervalSeconds",S::HapticInterval,"0.12"},
    Legacy{"PouchUI","fIndicatorRightGame",S::IndicatorRight,"0.0"},Legacy{"PouchUI","fIndicatorUpGame",S::IndicatorUp,"0.0"},
    Legacy{"PouchUI","fIndicatorOutwardGame",S::IndicatorOutward,"8.0"},Legacy{"PouchUI","fIndicatorTiltDegrees",S::IndicatorTilt,"0.0"},
    Legacy{"PouchUI","fIndicatorTurnDegrees",S::IndicatorTurn,"0.0"},Legacy{"PouchUI","fIndicatorRollDegrees",S::IndicatorRoll,"0.0"},
    Legacy{"PouchUI","bIndicatorFacePlayer",S::IndicatorFacePlayer,"true"},
};
std::span<const settings::LegacyKey> legacyKeys() {
    static const auto keys=[] {
        std::vector<settings::LegacyKey> result;
        for(const auto& legacy:kLegacy) {
            const auto& metadata=config::metadata(legacy.id);
            settings::LegacyKey key{};key.oldKey=legacy.oldKey;key.oldSection=legacy.section;
            key.table=metadata.table;key.key=metadata.key;key.oldDefault=legacy.oldDefault;
            result.push_back(key);
        }
        // The always-on boundary became the outline's visibility.
        settings::LegacyKey outline{};outline.oldKey="bShowGrabZone";outline.oldSection="Feedback";
        outline.table=config::metadata(S::PickupOutline).table;outline.key=config::metadata(S::PickupOutline).key;
        outline.kind=settings::LegacyKind::BooleanToString;outline.oldDefault="true";
        outline.trueText=config::kVisibility[static_cast<std::size_t>(config::Visibility::Always)];
        outline.falseText=config::kVisibility[static_cast<std::size_t>(config::Visibility::Never)];
        result.push_back(outline);
        return result;
    }();
    return keys;
}
}

std::vector<settings::Definition> Configuration::definitions() {
    std::vector<settings::Definition> result;
    for(const auto& metadata:config::kSettings) {
        auto description=std::string(metadata.description);
        if(metadata.type==config::Type::Number)description+=std::format("\nRange: {} to {}.",metadata.minimum,metadata.maximum);
        if(metadata.type==config::Type::Choice) {
            description+="\nChoices:";
            for(std::uint32_t i=0;i<metadata.choiceCount;++i)description+=std::format("{} {}",i?",":"",metadata.choices[i]);
            description+=".";
        }
        result.push_back({metadata.table,metadata.key,metadata.category,std::move(description),settings::Group::Player,
            typeOf(metadata),textOf(metadata,metadata.defaultValue)});
    }
    return result;
}
Configuration::Configuration():values_(defaultValues()) {}
Configuration::~Configuration()=default;
Configuration& Configuration::instance(){static Configuration value;return value;}
bool Configuration::initialize(const std::filesystem::path& directory) {
    std::scoped_lock lock(mutex_);
    if(store_||directory.empty())return false;
    try {
        std::filesystem::create_directories(directory);
        store_=std::make_unique<settings::Store>(
            settings::Files{directory,"DIAMOND",std::string(kFileName),{},
                "## DIAMOND.toml - physical reload options: the ammo pouch, the magazine counter and the weapon counter\n"
                "## Change these in game in the ROCK Family Configurator, or edit this file and restart the game.\n"
                "## Each option has its help above it. Values are true or false, numbers, or one of the choices its help names.\n"
                "## When DIAMOND starts it adds new options with their defaults and rewrites its help lines (##).\n"
                "## Your own notes are kept when they start with a single # on the lines above an option.\n",{}},
            definitions(),settings::LegacyIni{{directory/"DIAMOND.ini"},legacyKeys()});
        (void)loadLocked(true);
        spdlog::info("DIAMOND configuration owner: {}",(directory/kFileName).string());return true;
    }catch(const std::exception& error){store_.reset();spdlog::error("DIAMOND configuration initialization failed: {}",error.what());return false;}
}
bool Configuration::loadLocked(bool startup) {
    store_->load(startup);
    for(const auto& notice:store_->notices())spdlog::info("DIAMOND configuration: {}",notice);
    const auto& problems=store_->messages();
    if(problems!=lastProblems_) {
        for(const auto& problem:problems)spdlog::warn("DIAMOND configuration: {}",problem);
        lastProblems_=problems;
    }
    auto next=defaultValues();
    for(const auto& metadata:config::kSettings) {
        const auto* setting=store_->find(metadata.table,metadata.key);
        if(!setting)continue;
        if(const auto value=valueOf(metadata,setting->value))next[static_cast<std::size_t>(metadata.id)]=*value;
        else spdlog::warn("DIAMOND configuration: {}.{} = {} is not one of its values; using {}",metadata.table,metadata.key,setting->value,textOf(metadata,metadata.defaultValue));
    }
    // Rotations that build no valid frame keep the last complete settings.
    const auto built=makeConfig(next);
    if(!revision_||next!=values_){values_=next;++revision_;mailbox_.publish(built);}
    return problems.empty();
}
config::Status Configuration::snapshot(config::Snapshot* result) const noexcept {
    if(!result||result->size<sizeof(*result))return config::Status::InvalidArgument;
    std::scoped_lock lock(mutex_);
    if(!revision_)return config::Status::NotReady;
    result->count=static_cast<std::uint32_t>(values_.size());result->revision=revision_;
    std::copy(values_.begin(),values_.end(),result->values.begin());
    return config::Status::Ok;
}
config::Status Configuration::setValue(config::Setting id,float value,std::string& error) {
    if(static_cast<std::size_t>(id)>=config::kSettingCount)return config::Status::InvalidArgument;
    const auto& metadata=config::metadata(id);
    if(!validValue(metadata,value))return config::Status::InvalidArgument;
    std::scoped_lock lock(mutex_);
    if(!store_||!revision_)return config::Status::NotReady;
    try {
        // A number within a rounding step of its default is the default.
        const auto text=metadata.type==config::Type::Number&&std::fabs(value-metadata.defaultValue)<1.0e-4f?
            textOf(metadata,metadata.defaultValue):textOf(metadata,value);
        if(!store_->setValue(settings::Group::Player,metadata.table,metadata.key,text)){error=store_->error();return config::Status::IoError;}
        (void)loadLocked(false);return config::Status::Ok;
    }catch(const std::exception& exception){error=exception.what();return config::Status::IoError;}
}
}

