#include "AmmoPouch.h"
#include <DIAMOND/Configuration.h>
#include <fstream>
#include <charconv>
#include <numbers>
#include <stdexcept>

namespace diamond {
namespace {
std::string trim(std::string value) {
    const auto first=value.find_first_not_of(" \t\r\n");if(first==std::string::npos)return {};
    return value.substr(first,value.find_last_not_of(" \t\r\n")-first+1);
}
bool same(std::string_view a,std::string_view b) {
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i){const auto lower=[](char c){return c>='A'&&c<='Z'?c+32:c;};if(lower(a[i])!=lower(b[i]))return false;}return true;
}
double valueOf(const configuration::Setting& setting,std::string_view text) {
    if(setting.boolean) {
        if(same(text,"true")||text=="1")return 1;
        if(same(text,"false")||text=="0")return 0;
    }else {
        double value{};const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
        if(parsed.ec==std::errc{}&&parsed.ptr==text.data()+text.size()&&std::isfinite(value)&&value>=setting.minimum&&value<=setting.maximum)return value;
    }
    throw std::runtime_error(std::string("Invalid DIAMOND.ini value: ")+setting.section+"/"+setting.key);
}
}
PouchConfig loadPouchConfig(const std::filesystem::path& path,bool createIfMissing) {
    using namespace configuration;
    if(createIfMissing&&!std::filesystem::exists(path)) {
        std::filesystem::create_directories(path.parent_path());std::ofstream output(path);
        if(!output)throw std::runtime_error("Cannot create DIAMOND.ini");
        output<<"; DIAMOND settings. PALM applies edits immediately.\n; Pouch position uses Chest-local game units. AmmoHUD offsets use the weapon-fixed panel axes.\n";
        std::string_view section;
        for(const auto& setting:kSettings){if(section!=setting.section){section=setting.section;output<<"\n["<<section<<"]\n";}output<<"; "<<setting.label<<"\n"<<setting.key<<" = "<<setting.defaultValue<<"\n";}
        output.close();if(!output)throw std::runtime_error("Cannot finish writing DIAMOND.ini");
    }
    std::array<double,kSettings.size()> values{};
    for(std::size_t i=0;i<values.size();++i)values[i]=valueOf(kSettings[i],kSettings[i].defaultValue);
    std::ifstream input(path);if(!input)throw std::runtime_error("Cannot read DIAMOND.ini");
    std::string section,line;
    while(std::getline(input,line)) {
        line=trim(line);if(line.empty()||line[0]==';'||line[0]=='#')continue;
        if(line.front()=='['&&line.back()==']'){section=trim(line.substr(1,line.size()-2));continue;}
        const auto equals=line.find('=');if(equals==std::string::npos)continue;
        const auto key=trim(line.substr(0,equals));auto text=line.substr(equals+1);text=trim(text.substr(0,text.find_first_of(";#")));
        for(std::size_t i=0;i<values.size();++i)if(same(section,kSettings[i].section)&&same(key,kSettings[i].key)){values[i]=valueOf(kSettings[i],text);break;}
    }
    PouchConfig result;
    rock::api::Transform base;const float basis[9]{0,0,1,1,0,0,0,1,0};std::copy_n(basis,9,base.rotate);
    auto adjustment=transform(Pose{});
    for(int axis=0;axis<3;++axis) {
        const auto angle=static_cast<float>(values[4+axis])*std::numbers::pi_v<float>/360.f;
        Pose rotation;rotation.quaternion={0,0,0,std::cos(angle)};rotation.quaternion[axis]=std::sin(angle);
        adjustment=compose(transform(rotation),adjustment);
    }
    result.chestLocal=compose(adjustment,base);
    for(int axis=0;axis<3;++axis){result.chestLocal.translate[axis]=static_cast<float>(values[1+axis]);result.grabCenter[axis]=static_cast<float>(values[8+axis]);result.grabHalfExtents[axis]=static_cast<float>(values[11+axis]);}
    result.chestLocal.scale=static_cast<float>(values[7]);result.enabled=values[0]!=0;result.haptics=values[14]!=0;
    result.hapticIntensity=static_cast<float>(values[15]);result.hapticInterval=static_cast<float>(values[16]);
    result.showGrabZone=values[17]!=0;
    for(int axis=0;axis<3;++axis)result.ammoHudOffset[axis]=static_cast<float>(values[18+axis]);
    for(int axis=0;axis<3;++axis){
        result.indicatorOffset[axis]=static_cast<float>(values[21+axis]);
        const auto angle=static_cast<float>(values[24+axis])*std::numbers::pi_v<float>/360.f;
        Pose rotation;rotation.quaternion={0,0,0,std::cos(angle)};rotation.quaternion[axis]=std::sin(angle);
        result.indicatorRotation=compose(transform(rotation),result.indicatorRotation);
    }
    result.indicatorFacePlayer=values[27]!=0;
    if(!validTransform(result.chestLocal))throw std::runtime_error("Invalid DIAMOND pouch rotation");return result;
}
bool insidePouch(const PouchConfig& config,const rock::api::Transform& world,const Point& hand) noexcept {
    if(!config.enabled||!validTransform(world))return false;
    const auto local=transformPoint(inverse(world),hand);
    for(int i=0;i<3;++i)if(!std::isfinite(local[i])||std::abs(local[i]-config.grabCenter[i])>config.grabHalfExtents[i])return false;
    return true;
}
}
