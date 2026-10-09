#include "Admission.h"
#include <algorithm>
#include <charconv>

namespace diamond {
bool ResolvedSlidePack::acceptsWeapon(std::uint32_t actual) const noexcept {
    return weapon&&actual&&(actual==weapon||std::find(weaponAliases.begin(),weaponAliases.end(),actual)!=weaponAliases.end());
}
int selectSlideVariant(const ResolvedSlidePack& pack,const rock::api::weapon::WeaponCompositionStateV1& state,
    std::span<const rock::api::weapon::WeaponCompositionEntryV1> entries,CompatiblePart compatible) noexcept {
    if(!pack.acceptsWeapon(state.weaponFormId)||!state.weaponGenerationKey||state.entryCount!=entries.size()||
        entries.size()>64)return -1;
    std::uint32_t magazine{},receiver{},operatingPart{};bool ambiguousReceiver=false;
    constexpr auto active=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Active);
    constexpr auto disabled=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Disabled);
    constexpr auto resolvedPoint=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::AttachPointResolved);
    std::uint32_t embedded{};
    for(const auto& entry:entries)if((entry.flags&active)&&!(entry.flags&disabled)&&entry.omodFormId) {
        if(std::find(pack.blockedMods.begin(),pack.blockedMods.end(),entry.omodFormId)!=pack.blockedMods.end())return -1;
        if(std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),entry.omodFormId)!=pack.embeddedMagazineReceivers.end()) {
            if(embedded&&embedded!=entry.omodFormId)return -1;
            embedded=entry.omodFormId;
        }
    }
    magazine=embedded;
    // Older exports can incorrectly name the receiver's slot as the magazine
    // slot (observed SREP 024004 vs live 05D4D7). The recognized physical
    // magazine's resolved attachment is authoritative; never classify its
    // receiver/accessories as unknown magazines because of that metadata.
    auto magazineAttachPoint=pack.magazineAttachPoint;
    if(!embedded)for(const auto& entry:entries) {
        if(!(entry.flags&active)||(entry.flags&disabled)||!(entry.flags&resolvedPoint)||!entry.attachPointFormId)continue;
        const bool authored=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){
            return v.magazine&&std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),v.magazine)==pack.embeddedMagazineReceivers.end()&&
                (v.magazine==entry.omodFormId||(compatible&&compatible(entry.omodFormId,v.magazine)));});
        if(authored){magazineAttachPoint=entry.attachPointFormId;break;}
    }
    for(const auto& entry:entries) {
        if(!(entry.flags&active)||(entry.flags&disabled))continue;
        if(!entry.omodFormId)continue;
        // Native composition retains the random-selection collection alongside
        // its chosen leaf. Only explicitly imported containers are skipped;
        // a supported, unambiguous physical magazine is still required below.
        if(std::find(pack.magazineCollections.begin(),pack.magazineCollections.end(),entry.omodFormId)!=pack.magazineCollections.end())continue;
        const bool knownMagazine=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine==entry.omodFormId;});
        std::uint32_t chosenMagazine=knownMagazine?entry.omodFormId:0;
        if(!embedded&&!knownMagazine&&(entry.flags&resolvedPoint)&&magazineAttachPoint&&entry.attachPointFormId==magazineAttachPoint) {
            // Another record with the same magazine model reuses that
            // magazine's authoring (owner, 2026-10-08); a different model
            // is a genuinely different magazine and is refused.
            if(compatible)for(const auto& v:pack.variants)if(v.magazine&&compatible(entry.omodFormId,v.magazine)){chosenMagazine=v.magazine;break;}
            if(!chosenMagazine)return -1;
        }
        if(chosenMagazine&&!embedded) {
            if(magazine&&magazine!=chosenMagazine)return -1;
            magazine=chosenMagazine;
        }
        if(pack.operatingAttachPoint) {
            const bool known=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.operatingPart&&v.operatingPart==entry.omodFormId;});
            if((entry.flags&resolvedPoint)&&entry.attachPointFormId==pack.operatingAttachPoint&&!known) {
                std::uint32_t equivalent{};
                if(compatible)for(const auto& v:pack.variants)if(v.operatingPart&&compatible(entry.omodFormId,v.operatingPart)){equivalent=v.operatingPart;break;}
                if(!equivalent||(operatingPart&&operatingPart!=equivalent))return -1;
                operatingPart=equivalent;
            }
            if(known){if(operatingPart&&operatingPart!=entry.omodFormId)return -1;operatingPart=entry.omodFormId;}
        }
        if(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.receiver==entry.omodFormId;})) {
            if(receiver&&receiver!=entry.omodFormId)ambiguousReceiver=true;
            receiver=entry.omodFormId;
        }
    }
    if(!magazine||(pack.operatingAttachPoint&&!operatingPart))return -1;
    if(!receiver&&compatible) {
        // A receiver record is not a geometry identity. Property/material
        // variations can use the same moving assembly and authored stroke.
        for(const auto& v:pack.variants) {
            if(v.magazine!=magazine||v.operatingPart!=operatingPart)continue;
            for(const auto& entry:entries)if((entry.flags&active)&&!(entry.flags&disabled)&&entry.omodFormId&&compatible(entry.omodFormId,v.receiver)) {
                receiver=v.receiver;break;
            }
            if(receiver)break;
        }
    }
    // An unknown or ambiguous receiver uses the standard (anchor) receiver's
    // curve, else any authored receiver's for this magazine and moving part
    // (owner, 2026-10-08). Source binding still refuses a receiver whose
    // moving nodes differ, so the anchor never drives foreign geometry.
    if(!receiver||ambiguousReceiver)receiver=pack.standardReceiver;
    int standard=-1,any=-1;
    for(std::size_t i=0;i<pack.variants.size();++i) {
        const auto& v=pack.variants[i];
        if(!v.receiver||!v.magazine)continue;
        if(v.magazine!=magazine)continue;
        if(v.operatingPart!=operatingPart)continue;
        if(v.receiver==receiver)return static_cast<int>(i);
        if(v.receiver==pack.standardReceiver&&standard<0)standard=static_cast<int>(i);
        if(any<0)any=static_cast<int>(i);
    }
    return standard>=0?standard:any;
}
std::uint64_t resolveSource(std::string_view path,std::uint32_t weaponForm,std::uint64_t generation,
    std::span<const rock::api::weaponparts::SourceV1> sources) noexcept {
    if(path.empty()||!generation)return 0;
    const auto name=[](const auto& node){
        const auto end=std::find(std::begin(node.name),std::end(node.name),'\0');
        return std::string_view(node.name,static_cast<std::size_t>(end-std::begin(node.name)));
    };
    const auto attachmentWrapper=[weaponForm](std::string_view value,std::string_view expected,std::string_view childBone) {
        // The observed native Glock assembly retains these attachment frames
        // between HKX bones. Skip only this contract, never arbitrary ancestors
        // or another animated bone. The instance wrapper must name this weapon.
        if(expected=="WeaponMagazine")return value=="Mag"||value=="P-Mag";
        if(expected!="Weapon")return false;
        if(value=="WEAPON")return true; // Native receiver-model wrapper, beneath the animated Weapon frame.
        if(value=="P-Receiver")return true;
        // MCPR's separate bolt NIF is mounted below P-Bolt. Only its
        // observed operating siblings may cross this attachment wrapper.
        if(value=="P-Bolt")return childBone=="WeaponBolt"||childBone=="WeaponExtra1"||childBone=="WeaponExtra2";
        // G3 magazine NIFs also carry their native reload spare under
        // WeaponOptics2. Preserve that bone and helper ancestry across P-Mag.
        if(value=="P-Mag")return childBone=="WeaponMagazine"||childBone=="WeaponExtra3"||childBone=="WeaponOptics2";
        // MK18 mounts these separate NIF roots beneath the receiver's WEAPON.
        if(value=="Mag")return childBone=="WeaponMagazine"||childBone=="WeaponExtra3";
        if(value=="ChargingHandle")return childBone=="WeaponExtra1";
        // Native MK18 attachment assembly renames the handle root to its
        // connection slot. The driven bone and complete ancestry still match.
        if(value=="P-ModChargingHandle")return childBone=="WeaponExtra1";
        if(!value.starts_with("Weapon  (")||value.size()!=18||value.back()!=')')return false;
        std::uint32_t form{};const auto* first=value.data()+9;const auto* last=value.data()+17;
        const auto parsed=std::from_chars(first,last,form,16);
        return parsed.ec==std::errc{}&&parsed.ptr==last&&form==weaponForm;
    };
    const auto leaf=path.substr(path.find_last_of('/')==std::string_view::npos?0:path.find_last_of('/')+1);
    std::uint64_t result=0;
    for(const auto& source:sources) {
        if(source.weaponGenerationKey!=generation||!source.sourceKey||name(source)!=leaf)continue;
        auto remaining=path;
        const auto* node=&source;
        std::string_view childBone;
        bool matched=false;
        // Source path depth is bounded independently of a malformed/cyclic catalog.
        for(std::size_t depth=0;depth<64&&node;++depth) {
            const auto separator=remaining.find_last_of('/');
            const auto component=separator==std::string_view::npos?remaining:remaining.substr(separator+1);
            if(name(*node)==component) {
                if(separator==std::string_view::npos){matched=true;break;}
                childBone=component;
                remaining=remaining.substr(0,separator);
            }else if(!attachmentWrapper(name(*node),component,childBone))break;
            const auto parentKey=node->parentKey;
            node=nullptr;
            for(const auto& parent:sources)if(parent.sourceKey==parentKey&&parent.weaponGenerationKey==generation){
                if(node)return 0;
                node=&parent;
            }
        }
        if(matched){if(result)return 0;result=source.sourceKey;}
    }
    return result;
}
SourceBinding bindSlideSources(const Profile& profile,std::uint32_t weaponForm,std::uint64_t generation,
    std::span<const rock::api::weaponparts::SourceV1> sources) noexcept {
    using namespace rock::api::weaponparts;
    SourceBinding binding;
    binding.anchor=resolveSource(profile.framePath,weaponForm,generation,sources);
    if(!binding.anchor)return binding;
    for(const auto index:profile.slideTracks) {
        if(index>=binding.tracks.size()||index>=profile.tracks.size())return binding;
        binding.tracks[index]=resolveSource(profile.tracks[index].runtimePath,weaponForm,generation,sources);
        if(!binding.tracks[index]){binding.status=SourceBindingStatus::MissingPart;binding.failedTrack=index;return binding;}
    }
    const auto find=[&](std::uint64_t key)->const SourceV1* {
        for(const auto& node:sources)if(node.sourceKey==key&&node.weaponGenerationKey==generation)return &node;
        return nullptr;
    };
    const auto primaryKey=binding.tracks[profile.slideTrack];const auto* primary=find(primaryKey);
    if(!primary){binding.status=SourceBindingStatus::MissingPart;return binding;}
    if(profile.grabPoints&&profile.grabPoints->empty()){binding.status=SourceBindingStatus::Ready;return binding;}
    for(const auto& source:sources) {
        if(source.weaponGenerationKey!=generation||source.bodyId==0x7fffffff)continue;
        const auto* node=&source;bool descendant=false;
        for(unsigned depth=0;node&&depth<64;++depth){if(node->sourceKey==primaryKey){descendant=true;break;}node=find(node->parentKey);}
        if(!descendant)continue;
        if(binding.count==binding.targets.size()){binding.status=SourceBindingStatus::TooManyColliders;return binding;}
        auto& target=binding.targets[binding.count++];
        target.flags=static_cast<std::uint32_t>(WeaponPartTargetFlagV1::MatchSourceKey)|static_cast<std::uint32_t>(WeaponPartTargetFlagV1::NonExclusive);
        target.grabMode=WeaponPartGrabModeV1::AttachOnly;target.weaponGenerationKey=generation;
        target.sourceKey=source.sourceKey;target.bodyId=source.bodyId;target.groupId=1;target.priority=100;
    }
    binding.status=binding.count?SourceBindingStatus::Ready:SourceBindingStatus::NoColliders;return binding;
}
}
