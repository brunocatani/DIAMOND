#include "PouchUI.h"
#include <RPSUIPassivePanelApi.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <spdlog/spdlog.h>
#include <cstring>
#include <stdexcept>

namespace diamond {
struct PouchUI::Renderer {
    ImGuiContext* context{};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    std::uint64_t generation{};
    bool backend{};
    void release() noexcept {
        if(context){ImGui::SetCurrentContext(context);if(backend)ImGui_ImplDX11_Shutdown();ImGui::DestroyContext(context);}
        context=nullptr;backend=false;device.Reset();
    }
    ~Renderer(){release();}
    void draw(const rpsui::sdk::PanelRenderFrameV1& frame,PouchHint hint) {
        auto* d3d=static_cast<ID3D11Device*>(frame.d3dDevice);auto* commands=static_cast<ID3D11DeviceContext*>(frame.d3dContext);
        if(!context||device.Get()!=d3d||generation!=frame.deviceGeneration) {
            release();context=ImGui::CreateContext();if(!context)throw std::runtime_error("Pouch UI context unavailable");
            ImGui::SetCurrentContext(context);ImGui::GetIO().IniFilename=nullptr;ImGui::GetIO().LogFilename=nullptr;
            if(!ImGui_ImplDX11_Init(d3d,commands))throw std::runtime_error("Pouch UI renderer unavailable");
            backend=true;device=d3d;generation=frame.deviceGeneration;
        }
        ImGui::SetCurrentContext(context);auto& io=ImGui::GetIO();io.DisplaySize={512,128};
        io.DisplayFramebufferScale={frame.pixelWidth/512.f,frame.pixelHeight/128.f};
        io.DeltaTime=std::isfinite(frame.deltaSeconds)?std::clamp(frame.deltaSeconds,.001f,.1f):1.f/90;
        auto* target=static_cast<ID3D11RenderTargetView*>(frame.renderTargetView);commands->OMSetRenderTargets(1,&target,nullptr);
        ImGui_ImplDX11_NewFrame();ImGui::NewFrame();auto* draw=ImGui::GetBackgroundDrawList();
        const auto accent=hint==PouchHint::Ready?IM_COL32(60,255,167,255):hint==PouchHint::Busy?IM_COL32(255,180,62,255):IM_COL32(96,199,218,245);
        draw->AddRectFilled({0,0},{512,128},IM_COL32(12,22,25,205),12);
        draw->AddRectFilled({0,14},{5,114},accent,2);
        draw->AddText(nullptr,22,{23,16},IM_COL32(180,207,214,255),"AMMO POUCH");
        draw->AddText(nullptr,30,{23,58},accent,pouchHintText(hint));
        ImGui::Render();ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
};
PouchUI::PouchUI():renderer_(std::make_unique<Renderer>()){}
// Resident plugin, like Backpack: callbacks/context live to process exit.
// Lifecycle transitions close presentation; no hot unload is supported.
PouchUI::~PouchUI()=default;
bool PouchUI::registerPanel() {
    using namespace rpsui::sdk;
    if(panel_)return ui_->isFrameworkReady()&&!renderFailed_;
    auto result=ResultV1::FrameworkNotReady;
    if(ui_&&passive_&&ui_->registerConsumer&&ui_->submitPanelPresentation&&ui_->isFrameworkReady&&ui_->isFrameworkReady()) {
        if(!uiOwner_) {
            ConsumerRegistrationV1 registration;std::strcpy(registration.consumerId,"diamond.pouch");std::strcpy(registration.displayName,"DIAMOND pouch");
            registration.requestedFeatures=featureMask(FeatureV1::ConsumerRenderCallbacks)|featureMask(FeatureV1::SceneDepthOcclusion);
            ConsumerHandleV1 handle;result=ui_->registerConsumer(&registration,&handle);if(result==ResultV1::Ok)uiOwner_=handle.ownerToken;
        }
        if(uiOwner_) {
            PanelRegistrationV1 registration;std::strcpy(registration.panelId,"diamond.pouch.hint");std::strcpy(registration.displayName,"Ammo pouch");
            // Framework panels require at least 640x480; retain the 4:1 aspect.
            registration.pixelWidth=1920;registration.pixelHeight=480;registration.defaultPhysicalWidth=18;
            registration.minimumPhysicalWidth=.5f;registration.maximumPhysicalWidth=100;
            registration.flags=static_cast<unsigned>(PanelFlagV1::Transparent)|static_cast<unsigned>(PanelFlagV1::FixedSize);
            registration.sortOrder=85;registration.renderCallback=&render;registration.userData=this;
            result=passive_->registerPanel(uiOwner_,&registration,&panel_);
        }
    }
    if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI registration status={}",static_cast<unsigned>(result));
    uiResult_=result;return panel_!=0;
}
void PouchUI::present(const PouchConfig& config,const rock::api::Transform& world,const rock::api::core::SnapshotV1& frame,PouchHint hint,bool inside,const Point* viewer) {
    hint_.store(hint,std::memory_order_relaxed);
    if(config.showGrabZone&&diagnostics_) {
        const auto lines=pouchBoundary(config,world,hint);rock::api::diagnostics::DebugOverlayPublicationV1 publication;
        publication.lines=lines.data();publication.lineCount=static_cast<unsigned>(lines.size());publication.leaseFrames=2;
        publication.worldGeneration=frame.worldGeneration;publication.skeletonGeneration=frame.skeletonGeneration;publication.providerGeneration=frame.providerGeneration;
        const auto result=diagnostics_->publishDebugOverlayV1(owner_,&publication);
        if(result!=lineResult_)spdlog::warn("Ammo pouch boundary publication status={}",static_cast<unsigned>(result));
        lineResult_=result;lines_=result==rock::api::Status::Ok;
    }else if(lines_&&diagnostics_) {
        const auto result=diagnostics_->clearDebugOverlayV1(owner_);if(result==rock::api::Status::Ok)lines_=false;
    }
    const auto pose=viewer?pouchHintPose(config,world,*viewer):std::nullopt;
    if((!config.showGrabZone&&!inside)||!pose){if(open_){rpsui::sdk::PanelPresentationV1 closed;closed.sequence=++sequence_;ui_->submitPanelPresentation(uiOwner_,panel_,&closed);open_=false;}return;}
    if(!registerPanel())return;
    rpsui::sdk::PanelPresentationV1 presentation;presentation.sequence=++sequence_;presentation.open=1;presentation.pose=*pose;
    const auto result=ui_->submitPanelPresentation(uiOwner_,panel_,&presentation);
    if(result!=uiResult_)spdlog::info("Ammo pouch RPS UI presentation status={}",static_cast<unsigned>(result));
    uiResult_=result;open_=result==rpsui::sdk::ResultV1::Ok;
}
void PouchUI::hide() noexcept {
    if(lines_&&diagnostics_){const auto status=diagnostics_->clearDebugOverlayV1(owner_);if(status==rock::api::Status::Ok||status==rock::api::Status::OwnerRevoked)lines_=false;}
    if(open_&&ui_&&panel_) {rpsui::sdk::PanelPresentationV1 closed;closed.sequence=++sequence_;ui_->submitPanelPresentation(uiOwner_,panel_,&closed);open_=false;}
}
void RPSUI_CALL PouchUI::render(const rpsui::sdk::PanelRenderFrameV1* frame,void* context) noexcept {
    if(!frame||frame->structSize<sizeof(*frame)||!context||!frame->d3dDevice||!frame->d3dContext||!frame->renderTargetView)return;
    auto& self=*static_cast<PouchUI*>(context);if(self.renderFailed_)return;
    try{self.renderer_->draw(*frame,self.hint_.load(std::memory_order_relaxed));}
    catch(...){if(!self.renderFailed_.exchange(true))spdlog::error("Ammo pouch RPS UI rendering failed");}
}
}
