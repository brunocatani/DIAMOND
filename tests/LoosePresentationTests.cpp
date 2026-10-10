#include "LoosePresentationArchive.h"
#include <cassert>
#include <vector>
#include <limits>
using namespace diamond::loose_presentation;
int main() {
    Record item;item.key={0x0d01ec2e,0x14,7};item.state.count=2;
    std::strcpy(item.state.parts[0].path,"WeaponMagazine");item.state.parts[0].hidden=1;
    item.state.parts[0].local.rotate[0]=item.state.parts[0].local.rotate[4]=item.state.parts[0].local.rotate[8]=1;
    std::strcpy(item.state.parts[1].path,"Receiver/WeaponBolt");item.state.parts[1].local=item.state.parts[0].local;
    item.state.parts[1].local.translate[1]=-6.25f;
    const auto length=recordBytes(item);assert(validRecord(item,length));
    std::vector<std::byte> serialized(length);std::memcpy(serialized.data(),&item,length);
    Record restored;std::memcpy(&restored,serialized.data(),serialized.size());
    assert(validRecord(restored,length)&&restored.key==item.key);
    assert(restored.state.parts[0].hidden==1&&restored.state.parts[1].local.translate[1]==-6.25f);
    auto second=restored;second.key.unique=8;second.state.parts[0].hidden=0;second.state.parts[1].local.translate[1]=0;
    assert(restored.state.parts[0].hidden==1&&restored.key!=second.key);
    assert(!validRecord(restored,length-1));restored.state.count=97;assert(!validRecord(restored,length));
    restored=item;std::memset(restored.state.parts[1].path,'x',256);assert(!validRecord(restored,length));
    restored=item;restored.state.parts[1].local.translate[0]=std::numeric_limits<float>::quiet_NaN();assert(!validRecord(restored,length));
    restored=item;std::strcpy(restored.state.parts[1].path,restored.state.parts[0].path);assert(!validRecord(restored,length));
    restored=item;restored.state.parts[0].local.scale=0;assert(validRecord(restored,length)); // native hidden payload
}
