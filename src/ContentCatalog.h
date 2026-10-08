#pragma once
#include "Magazine.h"
#include "ReloadSounds.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace diamond {
struct ContentWeapon {
    std::string packId,templateId,generatedPlugin;
    std::int64_t installed{}; // manifest write time: the newest pack wins a shared configuration
    SlidePack profile;
    std::vector<MagazineProfile> magazines;
    std::vector<SoundProfile> sounds;
};
struct ContentIssue {std::string packId,message;};
struct ContentCatalog {
    std::vector<ContentWeapon> weapons;
    std::vector<ContentIssue> issues;
};
// Called during startup, before any runtime lease is acquired. Each manifest
// owns its files and fails independently. dataRoot is the effective Data view
// holding the generated ESP, its object bindings and finished models. No file
// is compared with a digest (owner, 2026-10-05); digest fields in packs made
// before that are ignored.
ContentCatalog loadContentCatalog(const std::filesystem::path& directory,const std::filesystem::path& dataRoot,
    const std::function<bool(std::string_view)>& enabledPlugin={});
}
