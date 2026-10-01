#include "LoadedFormID.h"
#include "Admission.h"
#include <cassert>
#include <map>

using namespace diamond;
namespace {
struct File {
    std::string name;
    std::uint8_t compileIndex;
    std::uint16_t smallFileCompileIndex;
    bool light;
    bool IsLight() const {return light;}
    std::string_view GetFilename() const {return name;}
};
struct Form {
    const File* origin{};
    inline static std::map<std::uint32_t,Form> records;
    const File* GetFile(int index) const {assert(index==0);return origin;}
    static const Form* GetFormByID(std::uint32_t id) {
        const auto found=records.find(id);return found==records.end()?nullptr:&found->second;
    }
};
struct Handler {
    std::vector<File> files;
    const File* LookupModByName(std::string_view name) const {
        for(const auto& file:files)if(file.name.size()==name.size()&&_strnicmp(file.name.data(),name.data(),name.size())==0)return &file;
        return nullptr;
    }
    // Reproduce CommonLib's installed VR path when the loader has no
    // GetCompiledFileCollectionExtern export. It discards the assigned index.
    std::uint32_t oldLookup(const FormKey& key) const {
        const auto* file=LookupModByName(key.plugin);
        return file?(static_cast<std::uint32_t>(file->compileIndex)<<24)|key.localId:0;
    }
};
}
int main(int argc,char** argv) {
    assert(argc==2);const auto pack=loadSlidePack(argv[1]);
    Handler handler{{{"DiaRifles.esp",0xfe,0xb,true},{"Fallout4.esm",0,0,false},
                     {"DIAMOND.esp",0x53,0,false},{"ccUpdate-Fallout4_VR.esl",0xfe,0,true}}};
    const auto resolve=[&](const FormKey& key){return loadedFormID<Form>(handler,key);};
    const auto add=[&](std::uint32_t id,const File* origin){Form::records[id]={origin};};
    // Correlated Daytripper/ROCK/DIAMOND 2026-10-01 12:36–12:50 session.
    add(0xfe00b59e,&handler.files[0]);
    add(0xfe00059e,&handler.files[3]); // A colliding local ID must not select another plugin.
    assert(handler.oldLookup(pack.weapon)==0xfe00059e);
    assert(resolve(pack.weapon)==0xfe00b59e);
    add(0xfe00b592,&handler.files[0]);add(0xfe00b588,&handler.files[0]);add(0xfe00b589,&handler.files[0]);
    add(0x0005d4d7,&handler.files[1]);add(0x5300082e,&handler.files[2]);add(0xfe00b57c,&handler.files[0]);
    assert(resolve({"DIAMOND.esp",0x82e})==0x5300082e);
    assert(resolve({"diarifles.esp",0x57c})==0xfe00b57c); // Native manual bolt sound.
    ResolvedSlidePack resolved;resolved.weapon=resolve(pack.weapon);
    resolved.standardReceiver=resolve(pack.standardReceiver);resolved.magazineAttachPoint=resolve(pack.magazineAttachPoint);
    for(const auto& v:pack.variants)resolved.variants.push_back({resolve(v.receiver),resolve(v.magazine)});
    assert(resolved.standardReceiver==0xfe00b592&&resolved.magazineAttachPoint==0x5d4d7);
    for(std::size_t i=0;i<resolved.variants.size();++i) {
        rock::api::weapon::WeaponCompositionStateV1 state;state.weaponFormId=0xfe00b59e;state.weaponGenerationKey=1;state.entryCount=2;
        std::array<rock::api::weapon::WeaponCompositionEntryV1,2> entries;
        entries[0].omodFormId=resolved.variants[i].receiver;entries[0].flags=1;
        entries[1].omodFormId=resolved.variants[i].magazine;entries[1].flags=1;
        assert(selectSlideVariant(resolved,state,entries)==static_cast<int>(i));
        auto broken=resolved;broken.weapon=handler.oldLookup(pack.weapon);
        assert(selectSlideVariant(broken,state,entries)==-1);
    }
    // Index assignment is current load-order data, including zero and the last
    // valid light index. Nothing in the resolver is specific to FE00B.
    for(const auto index:{0u,0x21u,0xfffu}) {
        handler.files[0].smallFileCompileIndex=static_cast<std::uint16_t>(index);
        const auto id=0xfe00059eu|(index<<12);add(id,&handler.files[0]);assert(resolve(pack.weapon)==id);
    }
    handler.files[0].smallFileCompileIndex=0x1000;assert(resolve(pack.weapon)==0);
    handler.files[0].smallFileCompileIndex=0xb;
    assert(resolve({"DiaRifles.esp",0x1000})==0); // Never mask an invalid local ID into another record.
    add(0xfe00b59e,&handler.files[3]);assert(resolve(pack.weapon)==0);
    add(0xfe00b59e,nullptr);assert(resolve(pack.weapon)==0);
    Form::records.erase(0xfe00b59e);assert(resolve(pack.weapon)==0);
    assert(resolve({"missing.esp",0x59e})==0&&resolve({"",0x59e})==0);
    assert(resolve({"DiaRifles.esp",0})==0&&resolve({"DIAMOND.esp",0x1000000})==0);
    // With native full-plugin assignment, an ESL header flag does not add a
    // secondary index. Ordinary full slot FE is valid without a light loader.
    handler.files[0].compileIndex=0x29;handler.files[0].smallFileCompileIndex=0xeeee;
    add(0x2900059e,&handler.files[0]);assert(resolve(pack.weapon)==0x2900059e);
    handler.files[0].compileIndex=0xfe;handler.files[0].light=false;
    add(0xfe00059e,&handler.files[0]);assert(resolve(pack.weapon)==0xfe00059e);
    handler.files[0].compileIndex=0xff;assert(resolve(pack.weapon)==0);
}
