#include "task.hpp"
#include <toml.hpp>
#include <fstream>
#include <limits>

namespace lab {
Values readPreset(const fs::path& path) {
    std::ifstream f(path,std::ios::binary);
    if(!f)throw std::runtime_error("Cannot read "+utf8(path));
    auto cfg=toml::parse(f,utf8(path));
    Values out;
    for(auto& [alias,fields]:cfg.as_table()) {
        if(!fields.is_table() || alias.find('.')!=alias.npos)
            throw std::runtime_error("Expected [script] tables");
        for(auto& [name,v]:fields.as_table()) {
            if(!(v.is_integer()||v.is_floating()))throw std::runtime_error("Expected numeric value: "+name);
            out.emplace(alias+"."+name,v.is_integer()?double(v.as_integer()):v.as_floating());
        }
    }
    if(out.empty()) throw std::runtime_error("No parameters in file");
    return out;
}
void writePreset(const fs::path& path,const Values& values) {
    std::ofstream f(path);
    f.exceptions(std::ios::badbit|std::ios::failbit);
    std::string section;
    auto name=[](std::string key) {
        if(key.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==key.npos)
            return key;
        std::ostringstream out;out<<std::quoted(key);return out.str();
    };
    for(auto& [key,v]:values) {
        auto p=key.find('.');
        auto alias=key.substr(0,p);
        if(section!=alias){section=alias;f<<"["<<name(alias)<<"]\n";}
        char buf[64];
        auto [end,ec]=std::to_chars(buf,buf+sizeof(buf),v);
        std::string n(buf,end);
        if(n.find_first_of(".eE")==n.npos)n+=".0";
        f<<name(key.substr(p+1))<<" = "<<n<<"\n";
    }
    f.close();
}
}
