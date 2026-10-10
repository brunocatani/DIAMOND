#pragma once
#include <string_view>
#include <string>
#include <vector>

namespace diamond {
inline std::string_view sourceLeaf(std::string_view path) noexcept {
    return path.substr(path.find_last_of('/')+1);
}
inline bool validSourcePath(std::string_view path) noexcept {
    if(!path.starts_with("Weapon/")||path.size()>1024||path.find('\\')!=std::string_view::npos||path.find('\0')!=std::string_view::npos)return false;
    unsigned depth=0;
    while(!path.empty()) {
        const auto end=path.find('/');const auto part=path.substr(0,end);
        if(part.empty()||part=="."||part==".."||part.size()>127||++depth>64)return false;
        if(end==std::string_view::npos)return true;
        path.remove_prefix(end+1);if(path.empty())return false;
    }
    return false;
}
// Older Maker exports used the animation skeleton path, which omits NIF
// helper parents. Restore only omitted ancestors from the authored model path;
// live binding still requires the complete, unique current-generation chain.
inline std::string authoredRuntimePath(std::string_view runtime,std::string_view source) {
    const auto split=[](std::string_view path) {
        std::vector<std::string_view> parts;
        while(!path.empty()){const auto slash=path.find('/');parts.push_back(path.substr(0,slash));if(slash==std::string_view::npos)break;path.remove_prefix(slash+1);}
        return parts;
    };
    if(!validSourcePath(runtime)||source.size()>1024||sourceLeaf(source)!=sourceLeaf(runtime))return std::string(runtime);
    const auto r=split(runtime),s=split(source);
    for(std::size_t a=1;a<s.size();++a)for(std::size_t b=1;b<r.size();++b) {
        if(s[a]!=r[b])continue;
        std::size_t next=b;
        for(std::size_t i=a;i<s.size()&&next<r.size();++i)if(s[i]==r[next])++next;
        if(next!=r.size())continue;
        std::string result;
        const auto append=[&](std::string_view part){if(!result.empty())result+='/';result+=part;};
        for(std::size_t i=0;i<b;++i)append(r[i]);
        for(std::size_t i=a;i<s.size();++i)append(s[i]);
        return validSourcePath(result)?result:std::string(runtime);
    }
    return std::string(runtime);
}

}
