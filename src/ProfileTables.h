#pragma once
#include "Profile.h"
#include "OperatingFingers.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>

namespace diamond {
// Both source-authoring arrays and compact runtime references use the same
// decoder. No file-global cache or pointers into the temporary JSON survive.
template<class Decoder> class CurveTable {
public:
    CurveTable(const nlohmann::json& root, Decoder decode) : root_(root), decode_(std::move(decode)),
        curves_(root.contains("curves")?root.at("curves").size():0) {
        if(root.contains("curves")&&!root.at("curves").is_array())throw std::runtime_error("Invalid curve table");
    }
    SharedCurve<Pose> read(const nlohmann::json& value) {
        if(value.is_array())return decode_(value);
        if(!value.is_object()||value.size()!=1||!value.contains("curve")||!value.at("curve").is_number_unsigned())
            throw std::runtime_error("Invalid curve reference");
        const auto index=value.at("curve").get<std::size_t>();
        if(index>=curves_.size())throw std::runtime_error("Curve reference outside table");
        if(!curves_[index])curves_[index]=decode_(root_.at("curves")[index]);
        return *curves_[index];
    }
private:
    const nlohmann::json& root_;
    Decoder decode_;
    std::vector<std::optional<SharedCurve<Pose>>> curves_;
};
inline void readProfileHands(const nlohmann::json& profile,const nlohmann::json& root,Profile& target) {
    target.templateId=profile.value("template",root.value("template",std::string{}));
    const auto feed=profile.find("feed");
    const auto* value=feed!=profile.end()?&*feed:root.contains("feed")?&root.at("feed"):nullptr;
    if(value)target.feed=Profile::Feed{value->at("unitLoading").get<bool>(),value->at("tubeFeed").get<bool>(),value->at("loadWhileClosed").get<bool>()};
    if(!profile.contains("operatingFingers")||profile.at("operatingFingers").is_array()) {
        readOperatingFingers(profile,target);return;
    }
    const auto& ref=profile.at("operatingFingers");
    if(!ref.is_object()||ref.size()!=1||!ref.contains("hands")||!ref.at("hands").is_number_unsigned()||
        !root.contains("hands")||!root.at("hands").is_array()||ref.at("hands").get<std::size_t>()>=root.at("hands").size())
        throw std::runtime_error("Invalid operating hand reference");
    readOperatingFingers(nlohmann::json{{"operatingFingers",root.at("hands")[ref.at("hands").get<std::size_t>()]}},target);
}
}
