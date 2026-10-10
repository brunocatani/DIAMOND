#include "Magazine.h"
#include "MagazinePartLookup.h"
#include <memory>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace diamond;
namespace {
auto atDistance(const MagazineProfile& p,float distance) {
    auto mag=p.seat;for(int i=0;i<3;++i)mag.translate[i]+=p.outward[i]*distance;
    return compose(mag,p.handInMagazine);
}
void near(const rock::api::Transform& a,const rock::api::Transform& b) {
    for(int i=0;i<3;++i){if(std::abs(a.translate[i]-b.translate[i])>=.002f)std::cerr<<"Translation axis "<<i<<": "<<a.translate[i]<<" expected "<<b.translate[i]<<std::endl;assert(std::abs(a.translate[i]-b.translate[i])<.002f);}
    for(int i=0;i<9;++i)assert(std::abs(a.rotate[i]-b.rotate[i])<.002f);
}
Point authoringPoint(const nlohmann::json& t,const Point& point) {
    // Independent reference for HandPoseLibrary::transformJson/HkxReader::
    // rotated: ordinary active matrix times a column vector. Do not reuse
    // the runtime's Ni compose/inverse pair to validate this import boundary.
    const auto r=t.at("rotate").get<std::array<double,9>>();
    const auto translation=t.at("translate").get<std::array<double,3>>();
    const double scale=t.at("scale").get<double>();Point result;
    for(int row=0;row<3;++row){double v=translation[row];for(int col=0;col<3;++col)v+=r[row*3+col]*point[col]*scale;result[row]=static_cast<float>(v);}
    return result;
}
void nearPoint(const Point& runtime,const Point& authoring) {
    for(int axis=0;axis<3;++axis) {
        if(std::abs(runtime[axis]-authoring[axis])>=.002f)std::cerr<<"Saved pose point mismatch: axis="<<axis<<" runtime="<<runtime[axis]<<" authoring="<<authoring[axis]<<std::endl;
        assert(std::abs(runtime[axis]-authoring[axis])<.002f);
    }
}
}
namespace {
struct PartNode {
    std::string name;PartNode* parent{};std::vector<std::unique_ptr<PartNode>> children;
    PartNode* IsNode(){return this;}
    PartNode* add(std::string value){auto p=std::make_unique<PartNode>();p->name=std::move(value);p->parent=this;auto* raw=p.get();children.push_back(std::move(p));return raw;}
};
void replacementMagazineParts() {
    // Pipe replacer: the live physical branch is Extra3/P-Mag, while the
    // saved optional pose list includes Magazine and its unrelated children.
    PartNode root;root.name="WeaponExtra3";auto* mount=root.add("P-Mag");auto* body=mount->add("PipeRifle45Mag:0");bool absent{};
    MagazineProfile::Part part;part.name="WeaponMagazine";
    assert(!magazinePart(&root,part,&absent)&&absent);
    part.name="WeaponMagazineChild1";assert(!magazinePart(&root,part,&absent)&&absent);
    part.name="PipeRifle45Mag:0";assert(magazinePart(&root,part,&absent)==body&&!absent);
    part.path="WeaponExtra3/P-Mag/PipeRifle45Mag:0";assert(magazinePart(&root,part,&absent)==body&&!absent);
    part.path="WeaponExtra3/RemovedHelper/PipeRifle45Mag:0";assert(!magazinePart(&root,part,&absent)&&absent);
    part.path.clear();mount->add("PipeRifle45Mag:0");assert(!magazinePart(&root,part,&absent)&&!absent);
    part.path="WeaponExtra3/P-Mag/PipeRifle45Mag:0";assert(!magazinePart(&root,part,&absent)&&!absent);
    mount->children.pop_back();body->parent=&root;assert(!magazinePart(&root,part,&absent)&&!absent);
}
}
int main(int argc,char** argv) {
    replacementMagazineParts();
    assert(argc==2);const auto profiles=loadMagazines(argv[1]);assert(profiles.size()==7);
    std::ifstream input(argv[1]);nlohmann::json exported;input>>exported;
    auto logical=exported;
    for(auto& magazine:logical["magazines"])magazine["grip"]["placement"]["anchorName"]="AuthoredMagazineGripRoot";
    const auto logicalProfiles=parseMagazines(logical.dump());assert(logicalProfiles.size()==profiles.size());
    auto named=logical;
    for(auto& mag:named["magazines"]) {
        mag["fullName"]="LoadedBody";mag["fullPath"]="Weapon/Receiver/MagMount/LoadedBody";
        const bool shared=mag["rail"].value("sharedBody",false);
        mag["emptyName"]=shared?"LoadedBody":"EmptyBody";mag["emptyPath"]=shared?"Weapon/Receiver/MagMount/LoadedBody":"Weapon/Receiver/MagMount/EmptyBody";
    }
    const auto namedProfiles=parseMagazines(named.dump());
    for(std::size_t i=0;i<profiles.size();++i){assert(namedProfiles[i].fullPath=="Weapon/Receiver/MagMount/LoadedBody");near(namedProfiles[i].handInMagazine,profiles[i].handInMagazine);}
    const auto rejects=[](const auto& value){try{parseMagazines(value.dump());return false;}catch(const std::exception&){return true;}};
    auto authoredConnection=logical;authoredConnection["magazines"][0]["rail"]["connectionName"]="Selected carrier frame";
    authoredConnection["magazines"][0]["capturePointInMagazine"]={2,0,0};
    assert(parseMagazines(authoredConnection.dump())[0].capturePointInMagazine[0]==2);
    auto badPoint=authoredConnection;badPoint["magazines"][0]["capturePointInMagazine"]={1001,0,0};assert(rejects(badPoint));
    MagazineProfile customPoint;customPoint.seat=customPoint.handInMagazine=transform(Pose{});customPoint.capturePointInMagazine={2,0,0};customPoint.outward={0,0,1};customPoint.travel=10;customPoint.captureRadius=.2f;customPoint.releaseMargin=1;
    auto approach=customPoint.seat;approach.rotate[0]=approach.rotate[4]=-1;approach.translate[0]=4;approach.translate[2]=5;
    MagazineMotion pointMotion;assert(pointMotion.eject());pointMotion.supply(customPoint,approach);pointMotion.move(customPoint,approach);
    assert(pointMotion.phase()==MagazinePhase::Rail); // Carrier origin is four units away, authored point is on the guide.
    auto unconfigured=customPoint;unconfigured.capturePointInMagazine={};MagazineMotion originMotion;assert(originMotion.eject());originMotion.supply(unconfigured,approach);originMotion.move(unconfigured,approach);assert(originMotion.phase()==MagazinePhase::Free);
    for(const auto* path:{"Weapon/../LoadedBody","Weapon//LoadedBody","Weapon/Other","Other/LoadedBody","Weapon/LoadedBody/"}) {
        auto bad=named;bad["magazines"][0]["fullPath"]=path;assert(rejects(bad));
    }
    auto hidden=named;hidden["magazines"][0]["emptyHideNodes"]={"LoadedBody"};assert(rejects(hidden));
    auto spares=named;spares["magazines"][0].erase("parkedMagazinePath");spares["magazines"][0]["parkedMagazinePaths"]={"Weapon/WeaponMagazine2","Weapon/WeaponOptics1"};
    assert(parseMagazines(spares.dump())[0].parkedMagazinePaths.size()==2);
    spares["magazines"][0]["parkedMagazinePaths"].push_back("Weapon/WeaponMagazine2");assert(rejects(spares));
    auto alias=named;alias["magazines"][0]["parkedMagazinePath"]=alias["magazines"][0]["fullPath"];assert(rejects(alias));
    auto nested=named;nested["magazines"][0]["emptyPath"]="Weapon/Receiver/MagMount/LoadedBody/EmptyBody";assert(rejects(nested));
    auto pieces=named;pieces["magazines"][0]["excludedFullPieces"]={"LoadedBody/AlternativeBullet:0"};
    assert(parseMagazines(pieces.dump())[0].excludedFullPieces==std::vector<std::string>{"LoadedBody/AlternativeBullet:0"});
    for(const auto* path:{"LoadedBody","Other/Bullet","LoadedBody/../Bullet","LoadedBody//Bullet"}) {
        auto bad=pieces;bad["magazines"][0]["excludedFullPieces"]={path};assert(rejects(bad));
    }
    auto duplicatePiece=pieces;duplicatePiece["magazines"][0]["excludedFullPieces"].push_back("LoadedBody/AlternativeBullet:0");assert(rejects(duplicatePiece));
    for(std::size_t i=0;i<profiles.size();++i){near(logicalProfiles[i].handInMagazine,profiles[i].handInMagazine);for(int finger=0;finger<15;++finger)near(logicalProfiles[i].fingers[finger],profiles[i].fingers[finger]);}
    auto malformed=logical;malformed["magazines"][0]["grip"]["placement"]["anchorName"]="";bool badAnchor=false;
    try{(void)parseMagazines(malformed.dump());}catch(const std::exception&){badAnchor=true;}assert(badAnchor);
    const auto slides=loadSlidePack(std::filesystem::path(argv[1]).parent_path()/"Glock.json");
    validateMagazineCoverage(slides,profiles);
    // Runtime selects by the complete canonical FormKey, not local ID alone.
    std::size_t reloadVariants=0;
    for(const auto& variant:slides.variants) {
        const auto selected=std::find_if(profiles.begin(),profiles.end(),[&](const auto& p){return p.record==variant.magazine;});
        if(selected!=profiles.end())++reloadVariants;
        else assert(false);
    }
    assert(reloadVariants==196);
    auto wrongCase=profiles;wrongCase[0].record.plugin="Glock19x.esp";bool rejected=false;
    try{validateMagazineCoverage(slides,wrongCase);}catch(const std::exception&){rejected=true;}assert(rejected);
    const std::array<std::pair<std::uint32_t,std::uint32_t>,7> expected{{{0xfa4,17},{0xfa5,22},{0x176f,24},{0x1770,29},{0x1779,33},{0x177a,38},{0x2e6c,50}}};
    for(const auto& p:profiles) {
        const auto it=std::find_if(expected.begin(),expected.end(),[&](const auto& e){return e.first==p.record.localId;});
        assert(it!=expected.end()&&p.capacity==it->second);
        assert(p.sharedBody==(p.record.localId==0x2e6c));
        const auto& records=exported.at("magazines");
        const auto authored=std::find_if(records.begin(),records.end(),[&](const auto& m){return m.at("grip").at("id")==p.gripId;});assert(authored!=records.end());
        const auto& grip=authored->at("grip");const auto& wrist=grip.at("placement").at("handInAnchor");
        const auto& joints=grip.at("fingerLocalTransforms");
        for(const Point probe:std::array<Point,4>{{{1,0,0},{0,1,0},{0,0,1},{1.4f,-.8f,.5f}}}) {
            nearPoint(transformPoint(p.handInMagazine,probe),authoringPoint(wrist,probe));
            for(int finger=0;finger<5;++finger)for(int joint=0;joint<3;++joint) {
                auto actual=probe,expectedPoint=probe;
                for(int ancestor=joint;ancestor>=0;--ancestor) {
                    const auto index=finger*3+ancestor;
                    actual=transformPoint(p.fingers[index],actual);expectedPoint=authoringPoint(joints[index],expectedPoint);
                }
                nearPoint(transformPoint(p.handInMagazine,actual),authoringPoint(wrist,expectedPoint));
            }
        }
        MagazineMotion motion;assert(motion.eject());assert(!motion.eject());
        auto hand=atDistance(p,p.travel+p.captureRadius*3);motion.supply(p,hand);
        assert(motion.phase()==MagazinePhase::Free);near(compose(motion.pose(),p.handInMagazine),hand);
        // Supplying again cannot teleport or duplicate the carried magazine.
        const auto before=motion.pose();motion.supply(p,atDistance(p,0));near(motion.pose(),before);
        hand=atDistance(p,p.travel-p.captureRadius*2);motion.move(p,hand);
        assert(motion.phase()==MagazinePhase::Rail);
        near(motion.pose(),compose(atDistance(p,p.travel),inverse(p.handInMagazine)));
        // Rail is relative to capture, not an immediate seat when a long frame
        // crosses the capture sphere. Lateral wrist movement stays constrained.
        const auto capture=hand;
        hand.translate[0]+=p.outward[1]*5;hand.translate[1]-=p.outward[0]*5;
        motion.move(p,hand);
        assert(motion.phase()==MagazinePhase::Rail);
        hand=capture;
        for(int i=0;i<3;++i)hand.translate[i]+=p.outward[i]*(p.releaseMargin+1);
        motion.move(p,hand);assert(motion.phase()==MagazinePhase::Free);
        // Recapture then push the complete authored distance and commit once.
        hand=atDistance(p,p.travel);motion.move(p,hand);assert(motion.phase()==MagazinePhase::Rail);
        for(int i=0;i<3;++i)hand.translate[i]-=p.outward[i]*p.travel;
        motion.move(p,hand);assert(motion.phase()==MagazinePhase::Seating);near(motion.pose(),p.seat);
        motion.seat();assert(motion.phase()==MagazinePhase::Seated);motion.move(p,atDistance(p,100));near(motion.pose(),p.seat);
        // With real physics, the solved body may remain inside the guide for
        // several frames after the wrist withdraws. Stay free, then rearm only
        // after the body exits; the outward sweep itself must not recapture.
        motion.reset();assert(motion.eject());hand=atDistance(p,p.travel);motion.supply(p,hand);
        auto physical=compose(hand,inverse(p.handInMagazine));motion.move(p,hand,&physical);assert(motion.phase()==MagazinePhase::Rail);
        const auto withdrawn=atDistance(p,p.travel+p.releaseMargin+p.captureRadius*3);
        for(int i=0;i<4;++i){motion.move(p,withdrawn,&physical);assert(motion.phase()==MagazinePhase::Free);}
        physical=compose(withdrawn,inverse(p.handInMagazine));
        for(int i=0;i<3;++i){motion.move(p,withdrawn,&physical);assert(motion.phase()==MagazinePhase::Free);}
        physical=compose(hand,inverse(p.handInMagazine));motion.move(p,hand,&physical);assert(motion.phase()==MagazinePhase::Rail);
        motion.seat();
        assert(motion.eject());motion.reset();assert(motion.phase()==MagazinePhase::Seated);
        // Sideways entry works along the whole segment, without snapping back
        // to its outer endpoint. Beyond either endpoint remains free.
        Point lateral{p.outward[1],-p.outward[0],0};
        const float lateralLength=std::sqrt(lateral[0]*lateral[0]+lateral[1]*lateral[1]);
        for(auto& value:lateral)value/=lateralLength;
        for(const float fraction:{.15f,.5f,.85f,-1.f,2.f}) {
            motion.reset();assert(motion.eject());
            auto start=atDistance(p,p.travel*fraction),finish=start;
            for(int i=0;i<3;++i){start.translate[i]+=lateral[i]*p.captureRadius*3;finish.translate[i]-=lateral[i]*p.captureRadius*3;}
            motion.supply(p,start);motion.move(p,finish);
            if(fraction<0||fraction>1)assert(motion.phase()==MagazinePhase::Free);
            else {
                assert(motion.phase()==MagazinePhase::Rail);
                near(motion.pose(),compose(atDistance(p,p.travel*fraction),inverse(p.handInMagazine)));
                for(int i=0;i<3;++i)finish.translate[i]-=p.outward[i]*p.travel*fraction;
                motion.move(p,finish);assert(motion.phase()==MagazinePhase::Seating);
            }
        }
        // Arbitrary world translation/rotation/scale must not alter raw hand
        // coordinates passed into the rail calculation.
        const auto world=transform({{1450,-370,52},{0,0,.70710678f,.70710678f},1.2f});
        hand=atDistance(p,p.travel);near(compose(inverse(world),compose(world,hand)),hand);
    }
    std::cout<<"PASS: authoring-to-Ni wrist and all finger chains for seven grips, capacities, one replacement per eject, swept capture, withdrawal, full insertion and reset\n";
}
