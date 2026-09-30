#include "AmmoPouch.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <cmath>
#include <stdexcept>

namespace diamond {
PouchConfig loadPouchConfig(const std::filesystem::path& path) {
    std::ifstream input(path);nlohmann::json j;input>>j;
    PouchConfig result;
    const auto& t=j.at("chestLocal");
    const auto r=t.at("rotate").get<std::array<float,9>>();const auto p=t.at("translate").get<std::array<float,3>>();
    std::copy(r.begin(),r.end(),result.chestLocal.rotate);std::copy(p.begin(),p.end(),result.chestLocal.translate);
    result.chestLocal.scale=t.at("scale").get<float>();
    result.grabCenter=j.at("grabCenter").get<Point>();result.grabHalfExtents=j.at("grabHalfExtents").get<Point>();
    if(!validTransform(result.chestLocal)||result.chestLocal.scale<.1f||result.chestLocal.scale>3)throw std::runtime_error("Invalid chest pouch transform");
    for(int i=0;i<3;++i)if(!std::isfinite(result.grabCenter[i])||!std::isfinite(result.grabHalfExtents[i])||result.grabHalfExtents[i]<=0||result.grabHalfExtents[i]>50)
        throw std::runtime_error("Invalid chest pouch grab area");
    return result;
}
bool insidePouch(const PouchConfig& config,const rock::api::Transform& world,const Point& hand) noexcept {
    if(!validTransform(world))return false;
    const auto local=transformPoint(inverse(world),hand);
    for(int i=0;i<3;++i)if(!std::isfinite(local[i])||std::abs(local[i]-config.grabCenter[i])>config.grabHalfExtents[i])return false;
    return true;
}
}
