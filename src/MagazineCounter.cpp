#include "PCH.h"
#include "MagazineCounter.h"
#include <RPS_UI_Framework/Client.h>
#include <Windows.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace diamond {
void MagazineCounter::connect() noexcept {
    using namespace rpsui::api;
    const auto module=GetModuleHandleW(kModuleName);
    const auto query=module?reinterpret_cast<QueryInterfaceV1>(GetProcAddress(module,kQueryExportName)):nullptr;
    if(!query){spdlog::warn("RPS UI Framework not loaded; magazine counters unavailable");return;}
    const auto framework=acquire(query,ui_),numbers=acquire(query,numbers_);
    if(framework!=Result::Ok||numbers!=Result::Ok) {
        spdlog::error("RPS UI refused the magazine counters: framework={} numberOverlay={} (NumberOverlay 2.1 is required)",
            static_cast<unsigned>(framework),static_cast<unsigned>(numbers));
        ui_=nullptr;numbers_=nullptr;
    }
}
void MagazineCounter::report(const char* stage,rpsui::api::Result result) noexcept {
    if(result==reported_)return;
    reported_=result;spdlog::warn("Magazine counter {} status={}",stage,static_cast<unsigned>(result));
}
bool MagazineCounter::bind() {
    using namespace rpsui::api;
    if(!ui_||!numbers_||!ui_->isFrameworkReady())return false;
    if(!owner_) {
        framework::ConsumerRegistration registration;
        std::snprintf(registration.consumerId,sizeof(registration.consumerId),"diamond.magazine");
        std::snprintf(registration.displayName,sizeof(registration.displayName),"DIAMOND magazine counters");
        framework::ConsumerHandle handle;const auto result=ui_->registerConsumer(&registration,&handle);
        if(result!=Result::Ok){report("registration",result);return false;}
        owner_=handle.ownerToken;
    }
    for(unsigned hand=0;hand<overlays_.size();++hand) {
        auto& overlay=overlays_[hand];if(overlay.handle)continue;
        number_overlay::Registration registration;
        std::snprintf(registration.overlayId,sizeof(registration.overlayId),"%s",hand?"diamond.magazine.left":"diamond.magazine.right");
        std::snprintf(registration.displayName,sizeof(registration.displayName),"%s",hand?"Left magazine rounds":"Right magazine rounds");
        const auto result=numbers_->registerOverlay(owner_,&registration,&overlay.handle);
        if(result!=Result::Ok){report("overlay registration",result);return false;}
    }
    return true;
}
bool MagazineCounter::present(unsigned hand,const MagazineCounterConfig& config,const MagazineReadout& readout,const Point& center,float radius,const Point& viewer) {
    using namespace rpsui::api;
    if(hand>=overlays_.size())return false;
    if(!config.enabled){hide(hand);return true;}
    const auto pose=magazineCounterPose(center,radius,viewer,config.width,config.height);
    if(!pose||!bind()){hide(hand);return false;}
    auto& overlay=overlays_[hand];
    if(overlay.ammoForm!=readout.ammoForm) {
        // Names change only with the magazine's ammunition; never format per frame.
        overlay.ammoForm=readout.ammoForm;overlay.caliber.clear();
        if(const auto* ammo=readout.ammoForm?RE::TESForm::GetFormByID<RE::TESAmmo>(readout.ammoForm):nullptr)
            overlay.caliber=caliberText(RE::TESFullName::GetFullName(*ammo,false),sizeof(number_overlay::Presentation::label)-1);
    }
    number_overlay::Presentation presentation;
    presentation.sequence=++overlay.sequence;presentation.open=1;presentation.pose=*pose;
    presentation.value=readout.rounds;presentation.secondaryValue=readout.capacity;presentation.opacity=config.opacity;
    presentation.style=static_cast<number_overlay::Style>(config.style);
    const auto color=config.fillColors?fillColor(config.color,readout.rounds,readout.capacity,config.lowFraction):config.color;
    std::copy(color.begin(),color.end(),presentation.color);
    const auto label=magazineLabel(config,readout,overlay.caliber);
    std::memcpy(presentation.label,label.data(),std::min(label.size(),sizeof(presentation.label)-1));
    const auto result=numbers_->submit(owner_,overlay.handle,&presentation);
    if(result!=Result::Ok){report("presentation",result);return false;}
    overlay.open=true;reported_=Result::Ok;return true;
}
void MagazineCounter::hide(unsigned hand) noexcept {
    using namespace rpsui::api;
    if(hand>=overlays_.size()||!numbers_)return;
    auto& overlay=overlays_[hand];if(!overlay.open)return;
    number_overlay::Presentation closed;closed.sequence=++overlay.sequence;
    const auto result=numbers_->submit(owner_,overlay.handle,&closed);
    if(result==Result::Ok||result==Result::PanelNotRegistered)overlay.open=false;
    else report("close",result);
}
}
