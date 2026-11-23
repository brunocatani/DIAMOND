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
ImU32 rgba(float r,float g,float b,float a) {
    const auto byte=[](float v){return static_cast<int>(std::clamp(v,0.f,1.f)*255.f+.5f);};
    return IM_COL32(byte(r),byte(g),byte(b),byte(a));
}
ImU32 rgba(const Rgb& c,float a){return rgba(c[0],c[1],c[2],a);}
ImU32 rgba(const rpsui::api::framework::ThemeColor& c,float opacity){return rgba(c.r,c.g,c.b,c.a*opacity);}
ImFont* font(const rpsui::api::framework::PanelDrawFrame& frame,rpsui::api::framework::FontRole role) {
    auto* face=static_cast<ImFont*>(frame.fonts[static_cast<std::size_t>(role)]);
    return face?face:ImGui::GetFont();
}
}
void PouchUI::connect() noexcept {
    using namespace rpsui::api;
    const auto module=GetModuleHandleW(kModuleName);
    const auto query=module?reinterpret_cast<QueryInterfaceV1>(GetProcAddress(module,kQueryExportName)):nullptr;
    if(!query){spdlog::warn("RPS UI Framework not loaded; ammo pouch indicator and pickup outline unavailable");return;}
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
void PouchUI::closePanel() noexcept {
    using namespace rpsui::api;
    if(!open_||!ui_||!panel_)return;
    framework::PanelPresentation closed;closed.sequence=++sequence_;
    if(ui_->submitPanelPresentation(uiOwner_,panel_,&closed)==Result::Ok)open_=false;
}
void PouchUI::present(const PouchConfig& config,const rock::api::Transform& world,PouchHint hint,bool inside,bool nearby,const PouchStock& stock,const Point* viewer) {
    using namespace rpsui::api;
    if(pouchPartShows(config.outline,inside,nearby)&&draw_&&registerConsumer()) {
        const auto lines=pouchBoundary(config,world,hint);
        world_draw::Publication publication;publication.leaseFrames=2;
        publication.lines=lines.data();publication.lineCount=static_cast<unsigned>(lines.size());
        const auto result=draw_->submit(uiOwner_,&publication);
        if(result!=lineResult_)spdlog::warn("Ammo pouch outline publication status={}",static_cast<unsigned>(result));
        lineResult_=result;lines_=result==Result::Ok;
    }else if(lines_&&draw_) {
        if(draw_->clear(uiOwner_)==Result::Ok)lines_=false;
    }
    const bool counts=stock.known&&(config.showMagazines||config.showRounds);
    const auto pose=viewer?pouchHintPose(config,world,*viewer):std::nullopt;
    if(!pouchPartShows(config.indicatorShow,inside,nearby)||(!config.showStatus&&!counts)||!pose){closePanel();return;}
    if(!registerPanel())return;
    {
        std::lock_guard lock(mutex_);
        view_.hint=hint;view_.status=config.showStatus;view_.statusColors=config.statusColors;
        view_.color=config.indicatorColor;view_.opacity=config.indicatorOpacity;
        if(stock!=formattedStock_||config.showMagazines!=formattedMagazines_||config.showRounds!=formattedRounds_) {
            // Formatted only when the stock or its toggles change.
            formattedStock_=stock;formattedMagazines_=config.showMagazines;formattedRounds_=config.showRounds;
            view_.stock[0]='\0';
            if(stock.known&&config.showMagazines&&config.showRounds)
                std::snprintf(view_.stock,sizeof(view_.stock),"%u %s  %u RDS",stock.magazines,stock.magazines==1?"MAG":"MAGS",stock.rounds);
            else if(stock.known&&config.showMagazines)std::snprintf(view_.stock,sizeof(view_.stock),"%u %s",stock.magazines,stock.magazines==1?"MAG":"MAGS");
            else if(stock.known&&config.showRounds)std::snprintf(view_.stock,sizeof(view_.stock),"%u RDS",stock.rounds);
        }
    }
    framework::PanelPresentation presentation;presentation.sequence=++sequence_;presentation.open=1;presentation.pose=*pose;
    const auto result=ui_->submitPanelPresentation(uiOwner_,panel_,&presentation);
    if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI presentation status={}",static_cast<unsigned>(result));
    uiResult_=result;open_=result==Result::Ok;
}
void PouchUI::hide() noexcept {
    if(lines_&&draw_&&draw_->clear(uiOwner_)==rpsui::api::Result::Ok)lines_=false;
    closePanel();
}
void PouchUI::draw(const rpsui::api::framework::PanelDrawFrame& frame,const View& view) const {
    using rpsui::api::framework::FontRole;
    const auto* theme=view.color==0&&frame.theme&&frame.theme->size>=sizeof(*frame.theme)?frame.theme:nullptr;
    const auto opacity=view.opacity;
    const auto status=view.statusColors?pouchStatusColor(view.hint):std::nullopt;
    const auto neutral=theme?rgba(theme->accent,1):rgba(view.color?paletteColor(view.color-1):paletteColor(3),1);
    const auto accent=status?rgba(*status,1):neutral;
    const auto background=theme?rgba(theme->background,opacity*.85f):rgba(.05f,.09f,.1f,opacity*.8f);
    const auto muted=theme?rgba(theme->textMuted,opacity):rgba(.7f,.81f,.84f,opacity);
    const auto accentFaded=(accent&~IM_COL32_A_MASK)|(static_cast<ImU32>(255*opacity)<<IM_COL32_A_SHIFT);
    ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({frame.layoutWidth,frame.layoutHeight});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ImGui::Begin("diamond.pouch.hint",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings);
    auto* list=ImGui::GetWindowDrawList();
    list->AddRectFilled({0,0},{kLayoutWidth,kLayoutHeight},background,theme?theme->rounding:12.f);
    list->AddRectFilled({0,14},{5,114},accentFaded,2);
    auto* strong=font(frame,FontRole::Strong);auto* interface=font(frame,FontRole::Interface);auto* mono=font(frame,FontRole::Mono);
    list->AddText(strong,22,{23,16},muted,"AMMO POUCH");
    if(view.status) {
        if(view.stock[0]) {
            const auto size=mono->CalcTextSizeA(22,kLayoutWidth,0,view.stock);
            list->AddText(mono,22,{kLayoutWidth-20-size.x,16},accentFaded,view.stock);
        }
        list->AddText(interface,30,{23,58},accentFaded,pouchHintText(view.hint));
    }else if(view.stock[0])list->AddText(mono,34,{23,56},accentFaded,view.stock);
    ImGui::End();ImGui::PopStyleVar(2);
}
void RPSUI_CALL PouchUI::render(const rpsui::api::framework::PanelDrawFrame* frame,void* context) noexcept {
    if(!frame||frame->size<sizeof(*frame)||!context)return;
    auto& self=*static_cast<PouchUI*>(context);if(self.renderFailed_)return;
    try {
        {std::unique_lock lock(self.mutex_,std::try_to_lock);if(lock)self.drawn_=self.view_;}
        RPSUI_IMGUI_BIND(frame->imgui);
        self.draw(*frame,self.drawn_);
    }catch(...){if(!self.renderFailed_.exchange(true))spdlog::error("Ammo pouch RPS UI rendering failed");}
}
}
