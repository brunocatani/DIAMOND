#include "LoosePresentationArchive.h"
#include <cassert>
#include <vector>
#include <limits>
using namespace diamond::loose_presentation;
namespace SF=RPS::Runtime::SavedForms;
namespace {
// Fallout4.esm at slot 0 and Mod.esp at `modSlot`, as the saved-form seam reports them.
class LoadOrder final : public SF::FormDirectory {
public:
    explicit LoadOrder(std::uint8_t modSlot):mod_(modSlot) {}
    std::optional<SF::LoadedFile> regularAt(std::uint8_t index) const override {
        if(index==0)return SF::LoadedFile{"Fallout4.esm",false,0,0};
        if(index==mod_&&mod_)return SF::LoadedFile{"Mod.esp",false,mod_,0};
        return std::nullopt;
    }
    std::optional<SF::LoadedFile> lightAt(std::uint16_t) const override {return std::nullopt;}
    std::optional<SF::LoadedFile> named(std::string_view name) const override {
        if(SF::sameFileName(name,"Fallout4.esm"))return regularAt(0);
        if(SF::sameFileName(name,"Mod.esp")&&mod_)return regularAt(mod_);
        return std::nullopt;
    }
    std::string_view origin(std::uint32_t) const override {return {};}
private:
    std::uint8_t mod_;
};
const LoadOrder kSaved{0x0d},kMoved{0x20},kRemoved{0};
std::vector<std::byte> encode(const Record& r) {
    std::vector<std::byte> out;
    assert(writeRecord(r,[&](const void* data,std::uint32_t bytes){const auto* p=static_cast<const std::byte*>(data);out.insert(out.end(),p,p+bytes);return true;},
        [](std::uint32_t id){return SF::save(id,kSaved);}));
    return out;
}
// Versions 1 and 2: the raw layout, as earlier saves hold it.
std::vector<std::byte> encodeV2(const Record& r) {
    std::vector<std::byte> out;
    const auto put=[&](const void* data,std::size_t bytes){const auto* p=static_cast<const std::byte*>(data);out.insert(out.end(),p,p+bytes);};
    put(&r.key,sizeof(r.key));put(&r.state.count,sizeof(r.state.count));put(r.state.parts,r.state.count*sizeof(contract::ItemPart));
    return out;
}
bool decode(const std::vector<std::byte>& bytes,std::uint32_t version,Record& r,const LoadOrder& order=kMoved,bool* unresolved=nullptr) {
    std::size_t at=0;bool lost{};
    const bool ok=readRecord(version,bytes.size(),r,[&](void* data,std::uint32_t length){
        if(at+length>bytes.size())return false;std::memcpy(data,bytes.data()+at,length);at+=length;return true;},
        [&](const SF::SavedForm& form,std::uint32_t& id){const auto resolved=SF::resolve(form,order);id=resolved.formID;return bool(resolved);},lost);
    if(unresolved)*unresolved=lost;
    return ok;
}
}
int main() {
    Record item;item.key={0x0d01ec2e,0x14,7};item.state.count=2;
    std::strcpy(item.state.parts[0].path,"WeaponMagazine");item.state.parts[0].hidden=1;
    item.state.parts[0].local.rotate[0]=item.state.parts[0].local.rotate[4]=item.state.parts[0].local.rotate[8]=1;
    std::strcpy(item.state.parts[1].path,"Receiver/WeaponBolt");item.state.parts[1].local=item.state.parts[0].local;
    item.state.parts[1].local.translate[1]=-6.25f;
    assert(validRecord(item));
    // Version 3 resolves the weapon by plugin and local ID after a load order change.
    const auto serialized=encode(item);
    Record restored;bool unresolved{};
    assert(decode(serialized,kRecordVersion,restored,kMoved,&unresolved)&&!unresolved&&restored.state.count==2);
    assert(restored.key.weapon==0x2001ec2e&&restored.key.owner==0x14&&restored.key.unique==7);
    assert(restored.state.parts[0].hidden==1&&restored.state.parts[1].local.translate[1]==-6.25f);
    // A plugin no longer installed: the record reads, its key stays unresolved.
    assert(decode(serialized,kRecordVersion,restored,kRemoved,&unresolved)&&unresolved);
    // Version 2 holds the raw key, left for F4SE to resolve.
    const auto raw=encodeV2(item);assert(raw.size()==recordBytes(2));
    assert(decode(raw,kRecordVersionRawKey,restored,kMoved,&unresolved)&&!unresolved&&restored.key==item.key);
    // Version 1 saves hold ROCK 0.9's item state raw: a size field before the count.
    std::vector<std::byte> legacy(raw.begin(),raw.begin()+12);
    const std::uint32_t legacySize=8+96*312;const auto* sizeBytes=reinterpret_cast<const std::byte*>(&legacySize);
    legacy.insert(legacy.end(),sizeBytes,sizeBytes+4);legacy.insert(legacy.end(),raw.begin()+12,raw.end());
    Record old;assert(decode(legacy,1,old)&&old.key==item.key&&old.state.parts[1].local.translate[1]==-6.25f);
    assert(!decode(legacy,kRecordVersionRawKey,old)&&!decode(raw,1,old)&&!decode(raw,4,old)&&!decode(raw,kRecordVersion,old));
    // Every short version 3 record, and one with bytes past its parts, is refused.
    for(std::size_t cut=0;cut<serialized.size();++cut) {
        const std::vector<std::byte> truncated(serialized.begin(),serialized.begin()+static_cast<std::ptrdiff_t>(cut));
        assert(!decode(truncated,kRecordVersion,old));
    }
    auto longer=serialized;longer.push_back(std::byte{});assert(!decode(longer,kRecordVersion,old));
    auto truncated=raw;truncated.pop_back();assert(!decode(truncated,kRecordVersionRawKey,old));
    restored=item;restored.state.count=97;assert(!validRecord(restored));
    restored=item;std::memset(restored.state.parts[1].path,'x',256);assert(!validRecord(restored));
    restored=item;restored.state.parts[1].local.translate[0]=std::numeric_limits<float>::quiet_NaN();assert(!validRecord(restored));
    restored=item;std::strcpy(restored.state.parts[1].path,restored.state.parts[0].path);assert(!validRecord(restored));
    restored=item;restored.state.parts[0].local.scale=0;assert(validRecord(restored)); // native hidden payload
}
