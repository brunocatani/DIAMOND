#include "Magazine.h"
#include "GrabLocations.h"
#include "Admission.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <algorithm>
#include <cmath>
#include <fstream>

using namespace diamond;
using Json=nlohmann::json;
namespace {
void verifyThanatosComposition(const SlidePack& pack,const std::filesystem::path& data) {
    std::ifstream input(data.parent_path()/"tests/fixtures/thanatos-native-composition.json");Json capture;input>>capture;
    assert((pack.magazineCollections==std::vector<FormKey>{{"diarifles.esp",0x67b}}));
    for(const auto prefix:{0xfe00b000u,0xfe021000u}) {
        const auto resolve=[&](const FormKey& key){return key.plugin==pack.weapon.plugin?prefix|key.localId:key.localId;};
        const auto remap=[&](std::uint32_t id){return (id&0xfffff000u)==0xfe00b000u?prefix|(id&0xfffu):id;};
        ResolvedSlidePack runtime;runtime.weapon=resolve(pack.weapon);runtime.standardReceiver=resolve(pack.standardReceiver);
        runtime.magazineAttachPoint=resolve(pack.magazineAttachPoint);
        for(const auto& key:pack.magazineCollections)runtime.magazineCollections.push_back(resolve(key));
        for(const auto& variant:pack.variants)runtime.variants.push_back({resolve(variant.receiver),resolve(variant.magazine)});
        std::vector<rock::api::weapon::WeaponCompositionEntryV1> entries;
        for(const auto& saved:capture.at("entries")) {
            rock::api::weapon::WeaponCompositionEntryV1 entry;
            entry.omodFormId=remap(saved.at("omod"));entry.attachPointFormId=remap(saved.at("attachPoint"));entry.flags=saved.at("flags");entries.push_back(entry);
        }
        assert(entries.size()==18&&remap(capture.at("weapon"))==runtime.weapon);
        const auto select=[&](const auto& resolved,const auto& values) {
            rock::api::weapon::WeaponCompositionStateV1 state;
            state.weaponFormId=runtime.weapon;state.weaponGenerationKey=73;state.entryCount=static_cast<std::uint32_t>(values.size());
            return selectSlideVariant(resolved,state,values);
        };
        auto old=runtime;old.magazineCollections.clear();assert(select(old,entries)==-1);
        const auto magazineIndex=static_cast<std::size_t>(std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.omodFormId==(prefix|0x588u);})-entries.begin());
        assert(magazineIndex<entries.size());
        for(std::size_t i=0;i<runtime.variants.size();++i) {
            entries[magazineIndex].omodFormId=runtime.variants[i].magazine;
            assert(select(runtime,entries)==static_cast<int>(i));
            auto reversed=entries;std::reverse(reversed.begin(),reversed.end());assert(select(runtime,reversed)==static_cast<int>(i));
            auto bare=entries;std::erase_if(bare,[&](const auto& e){return e.omodFormId==(prefix|0x67bu);});assert(select(runtime,bare)==static_cast<int>(i));
        }
        auto missing=entries;missing.erase(missing.begin()+magazineIndex);assert(select(runtime,missing)==-1);
        auto unsupported=entries;unsupported[magazineIndex].omodFormId=prefix|0xfffu;assert(select(runtime,unsupported)==-1);
        auto disabled=entries;disabled[magazineIndex].flags|=2;assert(select(runtime,disabled)==-1);
        auto conflicting=entries;auto second=conflicting[magazineIndex];second.omodFormId=runtime.variants[0].magazine;
        conflicting.push_back(second);assert(select(runtime,conflicting)==-1);
        auto unknownCollection=entries;for(auto& entry:unknownCollection)if(entry.omodFormId==(prefix|0x67bu))entry.omodFormId=prefix|0xffeu;
        assert(select(runtime,unknownCollection)==-1);
    }
    std::ifstream file(data/"Thanatos.json");Json saved;file>>saved;
    const auto rejects=[](const Json& value){try{parseSlidePack(value.dump());return false;}catch(const std::exception&){return true;}};
    auto duplicate=saved;duplicate["magazineCollections"].push_back(duplicate["magazineCollections"][0]);assert(rejects(duplicate));
    auto physical=saved;physical["magazineCollections"]={"DiaRifles.esp:000588"};assert(rejects(physical));
}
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
        // Explicit role indices and complete paths, rather than one conventional
        // bone name, identify a user-authored operating group.
        std::ifstream source(data/(std::string(name)+".json"));Json authored;source>>authored;
        for(auto& variant:authored["profiles"]) {
            auto& bolt=variant["tracks"][variant["boltTrack"].get<std::size_t>()];
            bolt["name"]="AuthoredBolt";bolt["runtimePath"]="Weapon/Receiver/Action/AuthoredBolt";
        }
        const auto renamed=parseSlidePack(authored.dump());assert(renamed.variants.size()==pack.variants.size());
        for(std::size_t i=0;i<pack.variants.size();++i) {
            const auto& a=renamed.variants[i].profile;const auto& b=pack.variants[i].profile;
            assert(a.tracks[a.boltTrack].runtimePath=="Weapon/Receiver/Action/AuthoredBolt");
            for(float u:{0.f,.25f,.5f,1.f})for(bool closing:{false,true}) {
                const auto p=sampleMechanism(a,a.boltTrack,u,closing,false,-1),q=sampleMechanism(b,b.boltTrack,u,closing,false,-1);
                assert(p.position==q.position&&p.quaternion==q.quaternion&&p.scale==q.scale);
            }
        }
        for(const auto* path:{"Weapon/../AuthoredBolt","Weapon//AuthoredBolt","Weapon/Other","Other/AuthoredBolt","Weapon/AuthoredBolt/"}) {
            auto bad=authored;auto& v=bad["profiles"][0];v["tracks"][v["boltTrack"].get<std::size_t>()]["runtimePath"]=path;
            bool rejected=false;try{parseSlidePack(bad.dump());}catch(const std::exception&){rejected=true;}assert(rejected);
        }
        const auto mags=loadMagazines(data/(std::string(name)+"Magazines.json"));
        assert(mags.size()==2&&pack.variants.size()==2);validateMagazineCoverage(pack,mags);
        if(std::string_view(name)=="Thanatos")verifyThanatosComposition(pack,data);
        assert(applyGrabLocations(pack,points)==2);
        std::ifstream file(data/(std::string(name)+"Magazines.json"));Json saved;file>>saved;
        for(std::size_t i=0;i<mags.size();++i) {
            const auto& profile=pack.variants[i].profile;verify(mags[i],saved["magazines"][i]);
            assert(profile.grabPoints->size()==1&&profile.grabPoints->front().hands==3);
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
    // M14 loose magazines must use the round stack before the bolt feeds it.
    // The final native reload frame moves Child2 into the chamber and is not
    // an admissible full-magazine presentation outside the weapon.
    const auto m14=loadMagazines(data/"M1AMagazines.json");
    std::ifstream file(data/"M1AMagazines.json");Json saved;file>>saved;
    assert(m14.size()==4);
    for(std::size_t i=0;i<m14.size();++i) {
        verify(m14[i],saved["magazines"][i]);
        const auto& body=*std::find_if(m14[i].parts.begin(),m14[i].parts.end(),[](const auto& p){return p.name=="WeaponMagazine";});
        for(const auto& part:m14[i].parts)if(part.name.starts_with("WeaponMagazineChild")) {
            const auto a=transformPoint(part.weaponLocal,{}),b=transformPoint(body.weaponLocal,{});float distance=0;
            for(int axis=0;axis<3;++axis)distance+=(a[axis]-b[axis])*(a[axis]-b[axis]);
            // Native pre-feed samples contain up to .034 units of settling;
            // the incorrect chamber pose displaces the round by ~6 units.
            assert(distance<.05f*.05f);
        }
        for(auto hand:{rock::api::Hand::Left,rock::api::Hand::Right}) {
            const auto& pose=magazineHand(m14[i],hand);float distance=0;
            for(float value:pose.translate)distance+=value*value;
            assert(distance<125); // Reject the old firing/support-hand capture.
        }
    }
}
