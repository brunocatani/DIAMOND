#include "PouchUI.h"
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cassert>
#include <fstream>
#include <vector>

namespace {
using namespace rpsui::sdk;
PanelRegistrationV1 registration;
PanelPresentationV1 presentation;
unsigned lineCount{};
bool ready() noexcept{return true;}
ResultV1 consumer(const ConsumerRegistrationV1*,ConsumerHandleV1* out) noexcept{out->ownerToken=7;return ResultV1::Ok;}
ResultV1 panel(std::uint64_t,const PanelRegistrationV1* in,std::uint64_t* out) noexcept {
    registration=*in;assert(in->pixelWidth>=640&&in->pixelHeight>=480&&in->pixelWidth<=4096&&in->pixelHeight<=4096);
    assert(hasPanelFlag(in->flags,PanelFlagV1::Transparent)&&hasPanelFlag(in->flags,PanelFlagV1::FixedSize)&&in->renderCallback);
    *out=8;return ResultV1::Ok;
}
ResultV1 submit(std::uint64_t,std::uint64_t,const PanelPresentationV1* in) noexcept{presentation=*in;return ResultV1::Ok;}
rock::api::Status lines(std::uint64_t,const rock::api::diagnostics::DebugOverlayPublicationV1* in) noexcept {
    lineCount=in->lineCount;assert(in->leaseFrames==2&&lineCount==12&&in->worldGeneration==1);return rock::api::Status::Ok;
}
rock::api::Status clear(std::uint64_t) noexcept{lineCount=0;return rock::api::Status::Ok;}
}
int main(int argc,char** argv) {
    using Microsoft::WRL::ComPtr;using namespace diamond;assert(argc==2);
    rpsui::sdk::ApiV1 api;api.isFrameworkReady=&ready;api.registerConsumer=&consumer;api.submitPanelPresentation=&submit;
    rpsui::sdk::PassivePanelApiV1 passive;passive.registerPanel=&panel;
    rock::api::diagnostics::ApiV1 diagnostics{};diagnostics.publishDebugOverlayV1=&lines;diagnostics.clearDebugOverlayV1=&clear;
    PouchUI ui;ui.connect(1,&diagnostics,&api,&passive);
    PouchConfig config;config.grabCenter={0,4,3};config.grabHalfExtents={4,3,3};
    const auto world=transform(Pose{});rock::api::core::SnapshotV1 sample;sample.worldGeneration=1;
    const Point viewer{0,-10,20};ui.present(config,world,sample,PouchHint::Ready,true,&viewer);assert(lineCount==12&&presentation.open);
    assert(presentation.pose.physicalWidth/presentation.pose.physicalHeight==float(registration.pixelWidth)/registration.pixelHeight);
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;D3D_FEATURE_LEVEL level;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,&level,&context)));
    D3D11_TEXTURE2D_DESC desc{};desc.Width=registration.pixelWidth;desc.Height=registration.pixelHeight;desc.MipLevels=desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> target;
    assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&texture)));assert(SUCCEEDED(device->CreateRenderTargetView(texture.Get(),nullptr,&target)));
    const float transparent[4]{};context->ClearRenderTargetView(target.Get(),transparent);
    PanelRenderFrameV1 frame;frame.d3dDevice=device.Get();frame.d3dContext=context.Get();frame.renderTargetView=target.Get();
    frame.pixelWidth=desc.Width;frame.pixelHeight=desc.Height;frame.deltaSeconds=1.f/90;frame.deviceGeneration=1;
    registration.renderCallback(&frame,registration.userData);
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> readback;assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&readback)));context->CopyResource(readback.Get(),texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};assert(SUCCEEDED(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped)));
    std::vector<unsigned char> pixels(desc.Width*desc.Height*4);unsigned green=0,visible=0;
    for(unsigned y=0;y<desc.Height;++y)for(unsigned x=0;x<desc.Width;++x) {
        const auto* source=static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4;auto* dest=pixels.data()+(y*desc.Width+x)*4;
        dest[0]=source[2];dest[1]=source[1];dest[2]=source[0];dest[3]=source[3];
        if(source[1]>100&&source[1]>source[0]*2)++green;if(source[3]>100)++visible;
    }
    context->Unmap(readback.Get(),0);assert(green>1000&&visible>desc.Width*desc.Height/2);
    const std::filesystem::path output=argv[1];std::filesystem::create_directories(output.parent_path());
    BITMAPFILEHEADER file{};file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);file.bfSize=file.bfOffBits+static_cast<DWORD>(pixels.size());
    BITMAPINFOHEADER bitmap{};bitmap.biSize=sizeof(bitmap);bitmap.biWidth=desc.Width;bitmap.biHeight=-static_cast<LONG>(desc.Height);bitmap.biPlanes=1;bitmap.biBitCount=32;
    std::ofstream out(output,std::ios::binary);out.write(reinterpret_cast<const char*>(&file),sizeof(file));out.write(reinterpret_cast<const char*>(&bitmap),sizeof(bitmap));out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());assert(out);
    ui.present(config,world,sample,PouchHint::Ready,true,nullptr);assert(!presentation.open&&lineCount==12);
    config.showGrabZone=false;ui.present(config,world,sample,PouchHint::Outside,false,&viewer);assert(lineCount==0&&!presentation.open);
    ui.present(config,world,sample,PouchHint::Ready,true,&viewer);assert(presentation.open&&lineCount==0);ui.hide();assert(!presentation.open);
}
