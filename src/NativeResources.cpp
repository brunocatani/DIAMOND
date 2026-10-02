#include "PCH.h"
#include "NativeResources.h"
#include <array>
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace diamond {
namespace {
using Construct=void*(*)(void*,const char*,bool,void*,bool);
using Destroy=void(*)(void*);
using BufferInfo=void(*)(void*,void*);
using Read=std::size_t(*)(void*,void*,std::size_t);
struct Functions {Construct construct{};Destroy destroy{};BufferInfo info{};Read read{};};
Functions qualified() {
    const auto base=REL::Module::get().base();
    constexpr unsigned char constructor[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x41,0x56,0x41,0x57};
    constexpr unsigned char destructor[]{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x51,0x18};
    constexpr unsigned char info[]{0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x33,0xd2};
    constexpr unsigned char read[]{0x40,0x53,0x48,0x83,0xec,0x30,0x33,0xc0,0x48,0x8b,0xd9,0x48,0x8b,0x49,0x18};
    if(std::memcmp(reinterpret_cast<const void*>(base+0x1c12b50),constructor,sizeof(constructor))||
       std::memcmp(reinterpret_cast<const void*>(base+0x1c12e10),destructor,sizeof(destructor))||
       std::memcmp(reinterpret_cast<const void*>(base+0x1c12fb0),info,sizeof(info))||
       std::memcmp(reinterpret_cast<const void*>(base+0x1c13110),read,sizeof(read)))return {};
    return {reinterpret_cast<Construct>(base+0x1c12b50),reinterpret_cast<Destroy>(base+0x1c12e10),
            reinterpret_cast<BufferInfo>(base+0x1c12fb0),reinterpret_cast<Read>(base+0x1c13110)};
}
class Resource final {
public:
    Resource(const Functions& functions,const char* path):functions_(functions){functions_.construct(storage_.data(),path,false,nullptr,false);}
    ~Resource(){functions_.destroy(storage_.data());}
    Resource(const Resource&)=delete;Resource& operator=(const Resource&)=delete;
    std::string bytes() {
        std::uintptr_t stream{};std::uint32_t error{};
        std::memcpy(&stream,storage_.data()+0x10,sizeof(stream));std::memcpy(&error,storage_.data()+0x28,sizeof(error));
        if(!stream||error)throw std::runtime_error("Native resource could not be opened");
        std::array<std::uint64_t,6> info{};functions_.info(storage_.data(),info.data());
        if(!info[1]||info[1]>64*1024*1024)throw std::runtime_error("Native resource exceeds the supported byte budget");
        std::string result(static_cast<std::size_t>(info[1]),'\0');
        if(functions_.read(storage_.data(),result.data(),result.size())!=result.size())throw std::runtime_error("Incomplete native resource read");
        std::memcpy(&error,storage_.data()+0x28,sizeof(error));if(error)throw std::runtime_error("Native resource read reported an error");
        return result;
    }
private:
    const Functions& functions_;
    // The verified native destructor already closes/releases the resource.
    // Raw storage avoids running a second C++ smart-pointer member destructor.
    alignas(8) std::array<std::byte,0x30> storage_{};
};
}
std::string readNativeSource(std::string_view path) {
    // Only called at GameDataReady, with the engine's effective loose/archive
    // view initialized. No resource I/O or retained stream enters frame work.
    static const auto functions=qualified();if(!functions.construct)throw std::runtime_error("FO4VR resource reader qualification failed");
    std::string nativePath(path);std::replace(nativePath.begin(),nativePath.end(),'/','\\');
    Resource resource(functions,nativePath.c_str());return resource.bytes();
}
}
