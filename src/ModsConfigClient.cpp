#include "PCH.h"
#include "ModsConfigClient.h"
#include "Configuration.h"
#include "ModsConfigFO4Api.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <format>
#include <iterator>
#include <string>
#include <variant>

namespace diamond::mods_config_client {
namespace {
using ::mods_config::api::Change;
using ::mods_config::api::MenuEventType;
using ::mods_config::api::MenuState;
using ::mods_config::api::ModsConfigFO4Client;
using ::mods_config::api::Saved;
using ::mods_config::api::Value;

// The modName of DIAMOND's page.
constexpr const char* kModName="DIAMOND";
// The ids of the pages that place the pouch and its panel.
constexpr std::string_view kPouchPages[]{"pouch","pouchIndicator"};

// A value of the menu as the text DIAMOND.toml holds: true or false, a
// number, or a choice's name.
std::string valueText(const Value& value) {
    return std::visit([](const auto& held)->std::string {
        using Held=std::decay_t<decltype(held)>;
        if constexpr(std::is_same_v<Held,bool>)return held?"true":"false";
        else if constexpr(std::is_same_v<Held,std::string>)return held;
        else return std::format("{}",held);
    },value);
}

// A setting's preview, or its Discard back to the file's value. Its TOML path
// is its tables, then its key. A handler that throws would cut DIAMOND off
// from the menu, so none does.
void onChange(const Change& change) noexcept {
    try {
        if(change.path.size()<2)return;
        std::string table;
        for(std::size_t i=0;i+1<change.path.size();++i){if(i)table+='.';table+=change.path[i];}
        auto& configuration=Configuration::instance();
        if(change.discard)configuration.discardPreview(table,change.path.back());
        else (void)configuration.setPreview(table,change.path.back(),valueText(change.value));
    }catch(...){try{spdlog::error("DIAMOND: a Mods Config change failed");}catch(...){}}
}

// A Save wrote DIAMOND.toml: the previews end and the file is read again.
void onSaved(const Saved&) noexcept {
    try {
        auto& configuration=Configuration::instance();
        configuration.clearPreviews();configuration.reload();
    }catch(...){try{spdlog::error("DIAMOND: reading DIAMOND.toml after a Mods Config Save failed");}catch(...){}}
}

// The menu closing ends every preview, should a Discard not have come for one.
void onMenuEvent(MenuEventType event,std::string_view) noexcept {
    try{if(event==MenuEventType::MenuClosed)Configuration::instance().clearPreviews();}
    catch(...){try{spdlog::error("DIAMOND: ending the Mods Config previews failed");}catch(...){}}
}

// Mods Config's F4SE message after a Save, sent to DIAMOND as a plugin of the
// page's f4sePluginRequirements. onSaved already handles the Save; without a
// listener F4SE logs a failed dispatch.
void F4SEAPI onModsConfigMessage(F4SE::MessagingInterface::Message*) {}
}

void connect() noexcept {
    try {
        auto& client=ModsConfigFO4Client::get();
        client.subscribeToChanges(&onChange);
        client.subscribeToSaves(&onSaved);
        client.subscribeToMenuEvents(&onMenuEvent);
        if(const auto* messaging=F4SE::GetMessagingInterface())
            (void)messaging->RegisterListener(&onModsConfigMessage,::mods_config::api::MODS_CONFIG_FO4_F4SE_NAME);
        if(const int error=client.connect(kModName);error!=0)
            spdlog::info("Mods Config FO4 VR not connected ({}): DIAMOND runs without it",error);
        else spdlog::info("Connected to Mods Config FO4 VR (API {})",client.apiVersion());
    }catch(...){try{spdlog::warn("Connecting to Mods Config FO4 VR failed");}catch(...){}}
}

bool pouchPageShown() noexcept {
    const auto& client=ModsConfigFO4Client::get();
    const auto* api=client.api();
    if(!api||api->getMenuState()!=MenuState::Open)return false;
    const auto page=client.shownPage();
    return page&&std::ranges::find(kPouchPages,*page)!=std::end(kPouchPages);
}
}
