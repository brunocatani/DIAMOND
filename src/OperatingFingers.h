#pragma once
#include "SlideMotion.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <stdexcept>

namespace diamond {
inline void readOperatingFingers(const nlohmann::json& profile,Profile& target) {
    if(!profile.contains("operatingFingers"))return;
    const auto require=[](bool valid,const char* why){if(!valid)throw std::runtime_error(why);};
    const auto& hands=profile.at("operatingFingers");
    // One or both hands: a hand without authored fingers keeps ROCK's pose.
    require(hands.is_array()&&!hands.empty()&&hands.size()<=2,"Operating fingers name one or two physical hands");
    for(const auto& hand:hands) {
        const auto side=hand.at("hand").get<std::string>();
        require(side=="left"||side=="right","Invalid operating finger hand");
        auto& saved=target.operatingFingers[side=="left"?0:1];
        require(saved.hand==rock::api::Hand::None,"Duplicate operating finger hand");
        require(!hand.contains("placement")&&!hand.contains("worldTransform"),"Operating fingers cannot carry wrist authority");
        require(hand.at("fingerLocalTransformMask")==0x7fff,"Operating finger chain must be complete");
        const auto& joints=hand.at("fingerLocalTransforms");
        require(joints.is_array()&&joints.size()==15,"Operating fingers require fifteen joints");
        saved.hand=side=="left"?rock::api::Hand::Left:rock::api::Hand::Right;
        for(std::size_t i=0;i<saved.joints.size();++i) {
            auto& t=saved.joints[i];const auto& joint=joints[i];
            const auto r=joint.at("rotate").get<std::array<float,9>>();
            const auto p=joint.at("translate").get<std::array<float,3>>();
            // Maker active matrices -> ROCK/Ni basis rows, exactly once.
            for(int row=0;row<3;++row)for(int col=0;col<3;++col)t.rotate[row*3+col]=r[col*3+row];
            std::copy(p.begin(),p.end(),t.translate);t.scale=joint.at("scale").get<float>();
            require(validTransform(t),"Invalid operating finger transform");
        }
    }
}
}
