#pragma once
#include "Magazine.h"
#include "ReloadSounds.h"
#include "ContentSources.h"
#include <filesystem>
#include <string>
#include <vector>

namespace diamond {
struct ContentWeapon {
    std::string packId,templateId;
    SlidePack profile;
    std::vector<MagazineProfile> magazines;
    std::vector<SoundProfile> sounds;
    std::vector<std::vector<ContentSource>> variantSources;
};
struct ContentIssue {std::string packId,message;};
struct ContentCatalog {
    std::vector<ContentWeapon> weapons;
    std::vector<ContentIssue> issues;
};
// Called during startup, before any runtime lease is acquired. Each manifest
// owns its files and fails independently. dataRoot is the effective Data view
// holding the generated ESP, its object bindings and finished models.
ContentCatalog loadContentCatalog(const std::filesystem::path& directory,const std::filesystem::path& dataRoot);
}
