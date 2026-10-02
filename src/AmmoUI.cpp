#include "AmmoUI.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <spdlog/spdlog.h>
#include <cstring>
#include <cstdio>
#include <stdexcept>

namespace diamond {
struct AmmoUI::Renderer {
    ImGuiContext* context{};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    std::uint64_t generation{};bool backend{};
    void release() noexcept {
        if(context){ImGui::SetCurrentContext(context);if(backend)ImGui_ImplDX11_Shutdown();ImGui::DestroyContext(context);}
        context=nullptr;backend=false;device.Reset();
    }
    ~Renderer(){release();}
    void draw(const rpsui::sdk::PanelRenderFrameV1& frame,const WeaponAmmo& ammo,float opacity,Kind kind) {
        auto* d3d=static_cast<ID3D11Device*>(frame.d3dDevice);auto* commands=static_cast<ID3D11DeviceContext*>(frame.d3dContext);
        if(!context||device.Get()!=d3d||generation!=frame.deviceGeneration) {
            release();context=ImGui::CreateContext();if(!context)throw std::runtime_error("Ammo UI context unavailable");
            ImGui::SetCurrentContext(context);auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
            if(!ImGui_ImplDX11_Init(d3d,commands))throw std::runtime_error("Ammo UI renderer unavailable");
            backend=true;device=d3d;generation=frame.deviceGeneration;
        }
        ImGui::SetCurrentContext(context);auto& io=ImGui::GetIO();io.DisplaySize={512,240};
        io.DisplayFramebufferScale={frame.pixelWidth/512.f,frame.pixelHeight/240.f};
        io.DeltaTime=std::isfinite(frame.deltaSeconds)?std::clamp(frame.deltaSeconds,.001f,.1f):1.f/90;
        auto* target=static_cast<ID3D11RenderTargetView*>(frame.renderTargetView);commands->OMSetRenderTargets(1,&target,nullptr);
        ImGui_ImplDX11_NewFrame();ImGui::NewFrame();auto* draw=ImGui::GetBackgroundDrawList();
        const auto white=IM_COL32(240,247,244,static_cast<int>(255*opacity));
        char count[32]{};
        if(kind!=Kind::Weapon) {
            std::snprintf(count,sizeof(count),"%u / %u",ammo.magazine,ammo.capacity);
            auto* font=ImGui::GetFont();const auto size=font->CalcTextSizeA(88,1000,0,count);
            draw->AddText(font,88,{(512-size.x)*.5f,76},white,count);
            ImGui::Render();ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());return;
        }
        std::snprintf(count,sizeof(count),"%u",ammo.magazine);
        auto* font=ImGui::GetFont();const auto size=font->CalcTextSizeA(120,1000,0,count);
        draw->AddText(font,120,{315-size.x,56},white,count);
        // Thin cartridge silhouette. The hollow, dim shape means no chambered
        // round; a soft fill and brighter rim indicate a real chambered round.
        const auto outline=IM_COL32(240,247,244,static_cast<int>(255*opacity*(ammo.chambered?1.f:.38f)));
        const ImVec2 bullet[]{{377,163},{377,89},{380,70},{389,53},{398,70},{401,89},{401,163}};
        if(ammo.chambered)draw->AddConvexPolyFilled(bullet,7,IM_COL32(240,247,244,static_cast<int>(180*opacity)));
        draw->AddPolyline(bullet,7,outline,ImDrawFlags_Closed,2.2f);
        draw->AddRect({374,165},{404,174},outline,1.f,0,2.2f);
        ImGui::Render();ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
};
AmmoUI::AmmoUI(Kind kind):renderer_(std::make_unique<Renderer>()),kind_(kind){}
// Like the pouch/Backpack, this is a resident callback, never hot-unloaded.
AmmoUI::~AmmoUI()=default;
bool AmmoUI::registerPanel() {
    using namespace rpsui::sdk;
    if(panel_)return ui_->isFrameworkReady()&&!renderFailed_;
    auto status=ResultV1::FrameworkNotReady;
    if(ui_&&passive_&&ui_->registerConsumer&&ui_->submitPanelPresentation&&passive_->registerPanel&&ui_->isFrameworkReady&&ui_->isFrameworkReady()) {
        if(!owner_) {
            ConsumerRegistrationV1 registration;std::strcpy(registration.consumerId,kind_==Kind::Weapon?"diamond.ammo":kind_==Kind::MagazineRight?"diamond.magazine.right":"diamond.magazine.left");std::strcpy(registration.displayName,kind_==Kind::Weapon?"DIAMOND weapon ammunition":"DIAMOND magazine ammunition");
            registration.requestedFeatures=featureMask(FeatureV1::ConsumerRenderCallbacks)|featureMask(FeatureV1::SceneDepthOcclusion);
            ConsumerHandleV1 handle;status=ui_->registerConsumer(&registration,&handle);if(status==ResultV1::Ok)owner_=handle.ownerToken;
        }
        if(owner_) {
            PanelRegistrationV1 registration;std::strcpy(registration.panelId,kind_==Kind::Weapon?"diamond.ammo":kind_==Kind::MagazineRight?"diamond.magazine.right":"diamond.magazine.left");std::strcpy(registration.displayName,kind_==Kind::Weapon?"Magazine and chamber":"Magazine rounds");
            registration.pixelWidth=1024;registration.pixelHeight=480;registration.defaultPhysicalWidth=4.5f;
            registration.minimumPhysicalWidth=.5f;registration.maximumPhysicalWidth=20;
            registration.flags=static_cast<unsigned>(PanelFlagV1::Transparent)|static_cast<unsigned>(PanelFlagV1::FixedSize);
            registration.sortOrder=86;registration.renderCallback=&render;registration.userData=this;
            status=passive_->registerPanel(owner_,&registration,&panel_);
            if(status==ResultV1::Ok&&panel_)spdlog::info("DIAMOND ammo HUD registered with RPS UI: owner={} panel={}",owner_,panel_);
        }
    }
    if(status!=result_)spdlog::info("DIAMOND ammo HUD registration status={}",static_cast<unsigned>(status));
    result_=status;return panel_!=0;
}
bool AmmoUI::present(const WeaponAmmo& ammo,const WeaponHudPose& pose) {
    if(!ammo.active||!pose.valid||!registerPanel()){hide();return false;}
    if(pose.opacity<=0){hide();return true;}
    {std::unique_lock lock(mutex_,std::try_to_lock);if(!lock)return !renderFailed_;ammo_=ammo;opacity_=pose.opacity;expires_.store(GetTickCount64()+250,std::memory_order_release);}
    rpsui::sdk::PanelPresentationV1 presentation;presentation.sequence=++sequence_;presentation.open=1;presentation.pose=pose.pose;
    const auto status=ui_->submitPanelPresentation(owner_,panel_,&presentation);
    if(status!=result_)spdlog::warn("DIAMOND ammo HUD presentation status={}",static_cast<unsigned>(status));
    result_=status;if(status!=rpsui::sdk::ResultV1::Ok){hide();return false;}open_=true;return true;
}
void AmmoUI::hide() noexcept {
    expires_.store(0,std::memory_order_release);
    if(!open_||!ui_||!panel_)return;
    rpsui::sdk::PanelPresentationV1 close;close.sequence=++sequence_;
    const auto status=ui_->submitPanelPresentation(owner_,panel_,&close);
    if(status==rpsui::sdk::ResultV1::Ok||status==rpsui::sdk::ResultV1::PanelNotRegistered)open_=false;
    else if(status!=result_)spdlog::warn("DIAMOND ammo HUD close rejected; will retry: {}",static_cast<unsigned>(status));
    result_=status;
}
void RPSUI_CALL AmmoUI::render(const rpsui::sdk::PanelRenderFrameV1* frame,void* context) noexcept {
    if(!frame||frame->structSize<sizeof(*frame)||!context||!frame->d3dDevice||!frame->d3dContext||!frame->renderTargetView)return;
    auto& self=*static_cast<AmmoUI*>(context);if(self.renderFailed_||GetTickCount64()>=self.expires_.load(std::memory_order_acquire))return;
    try {
        WeaponAmmo ammo;float opacity;
        {std::unique_lock lock(self.mutex_,std::try_to_lock);if(!lock)return;ammo=self.ammo_;opacity=self.opacity_;}
        self.renderer_->draw(*frame,ammo,opacity,self.kind_);
        if(!self.rendered_.exchange(true))spdlog::info("DIAMOND ammo HUD first render completed: {}x{} magazine={} chamber={}",frame->pixelWidth,frame->pixelHeight,ammo.magazine,ammo.chambered);
    }catch(...){if(!self.renderFailed_.exchange(true))spdlog::error("DIAMOND ammo HUD render failed; restoring native counter");}
}
}
