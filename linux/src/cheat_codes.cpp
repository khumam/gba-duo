#include "providers.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

namespace {
bool hex(const string &s) {
    return !s.empty() && s.find_first_not_of("0123456789ABCDEF")==string::npos;
}
string normalize(string raw,bool gba) {
    std::replace(raw.begin(),raw.end(),'+',' ');
    for(auto &c:raw) c=std::toupper((unsigned char)c);
    std::istringstream in(raw);
    string word,output;
    for(int lines=0;in>>word;++lines) {
        if(lines>=256) return {};
        if(!gba && word.size()==3) {
            if(!hex(word)) return {};
            int parts=1;
            while(in) {
                auto pos=in.tellg();
                string next;
                if(!(in>>next)) break;
                if(next.size()!=3) {in.seekg(pos); break;}
                if(++parts>3 || !hex(next)) return {};
                word+="-"+next;
            }
            if(parts<2) return {};
        }
        if(gba) {
            if(word.size()==8) {
                string tail;
                if(!(in>>tail)) return {};
                word+=tail;
            }
            if(word.size()>8 && word[8]==':') {
                if(!hex(word.substr(0,8)) || !hex(word.substr(9)) ||
                    (word.size()!=11 && word.size()!=13 && word.size()!=17)) return {};
            } else {
                if(!hex(word) || (word.size()!=12 && word.size()!=16)) return {};
                word.insert(8," ");
            }
        } else if(word.size()==7 && word[4]==':') {
            word="01"+word.substr(5)+word.substr(2,2)+word.substr(0,2);
            if(!hex(word)) return {};
        } else if(word.size()==7 || word.size()==11) {
            if(word[3]!='-' || !hex(word.substr(0,3)) || !hex(word.substr(4,3)) ||
               (word.size()==11 && (word[7]!='-' || !hex(word.substr(8))))) return {};
        } else if(word.size()!=8 || !hex(word)) return {};
        output+=word+"\n";
    }
    return output;
}
}
Entries parse_codes(const string &raw,bool gba) {
    std::map<int,Entry> rows;
    std::istringstream input(raw.compare(0,3,"\xef\xbb\xbf")==0?raw.substr(3):raw);
    bool declared=false;
    string line;
    while(std::getline(input,line)) {
        auto pos=line.find('=');
        if(pos==string::npos) continue;
        std::istringstream key(line.substr(0,pos)),val(line.substr(pos+1));
        string name,value;
        if(!(key>>name) || name.compare(0,5,"cheat") || !(val>>std::quoted(value))) continue;
        if(name=="cheats") {
            if(value.empty() || value.size()>5 || value.find_first_not_of("0123456789")!=string::npos ||
               std::stoi(value)>32768) throw std::runtime_error("Invalid cheat count");
            declared=true;
            continue;
        }
        auto split=name.find('_');
        if(split<=5 || split>10 || name.find_first_not_of("0123456789",5)!=split) continue;
        int index=std::stoi(name.substr(5,split-5));
        if(index>=32768) continue;
        auto &e=rows[index];
        auto field=name.substr(split+1);
        if(field=="code") e.value=normalize(value,gba);
        if(field=="desc") e.name=value.substr(0,256);
        if(field=="handler") e.enabled=value!="0";
    }
    if(!declared) throw std::runtime_error("Missing cheat count");
    Entries result;
    for(auto &[i,e]:rows) if(!e.enabled && !e.value.empty()) {
        if(e.name.empty()) e.name="Cheat "+std::to_string(i+1);
        result.push_back(e);
    }
    if(result.empty()) throw std::runtime_error("No supported cheats for this system");
    return result;
}
void save_codes(const fs::path &dir,const string &id,const Entries &codes) {
    auto list=dir/(id+".codes.tmp"),active=dir/(id+".cht.tmp");
    std::ofstream out(list),cht(active);
    for(auto &code:codes) {
        out<<std::quoted(code.name)<<' '<<std::quoted(code.value)<<' '<<code.enabled<<'\n';
        if(code.enabled) cht<<"# "<<code.name.substr(0,code.name.find_first_of("\r\n"))<<'\n'<<code.value;
    }
    out.close(); cht.close();
    if(!out || !cht) throw std::runtime_error("Cannot save cheats");
    fs::rename(list,dir/(id+".codes"));
    fs::rename(active,dir/(id+".cht"));
}
Entries load_codes(const fs::path &dir,const string &id) {
    Entries result;
    std::ifstream in(dir/(id+".codes"));
    Entry row;
    while(in>>std::quoted(row.name)>>std::quoted(row.value)>>row.enabled) result.push_back(row);
    return result;
}
