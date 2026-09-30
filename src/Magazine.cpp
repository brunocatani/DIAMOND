#include "Magazine.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace diamond {
namespace {
using Json=nlohmann::json;
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
rock::api::Transform authoringMatrix(const Json& j) {
    rock::api::Transform t;
    const auto r=j.at("rotate").get<std::array<float,9>>();const auto p=j.at("translate").get<Point>();
    // HandPoseLibrary::transformJson writes the active rotation matrix for
    // column vectors. ROCK copies its public rotation directly to Ni basis
    // rows, whose point transform uses transpose(R). Convert once here, for
    // BOTH wrist placement and finger locals; translations/scales stay native.
    for(int row=0;row<3;++row)for(int col=0;col<3;++col)t.rotate[row*3+col]=r[col*3+row];
    std::copy(p.begin(),p.end(),t.translate);t.scale=j.at("scale").get<float>();
    require(validTransform(t),"Invalid magazine/hand transform");return t;
}
rock::api::Transform pose(const Json& j) {
    const auto v=j.get<std::array<float,10>>();
    require(std::abs(v[7]-v[8])<.0001f&&std::abs(v[7]-v[9])<.0001f,"Nonuniform magazine pose");
    auto t=transform({{v[0],v[1],v[2]},{v[3],v[4],v[5],v[6]},v[7]});
    require(validTransform(t),"Invalid source magazine pose");return t;
}
Point position(const rock::api::Transform& t){return {t.translate[0],t.translate[1],t.translate[2]};}
Point subtract(Point a,const Point& b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
float dot(const Point& a,const Point& b){float v=0;for(int i=0;i<3;++i)v+=a[i]*b[i];return v;}
}
std::vector<MagazineProfile> loadMagazines(const std::filesystem::path& path) {
    require(std::filesystem::file_size(path)<=1024*1024,"Magazine data too large");
    std::ifstream input(path);Json root;input>>root;
    require(root.at("format")=="diamond-magazine-profiles"&&root.at("version")==1&&root.at("weapon")=="Glock19x.esp:000f9b","Unsupported magazine pack");
    std::vector<MagazineProfile> result;
    require(root.at("magazines").is_array()&&root.at("magazines").size()<=7,"Invalid magazine catalog");
    for(const auto& j:root.at("magazines")) {
        MagazineProfile p;const auto record=j.at("record").get<std::string>();
        require(record.starts_with("Glock19x.esp:")&&record.size()==19,"Invalid magazine identity");
        // FormKey uses the same lowercase plugin identity as the slide loader.
        std::size_t used{};p.record={"glock19x.esp",static_cast<std::uint32_t>(std::stoul(record.substr(13),&used,16))};
        require(used==6&&p.record.localId>0&&std::none_of(result.begin(),result.end(),[&](const auto& m){return m.record==p.record;}),"Duplicate magazine");
        p.model=j.at("model").get<std::string>();p.capacity=j.at("capacity").get<std::uint32_t>();require(p.capacity>0&&p.capacity<=65535,"Invalid capacity");
        p.sharedBody=j.at("rail").value("sharedBody",false);
        require(j.at("fullName")=="WeaponMagazine"&&j.at("emptyName")== (p.sharedBody?"WeaponMagazine":"WeaponExtra3"),"Unsupported magazine roots");
        require(p.sharedBody==(p.record.localId==0x2e6c),"Unexpected shared-body magazine identity");
        require((j.at("rail").at("fullTrack")==j.at("rail").at("emptyTrack"))==p.sharedBody,"Inconsistent magazine body tracks");
        p.seat=pose(j.at("seat"));
        const auto& rail=j.at("rail");require(rail.at("version")==1&&rail.at("connectionName")=="P-Mag","Invalid rail source");
        p.outward=rail.at("outwardInWeapon").get<Point>();p.travel=rail.at("travel");p.captureRadius=rail.at("captureRadius");p.releaseMargin=rail.at("releaseMargin");
        p.dropSeconds=rail.at("animationSeconds");require(std::isfinite(p.dropSeconds)&&p.dropSeconds>0&&p.dropSeconds<=2,"Invalid magazine extraction duration");
        require(std::abs(dot(p.outward,p.outward)-1)<.001f&&std::isfinite(p.travel)&&p.travel>0&&p.travel<1000&&
            std::isfinite(p.captureRadius)&&p.captureRadius>0&&p.captureRadius<p.travel&&std::isfinite(p.releaseMargin)&&p.releaseMargin>0,"Invalid insertion rail");
        const auto& grip=j.at("grip");const auto& placement=grip.at("placement");
        require(grip.at("hand")=="left"&&grip.at("convention")=="fallout4-first-person-native-parent-local-v1"&&
            grip.at("rotationLayout")=="row-major-3x3"&&grip.at("units")=="fallout4-game-units"&&
            placement.at("ownerRecord")==record&&placement.at("ownerModel")==p.model&&placement.at("anchorName")=="WeaponMagazine"&&
            grip.at("fingerLocalTransformMask")==32767,"Magazine grip identity mismatch");
        p.gripId=grip.at("id").get<std::string>();p.handInMagazine=authoringMatrix(placement.at("handInAnchor"));
        const auto& fingers=grip.at("fingerLocalTransforms");require(fingers.size()==15,"Incomplete finger pose");
        for(std::size_t i=0;i<15;++i) {
            const auto name="LArm_Finger"+std::to_string(i/3+1)+std::to_string(i%3+1);
            require(fingers[i].at("bone")==name,"Incorrect finger order");p.fingers[i]=authoringMatrix(fingers[i]);
        }
        require(j.at("parts").is_array()&&!j.at("parts").empty()&&j.at("parts").size()<=16,"Missing magazine part poses");
        for(const auto& part:j.at("parts"))p.parts.push_back({part.at("name").get<std::string>(),pose(part.at("pose"))});
        result.push_back(std::move(p));
    }
    return result;
}
void validateMagazineCoverage(const SlidePack& pack,std::span<const MagazineProfile> magazines) {
    require(magazines.size()==7,"Expected all seven authored Glock magazine grips");
    for(const auto& variant:pack.variants) {
        require(std::count_if(magazines.begin(),magazines.end(),[&](const auto& m){return m.record==variant.magazine;})==1,
            "Slide/magazine catalog identity mismatch; physical reload cannot bind");
    }
    for(const auto& mag:magazines)require(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine==mag.record;}),"Magazine grip is outside the slide catalog");
}
bool MagazineMotion::eject() noexcept {
    if(phase_!=MagazinePhase::Seated)return false;phase_=MagazinePhase::Waiting;return true;
}
void MagazineMotion::supply(const MagazineProfile& p,const rock::api::Transform& hand) noexcept {
    if(phase_!=MagazinePhase::Waiting)return;
    pose_=compose(hand,inverse(p.handInMagazine));previous_=subtract(position(pose_),position(p.seat));phase_=MagazinePhase::Free;waitingForPhysicalExit_=false;
}
void MagazineMotion::move(const MagazineProfile& p,const rock::api::Transform& hand,const rock::api::Transform* physical,bool captureEnabled) noexcept {
    if(!carried()||!validTransform(hand))return;
    const auto freePose=compose(hand,inverse(p.handInMagazine));const auto offset=subtract(position(physical?*physical:freePose),position(p.seat));
    if(phase_==MagazinePhase::Free) {
        if(waitingForPhysicalExit_) {
            // The solved body trails the wrist. After withdrawal, do not let
            // its outward sweep immediately capture the same guide again.
            pose_=freePose;previous_=offset;
            const auto distance=std::clamp(dot(offset,p.outward),0.f,p.travel);
            Point difference{};for(int i=0;i<3;++i)difference[i]=offset[i]-p.outward[i]*distance;
            if(dot(difference,difference)>p.captureRadius*p.captureRadius)waitingForPhysicalExit_=false;
            return;
        }
        const auto step=subtract(offset,previous_);const auto length=dot(step,step);
        // Closest points between the swept free magazine and the FINITE
        // insertion segment. Preserve the depth reached, including side entry.
        const float along=dot(step,p.outward),start=dot(previous_,p.outward);
        const float denominator=length-along*along;
        float u=denominator>std::max(1e-8f,length*1e-6f)?std::clamp((along*start-dot(step,previous_))/denominator,0.f,1.f):0;
        const float distance=std::clamp(start+u*along,0.f,p.travel);
        if(length>1e-10f)u=std::clamp((along*distance-dot(step,previous_))/length,0.f,1.f);
        Point difference{};for(int i=0;i<3;++i)difference[i]=previous_[i]+u*step[i]-p.outward[i]*distance;
        pose_=freePose;previous_=offset;
        if(!captureEnabled||dot(difference,difference)>p.captureRadius*p.captureRadius)return;
        phase_=MagazinePhase::Rail;railStartHand_=position(hand);railStartDistance_=distance;
    }
    const float distance=std::max(0.f,railStartDistance_+dot(subtract(position(hand),railStartHand_),p.outward));
    pose_=p.seat;for(int i=0;i<3;++i)pose_.translate[i]+=p.outward[i]*distance;
    if(distance>p.travel+p.releaseMargin){phase_=MagazinePhase::Free;pose_=freePose;previous_=offset;waitingForPhysicalExit_=physical!=nullptr;}
    else if(distance<=p.travel*.005f){phase_=MagazinePhase::Seating;pose_=p.seat;}
    else phase_=MagazinePhase::Rail;
}
}
