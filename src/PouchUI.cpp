#include "PouchUI.h"
#include <RPS_UI_Framework/Client.h>
#include <Windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>
#include <cstdio>

namespace diamond {
namespace {
constexpr float kLayoutWidth=512,kLayoutHeight=128;
}
void PouchUI::connect() noexcept {
    using namespace rpsui::api;
    const auto module=GetModuleHandleW(kModuleName);
    const auto query=module?reinterpret_cast<QueryInterfaceV1>(GetProcAddress(module,kQueryExportName)):nullptr;
    if(!query){spdlog::warn("RPS UI Framework not loaded; ammo pouch indicator and grab-zone outline unavailable");return;}
    const auto framework=acquire(query,ui_),passive=acquire(query,passive_),world=acquire(query,draw_);
    if(framework!=Result::Ok||passive!=Result::Ok||world!=Result::Ok)
        spdlog::error("RPS UI 2.0 refused the ammo pouch: framework={} passivePanel={} worldDraw={}",
            static_cast<unsigned>(framework),static_cast<unsigned>(passive),static_cast<unsigned>(world));
}
bool PouchUI::registerConsumer() {
    using namespace rpsui::api;
    if(uiOwner_)return true;
    if(!ui_||!ui_->isFrameworkReady())return false;
    framework::ConsumerRegistration registration;
    std::snprintf(registration.consumerId,sizeof(registration.consumerId),"diamond.pouch");
    std::snprintf(registration.displayName,sizeof(registration.displayName),"DIAMOND pouch");
    framework::ConsumerHandle handle;
    const auto result=ui_->registerConsumer(&registration,&handle);
    if(result==Result::Ok)uiOwner_=handle.ownerToken;
    else if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI consumer status={}",static_cast<unsigned>(result));
    uiResult_=result;return uiOwner_!=0;
}
bool PouchUI::registerPanel() {
    using namespace rpsui::api;
    if(panel_)return ui_->isFrameworkReady()&&!renderFailed_;
    if(!passive_||!registerConsumer())return false;
    framework::PanelRegistration registration;
    std::snprintf(registration.panelId,sizeof(registration.panelId),"diamond.pouch.hint");
    std::snprintf(registration.displayName,sizeof(registration.displayName),"Ammo pouch");
    registration.layoutWidth=kLayoutWidth;registration.layoutHeight=kLayoutHeight;registration.defaultPhysicalWidth=18;
    registration.minimumPhysicalWidth=.5f;registration.maximumPhysicalWidth=100;
    registration.flags=static_cast<unsigned>(framework::PanelFlag::Transparent)|static_cast<unsigned>(framework::PanelFlag::FixedSize);
    registration.sortOrder=85;registration.imgui=RPSUI_IMGUI_BUILD();registration.drawCallback=&render;registration.userData=this;
    const auto result=passive_->registerPanel(uiOwner_,&registration,&panel_);
    if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI registration status={}",static_cast<unsigned>(result));
    uiResult_=result;return panel_!=0;
}
void PouchUI::present(const PouchConfig& config,const rock::api::Transform& world,PouchHint hint,bool inside,const Point* viewer) {
    using namespace rpsui::api;
    hint_.store(hint,std::memory_order_relaxed);
    if(config.showGrabZone&&draw_&&registerConsumer()) {
        const auto lines=pouchBoundary(config,world,hint);
        world_draw::Publication publication;publication.leaseFrames=2;
        publication.lines=lines.data();publication.lineCount=static_cast<unsigned>(lines.size());
        const auto result=draw_->submit(uiOwner_,&publication);
        if(result!=lineResult_)spdlog::warn("Ammo pouch boundary publication status={}",static_cast<unsigned>(result));
        lineResult_=result;lines_=result==Result::Ok;
    }else if(lines_&&draw_) {
        if(draw_->clear(uiOwner_)==Result::Ok)lines_=false;
    }
    const auto pose=viewer?pouchHintPose(config,world,*viewer):std::nullopt;
    if((!config.showGrabZone&&!inside)||!pose){
        if(open_){framework::PanelPresentation closed;closed.sequence=++sequence_;ui_->submitPanelPresentation(uiOwner_,panel_,&closed);open_=false;}
        return;
    }
    if(!registerPanel())return;
    framework::PanelPresentation presentation;presentation.sequence=++sequence_;presentation.open=1;presentation.pose=*pose;
    const auto result=ui_->submitPanelPresentation(uiOwner_,panel_,&presentation);
    if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI presentation status={}",static_cast<unsigned>(result));
    uiResult_=result;open_=result==Result::Ok;
}
void PouchUI::hide() noexcept {
    using namespace rpsui::api;
    if(lines_&&draw_&&draw_->clear(uiOwner_)==Result::Ok)lines_=false;
    if(open_&&ui_&&panel_){framework::PanelPresentation closed;closed.sequence=++sequence_;ui_->submitPanelPresentation(uiOwner_,panel_,&closed);open_=false;}
}
void RPSUI_CALL PouchUI::render(const rpsui::api::framework::PanelDrawFrame* frame,void* context) noexcept {
    if(!frame||frame->size<sizeof(*frame)||!context)return;
    auto& self=*static_cast<PouchUI*>(context);if(self.renderFailed_)return;
    try {
        RPSUI_IMGUI_BIND(frame->imgui);
        const auto hint=self.hint_.load(std::memory_order_relaxed);
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({frame->layoutWidth,frame->layoutHeight});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
        ImGui::Begin("diamond.pouch.hint",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings);
        auto* draw=ImGui::GetWindowDrawList();auto* font=ImGui::GetFont();
        const auto accent=hint==PouchHint::Ready?IM_COL32(60,255,167,255):hint==PouchHint::Busy?IM_COL32(255,180,62,255):IM_COL32(96,199,218,245);
        draw->AddRectFilled({0,0},{kLayoutWidth,kLayoutHeight},IM_COL32(12,22,25,205),12);
        draw->AddRectFilled({0,14},{5,114},accent,2);
        draw->AddText(font,22,{23,16},IM_COL32(180,207,214,255),"AMMO POUCH");
        draw->AddText(font,30,{23,58},accent,pouchHintText(hint));
        ImGui::End();ImGui::PopStyleVar(2);
    }catch(...){if(!self.renderFailed_.exchange(true))spdlog::error("Ammo pouch RPS UI rendering failed");}
}
}
