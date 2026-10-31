#include "Magazine.h"
#include "SourcePath.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace diamond {
namespace {
using Json=nlohmann::json;
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
FormKey form(const Json& j) {
    const auto s=j.get<std::string>();const auto split=s.find(':');
    require(split!=std::string::npos&&split>0&&split<255,"Invalid magazine form");
    FormKey k{s.substr(0,split)};require(k.plugin.find_first_of("/\\")==std::string::npos,"Invalid plugin filename");
    std::transform(k.plugin.begin(),k.plugin.end(),k.plugin.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    const auto r=std::from_chars(s.data()+split+1,s.data()+s.size(),k.localId,16);
    require(r.ec==std::errc{}&&r.ptr==s.data()+s.size()&&k.localId&&k.localId<=0xffffff,"Invalid magazine form ID");return k;
}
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
    const auto size=std::filesystem::file_size(path);require(size>0,"Magazine data is empty");
    std::ifstream input(path,std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(input.read(bytes.data(),static_cast<std::streamsize>(size))),"Incomplete magazine file");return parseMagazines(bytes);
}
std::vector<MagazineProfile> parseMagazines(std::string_view bytes) {
    require(!bytes.empty(),"Magazine data is empty");const auto root=Json::parse(bytes);
    require(root.at("format")=="diamond-magazine-profiles"&&root.at("version")==3,"Unsupported magazine pack");
    (void)form(root.at("weapon"));
    std::vector<MagazineProfile> result;
    require(root.at("magazines").is_array()&&root.at("magazines").size()<=64,"Invalid magazine catalog");
    for(const auto& j:root.at("magazines")) {
        MagazineProfile p;const auto record=j.at("record").get<std::string>();
        p.record=form(j.at("record"));require(std::none_of(result.begin(),result.end(),[&](const auto& m){return m.record==p.record;}),"Duplicate magazine");
        // World objects come only from the generated ESP's bindings.
        require(!j.contains("worldFull")&&!j.contains("worldEmpty"),"Logical magazines cannot embed installation FormIDs");
        p.emptyHidePrefix=j.at("emptyHidePrefix");
        if(j.contains("emptyHideNodes")) {
            require(j.at("emptyHideNodes").is_array()&&j.at("emptyHideNodes").size()<=16,"Invalid magazine payload selectors");
            for(const auto& node:j.at("emptyHideNodes")) {
                auto name=node.get<std::string>();
                require(!name.empty()&&name.size()<128&&name!="WeaponMagazine"&&std::find(p.emptyHideNodes.begin(),p.emptyHideNodes.end(),name)==p.emptyHideNodes.end(),"Invalid magazine payload node");
                p.emptyHideNodes.push_back(std::move(name));
            }
        }
        if(j.contains("parkedMagazinePaths"))p.parkedMagazinePaths=j.at("parkedMagazinePaths").get<std::vector<std::string>>();
        else if(j.contains("parkedMagazinePath"))p.parkedMagazinePaths.push_back(j.at("parkedMagazinePath").get<std::string>());
        require(p.parkedMagazinePaths.size()<=14,"Spare branches exceed the collision source capacity");
        for(std::size_t i=0;i<p.parkedMagazinePaths.size();++i) {
            const auto& path=p.parkedMagazinePaths[i];require(validSourcePath(path),"Invalid parked magazine root");
            require(std::find(p.parkedMagazinePaths.begin(),p.parkedMagazinePaths.begin()+i,path)==p.parkedMagazinePaths.begin()+i,"Duplicate parked magazine root");
        }
        p.model=j.at("model").get<std::string>();p.capacity=j.at("capacity").get<std::uint32_t>();require(p.capacity>0&&p.capacity<=65535,"Invalid capacity");
        p.unitLoading=j.value("unitLoading",false);
        p.sharedBody=j.at("rail").value("sharedBody",false);
        if(j.contains("fullPath"))p.fullPath=j.at("fullPath");
        if(j.contains("emptyPath"))p.emptyPath=j.at("emptyPath");
        else if(p.sharedBody)p.emptyPath=p.fullPath;
        require(validSourcePath(p.fullPath)&&validSourcePath(p.emptyPath)&&
            sourceLeaf(p.fullPath)==j.at("fullName").get<std::string>()&&sourceLeaf(p.emptyPath)==j.at("emptyName").get<std::string>(),"Invalid magazine native paths");
        require((p.fullPath==p.emptyPath)==p.sharedBody,"Inconsistent magazine root paths");
        require(p.sharedBody||(!p.fullPath.starts_with(p.emptyPath+"/")&&!p.emptyPath.starts_with(p.fullPath+"/")),"Separate magazine carriers must be independent branches");
        for(const auto& path:p.parkedMagazinePaths)require(path!=p.fullPath&&path!=p.emptyPath&&!p.fullPath.starts_with(path+"/")&&!p.emptyPath.starts_with(path+"/"),"Parked magazine aliases active body");
        require(!p.isPayload(sourceLeaf(p.fullPath)),"Payload selector hides magazine body");
        for(const auto* field:{"excludedFullPieces","excludedEmptyPieces"})if(j.contains(field)) {
            const bool full=std::string_view(field)=="excludedFullPieces";auto& list=full?p.excludedFullPieces:p.excludedEmptyPieces;
            const auto& paths=j.at(field);require(paths.is_array()&&paths.size()<=256,"Invalid magazine piece exclusions");
            const auto root=std::string(sourceLeaf(full?p.fullPath:p.emptyPath))+"/";
            for(const auto& entry:paths){auto path=entry.get<std::string>();require(path.starts_with(root)&&validSourcePath("Weapon/"+path)&&std::find(list.begin(),list.end(),path)==list.end(),"Invalid magazine piece path");list.push_back(std::move(path));}
        }
        require(p.excludedFullPieces.size()+p.excludedEmptyPieces.size()<=256,"Too many magazine piece exclusions");
        require(!p.sharedBody||std::is_permutation(p.excludedFullPieces.begin(),p.excludedFullPieces.end(),p.excludedEmptyPieces.begin(),p.excludedEmptyPieces.end()),"Shared magazine body must use the same excluded pieces in both states");
        require((j.at("rail").at("fullTrack")==j.at("rail").at("emptyTrack"))==p.sharedBody,"Inconsistent magazine body tracks");
        p.seat=pose(j.at("seat"));
        const auto& rail=j.at("rail");const auto connectionName=rail.at("connectionName").get<std::string>();
        require((rail.at("version")==1||rail.at("version")==3)&&!connectionName.empty()&&connectionName.size()<128,"Invalid rail source");
        require(!rail.contains("inputReference")||(rail.at("inputReference")=="magazine-connection"||rail.at("inputReference")=="magazine-carrier"),"Unknown magazine input reference");
        if(j.contains("capturePointInMagazine")) {
            p.capturePointInMagazine=j.at("capturePointInMagazine").get<Point>();
            for(float component:p.capturePointInMagazine)require(std::isfinite(component)&&std::abs(component)<1000,"Invalid magazine capture point");
        }
        p.outward=rail.at("outwardInWeapon").get<Point>();p.travel=rail.at("travel");p.captureRadius=rail.at("captureRadius");p.releaseMargin=rail.at("releaseMargin");
        p.contactAssistRadius=rail.value("contactAssistRadius",0.f);
        require(std::isfinite(p.contactAssistRadius)&&p.contactAssistRadius>=0&&p.contactAssistRadius<1000,"Invalid loading contact assist radius");
        p.ejectionSpeed=j.value("ejectionSpeed",0.f);require(std::isfinite(p.ejectionSpeed)&&p.ejectionSpeed>=0&&p.ejectionSpeed<=1000,"Invalid magazine ejection speed");
        p.dropSeconds=rail.at("animationSeconds");require(std::isfinite(p.dropSeconds)&&p.dropSeconds>0&&p.dropSeconds<=2,"Invalid magazine extraction duration");
        require(std::abs(dot(p.outward,p.outward)-1)<.001f&&std::isfinite(p.travel)&&p.travel>0&&p.travel<1000&&
            std::isfinite(p.captureRadius)&&p.captureRadius>0&&p.captureRadius<p.travel&&std::isfinite(p.releaseMargin)&&p.releaseMargin>0,"Invalid insertion rail");
        const auto& grip=j.at("grip");const auto& placement=grip.at("placement");
        const auto anchorName=placement.at("anchorName").get<std::string>();
        require(grip.at("hand")=="left"&&grip.at("convention")=="fallout4-first-person-native-parent-local-v1"&&
            grip.at("rotationLayout")=="row-major-3x3"&&grip.at("units")=="fallout4-game-units"&&
            placement.at("ownerRecord")==record&&placement.at("ownerModel")==p.model&&
            !anchorName.empty()&&anchorName.size()<128&&anchorName.find_first_of("/\\")==std::string::npos&&
            grip.at("fingerLocalTransformMask")==32767,"Magazine grip identity mismatch");
        p.gripId=grip.at("id").get<std::string>();p.handInMagazine=authoringMatrix(placement.at("handInAnchor"));
        // World geometry uses the animated carrier frame. Some installed
        // magazines have a nonidentity P-Mag connection inside that carrier.
        // Keep Maker's original wrist data and convert it exactly once here.
        const auto modelInMagazine=j.contains("modelInMagazine")?pose(j.at("modelInMagazine")):transform(Pose{});
        p.handInMagazine=compose(modelInMagazine,p.handInMagazine);
        const auto& fingers=grip.at("fingerLocalTransforms");require(fingers.size()==15,"Incomplete finger pose");
        for(std::size_t i=0;i<15;++i) {
            const auto name="LArm_Finger"+std::to_string(i/3+1)+std::to_string(i%3+1);
            require(fingers[i].at("bone")==name,"Incorrect finger order");p.fingers[i]=authoringMatrix(fingers[i]);
        }
        if(j.contains("rightGrip")) {
            const auto& right=j.at("rightGrip");require(right.at("hand")=="right"&&right.at("placement").at("ownerRecord")==record&&right.at("fingerLocalTransformMask")==32767,"Right magazine grip identity mismatch");
            p.rightGrip.hand=rock::api::Hand::Right;p.rightGrip.placement=authoringMatrix(right.at("placement").at("handInAnchor"));
            require(right.at("placement").at("ownerModel")==p.model&&right.at("placement").at("anchorName")==placement.at("anchorName"),"Right magazine anchor mismatch");
            p.rightGrip.placement=compose(modelInMagazine,p.rightGrip.placement);
            const auto& joints=right.at("fingerLocalTransforms");require(joints.size()==15,"Incomplete right fingers");
            for(std::size_t i=0;i<15;++i){require(joints[i].at("bone")=="RArm_Finger"+std::to_string(i/3+1)+std::to_string(i%3+1),"Invalid right finger order");p.rightGrip.fingers[i]=authoringMatrix(joints[i]);}
        }
        const auto& motion=j.at("motion");require(motion.is_array()&&motion.size()<=8192,"Invalid magazine motion count");
        for(const auto& key:motion){const auto values=key.at("pose").get<std::array<float,10>>();pose(key.at("pose"));const float u=key.at("progress");
            require(std::isfinite(u)&&u>=0&&u<=1&&(p.motion.empty()||u>p.motion.back().progress),"Invalid magazine progress");
            p.motion.push_back({u,{{values[0],values[1],values[2]},{values[3],values[4],values[5],values[6]},values[7]}});
        }
        require(p.motion.empty()||(p.motion.size()>=2&&p.motion.front().progress==0&&p.motion.back().progress==1),"Incomplete magazine path");
        if(rail.value("inputReference",std::string{})=="magazine-connection"&&!rail.contains("inputSetup")) {
            // Connection-era automatic rails narrowed capture and halved hand
            // travel. Restore the original carrier reference and clearance
            // stroke for already installed packs, without changing visual motion.
            p.capturePointInMagazine={};
            p.travel=rail.at("weaponMaxProjection").get<float>()-rail.at("magazineMinProjection").get<float>()+rail.at("clearance").get<float>();
            require(std::isfinite(p.travel)&&p.travel>0&&p.travel<1000,"Invalid restored insertion travel");
            // Keep exported tolerances; their pre-clamp geometry cannot be
            // reconstructed from a rail alone. Fresh Maker exports restore it.
        }
        require(j.at("parts").is_array()&&!j.at("parts").empty()&&j.at("parts").size()<=16,"Missing magazine part poses");
        for(const auto& part:j.at("parts"))p.parts.push_back({part.at("name").get<std::string>(),pose(part.at("pose")),part.value("path",std::string{})});
        if(j.contains("emptyParts"))for(const auto& part:j.at("emptyParts"))p.emptyParts.push_back({part.at("name").get<std::string>(),pose(part.at("pose")),part.value("path",std::string{})});
        for(const auto* list:{&p.parts,&p.emptyParts})for(const auto& part:*list)
            require(part.path.empty()||(validSourcePath("Weapon/"+part.path)&&sourceLeaf(part.path)==part.name),"Invalid magazine part path");
        if(j.contains("loadingParts")){
            const auto& parts=j.at("loadingParts");require(parts.is_array()&&parts.size()<=16,"Too many loading parts");
            for(const auto& part:parts){
                MagazineProfile::LoadingPart loading;loading.path=part.at("path").get<std::string>();
                require(validSourcePath(loading.path),"Invalid loading part source");
                const auto& keys=part.at("motion");require(keys.is_array()&&keys.size()>=2&&keys.size()<=257,"Invalid loading part motion");
                for(const auto& key:keys){
                    const float u=key.at("progress").get<float>();(void)pose(key.at("pose"));const auto v=key.at("pose").get<std::array<float,10>>();
                    require(std::isfinite(u)&&u>=0&&u<=1&&(loading.motion.empty()||u>loading.motion.back().progress),"Invalid loading part progress");
                    loading.motion.push_back({u,{{v[0],v[1],v[2]},{v[3],v[4],v[5],v[6]},v[7]}});
                }
                require(loading.motion.front().progress==0&&loading.motion.back().progress==1,"Incomplete loading part motion");
                p.loadingParts.push_back(std::move(loading));
            }
        }
        if(j.contains("chambers")) {
            const auto& chambers=j.at("chambers");
            require(p.unitLoading&&chambers.is_array()&&!chambers.empty()&&chambers.size()<=8,"Invalid individual chamber array");
            for(const auto& item:chambers) {
                MagazineProfile::Chamber chamber;chamber.path=item.at("path");chamber.offsetInWeapon=item.at("offsetInWeapon").get<Point>();
                require(validSourcePath(chamber.path),"Invalid chamber source path");
                for(auto value:chamber.offsetInWeapon)require(std::isfinite(value),"Invalid chamber offset");
                require(std::none_of(p.chambers.begin(),p.chambers.end(),[&](const auto& previous){return previous.path==chamber.path;}),"Duplicate physical chamber");
                p.chambers.push_back(std::move(chamber));
            }
        }
        result.push_back(std::move(p));
    }
    return result;
}
void validateMagazineCoverage(const SlidePack& pack,std::span<const MagazineProfile> magazines) {
    require(!magazines.empty(),"Missing authored magazine grips");
    for(const auto& variant:pack.variants) {
        require(std::count_if(magazines.begin(),magazines.end(),[&](const auto& m){return m.record==variant.magazine;})==1,
            "Slide/magazine catalog identity mismatch; physical reload cannot bind");
    }
    for(const auto& mag:magazines)require(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine==mag.record;}),"Magazine grip is outside the slide catalog");
}
MagazineProfile chamberLoadingProfile(const MagazineProfile& source,unsigned chamber) {
    auto result=source;
    const auto offset=source.chambers.at(chamber).offsetInWeapon;
    for(unsigned i=0;i<3;++i)result.seat.translate[i]+=offset[i];
    // Rail deltas act in weapon space: translate both the socket and the
    // curve's pivot, preserving its source rotations and physical travel.
    for(auto& key:result.motion) {
        const auto moved=transformPoint(transform(key.delta),offset);
        for(unsigned i=0;i<3;++i)key.delta.position[i]+=offset[i]-(moved[i]-key.delta.position[i]);
    }
    return result;
}
rock::api::Transform magazineRailPose(const MagazineProfile& p,float distance) {
    if(p.motion.empty()){auto t=p.seat;for(int i=0;i<3;++i)t.translate[i]+=p.outward[i]*distance;return t;}
    const float u=std::clamp(distance/p.travel,0.f,1.f);
    const auto next=std::upper_bound(p.motion.begin(),p.motion.end(),u,[](float value,const auto& key){return value<key.progress;});
    const auto b=std::min(static_cast<std::size_t>(next-p.motion.begin()),p.motion.size()-1),a=b?b-1:0;
    const float span=p.motion[b].progress-p.motion[a].progress;
    auto delta=transform(interpolate(p.motion[a].delta,p.motion[b].delta,span>0?(u-p.motion[a].progress)/span:0.f));
    if(distance>p.travel)for(int i=0;i<3;++i)delta.translate[i]+=p.outward[i]*(distance-p.travel);
    return compose(delta,p.seat);
}
bool MagazineMotion::eject() noexcept {
    if(phase_!=MagazinePhase::Seated)return false;phase_=MagazinePhase::Waiting;return true;
}
void MagazineMotion::supply(const MagazineProfile& p,const rock::api::Transform& hand,rock::api::Hand side) noexcept {
    if(phase_!=MagazinePhase::Waiting)return;
    hand_=side;pose_=compose(hand,inverse(magazineHand(p,hand_)));previous_=subtract(transformPoint(pose_,p.capturePointInMagazine),transformPoint(p.seat,p.capturePointInMagazine));phase_=MagazinePhase::Free;waitingForPhysicalExit_=false;assistedCapture_=false;
}
void MagazineMotion::move(const MagazineProfile& p,const rock::api::Transform& hand,const rock::api::Transform* physical,bool captureEnabled,bool weaponContact) noexcept {
    if(!carried()||!validTransform(hand))return;
    // A finite capture sleeve accepts a natural off-axis approach. Exact seat
    // placement and physical readback remain the insertion commit authority.
    const float assistRadius=p.loadingAssistRadius();
    const float captureRadius=p.captureRadius+std::min(p.captureRadius*.5f,p.travel*.1f);
    const auto freePose=compose(hand,inverse(magazineHand(p,hand_)));
    const auto offset=subtract(transformPoint(physical?*physical:freePose,p.capturePointInMagazine),transformPoint(p.seat,p.capturePointInMagazine));
    if(phase_==MagazinePhase::Free) {
        if(waitingForPhysicalExit_) {
            // The solved body trails the wrist. After withdrawal, do not let
            // its outward sweep immediately capture the same guide again.
            pose_=freePose;previous_=offset;
            const auto distance=std::clamp(dot(offset,p.outward),0.f,p.travel);
            Point difference{};for(int i=0;i<3;++i)difference[i]=offset[i]-p.outward[i]*distance;
            if(dot(difference,difference)>captureRadius*captureRadius&&(!assistedCapture_||dot(difference,difference)>assistRadius*assistRadius))waitingForPhysicalExit_=false;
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
        const bool assisted=weaponContact&&dot(difference,difference)<=assistRadius*assistRadius;
        pose_=freePose;previous_=offset;
        if(!captureEnabled||(!assisted&&dot(difference,difference)>captureRadius*captureRadius))return;
        phase_=MagazinePhase::Rail;railStartHand_=position(hand);assistedCapture_=assisted;
        // Assist acquires and aligns; physical seating still needs an inward push.
        railStartDistance_=assisted?std::clamp(dot(offset,p.outward),std::min(2.f,p.travel*.25f),p.travel):distance;
    }
    const float distance=std::max(0.f,railStartDistance_+dot(subtract(position(hand),railStartHand_),p.outward));
    pose_=magazineRailPose(p,distance);
    if(distance>p.travel+p.releaseMargin){phase_=MagazinePhase::Free;pose_=freePose;previous_=offset;waitingForPhysicalExit_=physical!=nullptr;}
    else if(distance<=std::min(p.travel*.05f,.5f)){phase_=MagazinePhase::Seating;pose_=p.seat;}
    else phase_=MagazinePhase::Rail;
}
}
