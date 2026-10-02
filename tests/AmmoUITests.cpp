#include "AmmoUI.h"
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cassert>
#include <fstream>
#include <filesystem>
#include <vector>

namespace {
using namespace rpsui::sdk;
PanelRegistrationV1 registration;
PanelPresentationV1 presentation;
bool available=true;
bool ready() noexcept{return available;}
ResultV1 consumer(const ConsumerRegistrationV1*,ConsumerHandleV1* out) noexcept{out->ownerToken=7;return ResultV1::Ok;}
ResultV1 panel(std::uint64_t,const PanelRegistrationV1* in,std::uint64_t* out) noexcept {
    registration=*in;assert(in->pixelWidth>=640&&in->pixelHeight>=480&&in->pixelWidth<=4096&&in->pixelHeight<=4096);
    assert(hasPanelFlag(in->flags,PanelFlagV1::Transparent)&&hasPanelFlag(in->flags,PanelFlagV1::FixedSize));*out=8;return ResultV1::Ok;
}
ResultV1 submit(std::uint64_t,std::uint64_t,const PanelPresentationV1* in) noexcept {presentation=*in;return ResultV1::Ok;}
}
int main(int argc,char** argv) {
    using namespace diamond;using Microsoft::WRL::ComPtr;assert(argc==2);
    rpsui::sdk::ApiV1 api;api.isFrameworkReady=&ready;api.registerConsumer=&consumer;api.submitPanelPresentation=&submit;
    rpsui::sdk::PassivePanelApiV1 passive;passive.registerPanel=&panel;
    AmmoUI ui;ui.connect(&api,&passive);const auto identity=transform(Pose{});
    const auto facing=weaponHudPose(identity,identity,{-20,0,0},{0,0,6});
    assert(ui.present({17,true,true,true},facing)&&presentation.open);
    assert(std::abs(presentation.pose.physicalWidth/presentation.pose.physicalHeight-float(registration.pixelWidth)/registration.pixelHeight)<.001f);
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;D3D_FEATURE_LEVEL level;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,&level,&context)));
    D3D11_TEXTURE2D_DESC desc{};desc.Width=registration.pixelWidth;desc.Height=registration.pixelHeight;desc.MipLevels=desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> target;
    assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&texture)));assert(SUCCEEDED(device->CreateRenderTargetView(texture.Get(),nullptr,&target)));
    PanelRenderFrameV1 frame;frame.d3dDevice=device.Get();frame.d3dContext=context.Get();frame.renderTargetView=target.Get();
    frame.pixelWidth=desc.Width;frame.pixelHeight=desc.Height;frame.deltaSeconds=1.f/90;frame.deviceGeneration=1;
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> readback;assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&readback)));
    const std::filesystem::path folder=argv[1];std::filesystem::create_directories(folder);
    const auto capture=[&](const char* name) {
        const float transparent[4]{};context->ClearRenderTargetView(target.Get(),transparent);
        registration.renderCallback(&frame,registration.userData);context->CopyResource(readback.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};assert(SUCCEEDED(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped)));
        std::vector<unsigned char> pixels(desc.Width*desc.Height*4);unsigned bulletAlpha=0,digitPixels=0,backgroundPixels=0;
        for(unsigned y=0;y<desc.Height;++y)for(unsigned x=0;x<desc.Width;++x) {
            const auto* source=static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4;auto* dest=pixels.data()+(y*desc.Width+x)*4;
            dest[0]=source[2];dest[1]=source[1];dest[2]=source[0];dest[3]=source[3];
            if(x>740&&x<820)bulletAlpha+=source[3];else if(source[3]>50)++digitPixels;
            if(!source[3])++backgroundPixels;
        }
        context->Unmap(readback.Get(),0);assert(digitPixels>1000&&backgroundPixels>desc.Width*desc.Height/2);
        BITMAPFILEHEADER file{};file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);file.bfSize=file.bfOffBits+static_cast<DWORD>(pixels.size());
        BITMAPINFOHEADER bitmap{};bitmap.biSize=sizeof(bitmap);bitmap.biWidth=desc.Width;bitmap.biHeight=-static_cast<LONG>(desc.Height);bitmap.biPlanes=1;bitmap.biBitCount=32;
        std::ofstream out(folder/name,std::ios::binary);out.write(reinterpret_cast<const char*>(&file),sizeof(file));out.write(reinterpret_cast<const char*>(&bitmap),sizeof(bitmap));out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());assert(out);return bulletAlpha;
    };
    const auto filled=capture("chamber-loaded.bmp");
    assert(ui.present({17,false,true,true},facing));const auto hollow=capture("chamber-empty.bmp");assert(filled>hollow*3&&hollow>0);
    assert(ui.present({0,true,false,true},facing));capture("magazine-removed.bmp");
    const auto away=weaponHudPose(identity,identity,{20,0,0},{0,0,6});assert(ui.present({0,true,false,true},away)&&!presentation.open);
    // Intentional facing fade keeps ownership; unsupported/stale data and UI
    // loss relinquish it so the caller restores the original native counter.
    assert(!ui.present({},facing)&&!presentation.open);
    assert(ui.present({0,false,true,true},facing)&&presentation.open);available=false;assert(!ui.present({0,false,true,true},facing)&&!presentation.open);
    available=true;
    AmmoUI magazine(AmmoUI::Kind::MagazineLeft);magazine.connect(&api,&passive);
    const auto loose=looseMagazineHudPose({0,0,0},3,{0,-30,10});assert(loose.valid);
    assert(magazine.present({27,false,true,true,30},loose)&&presentation.open);
    assert(std::string_view(registration.panelId)=="diamond.magazine.left");capture("magazine-27-of-30.bmp");
    assert(magazine.present({0,false,true,true,30},loose));capture("magazine-0-of-30.bmp");
    available=false;assert(!magazine.present({27,false,true,true,30},loose)&&!presentation.open);
}
