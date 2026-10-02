#include "ContentCatalog.h"
#include "GrabLocations.h"
#include "ContentSelection.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>

int main(int argc,char** argv) {
    if(argc==4&&std::string_view(argv[1])=="--published") {
        const std::filesystem::path data(argv[2]),source(argv[3]);
        const auto catalog=diamond::loadContentCatalog(data/"F4SE/Plugins/DIAMOND/Packs",data);
        for(const auto& issue:catalog.issues)std::cerr<<issue.packId<<": "<<issue.message<<'\n';
        assert(catalog.issues.empty()&&catalog.weapons.size()==12);
        std::size_t variants=0,magazines=0;std::set<std::uint32_t> objects;
        for(const auto& entry:catalog.weapons) {
            const auto original=diamond::loadSlidePack(source/(entry.packId.substr(8)+".json"));
            const auto grips=diamond::loadMagazines(source/(entry.packId.substr(8)+"Magazines.json"));
            assert(original.weapon==entry.profile.weapon&&original.variants.size()==entry.profile.variants.size());
            assert(entry.variantSources.size()==entry.profile.variants.size());
            for(const auto& requirements:entry.variantSources)assert(!requirements.empty());
            assert(grips.size()==entry.magazines.size());
            for(std::size_t i=0;i<grips.size();++i) {
                const auto& a=grips[i];const auto& b=entry.magazines[i];
                assert(a.record==b.record&&a.capacity==b.capacity&&a.parts.size()==b.parts.size());
                assert(a.emptyHidePrefix==b.emptyHidePrefix&&a.emptyHideNodes==b.emptyHideNodes&&a.parkedMagazinePath==b.parkedMagazinePath);
                assert(a.rightGrip.hand==b.rightGrip.hand);
                const auto same=[](const auto& x,const auto& y){
                    for(int k=0;k<9;++k)assert(x.rotate[k]==y.rotate[k]);
                    for(int k=0;k<3;++k)assert(x.translate[k]==y.translate[k]);
                    assert(x.scale==y.scale);
                };
                same(a.handInMagazine,b.handInMagazine);same(a.rightGrip.placement,b.rightGrip.placement);
                for(std::size_t k=0;k<a.fingers.size();++k){same(a.fingers[k],b.fingers[k]);same(a.rightGrip.fingers[k],b.rightGrip.fingers[k]);}
                for(const float u:{0.f,.25f,.5f,.75f,1.f})same(diamond::magazineRailPose(a,a.travel*u),diamond::magazineRailPose(b,b.travel*u));
                for(const auto& form:{b.fullForm,b.emptyForm})assert(form.plugin=="diamond_generated.esp"&&objects.insert(form.localId).second);
                assert(!b.expectedFullModel.empty()&&!b.expectedEmptyModel.empty());
            }
            variants+=entry.profile.variants.size();magazines+=entry.magazines.size();
        }
        assert(variants==852&&magazines==135&&objects.size()==270);
        std::cout<<"PASS twelve published packs, 852 configurations, 135 fits, both hands, curved magazine paths and 270 unique generated objects\n";return 0;
    }
    if(argc==3&&std::string_view(argv[1])=="--generated") {
        const std::filesystem::path data(argv[2]);
        const auto catalog=diamond::loadContentCatalog(data/"F4SE/Plugins/DIAMOND/Packs",data);
        for(const auto& issue:catalog.issues)std::cerr<<issue.packId<<": "<<issue.message<<'\n';
        assert(catalog.issues.empty()&&catalog.weapons.size()==1&&catalog.weapons[0].magazines.size()==1);
        const auto& magazine=catalog.weapons[0].magazines[0];
        assert(magazine.fullForm.plugin=="diamond_generated.esp"&&magazine.emptyForm.plugin=="diamond_generated.esp");
        assert(magazine.fullForm.localId!=magazine.emptyForm.localId);
        assert(!magazine.expectedFullModel.empty()&&!magazine.expectedEmptyModel.empty()&&!magazine.expectedFullName.empty());
        const auto& entry=catalog.weapons[0];assert(entry.variantSources.size()==entry.profile.variants.size());
        // Per-configuration requirements preserve the association to its clip;
        // an unrelated optional variation cannot become a global dependency.
        for(std::size_t i=0;i<entry.profile.variants.size();++i){const auto& p=entry.profile.variants[i].profile;
            assert(std::any_of(entry.variantSources[i].begin(),entry.variantSources[i].end(),[&](const auto& source){return source.digest==p.animationHash;}));}
        std::ofstream(data/"DIAMOND_Generated.esp",std::ios::binary|std::ios::app)<<'x';
        const auto stale=diamond::loadContentCatalog(data/"F4SE/Plugins/DIAMOND/Packs",data);
        assert(stale.weapons.empty()&&stale.issues.size()==1);
        std::cout<<"PASS current generated magazine bindings, model identities and stale ESP rejection\n";return 0;
    }
    assert(argc==4);
    struct Entry{diamond::ResolvedSlidePack forms;};
    Entry a{{100,200,300,{{300,400,0}}}},b=a;b.forms.variants[0].magazine=401;
    std::vector<Entry> candidates{a,b};
    rock::api::weapon::WeaponCompositionStateV1 state;state.weaponFormId=100;state.weaponGenerationKey=1;state.entryCount=1;
    std::array<rock::api::weapon::WeaponCompositionEntryV1,1> parts{};parts[0].omodFormId=400;parts[0].flags=1;
    auto selection=diamond::selectContentVariant(candidates,state,parts);assert(selection.variant==0&&selection.index==0&&!selection.ambiguous);
    std::swap(candidates[0],candidates[1]);selection=diamond::selectContentVariant(candidates,state,parts);assert(selection.variant==0&&selection.index==1&&!selection.ambiguous);
    candidates.push_back(a);assert(diamond::selectContentVariant(candidates,state,parts).ambiguous);
    parts[0].omodFormId=401;selection=diamond::selectContentVariant(candidates,state,parts);assert(!selection.ambiguous&&selection.index==0);
    parts[0].omodFormId=402;assert(diamond::selectContentVariant(candidates,state,parts).variant<0);
    const std::filesystem::path source(argv[1]),original(argv[2]);
    const auto scratch=std::filesystem::path(argv[3])/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(scratch);
    std::filesystem::copy(source,scratch,std::filesystem::copy_options::recursive);
    const auto first=diamond::loadContentCatalog(scratch);
    for(const auto& issue:first.issues)std::cerr<<issue.packId<<": "<<issue.message<<'\n';
    assert(first.issues.empty()&&first.weapons.size()==12);
    const auto runtime=diamond::loadContentCatalog(source,original);
    assert(runtime.weapons.empty()&&runtime.issues.size()==12);
    const auto allPoints=diamond::loadGrabLocations(original/"GrabLocations.json");
    std::size_t variants=0,magazines=0;
    for(const auto& entry:first.weapons) {
        auto before=diamond::loadSlidePack(original/(entry.packId.substr(8)+".json"));
        std::vector<diamond::GrabLocations> points;
        for(const auto& point:allPoints)if(diamond::matchesGrabSource(before,point))points.push_back(point);
        diamond::applyGrabLocations(before,points);
        assert(before.weapon==entry.profile.weapon&&before.variants.size()==entry.profile.variants.size());
        for(std::size_t i=0;i<before.variants.size();++i) {
            const auto& a=before.variants[i].profile;const auto& b=entry.profile.variants[i].profile;
            assert(a.grabPoints.has_value()==b.grabPoints.has_value()&&a.tracks.size()==b.tracks.size());
            if(a.grabPoints){assert(a.grabPoints->size()==b.grabPoints->size());for(std::size_t k=0;k<a.grabPoints->size();++k)assert((*a.grabPoints)[k].id==(*b.grabPoints)[k].id&&(*a.grabPoints)[k].position==(*b.grabPoints)[k].position);}
        }
        variants+=before.variants.size();magazines+=entry.magazines.size();
    }
    assert(variants==852&&magazines==135);
    std::filesystem::create_directories(scratch/"bad.pack");
    std::ofstream(scratch/"bad.pack/manifest.json")<<"{\"format\":\"invalid\",\"version\":99}";
    auto next=diamond::loadContentCatalog(scratch);
    assert(next.weapons.size()==12&&next.issues.size()==1);
    std::ofstream(scratch/"builtin.glock/profiles.json")<<"{}";
    next=diamond::loadContentCatalog(scratch);
    assert(next.weapons.size()==11&&next.issues.size()==2);
    nlohmann::json manifest;
    {std::ifstream stream(scratch/"builtin.m1a/manifest.json");stream>>manifest;}
    manifest["weapons"][0]["template"]="future.unsupported.v1";
    std::ofstream(scratch/"builtin.m1a/manifest.json")<<manifest;
    next=diamond::loadContentCatalog(scratch);
    assert(next.weapons.size()==10&&next.issues.size()==3);
    manifest["id"]="bad.pack";manifest["files"]={{"../profiles.json",std::string(64,'0')}};
    std::ofstream(scratch/"bad.pack/manifest.json")<<manifest;
    next=diamond::loadContentCatalog(scratch);
    assert(next.weapons.size()==10&&next.issues.size()==3);
    std::cout<<"PASS twelve independent packs, 852 variants, 135 magazines, moving grab preservation and isolated digest/template/path rejection\n";
}
