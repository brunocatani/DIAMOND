#pragma once
#include "SettingsMailbox.h"
#include <DIAMOND/Configuration.h>
#include <RPS/Settings/Store.h>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace diamond {
// DIAMOND.toml through RPS Framework's settings store, which carries a
// DIAMOND.ini of earlier versions over once at startup. File access belongs to
// startup and setValue (RPS UI's configurator thread), serialized by mutex_.
// The frame owner takes complete values from the mailbox without waiting.
// Hand edits to the file apply at the next start.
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
    configuration::Status snapshot(configuration::Snapshot* result) const noexcept;
    configuration::Status setValue(configuration::Setting id,float value,std::string& error);
    // The newest settings not yet taken; never waits.
    std::optional<Config> take() {return mailbox_.take();}
    static std::vector<RPS::Settings::Definition> definitions();
private:
    bool loadLocked(bool startup);
    mutable std::mutex mutex_;
    std::unique_ptr<RPS::Settings::Store> store_; // Guarded by mutex_.
    SettingValues values_; // Guarded by mutex_.
    std::uint64_t revision_{}; // Guarded by mutex_; 0 until the first load.
    std::vector<std::string> lastProblems_; // Guarded by mutex_.
    SettingsMailbox mailbox_;
};
}
