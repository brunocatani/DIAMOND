#include "AmmoUI.h"
#include <RPS_UI_Framework/Client.h>
#include <Windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>
#include <cstdio>

namespace diamond {
namespace {
constexpr float kLayoutWidth=512,kLayoutHeight=240;
}
void AmmoUI::connect() noexcept {
    using namespace rpsui::api;
    const auto module=GetModuleHandleW(kModuleName);
    const auto query=module?reinterpret_cast<QueryInterfaceV1>(GetProcAddress(module,kQueryExportName)):nullptr;
    if(!query){spdlog::warn("RPS UI Framework not loaded; DIAMOND magazine counter unavailable");return;}
    const auto framework=acquire(query,ui_),passive=acquire(query,passive_);
    if(framework!=Result::Ok||passive!=Result::Ok)
        spdlog::error("RPS UI 2.0 refused the DIAMOND magazine counter: framework={} passivePanel={}",static_cast<unsigned>(framework),static_cast<unsigned>(passive));
}
bool AmmoUI::registerPanel() {
    using namespace rpsui::api;
    if(panel_)return ui_->isFrameworkReady()&&!renderFailed_;
    auto status=Result::FrameworkNotReady;
    const char* id=kind_==Kind::MagazineRight?"diamond.magazine.right":"diamond.magazine.left";
    if(ui_&&passive_&&ui_->isFrameworkReady()) {
        if(!owner_) {
            framework::ConsumerRegistration registration;
            std::snprintf(registration.consumerId,sizeof(registration.consumerId),"%s",id);
            std::snprintf(registration.displayName,sizeof(registration.displayName),"%s","DIAMOND magazine ammunition");
            framework::ConsumerHandle handle;status=ui_->registerConsumer(&registration,&handle);if(status==Result::Ok)owner_=handle.ownerToken;
        }
        if(owner_) {
            framework::PanelRegistration registration;
            std::snprintf(registration.panelId,sizeof(registration.panelId),"%s",id);
            std::snprintf(registration.displayName,sizeof(registration.displayName),"%s","Magazine rounds");
            registration.layoutWidth=kLayoutWidth;registration.layoutHeight=kLayoutHeight;registration.defaultPhysicalWidth=4.5f;
            registration.minimumPhysicalWidth=.5f;registration.maximumPhysicalWidth=20;
            registration.flags=static_cast<unsigned>(framework::PanelFlag::Transparent)|static_cast<unsigned>(framework::PanelFlag::FixedSize);
            registration.sortOrder=86;registration.imgui=RPSUI_IMGUI_BUILD();registration.drawCallback=&render;registration.userData=this;
            status=passive_->registerPanel(owner_,&registration,&panel_);
            if(status==Result::Ok&&panel_)spdlog::info("DIAMOND magazine counter registered with RPS UI: owner={} panel={}",owner_,panel_);
        }
    }
    if(status!=result_)spdlog::info("DIAMOND magazine counter registration status={}",static_cast<unsigned>(status));
    result_=status;return panel_!=0;
}
bool AmmoUI::present(const WeaponAmmo& ammo,const WeaponHudPose& pose) {
    using namespace rpsui::api;
    if(!ammo.active||!pose.valid||!registerPanel()){hide();return false;}
    if(pose.opacity<=0){hide();return true;}
    {std::unique_lock lock(mutex_,std::try_to_lock);if(!lock)return !renderFailed_;ammo_=ammo;opacity_=pose.opacity;expires_.store(GetTickCount64()+250,std::memory_order_release);}
    framework::PanelPresentation presentation;presentation.sequence=++sequence_;presentation.open=1;presentation.pose=pose.pose;
    const auto status=ui_->submitPanelPresentation(owner_,panel_,&presentation);
    if(status!=result_)spdlog::warn("DIAMOND magazine counter presentation status={}",static_cast<unsigned>(status));
    result_=status;if(status!=Result::Ok){hide();return false;}open_=true;return true;
}
void AmmoUI::hide() noexcept {
    using namespace rpsui::api;
    expires_.store(0,std::memory_order_release);
    if(!open_||!ui_||!panel_)return;
    framework::PanelPresentation close;close.sequence=++sequence_;
    const auto status=ui_->submitPanelPresentation(owner_,panel_,&close);
    if(status==Result::Ok||status==Result::PanelNotRegistered)open_=false;
    else if(status!=result_)spdlog::warn("DIAMOND magazine counter close rejected; will retry: {}",static_cast<unsigned>(status));
    result_=status;
}
void AmmoUI::draw(const rpsui::api::framework::PanelDrawFrame& frame,const WeaponAmmo& ammo,float opacity) const {
    ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({frame.layoutWidth,frame.layoutHeight});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ImGui::Begin("diamond.magazine",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings);
    auto* list=ImGui::GetWindowDrawList();
    auto* font=ImGui::GetFont();
    const auto white=IM_COL32(240,247,244,static_cast<int>(255*opacity));
    char count[32]{};
    std::snprintf(count,sizeof(count),"%u / %u",ammo.magazine,ammo.capacity);
    const auto size=font->CalcTextSizeA(88,1000,0,count);
    list->AddText(font,88,{(kLayoutWidth-size.x)*.5f,76},white,count);
    ImGui::End();ImGui::PopStyleVar(2);
}
void RPSUI_CALL AmmoUI::render(const rpsui::api::framework::PanelDrawFrame* frame,void* context) noexcept {
    if(!frame||frame->size<sizeof(*frame)||!context)return;
    auto& self=*static_cast<AmmoUI*>(context);if(self.renderFailed_||GetTickCount64()>=self.expires_.load(std::memory_order_acquire))return;
    try {
        WeaponAmmo ammo;float opacity;
        {std::unique_lock lock(self.mutex_,std::try_to_lock);if(!lock)return;ammo=self.ammo_;opacity=self.opacity_;}
        RPSUI_IMGUI_BIND(frame->imgui);
        self.draw(*frame,ammo,opacity);
        if(!self.rendered_.exchange(true))spdlog::info("DIAMOND magazine counter first render completed: {}x{} magazine={} chamber={}",frame->pixelWidth,frame->pixelHeight,ammo.magazine,ammo.chambered);
    }catch(...){if(!self.renderFailed_.exchange(true))spdlog::error("DIAMOND magazine counter render failed");}
}
}
