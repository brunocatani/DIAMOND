#pragma once
#include <string_view>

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
}
