#include "PCH.h"
#include "NativeSound.h"
#include <Windows.h>
#include <cmath>
#include <spdlog/spdlog.h>

namespace diamond {
namespace {
template<class F>F entry(std::uintptr_t rva){return reinterpret_cast<F>(REL::Module::get().base()+rva);}
template<std::size_t N>bool check(std::uintptr_t rva,const std::array<std::uint8_t,N>& expected){
    std::array<std::uint8_t,N> got{};SIZE_T count{};
    if(ReadProcessMemory(GetCurrentProcess(),entry<const void*>(rva),got.data(),N,&count)&&count==N&&got==expected)return true;
    spdlog::error("DIAMOND sound entry mismatch RVA={:X}; sound playback disabled",rva);return false;
}
}
bool NativeSound::initialize() noexcept {
    // FO4VR raw witnesses: Sound.Play 1414D264C..1414D26B1 and animation
    // 140173B35..140173C00 both pass SNDR+20, an 8-byte handle, flags 10,
    // attach a Ni node and play. Constructor 1404A7B27 confirms BSISound at +20.
    ready_=REL::Module::IsVR()&&REL::Module::get().version()==F4SE::RUNTIME_VR_1_2_72&&
        check(0x1B4C3F0,std::array<std::uint8_t,8>{0x48,0x8B,0x05,0x99,0x17,0x02,0x04,0xC3})&&
        check(0x1B4CF50,std::array<std::uint8_t,16>{0x48,0x8B,0xC4,0x48,0x89,0x58,0x08,0x48,0x89,0x68,0x10,0x48,0x89,0x70,0x18,0x57})&&
        check(0x1B4B0A0,std::array<std::uint8_t,16>{0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x83,0x39,0xFF,0x48,0x8B,0xDA})&&
        check(0x1B4A9C0,std::array<std::uint8_t,17>{0x40,0x53,0x48,0x83,0xEC,0x20,0x8B,0x19,0x83,0xFB,0xFF,0x74,0x1B,0xC6,0x41,0x05,0x01})&&
        check(0x1B4AA90,std::array<std::uint8_t,17>{0x40,0x53,0x48,0x83,0xEC,0x20,0x8B,0x19,0x83,0xFB,0xFF,0x74,0x1B,0xC6,0x41,0x05,0x02})&&
        check(0x1B4ADD0,std::array<std::uint8_t,16>{0x40,0x53,0x48,0x83,0xEC,0x30,0x8B,0x19,0x0F,0x29,0x74,0x24,0x20,0x0F,0x28,0xF1});
    if(ready_)spdlog::info("DIAMOND native descriptor audio qualified");return ready_;
}
bool NativeSound::play(std::uint32_t descriptor,RE::NiAVObject* node,float volume) noexcept {
    if(!ready_||!node||!std::isfinite(volume)||volume<0||volume>2)return false;
    auto* form=RE::TESForm::GetFormByID(descriptor);if(!form||form->formType!=RE::ENUM_FORM_ID::kSNDR)return false;
    const auto* sound=reinterpret_cast<const std::byte*>(form)+0x20;
    // Verify the secondary base as well as the form tag before the native
    // virtual descriptor resolver. No cached TESForm or Ni pointers are kept.
    std::uintptr_t vtable{};SIZE_T count{};
    if(!ReadProcessMemory(GetCurrentProcess(),sound,&vtable,sizeof(vtable),&count)||count!=sizeof(vtable)||vtable!=REL::Module::get().base()+0x2CC7760)return false;
    auto* manager=entry<void*(*)()>(0x1B4C3F0)();if(!manager)return false;
    auto& h=handles_[next_++%handles_.size()];if(h.id!=0xffffffffu)entry<bool(*)(Handle*)>(0x1B4AA90)(&h);h={};
    if(!entry<bool(*)(void*,Handle*,const void*,float,std::uint32_t,void*)>(0x1B4CF50)(manager,&h,sound,0.f,0x10,nullptr)||h.id==0xffffffffu)return false;
    entry<void(*)(Handle*,RE::NiAVObject*)>(0x1B4B0A0)(&h,node);
    entry<bool(*)(Handle*,float)>(0x1B4ADD0)(&h,volume);
    if(entry<bool(*)(Handle*)>(0x1B4A9C0)(&h))return true;
    entry<bool(*)(Handle*)>(0x1B4AA90)(&h);h={};return false;
}
void NativeSound::clear() noexcept {if(ready_)for(auto& h:handles_)if(h.id!=0xffffffffu){entry<bool(*)(Handle*)>(0x1B4AA90)(&h);h={};}next_=0;}
}
