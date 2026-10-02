#include "ContentSources.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>

namespace diamond {
bool validContentSource(const ContentSource& s) noexcept {
    if(!s.path.starts_with("meshes/")||s.path.size()>=512||s.path.find_first_of(":\\\0",0,3)!=std::string::npos||
       (!s.path.ends_with(".hkx")&&!s.path.ends_with(".nif"))||s.path.find("//")!=std::string::npos||
       s.path.find("/../")!=std::string::npos||s.path.find("/./")!=std::string::npos)return false;
    return s.digest.size()==64&&s.digest.find_first_not_of("0123456789abcdef")==std::string::npos;
}
std::string contentSha256(std::string_view bytes) {
    struct Algorithm {BCRYPT_ALG_HANDLE handle{};~Algorithm(){if(handle)BCryptCloseAlgorithmProvider(handle,0);}} algorithm;
    if(BCryptOpenAlgorithmProvider(&algorithm.handle,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)throw std::runtime_error("SHA-256 provider unavailable");
    if(bytes.size()>512*1024*1024)throw std::runtime_error("Content digest exceeds startup budget");
    std::array<unsigned char,32> result{};
    if(BCryptHash(algorithm.handle,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),static_cast<ULONG>(bytes.size()),result.data(),static_cast<ULONG>(result.size()))<0)throw std::runtime_error("Content digest failed");
    constexpr char hex[]="0123456789abcdef";std::string out;out.reserve(64);
    for(auto byte:result){out.push_back(hex[byte>>4]);out.push_back(hex[byte&15]);}return out;
}
std::string ContentSourceAudit::verify(std::span<const ContentSource> sources) {
    if(sources.size()>512)return "Source requirements exceed their configuration budget";
    for(const auto& source:sources) {
        if(!validContentSource(source))return "Invalid source requirement";
        auto found=results_.find(source.path);
        if(found==results_.end()) {
            if(results_.size()>=4096||!remaining_)return "Source inspection exceeds its startup budget";
            Result result;
            try {
                const auto bytes=read_(source.path);
                const auto available=remaining_;remaining_-=std::min(remaining_,bytes.size());
                if(bytes.empty()||bytes.size()>64*1024*1024||bytes.size()>available)throw std::runtime_error("Missing, oversized or unreadable resource");
                result.digest=contentSha256(bytes);
            }catch(const std::exception& e){result.error=e.what();}
            found=results_.emplace(source.path,std::move(result)).first;
        }
        if(!found->second.error.empty())return source.path+": "+found->second.error;
        if(found->second.digest!=source.digest)return source.path+": effective resource differs from the authored source";
    }
    return {};
}
}
