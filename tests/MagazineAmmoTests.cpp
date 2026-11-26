#include "MagazineArchive.h"
#include "NativeMagazineHUD.h"
#include "MagazinePersistence.h"
#include <cassert>
#include <cstring>
#include <memory>
#include <vector>
#include <thread>
#include <latch>

// The native event registration lives in MagazinePersistence.cpp. Exercise
// its production frame/save gate without loading a game event dispatcher.
namespace diamond {
struct MagazinePersistence::IdentityEvents {};
MagazinePersistence::MagazinePersistence()=default;
MagazinePersistence::~MagazinePersistence()=default;
}

using namespace diamond;
namespace SF=RPS::Runtime::SavedForms;
struct Record {std::uint32_t type{},version{};std::vector<std::byte> bytes;};
using Archive=std::vector<Record>;
// The load order as the saved-form seam reports it: Fallout4.esm at slot 0,
// Pack.esp at 1 (2 once `moved`, absent once `removed`), Mod.esp at 0x0d.
class LoadOrder final : public SF::FormDirectory {
public:
    explicit LoadOrder(std::uint8_t packSlot,bool removed=false):pack_(packSlot),removed_(removed) {}
    std::optional<SF::LoadedFile> regularAt(std::uint8_t index) const override {
        if(index==0)return SF::LoadedFile{"Fallout4.esm",false,0,0};
        if(index==pack_&&!removed_)return SF::LoadedFile{"Pack.esp",false,pack_,0};
        if(index==0x0d)return SF::LoadedFile{"Mod.esp",false,0x0d,0};
        return std::nullopt;
    }
    std::optional<SF::LoadedFile> lightAt(std::uint16_t) const override {return std::nullopt;}
    std::optional<SF::LoadedFile> named(std::string_view name) const override {
        if(SF::sameFileName(name,"Fallout4.esm"))return regularAt(0);
        if(SF::sameFileName(name,"Pack.esp"))return regularAt(pack_);
        if(SF::sameFileName(name,"Mod.esp"))return regularAt(0x0d);
        return std::nullopt;
    }
    std::string_view origin(std::uint32_t) const override {return {};}
private:
    std::uint8_t pack_;bool removed_;
};
const LoadOrder kSaved{1},kMoved{2},kRemoved{1,true};
Archive save(const MagazineAmmo& ammo) {
    Archive out;
    magazine_archive::save(ammo,[&](auto type,auto version,const void* data,std::uint32_t size) {
        Record r{type,version,{}};r.bytes.resize(size);if(size)std::memcpy(r.bytes.data(),data,size);out.push_back(std::move(r));return true;
    },[](std::uint32_t id){return SF::save(id,kSaved);});return out;
}
// Version 4, the raw layout earlier saves hold: each struct as stored.
Archive saveV4(const MagazineAmmo& ammo) {
    const auto world=ammo.world();const auto weapons=ammo.weapons();
    Archive out{{magazine_archive::worldType,4,{}},{magazine_archive::weaponType,4,{}}};
    out[0].bytes.resize(world.size_bytes());if(!world.empty())std::memcpy(out[0].bytes.data(),world.data(),world.size_bytes());
    out[1].bytes.resize(weapons.size_bytes());if(!weapons.empty())std::memcpy(out[1].bytes.data(),weapons.data(),weapons.size_bytes());
    return out;
}
// `remap`: raw IDs of slot 1 move to slot 2 (old versions), and Pack.esp moves
// from slot 1 to 2 (version 5). `order` overrides the version 5 load order.
void load(MagazineAmmo& ammo,const Archive& records,bool remap=true,const LoadOrder* order=nullptr) {
    std::size_t index{},offset{};
    const LoadOrder& now=order?*order:remap?kMoved:kSaved;
    magazine_archive::load(ammo,[&](auto& type,auto& version,auto& size){if(index==records.size())return false;const auto& r=records[index++];type=r.type;version=r.version;size=static_cast<unsigned>(r.bytes.size());offset=0;return true;},
        [&](void* output,std::size_t size){const auto& r=records[index-1];const auto count=std::min(size,r.bytes.size()-offset);std::memcpy(output,r.bytes.data()+offset,count);offset+=count;return count;},
        [=](std::uint32_t& id){if(!id||id>>24==0xff||id==0x14||!remap)return true;id+=0x1000000;return true;},
        [&](const SF::SavedForm& form,std::uint32_t& id){const auto resolved=SF::resolve(form,now);id=resolved.formID;return resolved||resolved.status==SF::Status::None;});
}
int main() {
    {
        auto persistence=std::make_unique<MagazinePersistence>();
        auto frame=persistence->frameLock();assert(frame);
        std::atomic_bool drained{};std::latch ready(1),finish(1);
        std::thread saveThread([&]{auto saveLock=persistence->pauseFrames();drained=true;saveLock.unlock();ready.count_down();finish.wait();persistence->resumeFrames();});
        assert(!drained);frame.unlock();ready.wait();assert(drained&&!persistence->frameLock());
        finish.count_down();saveThread.join();assert(persistence->frameLock());
    }
    // A one-shot double barrel must retain one spent and one live chamber
    // across save/load; a partial extraction must not eject the spent one twice.
    {
        ChamberFeed chambers;assert(chambers.initialize(2,2));assert(chambers.fire());
        InstalledMagazine weapon;weapon.key={0x00092217,0x14,1};weapon.fullForm=0x01000800;weapon.emptyForm=0x01000801;
        weapon.capacity=2;weapon.rounds=chambers.rounds();weapon.flags=Installed|chambers.storedFlags();
        auto source=std::make_unique<MagazineAmmo>();assert(source->add(weapon));
        auto restored=std::make_unique<MagazineAmmo>();load(*restored,save(*source),false);assert(restored->available);
        auto* saved=restored->find(weapon.key);assert(saved);
        ChamberFeed resumed;assert(resumed.initialize(2,saved->rounds,saved->flags));
        assert(resumed.at(0)==ChamberFeed::Content::Spent&&resumed.at(1)==ChamberFeed::Content::Live);
        assert(resumed.extract(0)==ChamberFeed::Content::Spent);
        saved->flags=Installed|resumed.storedFlags();saved->rounds=resumed.rounds();
        load(*source,save(*restored),false);assert(source->available);
        saved=source->find(weapon.key);assert(saved&&resumed.initialize(2,saved->rounds,saved->flags));
        assert(resumed.at(0)==ChamberFeed::Content::Empty&&resumed.at(1)==ChamberFeed::Content::Live);
        assert(resumed.insert(0)&&resumed.rounds()==2);
        // Stat-only native capacity changes keep their rounds without adding
        // visible chambers. The explicit surplus transfer conserves the count.
        assert(resumed.initialize(2,8));const auto surplus=resumed.surplus();assert(surplus==6);
        resumed.extractSurplus();assert(resumed.rounds()+surplus==8);
    }
    auto ammo=std::make_unique<MagazineAmmo>();
    assert(ammo->add(MagazineRounds{0xff001001,0x1000100,0x1000101,30,27}));
    assert(ammo->add(MagazineRounds{0xff001002,0x1000100,0x1000101,30,5}));
    assert(ammo->add(MagazineRounds{0xff001003,0x1000100,0x1000101,30,0}));
    assert(!ammo->add(MagazineRounds{0xff001001,0x1000100,0x1000101,30,30})); // regrab cannot refill
    InstalledMagazine installed;installed.key={0x1000800,0x14,1};installed.fullForm=0x1000100;installed.emptyForm=0x1000101;
    installed.mechanism={1,1,1,MechanismState::Stored|MechanismState::Racked|MechanismState::Ejected};
    installed.capacity=30;installed.rounds=27;installed.flags=Installed|Chamber;assert(ammo->add(installed));
    installed.key.unique=2;installed.rounds=5;assert(ammo->add(installed)); // same base gun, independent instance
    installed.key.unique=3;installed.rounds=0;installed.flags=Chamber|CatchOpen;
    installed.pendingRoundsPlusOne=28;installed.dropCell=0x1000005;installed.dropWorld=transform(Pose{});installed.dropWorld.translate[0]=42;assert(ammo->add(installed));
    const auto archive=save(*ammo);
    ammo->find(0xff001001)->rounds=1;ammo->remove(0xff001003);
    load(*ammo,archive);assert(ammo->available&&ammo->world().size()==3&&ammo->weapons().size()==3);
    assert(ammo->find(0xff001001)->rounds==27&&ammo->find(0xff001002)->rounds==5&&ammo->find(0xff001003)->rounds==0);
    assert(ammo->find(WeaponMagazineKey{0x2000800,0x14,1})->loaded()==28);
    assert(ammo->find(WeaponMagazineKey{0x2000800,0x14,2})->loaded()==6);
    const auto* pending=ammo->find(WeaponMagazineKey{0x2000800,0x14,3});
    assert(pending->pendingRoundsPlusOne==28&&pending->dropCell==0x2000005&&pending->dropWorld.translate[0]==42&&pending->loaded()==1);
    assert(ammo->changeIdentity({0x2000800,0x14,1},{0x2000800,0xff123456,7}));
    assert(!ammo->find(WeaponMagazineKey{0x2000800,0x14,1}));
    assert(ammo->find(WeaponMagazineKey{0x2000800,0xff123456,7})->rounds==27);
    assert(ammo->find(WeaponMagazineKey{0x2000800,0xff123456,7})->mechanism.operating==1);
    assert(ammo->find(WeaponMagazineKey{0x2000800,0x14,2})->rounds==5);
    assert(ammo->changeIdentity({0x2000800,0xff123456,7},{0x2000800,0x14,4}));
    assert(ammo->find(WeaponMagazineKey{0x2000800,0x14,4})->loaded()==28);
    assert(ammo->changeIdentity({0x2000800,0x14,4},{0x2000800,0,0})); // native deletion retires the association
    assert(!ammo->find(WeaponMagazineKey{0x2000800,0x14,4}));
    assert(!ammo->changeIdentity({0x2000800,0,0},{0x2000800,0x14,2})); // delayed creation cannot erase existing state
    assert(ammo->find(WeaponMagazineKey{0x2000800,0x14,2})->rounds==5);
    assert(ammo->changeIdentity({0x2000800,0x14,2},{0x2000800,0,0}));
    assert(!ammo->changeIdentity({0x2000800,0,0},{0x2000800,0x14,2})); // ID reuse after native deletion starts fresh
    assert(!ammo->find(WeaponMagazineKey{0x2000800,0x14,2}));
    {
        auto typed=std::make_unique<MagazineAmmo>();
        assert(typed->add(MagazineRounds{0xff001100,0x1000100,0x1000101,30,17,0x1000777}));
        auto item=installed;item.ammoForm=0x1000777;item.flags|=ReserveSeparated;assert(typed->add(item));
        auto records=save(*typed);auto raw=saveV4(*typed);
        // Version 4 (raw IDs through the resolver) and version 5 (saved forms) restore alike.
        for(const auto& archived:{raw,records}) {
            load(*typed,archived);
            assert(typed->find(0xff001100)->ammoForm==0x2000777&&typed->find(0xff001100)->rounds==17);
            assert(typed->weapons()[0].ammoForm==0x2000777&&(typed->weapons()[0].flags&ReserveSeparated));
            assert(typed->weapons()[0].mechanism.operating==1&&typed->weapons()[0].mechanism.manualTarget==1);
            assert(typed->weapons()[0].key.weapon==0x2000800&&typed->weapons()[0].dropCell==0x2000005);
        }
        // A pack plugin no longer installed drops only the entries naming it.
        load(*typed,records,true,&kRemoved);assert(typed->available&&typed->world().empty()&&typed->weapons().empty());
        auto previous=raw;previous[0].version=2;previous[1].version=2;previous[1].bytes.resize(96);
        load(*typed,previous,false);assert(typed->available&&!typed->weapons()[0].mechanism.flags);
        auto invalid=raw;auto malformed=item;malformed.mechanism.operating=2;
        std::memcpy(invalid[1].bytes.data(),&malformed,sizeof(malformed));load(*typed,invalid,false);assert(!typed->available);
        invalid=records;std::memcpy(invalid[1].bytes.data()+4,&malformed,sizeof(malformed));load(*typed,invalid,false);assert(!typed->available);
        // Old records lack only the appended ammo identity; preserve every old
        // round/pose field and leave identity unresolved instead of guessing.
        item.flags&=~ReserveSeparated;
        records=raw;
        records[0].version=1;records[0].bytes.resize(20);
        records[1].version=1;records[1].bytes.resize(92);std::memcpy(records[1].bytes.data(),&item,92);
        load(*typed,records,false);
        assert(typed->available&&typed->find(0xff001100)->rounds==17&&!typed->find(0xff001100)->ammoForm);
        assert(typed->weapons()[0].rounds==item.rounds&&!typed->weapons()[0].ammoForm);
    }
    {
        // Native 3E2770 drops inventory identity 14/7 onto world ref/0;
        // 3E3DD0 later maps that reference back to an inventory stack.
        auto dropped=std::make_unique<MagazineAmmo>();
        InstalledMagazine first;first.key={0x0d01ec2e,0x14,7};first.fullForm=100;first.emptyForm=101;
        first.capacity=30;first.rounds=0;first.flags=Chamber|ReserveSeparated;
        first.mechanism={1,1,1,MechanismState::Stored|MechanismState::Racked|MechanismState::Ejected};
        assert(dropped->add(first));
        auto second=first;second.key.unique=8;second.flags=Installed|ReserveSeparated;second.rounds=17;second.mechanism={};
        assert(dropped->add(second));
        const WeaponMagazineKey loose{first.key.weapon,0xff00b2ca,0},other{first.key.weapon,0xff00b2cb,0};
        assert(dropped->changeIdentity(first.key,loose)&&dropped->find(loose));
        assert(dropped->changeIdentity(second.key,other)&&dropped->find(other));
        load(*dropped,save(*dropped),false);assert(dropped->available&&dropped->weapons().size()==2);
        const auto* state=dropped->find(loose);
        assert(state&&!state->rounds&&!(state->flags&Installed)&&(state->flags&Chamber));
        assert(state->mechanism.operating==1&&state->mechanism.manualTarget==1);
        assert(dropped->find(other)->rounds==17);
        // Same native ID on pickup must restore; a different inventory ID must too.
        assert(!dropped->recoverPickup(first.key.weapon,loose.owner,0x14,7,2));
        assert(!dropped->recoverPickup(first.key.weapon,loose.owner,0x14,0,1));
        assert(dropped->recoverPickup(first.key.weapon,loose.owner,0x14,7,1));
        assert(!dropped->recoverPickup(first.key.weapon,loose.owner,0x14,7,1));
        assert(dropped->find(first.key)->mechanism.operating==1&&!(dropped->find(first.key)->flags&Installed));
        second.key.unique=44;assert(dropped->recoverPickup(second.key.weapon,other.owner,0x14,44,1));
        assert(dropped->find(second.key)->rounds==17);
        // Reproduced 10 October: empty ContainerChanged notification followed
        // by late inventory-ID assignment, then a drop to the SAME reference.
        // The committed pickup bridge supplies the exact mapping before bind.
        // Repeated cycles must retain prepayment, missing-magazine/catch state,
        // and the independent same-base weapon without creating a fresh load.
        for(unsigned cycle=0;cycle<8;++cycle) {
            assert(dropped->changeIdentity(first.key,loose));
            assert(!dropped->recoverPickup(first.key.weapon,0,0x14,0,1));
            assert(dropped->recoverPickup(first.key.weapon,loose.owner,0x14,7,1));
            assert(!dropped->recoverPickup(first.key.weapon,loose.owner,0x14,7,1));
            const auto* restored=dropped->find(first.key);
            assert(dropped->available&&dropped->weapons().size()==2&&!dropped->find(loose));
            assert(restored&&restored->loaded()==1&&(restored->flags&ReserveSeparated)&&!(restored->flags&Installed));
            assert(restored->mechanism.operating==1&&restored->mechanism.manualTarget==1);
            assert(dropped->find(second.key)->rounds==17);
            load(*dropped,save(*dropped),false);
        }
        assert(dropped->changeIdentity(first.key,loose));
        assert(dropped->changeIdentity(loose,{first.key.weapon,0,0}));
        assert(!dropped->find(loose)&&dropped->find(second.key)->rounds==17);
    }
    // Truncated, duplicate, unsupported or impossible counts never become full magazines.
    auto broken=archive;broken[0].bytes.pop_back();load(*ammo,broken);assert(!ammo->available);
    broken=archive;broken[0].version=99;load(*ammo,broken);assert(!ammo->available);
    broken=archive;broken.push_back(broken[0]);load(*ammo,broken);assert(!ammo->available);
    broken=archive;MagazineRounds impossible{0xff001001,0x1000100,0x1000101,30,31};std::memcpy(broken[0].bytes.data()+4,&impossible,sizeof(impossible));load(*ammo,broken);assert(!ammo->available);
    broken=archive;broken[0].bytes.push_back(std::byte{});load(*ammo,broken);assert(!ammo->available); // bytes past the entries
    for(std::size_t cut=0;cut<archive[1].bytes.size();cut+=7) { // every short weapon record
        broken=archive;broken[1].bytes.resize(cut);load(*ammo,broken);assert(!ammo->available);
    }
    broken=archive;broken.pop_back();load(*ammo,broken);assert(!ammo->available);
    load(*ammo,save(*ammo));assert(!ammo->available); // failure survives subsequent save; no silent reset
    load(*ammo,{});assert(ammo->available&&ammo->world().empty()&&ammo->weapons().empty()); // new/older save
    for(unsigned i=1;i<=MagazineAmmo::kWorldLimit;++i)assert(ammo->add(MagazineRounds{i,100,101,30,i%31}));
    assert(!ammo->add(MagazineRounds{5000,100,101,30,30})&&ammo->find(1)->rounds==1);
    assert(ammo->remove(1)&&ammo->add(MagazineRounds{5000,100,101,30,27}));
    native_magazine_hud::RolloverLease lease;lease.publish(123,true,100);
    assert(lease.suppress(123,101)&&!lease.suppress(456,101)&&!lease.suppress(0,101)&&!lease.suppress(123,350));
    lease.publish(123,false,101);assert(!lease.suppress(123,101));
    lease.publish(456,true,110);assert(!lease.suppress(123,111)&&lease.suppress(456,111));
}
