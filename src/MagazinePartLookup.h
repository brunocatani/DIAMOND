#pragma once
#include <array>
#include <string_view>
namespace diamond {
// Missing optional pose refinements retain the live clone transforms.
// Ambiguous names, broken parent links and invalid traversal remain errors.
template<class Node,class Part>
Node* magazinePart(Node* root,const Part& part,bool* absent=nullptr) noexcept {
    if(absent)*absent=false;
    if(!root)return nullptr;
    if(!part.path.empty()) {
        std::string_view path=part.path;const auto first=path.find('/');
        if(first==std::string_view::npos)return root;
        path.remove_prefix(first+1);auto* object=root;
        for(unsigned depth=0;depth<64;++depth) {
            const auto slash=path.find('/');const auto name=path.substr(0,slash);
            auto* parent=object?object->IsNode():nullptr;if(!parent||parent->children.size()>8192)return nullptr;
            object=nullptr;
            for(const auto& child:parent->children)if(child&&child->name.c_str()&&name==child->name.c_str()) {
                if(object||child->parent!=parent)return nullptr;object=child.get();
            }
            if(!object){if(absent)*absent=true;return nullptr;}
            if(slash==std::string_view::npos)return object;
            path.remove_prefix(slash+1);
        }
        return nullptr;
    }
    std::array<Node*,512> nodes{};nodes[0]=root;std::size_t count=1;Node* match{};
    for(std::size_t i=0;i<count;++i) {
        auto* node=nodes[i];if(node->name.c_str()&&part.name==node->name.c_str()){if(match)return nullptr;match=node;}
        if(auto* parent=node->IsNode())for(const auto& child:parent->children)if(child){if(count==nodes.size()||child->parent!=parent)return nullptr;nodes[count++]=child.get();}
    }
    if(!match&&absent)*absent=true;
    return match;
}
}
