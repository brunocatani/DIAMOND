#include "LoosePresentationArchive.h"
#include <cassert>
#include <vector>
#include <limits>
using namespace diamond::loose_presentation;
namespace {
std::vector<std::byte> encode(const Record& r) {
    std::vector<std::byte> out;
    assert(writeRecord(r,[&](const void* data,std::uint32_t bytes){const auto* p=static_cast<const std::byte*>(data);out.insert(out.end(),p,p+bytes);return true;}));
    return out;
}
bool decode(const std::vector<std::byte>& bytes,std::uint32_t version,Record& r) {
    std::size_t at=0;
    return readRecord(version,bytes.size(),r,[&](void* data,std::uint32_t length){
        if(at+length>bytes.size())return false;std::memcpy(data,bytes.data()+at,length);at+=length;return true;});
}
}
int main() {
    Record item;item.key={0x0d01ec2e,0x14,7};item.state.count=2;
    std::strcpy(item.state.parts[0].path,"WeaponMagazine");item.state.parts[0].hidden=1;
    item.state.parts[0].local.rotate[0]=item.state.parts[0].local.rotate[4]=item.state.parts[0].local.rotate[8]=1;
    std::strcpy(item.state.parts[1].path,"Receiver/WeaponBolt");item.state.parts[1].local=item.state.parts[0].local;
    item.state.parts[1].local.translate[1]=-6.25f;
    assert(validRecord(item));
    const auto serialized=encode(item);assert(serialized.size()==recordBytes(2));
    Record restored;assert(decode(serialized,kRecordVersion,restored)&&restored.key==item.key&&restored.state.count==2);
    assert(restored.state.parts[0].hidden==1&&restored.state.parts[1].local.translate[1]==-6.25f);
    // Version 1 saves hold ROCK 0.9's item state raw: a size field before the count.
    std::vector<std::byte> legacy(serialized.begin(),serialized.begin()+12);
    const std::uint32_t legacySize=8+96*312;const auto* sizeBytes=reinterpret_cast<const std::byte*>(&legacySize);
    legacy.insert(legacy.end(),sizeBytes,sizeBytes+4);legacy.insert(legacy.end(),serialized.begin()+12,serialized.end());
    Record old;assert(decode(legacy,1,old)&&old.key==item.key&&old.state.parts[1].local.translate[1]==-6.25f);
    assert(!decode(legacy,kRecordVersion,old)&&!decode(serialized,1,old)&&!decode(serialized,3,old));
    auto truncated=serialized;truncated.pop_back();assert(!decode(truncated,kRecordVersion,old));
    restored=item;restored.state.count=97;assert(!validRecord(restored));
    restored=item;std::memset(restored.state.parts[1].path,'x',256);assert(!validRecord(restored));
    restored=item;restored.state.parts[1].local.translate[0]=std::numeric_limits<float>::quiet_NaN();assert(!validRecord(restored));
    restored=item;std::strcpy(restored.state.parts[1].path,restored.state.parts[0].path);assert(!validRecord(restored));
    restored=item;restored.state.parts[0].local.scale=0;assert(validRecord(restored)); // native hidden payload
}
