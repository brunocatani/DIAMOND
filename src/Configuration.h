#pragma once
#include "Settings.h"
#include <RPS/Settings/Store.h>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace diamond {
// DIAMOND.toml through RPS Framework's settings store, which carries a
// DIAMOND.ini of earlier versions over once at startup.
//
// Mods Config FO4 VR edits the file: each pending change of its page is a
// preview value laid over the file's values without writing anything; its
// Discard, a Save or the menu closing ends it, and a Save, which wrote the
// file in place, reads the file again. Hand edits to the file apply at the
// next start.
//
// Threads: the game's main thread only. F4SE Load initializes it, Mods
// Config calls on the main thread, and ROCK's frame callback, which takes the
// values, runs there too; so nothing here is locked.
class Configuration {
public:
    static constexpr std::string_view kFileName="DIAMOND.toml";
    Configuration();
    ~Configuration();
    Configuration(const Configuration&)=delete;
    Configuration& operator=(const Configuration&)=delete;
    // The plugin's one configuration owner.
    static Configuration& instance();
    bool initialize(const std::filesystem::path& directory);
    // Reads the file again, keeping the preview values over it.
    void reload();
    // A preview value of an option as its text; false, logged, for an option
    // the catalog lacks, a value it cannot hold, or before the file is read.
    bool setPreview(std::string_view table,std::string_view key,std::string_view text);
    void discardPreview(std::string_view table,std::string_view key);
    void clearPreviews();
    // The values the game runs with: the file's, with the previews over them.
    const SettingValues& values() const noexcept {return applied_;}
    // The newest settings not yet taken.
    std::optional<Config> take() {return std::exchange(pending_,{});}
    static std::vector<RPS::Settings::Definition> definitions();
private:
    bool load(bool startup);
    void publish();
    std::unique_ptr<RPS::Settings::Store> store_;
    SettingValues fileValues_;
    std::array<std::optional<float>,configuration::kSettingCount> previews_;
    SettingValues applied_;
    bool published_{};
    std::vector<std::string> lastProblems_;
    std::optional<Config> pending_;
};
}
