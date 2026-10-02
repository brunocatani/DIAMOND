#include "ContentSources.h"
#include <array>
#include <cassert>
#include <stdexcept>
#include <iostream>

int main() {
    using namespace diamond;
    assert(contentSha256("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string clip="meshes/actors/character/reload.hkx",model="meshes/weapons/receiver.nif";
    const std::array first{ContentSource{clip,contentSha256("original")},ContentSource{model,contentSha256("model")}};
    unsigned reads=0;
    ContentSourceAudit original([&](auto path){++reads;return path==clip?"original":"model";});
    assert(original.verify(first).empty()&&reads==2);
    assert(original.verify(first).empty()&&reads==2);
    // Same filename and plugin set; only the overriding animation bytes differ.
    ContentSourceAudit replaced([&](auto path){++reads;return path==clip?"replacement":"model";});
    assert(replaced.verify(first).find(clip)!=std::string::npos);
    auto current=first;current[0].digest=contentSha256("replacement");
    assert(replaced.verify(current).empty());
    auto invalid=first;invalid[0].path="meshes/../private.hkx";assert(!original.verify(invalid).empty());
    invalid=first;invalid[0].digest="bad";assert(!original.verify(invalid).empty());
    ContentSourceAudit missing([&](auto path)->std::string{if(path==clip)throw std::runtime_error("missing");return "model";});
    assert(missing.verify(first).find("missing")!=std::string::npos);
    const std::array independent{first[1]};assert(missing.verify(independent).empty());
    std::cout<<"PASS effective-source hash, identical-content reuse, animation-only replacement, per-weapon isolation and unsafe-input rejection\n";
}
