#include "Admission.h"
#include "Magazine.h"
#include "GrabLocations.h"
#include "ReloadSounds.h"
#include <cassert>
#include <cmath>
#include <set>

using namespace diamond;
using namespace rock::api;
int main(int argc,char** argv) {
    assert(argc==2);const std::filesystem::path root=argv[1];
    const auto locations=loadGrabLocations(root/"GrabLocations.json");
    std::set<std::uint32_t> worlds;
    for(const auto* name:{"SREPService","SREPHoneyBadger","SREPAR10","SREPXM16E1"}) {
        auto pack=loadSlidePack(root/(std::string(name)+".json"));
        const auto mags=loadMagazines(root/(std::string(name)+"Magazines.json"));
        const auto sounds=loadSounds(root/(std::string(name)+"Sounds.json"));
        validateMagazineCoverage(pack,mags);validateSoundCoverage(pack,sounds);
        std::vector<GrabLocations> applicable;
        for(const auto& g:locations)if(matchesGrabSource(pack,g))applicable.push_back(g);
        assert(applyGrabLocations(pack,applicable)==pack.variants.size());
        const auto form=[](const FormKey& key){return key.localId?0x18000000u|key.localId:0u;};
        ResolvedSlidePack resolved;resolved.weapon=form(pack.weapon);resolved.standardReceiver=form(pack.standardReceiver);
        resolved.magazineAttachPoint=form(pack.magazineAttachPoint);resolved.strictReceiver=pack.strictReceiver;
        for(const auto& key:pack.blockedMods)resolved.blockedMods.push_back(form(key));
        for(const auto& key:pack.embeddedMagazineReceivers)resolved.embeddedMagazineReceivers.push_back(form(key));
        for(const auto& v:pack.variants)resolved.variants.push_back({form(v.receiver),form(v.magazine),0});
        for(std::size_t i=0;i<pack.variants.size();++i) {
            const auto& v=pack.variants[i];const auto& p=v.profile;
            assert(p.grabPoints&&p.grabPoints->size()==2);
            assert(p.tracks.size()==(p.mechanism==Mechanism::ChargingHandle?3:2));
            assert(p.manualBoltFromReload==(p.mechanism==Mechanism::ChargingHandle));
            assert(std::count_if(p.tracks.begin(),p.tracks.end(),[](const auto& t){return t.boltFollower;})==(p.mechanism==Mechanism::ChargingHandle?1:0));
            const auto closed=transform(sampleMechanism(p,p.slideTrack,0,false,false));
            const auto open=transform(sampleMechanism(p,p.slideTrack,1,false,false));
            float distance=0;for(int a=0;a<3;++a)distance+=std::pow(open.translate[a]-closed.translate[a],2.f);
            const bool embedded=std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),v.receiver)!=pack.embeddedMagazineReceivers.end();
            const float measured=embedded?3.65477f:5.92379f;
            assert(std::abs(std::sqrt(distance)-measured)<.02f);
            if(p.manualBoltFromReload) {
                const auto actual=transform(sampleMechanism(p,p.boltTrack,1,false,false));
                const auto expected=transform(p.tracks[p.boltTrack].poses.front());
                for(int a=0;a<3;++a)assert(std::abs(actual.translate[a]-expected.translate[a])<.0001f);
            }
            const auto fire=transform(sampleMechanism(p,p.slideTrack,0,false,false,p.fireDuration*.25f));
            if(p.mechanism==Mechanism::ChargingHandle)for(int a=0;a<3;++a)assert(std::abs(fire.translate[a]-closed.translate[a])<.0001f);
            std::vector<weapon::WeaponCompositionEntryV1> entries(2);
            entries[0].omodFormId=form(v.receiver);entries[1].omodFormId=form(v.magazine);for(auto& e:entries)e.flags=5;
            entries[1].attachPointFormId=resolved.magazineAttachPoint;
            weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=7;state.entryCount=2;
            assert(selectSlideVariant(resolved,state,entries)==int(i));
            entries[0].omodFormId=0x18abcdef;
            if(v.receiver!=v.magazine)assert((selectSlideVariant(resolved,state,entries)>=0)==!pack.strictReceiver);
            entries[0].omodFormId=form(v.receiver);
            weapon::WeaponCompositionEntryV1 blocked;blocked.omodFormId=resolved.blockedMods.front();blocked.flags=5;
            entries.push_back(blocked);state.entryCount=3;assert(selectSlideVariant(resolved,state,entries)<0);
        }
        for(const auto& m:mags) {
            assert(m.parts.size()==1&&m.parts.front().name=="WeaponMagazine");
            if(std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),m.record)!=pack.embeddedMagazineReceivers.end())
                assert(m.parkedMagazinePath=="Weapon/WeaponOptics2/MagHelperRotate/MagHelper");
            assert(worlds.insert(m.fullForm.localId).second&&worlds.insert(m.emptyForm.localId).second);
            assert(m.rightGrip.hand==Hand::Right&&m.handInMagazine.scale>0&&m.rightGrip.placement.scale>0);
        }
        // An embedded SMG body takes authority over an unequipped legacy mag
        // choice retained in composition; it must never select rifle geometry.
        for(const auto receiver:resolved.embeddedMagazineReceivers) {
            std::array<weapon::WeaponCompositionEntryV1,2> entries{};
            entries[0].omodFormId=receiver;entries[1].omodFormId=0x1800c7aa;for(auto& e:entries)e.flags=5;
            entries[1].attachPointFormId=resolved.magazineAttachPoint;
            weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=7;state.entryCount=2;
            const auto found=selectSlideVariant(resolved,state,entries);assert(found>=0&&resolved.variants[found].magazine==receiver);
        }
    }
    assert(worlds.size()==72);
}
