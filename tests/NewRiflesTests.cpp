#include "Magazine.h"
#include "GrabLocations.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cmath>
#include <fstream>

using namespace diamond;
using Json=nlohmann::json;
namespace {
Point authorPoint(const Json& t,Point p) {
    Point result{};
    for(int row=0;row<3;++row){result[row]=t.at("translate")[row];for(int col=0;col<3;++col)result[row]+=t.at("rotate")[row*3+col].get<float>()*p[col]*t.at("scale").get<float>();}
    return result;
}
Point sourcePoint(const Json& pose,Point p) {
    // Active quaternion point evaluation, independent of Ni basis-row math.
    const Point q{pose[3],pose[4],pose[5]};const float w=pose[6],scale=pose[7];
    const auto cross=[](Point a,Point b){return Point{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto t=cross(q,p),u=cross(q,t);Point out;
    for(int i=0;i<3;++i)out[i]=pose[i].get<float>()+scale*(p[i]+2*w*t[i]+2*u[i]);
    return out;
}
void near(Point a,Point b){for(int i=0;i<3;++i)assert(std::abs(a[i]-b[i])<.003f);}
void verify(const MagazineProfile& runtime,const Json& saved) {
    for(auto side:{rock::api::Hand::Left,rock::api::Hand::Right}) {
        const auto& hand=saved.at(side==rock::api::Hand::Left?"grip":"rightGrip");
        for(Point point: {Point{},Point{2,-3,5}}) {
            auto expected=authorPoint(hand.at("placement").at("handInAnchor"),point);
            if(saved.contains("modelInMagazine"))expected=sourcePoint(saved.at("modelInMagazine"),expected);
            near(transformPoint(magazineHand(runtime,side),point),expected);
        }
        const auto& joints=side==rock::api::Hand::Left?runtime.fingers:runtime.rightGrip.fingers;
        for(int finger=0;finger<5;++finger) {
            Point runtimePoint{1,0,0},source{1,0,0};
            for(int joint=2;joint>=0;--joint){runtimePoint=transformPoint(joints[finger*3+joint],runtimePoint);source=authorPoint(hand.at("fingerLocalTransforms")[finger*3+joint],source);}
            near(runtimePoint,source);
        }
    }
}
}
int main(int argc,char** argv) {
    assert(argc==3);const std::filesystem::path data=argv[1],scratch=argv[2];
    const auto points=loadGrabLocations(data/"GrabLocations.json");
    for(const auto* name:{"L118A2","Thanatos"}) {
        auto pack=loadSlidePack(data/(std::string(name)+".json"));
        const auto mags=loadMagazines(data/(std::string(name)+"Magazines.json"));
        assert(mags.size()==2&&pack.variants.size()==2);validateMagazineCoverage(pack,mags);
        assert(applyGrabLocations(pack,points)==2);
        std::ifstream file(data/(std::string(name)+"Magazines.json"));Json saved;file>>saved;
        for(std::size_t i=0;i<mags.size();++i) {
            const auto& profile=pack.variants[i].profile;verify(mags[i],saved["magazines"][i]);
            assert(profile.grabPoints->size()==1&&profile.grabPoints->front().hands==3);
            assert(profile.operatingHands.size()==1&&profile.operatingHands[0].hand==rock::api::Hand::Right);
            if(std::string_view(name)=="L118A2") {
                assert(profile.mechanism==Mechanism::ManualBolt&&profile.slideTracks.size()==3);
                assert(mags[i].isPayload("MagHelperNode")&&mags[i].isPayload("WeaponMagazineChild1"));
                assert(!mags[i].isPayload("WeaponMagazine")&&!mags[i].isPayload("WeaponMagazineChild10"));
            }else assert(profile.mechanism==Mechanism::ReciprocatingBolt&&profile.slideTracks.size()==1&&profile.fireCycle.size()>2);
        }
        // Exercise a substantial nonidentity mount, including rotation/scale;
        // the real Barrett mount has substantial translation but tiny rotation.
        for(auto& mag:saved["magazines"])mag["modelInMagazine"]=Json::array({3,-4,2,0,0,.5,.8660254038,1.25,1.25,1.25});
        std::filesystem::create_directories(scratch.parent_path());{std::ofstream out(scratch);out<<saved;}
        const auto converted=loadMagazines(scratch);for(std::size_t i=0;i<converted.size();++i)verify(converted[i],saved["magazines"][i]);
    }
}
