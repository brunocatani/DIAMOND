#include "PCH.h"
#include "Runtime.h"
#include "Configuration.h"
#include "NativeMagazineHUD.h"
#include <Windows.h>
#include <ShlObj_core.h>
#include <memory>
#include <spdlog/sinks/rotating_file_sink.h>

namespace {
    // Resident F4SE plugin: never call another provider during DLL destruction.
    diamond::Runtime& runtime(){static diamond::Runtime value;return value;}
    bool initializeLog() {
        PWSTR raw=nullptr;
        const auto result=SHGetKnownFolderPath(FOLDERID_Documents,KF_FLAG_DEFAULT,nullptr,&raw);
        const std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> documents(raw,&CoTaskMemFree);
        if(FAILED(result)||!documents)return false;
        const auto folder=std::filesystem::path(documents.get())/"My Games/Fallout4VR/F4SE";
        std::filesystem::create_directories(folder);
        auto sink=std::make_shared<spdlog::sinks::rotating_file_sink_mt>((folder/"DIAMOND.log").string(),1024*1024,3,true);
        auto logger=std::make_shared<spdlog::logger>("DIAMOND",std::move(sink));
        logger->set_pattern("%Y-%m-%d %H:%M:%S.%e [%l] %v");logger->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(logger));return true;
    }
    void onMessage(F4SE::MessagingInterface::Message* message) noexcept {
        if(!message)return;
        try {
            switch(message->type){
            case F4SE::MessagingInterface::kPostPostLoad:
                if(!runtime().connect())spdlog::info("Providers not ready; will retry at GameDataReady");
                break;
            case F4SE::MessagingInterface::kGameDataReady:
                if(!runtime().connect())spdlog::error("Missing/incompatible regular ROCK or PAPER; DIAMOND remains inactive");
                runtime().resolveForms();break;
            case F4SE::MessagingInterface::kPreLoadGame:
                runtime().prepareLoad();break;
            case F4SE::MessagingInterface::kPreSaveGame:
                runtime().prepareSave();break;
            case F4SE::MessagingInterface::kPostSaveGame:
            case F4SE::MessagingInterface::kPostLoadGame:
                runtime().resumeAfterSerialization();break;
            case F4SE::MessagingInterface::kNewGame:
                runtime().prepareLoad();runtime().resumeAfterSerialization();break;
            default:break;
            }
        }catch(const std::exception& error){try{spdlog::error("DIAMOND lifecycle failed: {}",error.what());}catch(...) {}}
        catch(...){OutputDebugStringA("DIAMOND lifecycle failed\n");}
    }
}
namespace {
using ConfigStatus=diamond::configuration::Status;
ConfigStatus setConfiguration(diamond::configuration::Setting id,float value,char* error,std::uint32_t capacity) noexcept {
    if(error&&capacity)error[0]='\0';
    try {
        std::string message;const auto status=diamond::Configuration::instance().setValue(id,value,message);
        if(error&&capacity) {
            const auto count=(std::min)(message.size(),std::size_t{capacity-1});
            std::copy_n(message.data(),count,error);error[count]='\0';
        }
        return status;
    }catch(...){return ConfigStatus::InternalError;}
}
}
extern "C" __declspec(dllexport) const diamond::configuration::Api* DIAMOND_GetConfiguration(
    std::uint32_t major,std::uint32_t minor,std::uint32_t size) noexcept {
    namespace config=diamond::configuration;
    if(major!=config::kMajor||minor>config::kMinor||size<sizeof(config::Api)) {
        // Major 1 (DIAMOND.ini and DIAMONDAPI_ReloadSettingsV1) is retired; it is refused, never served.
        try{spdlog::warn("Configuration request refused: unsupported version {}.{} (table {} bytes); this build serves {}.{}",
            major,minor,size,config::kMajor,config::kMinor);}catch(...){}
        return nullptr;
    }
    static const config::Api table{sizeof(config::Api),config::kMajor,config::kMinor,0,
        [](config::Snapshot* result) noexcept {return diamond::Configuration::instance().snapshot(result);},&setConfiguration};
    return &table;
}
extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* f4se,F4SE::PluginInfo* info) noexcept {
    try {
        if(!f4se||!info||!initializeLog())return false;
        info->infoVersion=F4SE::PluginInfo::kVersion;info->name="DIAMOND";info->version=1;
        if(f4se->IsEditor()||!REL::Module::IsVR()||REL::Module::get().version()!=F4SE::RUNTIME_VR_1_2_72)return false;
        spdlog::info("DIAMOND Query passed for Fallout4VR.exe 1.2.72; build {} {}",__DATE__,__TIME__);return true;
    }catch(...){OutputDebugStringA("DIAMOND Query failed\n");return false;}
}
extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Load(const F4SE::LoadInterface* f4se) noexcept {
    try {
        if(!f4se)return false;F4SE::Init(f4se,false);
        if(!REL::Module::IsVR()||REL::Module::get().version()!=F4SE::RUNTIME_VR_1_2_72)return false;
        std::array<wchar_t,32768> executable{};
        const auto length=GetModuleFileNameW(nullptr,executable.data(),static_cast<DWORD>(executable.size()));
        if(!length||length>=executable.size())return false;
        PWSTR raw=nullptr;const auto result=SHGetKnownFolderPath(FOLDERID_Documents,KF_FLAG_DEFAULT,nullptr,&raw);
        const std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> documents(raw,&CoTaskMemFree);
        if(FAILED(result)||!documents)return false;
        if(!diamond::Configuration::instance().initialize(std::filesystem::path(documents.get())/"My Games/Fallout4VR/Mods_Config/DIAMOND"))
            spdlog::error("DIAMOND settings unavailable; the ammo pouch and counters stay off");
        runtime().load(std::filesystem::path(executable.data()).parent_path()/"Data/F4SE/Plugins/DIAMOND");
        const auto* messaging=F4SE::GetMessagingInterface();
        if(!messaging||!messaging->RegisterListener(&onMessage))return false;
        if(!runtime().initializePersistence()){spdlog::error("Magazine ammunition serialization is unavailable");return false;}
        (void)diamond::native_magazine_hud::install();
        spdlog::info("DIAMOND Load complete; physical reload content uses authored packs and their generated object plugins");return true;
    }catch(const std::exception& error){try{spdlog::error("DIAMOND Load failed: {}",error.what());}catch(...){}return false;}
    catch(...){OutputDebugStringA("DIAMOND Load failed\n");return false;}
}
