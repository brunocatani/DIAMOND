#include "Admission.h"
#include <algorithm>
#include <charconv>

namespace diamond {
std::string_view admissionReasonName(AdmissionReason reason) noexcept {
    constexpr std::string_view names[]{"ready","different-weapon","invalid-composition-generation","blocked-conversion","missing-magazine",
        "ambiguous-magazine","incompatible-magazine","missing-operating-part","ambiguous-operating-part","incompatible-operating-part","missing-authored-variant"};
    return names[static_cast<unsigned>(reason)];
}
std::string_view sourceMatchReasonName(SourceMatchReason reason) noexcept {
    constexpr std::string_view names[]{"ready","invalid-generation","missing-node","unmatched-parent-chain","ambiguous-parent-chain"};
    return names[static_cast<unsigned>(reason)];
}
bool ResolvedSlidePack::acceptsWeapon(std::uint32_t actual) const noexcept {
    return weapon&&actual&&(actual==weapon||std::find(weaponAliases.begin(),weaponAliases.end(),actual)!=weaponAliases.end());
}
int selectSlideVariant(const ResolvedSlidePack& pack,const rock::api::weapon::WeaponCompositionStateV1& state,
    std::span<const rock::api::weapon::WeaponCompositionEntryV1> entries,CompatiblePart compatible,AdmissionDiagnostic* diagnostic) noexcept {
    if(diagnostic)*diagnostic={};
    const auto fail=[&](AdmissionReason reason,std::uint32_t record=0){if(diagnostic){diagnostic->reason=reason;diagnostic->record=record;}return -1;};
    if(!pack.acceptsWeapon(state.weaponFormId))return fail(AdmissionReason::OtherWeapon);
    if(!state.weaponGenerationKey||state.entryCount!=entries.size()||entries.size()>64)return fail(AdmissionReason::InvalidComposition);
    if(diagnostic)diagnostic->reason=AdmissionReason::Ready;
    std::uint32_t magazine{},receiver{},operatingPart{};bool ambiguousReceiver=false;
    constexpr auto active=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Active);
    constexpr auto disabled=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::Disabled);
    constexpr auto resolvedPoint=static_cast<std::uint32_t>(rock::api::weapon::WeaponCompositionFlagV1::AttachPointResolved);
    std::uint32_t embedded{};
    for(const auto& entry:entries)if((entry.flags&active)&&!(entry.flags&disabled)&&entry.omodFormId) {
        if(std::find(pack.blockedMods.begin(),pack.blockedMods.end(),entry.omodFormId)!=pack.blockedMods.end())return fail(AdmissionReason::BlockedConversion,entry.omodFormId);
        if(std::find(pack.embeddedMagazineReceivers.begin(),pack.embeddedMagazineReceivers.end(),entry.omodFormId)!=pack.embeddedMagazineReceivers.end()) {
            if(embedded&&embedded!=entry.omodFormId)return fail(AdmissionReason::AmbiguousMagazine,entry.omodFormId);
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
            if(!chosenMagazine)return fail(AdmissionReason::IncompatibleMagazine,entry.omodFormId);
        }
        if(chosenMagazine&&!embedded) {
            if(magazine&&magazine!=chosenMagazine)return fail(AdmissionReason::AmbiguousMagazine,entry.omodFormId);
            magazine=chosenMagazine;
        }
        if(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.receiver==entry.omodFormId;})) {
            if(receiver&&receiver!=entry.omodFormId)ambiguousReceiver=true;
            receiver=entry.omodFormId;
        }
    }
    if(!magazine)return fail(AdmissionReason::MissingMagazine);
    if(!receiver&&compatible) {
        // A receiver record is not a geometry identity. Property/material
        // variations can use the same moving assembly and authored stroke.
        for(const auto& v:pack.variants) {
            if(v.magazine!=magazine)continue;
            for(const auto& entry:entries)if((entry.flags&active)&&!(entry.flags&disabled)&&entry.omodFormId&&compatible(entry.omodFormId,v.receiver)) {
                receiver=v.receiver;break;
            }
            if(receiver)break;
        }
    }
    const bool exactReceiver=!ambiguousReceiver&&receiver&&std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine==magazine&&v.receiver==receiver;});
    const auto relevant=[&](const auto& v){return v.magazine==magazine&&(!exactReceiver||v.receiver==receiver);};
    const bool needsOperating=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return relevant(v)&&(v.operatingPart||v.requiresOperating);});
    const bool allowsNoOperating=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return relevant(v)&&!v.operatingPart&&!v.requiresOperating;});
    if(needsOperating)for(const auto& entry:entries) {
        if(!(entry.flags&active)||(entry.flags&disabled)||!entry.omodFormId)continue;
        const bool known=std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return relevant(v)&&v.operatingPart&&v.operatingPart==entry.omodFormId;});
        const bool operatingPoint=(entry.flags&resolvedPoint)&&entry.attachPointFormId&&std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){
            return relevant(v)&&(v.operatingPart||v.requiresOperating)&&entry.attachPointFormId==(v.operatingAttachPoint?v.operatingAttachPoint:pack.operatingAttachPoint);});
        if(operatingPoint&&!known) {
            std::uint32_t equivalent{};
            if(compatible)for(const auto& v:pack.variants)if(relevant(v)&&v.operatingPart&&compatible(entry.omodFormId,v.operatingPart)){equivalent=v.operatingPart;break;}
            if(!equivalent){if(allowsNoOperating)continue;return fail(AdmissionReason::IncompatibleOperatingPart,entry.omodFormId);}
            if(operatingPart&&operatingPart!=equivalent)return fail(AdmissionReason::AmbiguousOperatingPart,entry.omodFormId);
            operatingPart=equivalent;
        }
        if(known){if(operatingPart&&operatingPart!=entry.omodFormId)return fail(AdmissionReason::AmbiguousOperatingPart,entry.omodFormId);operatingPart=entry.omodFormId;}
    }
    if(needsOperating&&!allowsNoOperating&&!operatingPart)return fail(AdmissionReason::MissingOperatingPart);
    // An unknown or ambiguous receiver uses the standard (anchor) receiver's
    // curve, else any authored receiver's for this magazine and moving part
    // (owner, 2026-10-08). Source binding still refuses a receiver whose
    // moving nodes differ, so the anchor never drives foreign geometry.
    if(!receiver||ambiguousReceiver){receiver=pack.standardReceiver;if(diagnostic)diagnostic->receiverFallback=true;}
    if(const auto found=pack.selectorIndex.find({receiver,magazine,operatingPart});found!=pack.selectorIndex.end()) {
        const auto& v=pack.variants[found->second];
        if(v.operatingPart||!v.requiresOperating)return static_cast<int>(found->second);
    }
    int standard=-1,any=-1,withoutOperating=-1;
    for(std::size_t i=0;i<pack.variants.size();++i) {
        const auto& v=pack.variants[i];
        if(!v.receiver||!v.magazine)continue;
        if(v.magazine!=magazine)continue;
        if(v.requiresOperating&&!v.operatingPart)continue;
        if(v.operatingPart!=operatingPart&&!(allowsNoOperating&&!v.operatingPart))continue;
        if(v.receiver==receiver){if(v.operatingPart==operatingPart)return static_cast<int>(i);if(withoutOperating<0)withoutOperating=static_cast<int>(i);continue;}
        if(v.receiver==pack.standardReceiver&&standard<0)standard=static_cast<int>(i);
        if(any<0)any=static_cast<int>(i);
    }
    if(withoutOperating>=0)return withoutOperating;
    if(standard>=0||any>=0){if(diagnostic)diagnostic->receiverFallback=true;return standard>=0?standard:any;}
    return fail(AdmissionReason::MissingVariant,magazine);
}
std::uint64_t resolveSource(std::string_view path,std::uint32_t weaponForm,std::uint64_t generation,
    std::span<const rock::api::weaponparts::SourceV1> sources,bool* absent,SourceMatch* diagnostic) noexcept {
    if(diagnostic)*diagnostic={};
    if(absent)*absent=false;
    if(path.empty()||!generation){if(diagnostic)diagnostic->reason=SourceMatchReason::InvalidGeneration;return 0;}
    const auto name=[](const auto& node){
        const auto end=std::find(std::begin(node.name),std::end(node.name),'\0');
        return std::string_view(node.name,static_cast<std::size_t>(end-std::begin(node.name)));
    };
    const auto attachmentWrapper=[weaponForm](std::string_view value,std::string_view expected) {
        // The observed native Glock assembly retains these attachment frames
        // between HKX bones. Skip only this contract, never arbitrary ancestors
        // or another animated bone. The instance wrapper must name this weapon.
        if(expected=="WeaponMagazine")return value=="Mag"||value=="P-Mag";
        if(expected!="Weapon")return false;
        if(value=="WEAPON")return true; // Native receiver-model wrapper, beneath the animated Weapon frame.
        if(value=="P-Receiver")return true;
        // Assembly slots are structural wrappers, not a whitelist of which
        // animation bone a mod may place inside them. Require the complete
        // authored bone/helper chain and a unique current weapon match below.
        if(value=="P-Bolt"||value=="P-Mag"||value=="Mag"||
            value=="ChargingHandle"||value=="P-ModChargingHandle")return true;
        if(!value.starts_with("Weapon  (")||value.size()!=18||value.back()!=')')return false;
        std::uint32_t form{};const auto* first=value.data()+9;const auto* last=value.data()+17;
        const auto parsed=std::from_chars(first,last,form,16);
        return parsed.ec==std::errc{}&&parsed.ptr==last&&form==weaponForm;
    };
    const auto leaf=path.substr(path.find_last_of('/')==std::string_view::npos?0:path.find_last_of('/')+1);
    if(absent)*absent=std::none_of(sources.begin(),sources.end(),[&](const auto& source){return name(source)==leaf;});
    std::uint64_t result=0;
    for(const auto& source:sources) {
        if(source.weaponGenerationKey!=generation||!source.sourceKey||name(source)!=leaf)continue;
        if(diagnostic)diagnostic->reason=SourceMatchReason::UnmatchedChain;
        auto remaining=path;
        const auto* node=&source;
        bool matched=false;
        // Source path depth is bounded independently of a malformed/cyclic catalog.
        for(std::size_t depth=0;depth<64&&node;++depth) {
            const auto separator=remaining.find_last_of('/');
            const auto component=separator==std::string_view::npos?remaining:remaining.substr(separator+1);
            if(name(*node)==component) {
                if(separator==std::string_view::npos){matched=true;break;}
                remaining=remaining.substr(0,separator);
            }else if(!attachmentWrapper(name(*node),component))break;
            const auto parentKey=node->parentKey;
            node=nullptr;
            for(const auto& parent:sources)if(parent.sourceKey==parentKey&&parent.weaponGenerationKey==generation){
                if(node){if(diagnostic)diagnostic->reason=SourceMatchReason::AmbiguousChain;return 0;}
                node=&parent;
            }
        }
        if(matched){if(diagnostic)++diagnostic->matches;if(result){if(diagnostic)diagnostic->reason=SourceMatchReason::AmbiguousChain;return 0;}result=source.sourceKey;}
    }
    if(result&&diagnostic)diagnostic->reason=SourceMatchReason::Ready;
    return result;
}
SourceBinding bindSlideSources(const Profile& profile,std::uint32_t weaponForm,std::uint64_t generation,
    std::span<const rock::api::weaponparts::SourceV1> sources) noexcept {
    using namespace rock::api::weaponparts;
    SourceBinding binding;
    binding.anchor=resolveSource(profile.framePath,weaponForm,generation,sources,nullptr,&binding.sourceMatch);
    if(!binding.anchor)return binding;
    if(profile.mechanism==Mechanism::ManualCell){binding.status=SourceBindingStatus::Ready;return binding;}
    for(const auto index:profile.slideTracks) {
        if(index>=binding.tracks.size()||index>=profile.tracks.size())return binding;
        binding.tracks[index]=resolveSource(profile.tracks[index].runtimePath,weaponForm,generation,sources,nullptr,&binding.sourceMatch);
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
