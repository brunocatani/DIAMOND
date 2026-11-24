// DIAMOND's Mods Config FO4 VR page (data/mod/ModsConfigFO4/Config/DIAMOND/spec.json)
// against the option catalog (src/SettingsCatalog.h): every option is on the page
// exactly once, as the control its type needs, with the catalog's range, step,
// choices and default, so Reset and the sliders give what DIAMOND enforces. Every
// pouch option sits on a page whose id the DLL's client watches to show the pouch
// while it is placed. Labels and help are not checked.
#include "SettingsCatalog.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using nlohmann::json;
namespace config=diamond::configuration;

// The page ids ModsConfigClient.cpp shows the pouch for.
constexpr std::string_view kPouchPages[]{"pouch","pouchIndicator"};

void require(bool condition,const std::string& message) {
    if(!condition)throw std::runtime_error(message);
}
bool nearlyEqual(double a,double b) {
    return std::abs(a-b)<=1e-6*(std::max)({1.0,std::abs(a),std::abs(b)});
}
struct Row {const json* row;std::string page;};
// Every row with a storage, with the id of the top page it is on.
void collect(const json& node,const std::string& page,std::vector<Row>& rows) {
    if(node.is_array()){for(const auto& item:node)collect(item,page,rows);return;}
    if(!node.is_object())return;
    if(node.contains("storage"))rows.push_back({&node,page});
    if(node.contains("content"))collect(node.at("content"),page,rows);
    if(node.contains("pages"))collect(node.at("pages"),page,rows);
}
std::string nameOf(const json& storage) {
    require(!storage.contains("file")&&storage.contains("path")&&storage.at("path").size()>=2,
        std::format("a setting's storage is not a DIAMOND.toml table and key: {}",storage.dump()));
    std::string name;
    for(const auto& part:storage.at("path")){if(!name.empty())name+='.';name+=part.get<std::string>();}
    return name;
}
void checkRow(const std::string& name,const json& row,const config::Metadata& metadata) {
    const auto type=row.value("type",""),valueType=row.value("valueType","");
    const auto& value=row.at("default");
    switch(metadata.type) {
    case config::Type::Toggle:
        require(type=="switcher"&&valueType=="bool",std::format("{} is a toggle: a bool switcher",name));
        require(value.is_boolean()&&value.get<bool>()==(metadata.defaultValue!=0),std::format("{} has the wrong default",name));
        break;
    case config::Type::Number: {
        require(type=="slider"&&valueType=="float",std::format("{} is a number: a float slider",name));
        const auto& options=row.at("valueOptions");
        require(nearlyEqual(options.at("min").get<double>(),metadata.minimum)&&nearlyEqual(options.at("max").get<double>(),metadata.maximum)&&
            nearlyEqual(options.at("step").get<double>(),metadata.step),
            std::format("{} slides {} to {} by {}; DIAMOND takes {} to {} by {}",name,options.at("min").dump(),options.at("max").dump(),
                options.at("step").dump(),metadata.minimum,metadata.maximum,metadata.step));
        require(value.is_number()&&nearlyEqual(value.get<double>(),metadata.defaultValue),std::format("{} has the wrong default",name));
        break;
    }
    case config::Type::Choice: {
        require((type=="dropdown"||type=="stepper")&&valueType=="string",std::format("{} is a choice: a string dropdown or stepper",name));
        const auto& options=row.at("valueOptions").at("options");
        require(options.size()==metadata.choiceCount,std::format("{} offers {} choices; DIAMOND has {}",name,options.size(),metadata.choiceCount));
        for(std::uint32_t i=0;i<metadata.choiceCount;++i)
            require(options[i].at("value").get<std::string>()==metadata.choices[i],std::format("{} choice {} is not {}",name,i,metadata.choices[i]));
        require(value.is_string()&&value.get<std::string>()==metadata.choices[static_cast<std::size_t>(metadata.defaultValue)],
            std::format("{} has the wrong default",name));
        break;
    }
    }
}
}

int main(int argc,char** argv) {
    try {
        require(argc==2,"usage: DiamondModsConfigSpecTests <spec.json>");
        std::ifstream input(argv[1],std::ios::binary);
        require(input.good(),std::format("cannot read {}",argv[1]));
        const auto spec=json::parse(input);
        require(spec.value("modName","")=="DIAMOND","the page's modName is not DIAMOND, the name the DLL's client connects under");
        require(spec.at("f4sePluginRequirements")==json::array({"DIAMOND"}),"the page must require the DIAMOND F4SE plugin");
        require(spec.at("files").at("config").value("path","")=="Mods_Config/DIAMOND/DIAMOND.toml"&&
            spec.at("files").at("config").value("root","")=="myGames"&&spec.value("defaultFile","")=="config"&&spec.at("files").size()==1,
            "the page edits Mods_Config/DIAMOND/DIAMOND.toml under myGames only");
        require(spec.value("applies","")=="live","DIAMOND previews every change: the page is live");

        std::vector<Row> rows;
        collect(spec.at("content"),"",rows);
        for(const auto& page:spec.at("pages"))collect(page,page.value("id",""),rows);
        std::set<std::string> shown;
        for(const auto& [row,page]:rows) {
            const auto name=nameOf(row->at("storage"));
            require(shown.insert(name).second,std::format("{} is on the page twice",name));
            const auto split=name.rfind('.');
            const auto* metadata=config::find(std::string_view(name).substr(0,split),std::string_view(name).substr(split+1));
            require(metadata!=nullptr,std::format("{} is not a DIAMOND option",name));
            checkRow(name,*row,*metadata);
            if(std::string_view(metadata->table).starts_with("Pouch"))
                require(std::ranges::find(kPouchPages,page)!=std::end(kPouchPages),
                    std::format("{} places the pouch but is not on a page the client shows the pouch for",name));
        }
        for(const auto& metadata:config::kSettings)
            require(shown.contains(std::format("{}.{}",metadata.table,metadata.key)),
                std::format("{}.{} is missing from the Mods Config page",metadata.table,metadata.key));
        for(const auto id:kPouchPages)
            require(std::ranges::any_of(spec.at("pages"),[&](const json& page){return page.value("id","")==id;}),
                std::format("no page has the id {}",id));
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
    return 0;
}
