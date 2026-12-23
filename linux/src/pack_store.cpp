#include "pack_store.h"
#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <algorithm>
#include <climits>
#include <charconv>
#include <fstream>
#include <stdexcept>

namespace packs {
namespace {
constexpr size_t maxTotal=64*1024*1024,maxFile=16*1024*1024;
void require(bool ok,const string &reason) {
    if(!ok) throw std::runtime_error(reason);
}
bool valid(const string &id) {
    return id.size()>=1 && id.size()<=64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")==string::npos;
}
fs::path inside(const fs::path &root,const string &name) {
    fs::path file(name),path=root;
    require(!file.empty() && !file.is_absolute() && name.size()<512 &&
        name.find('\\')==string::npos && name.find('\0')==string::npos && !fs::is_symlink(root),"Unsafe pack path");
    for(const auto &part:file) {
        require(part!=".." && part!=".","Invalid pack path");
        path/=part;
        require(!fs::is_symlink(path),"Links not allowed in packs");
    }
    return path;
}
string finish(EVP_MD_CTX *ctx) {
    unsigned char bytes[32]; unsigned len=0;
    require(EVP_DigestFinal_ex(ctx,bytes,&len)==1 && len==32,"Cannot hash pack");
    string result;
    const char *digits="0123456789abcdef";
    for(auto c:bytes) {result+=digits[c>>4];result+=digits[c&15];}
    return result;
}
using Context=std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)>;
Context begin() {
    Context ctx(EVP_MD_CTX_new(),EVP_MD_CTX_free);
    require(ctx && EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)==1,"Cannot hash pack");
    return ctx;
}
template<class F> bool any(Obj value,F check) {
    if(!json_object_is_type(value,json_type_array)) return value && check(value);
    for(int i=0;i<count(value);++i) if(check(at(value,i))) return true;
    return false;
}
}
string read(const fs::path &root,const string &name,size_t limit) {
    auto path=inside(root,name);
    require(fs::is_regular_file(path) && fs::file_size(path)<=limit,"Missing or oversized file: "+name);
    string data(fs::file_size(path),'\0');
    std::ifstream input(path,std::ios::binary);
    require(bool(input.read(data.data(),data.size())),"Cannot read "+name);
    return data;
}
Json parse(const string &data) {
    // Each nested widget adds both an object and a children array.
    std::unique_ptr<json_tokener, decltype(&json_tokener_free)> tok(json_tokener_new_ex(64),
                                                                    json_tokener_free);
    require(bool(tok), "Cannot allocate pack parser");
    size_t start = data.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;
    require(data.size() < INT_MAX, "Pack JSON too large");
    auto result = own(json_tokener_parse_ex(tok.get(), data.c_str() + start, int(data.size() - start + 1)));
    auto error = json_tokener_get_error(tok.get());
    require(error == json_tokener_success, string("Invalid pack JSON: ") + json_tokener_error_desc(error));
    require(bool(result), "Invalid pack JSON");
    return result;
}
uint32_t hex(Obj value) {
    string s=str(value);
    if(s.compare(0,2,"0x")==0 || s.compare(0,2,"0X")==0) s.erase(0,2);
    uint32_t n=0;
    auto r=std::from_chars(s.data(),s.data()+s.size(),n,16);
    require(r.ec==std::errc{} && r.ptr==s.data()+s.size(),"Invalid hexadecimal value");
    return n;
}
bool newer(string candidate,string installed) {
    auto next=[](string &s) {
        auto dot=s.find('.');
        auto part=s.substr(0,dot);
        s=dot==string::npos?"":s.substr(dot+1);
        int value=0;
        auto r=std::from_chars(part.data(),part.data()+part.size(),value);
        return r.ec==std::errc{} && r.ptr==part.data()+part.size()?value:0;
    };
    while(!candidate.empty() || !installed.empty()) {
        int a=next(candidate),b=next(installed);
        if(a!=b) return a>b;
    }
    return false;
}
string digest(const string &bytes) {
    auto ctx=begin();
    EVP_DigestUpdate(ctx.get(),bytes.data(),bytes.size());
    return finish(ctx.get());
}
Pack::Pack(const fs::path &path):root(path),manifest(parse(read(root,"manifest.json"))) {
    Obj m=manifest.get(),match=get(m,"match"),variants=get(match,"variants");
    int format=number(m,"formatVersion");
    id=field(m,"id");name=field(m,"name",id);version=field(m,"version","0.0.0");
    require(format>=1 && format<=5 && valid(id) && match,"Invalid pack or unsupported format");
    hz=std::clamp(number(m,"tickHz",4),1,30);
    script=field(m,"script");gameScript=field(m,"gameScript");
    auto permissions=get(m,"permissions"),styles=get(m,"styles");
    require((!permissions || (format>=3 && json_object_is_type(permissions,json_type_array))) &&
        (gameScript.empty() || format>=4) && (!styles || format>=2) &&
        (!variants || (format>=5 && count(variants)<=64)),"Unsupported manifest fields");
    writes=false;
    for(int i=0;i<count(permissions);++i) {
        require(str(at(permissions,i))=="memory-write","Unknown permission");
        writes=true;
    }
    std::set<string> seen;
    for(int i=0;i<count(variants);++i) {
        auto v=at(variants,i);auto key=field(v,"id");
        auto codes=get(v,"gameCode");
        require(valid(key) && seen.insert(key).second &&
            any(codes,[](Obj code){return json_object_is_type(code,json_type_string) && !str(code).empty();}),
            "Invalid variant");
        require(!any(get(v,"version"),[](Obj x){
            return !json_object_is_type(x,json_type_int) || json_object_get_int(x)<0 || json_object_get_int(x)>255;
        }),"Invalid variant version");
        any(get(v,"crc32"),[](Obj x){hex(x);return false;});
    }
    for(auto &file:{script,gameScript}) if(!file.empty()) {
        auto source=read(root,file);
        require(source.find('\0')==string::npos,"Invalid script");
    }
    layout=parse(read(root,field(m,"layout","layout.json")));
    require(!field(layout.get(),"type").empty(),"Invalid pack layout");
    size_t styleBytes=0;
    for(int i=0;i<count(styles);++i) {
        auto filename=str(at(styles,i));
        auto data=read(root,filename);
        styleBytes+=data.size();
        require(styleBytes<=1024*1024,"Styles too large");
        stylesheets.emplace_back(fs::path(filename).parent_path(),std::move(data));
    }
}
bool Pack::matches(const string &code,Uint32 crc,int revision,string *variant,bool otherRegion) const {
    auto match=get(manifest.get(),"match"),variants=get(match,"variants");
    auto fits=[&](Obj v) {
        auto hashes=get(v,"crc32"),versions=get(v,"version");
        return any(get(v,"gameCode"),[&](Obj x){auto mapped=str(x);
            return mapped==code || (otherRegion && code.size()==4 && mapped.size()==4 &&
                mapped.find('-')==string::npos && code.find('-')==string::npos && mapped.compare(0,3,code,0,3)==0);}) &&
            (!hashes || (json_object_is_type(hashes,json_type_array) && !count(hashes)) || any(hashes,[&](Obj x){return hex(x)==crc;})) &&
            (revision<0 || !versions || (json_object_is_type(versions,json_type_array) && !count(versions)) || any(versions,[&](Obj x){return json_object_get_int(x)==revision;}));
    };
    for(int i=0;i<count(variants);++i) if(fits(at(variants,i))) {
        if(variant) *variant=field(at(variants,i),"id");
        return true;
    }
    return fits(match);
}
string Pack::fingerprint() const {
    std::set<string> names;
    size_t size=0;
    for(auto &f:fs::recursive_directory_iterator(root)) {
        require(!f.is_symlink(),"Unsafe link in pack");
        if(f.is_directory()) continue;
        require(f.is_regular_file() && names.size()<4096 && (size+=f.file_size())<=maxTotal,"Invalid or oversized pack");
        names.insert(f.path().lexically_relative(root).string());
    }
    auto ctx=begin();
    for(auto &file:names) {
        auto data=read(root,file,maxFile);
        auto item=file+"\n"+digest(data);
        EVP_DigestUpdate(ctx.get(),item.data(),item.size());
    }
    return finish(ctx.get());
}
string assigned(const fs::path &dir,const string &id) {
    if(!fs::exists(dir/(id+".pack"))) return {};
    auto value=field(parse(read(dir,id+".pack",4096)).get(),"packId");
    return valid(value)?value:"";
}
bool regionApproved(const fs::path &dir,const string &id,const string &fingerprint) {
    return !fingerprint.empty() && field(parse(read(dir,id+".pack",4096)).get(),"regionApproval")==fingerprint;
}
void assign(const fs::path &dir,const string &id,const string &pack,const string &regionFingerprint) {
    require(id.size()==8 && id.find_first_not_of("0123456789abcdef")==string::npos,"Invalid game CRC");
    auto target=dir/(id+".pack");
    if(pack.empty()) {fs::remove(target);return;}
    require(valid(pack),"Invalid pack ID");
    auto temp=inside(dir,id+".pack.tmp");
    std::ofstream out(temp);
    auto assignment=own(json_object_new_object());
    json_object_object_add(assignment.get(),"packId",json_object_new_string(pack.c_str()));
    if(!regionFingerprint.empty())
        json_object_object_add(assignment.get(),"regionApproval",json_object_new_string(regionFingerprint.c_str()));
    out<<str(assignment.get());
    out.close();
    require(bool(out),"Cannot save pack assignment");
    fs::rename(temp,target);
}
Pack install(const fs::path &dir,const fs::path &source,const string &expected,const string &version) {
    auto base=dir/"packs";
    require(!fs::is_symlink(base),"Invalid packs directory");
    fs::create_directories(base);
    auto stage=base/(".install-"+std::to_string(SDL_GetPerformanceCounter()));
    require(fs::create_directory(stage),"Cannot stage pack");
    try {
        size_t total=0,entries=0;
        std::vector<fs::path> manifests;
        auto save=[&](string name,auto reader) {
            require(++entries<=4096,"Too many pack entries");
            auto dest=inside(stage,name);
            require(!fs::exists(dest),"Duplicate pack file");
            fs::create_directories(dest.parent_path());
            std::ofstream out(dest,std::ios::binary);
            char buf[32768];size_t size=0;
            while(true) {
                auto n=reader(buf,sizeof buf);
                if(!n) break;
                require(n>0 && (size+=n)<=maxFile && (total+=n)<=maxTotal,"Corrupt or oversized pack");
                out.write(buf,n);
            }
            out.close();
            require(bool(out),"Cannot install file");
            if(dest.filename()=="manifest.json") manifests.push_back(dest.parent_path());
        };
        if(fs::is_directory(source)) {
            require(!fs::is_symlink(source) && fs::is_regular_file(source/"manifest.json"),"Choose the pack folder");
            for(auto &entry:fs::recursive_directory_iterator(source)) {
                require(!entry.is_symlink() && !fs::equivalent(entry.path(),stage),"Invalid pack directory");
                if(entry.is_directory()) continue;
                require(entry.is_regular_file(),"Invalid pack file");
                std::ifstream in(entry.path(),std::ios::binary);
                save(entry.path().lexically_relative(source).string(),[&](char *p,size_t len) {
                    in.read(p,len);return in.bad() || (!in && !in.eof())?std::streamsize(-1):in.gcount();
                });
            }
        } else {
            require(fs::file_size(source)<=maxTotal,"Pack ZIP too large");
            std::unique_ptr<archive,decltype(&archive_read_free)> zip(archive_read_new(),archive_read_free);
            archive_read_support_format_zip(zip.get());
            require(archive_read_open_filename(zip.get(),source.c_str(),32768)==ARCHIVE_OK,"Cannot open ZIP");
            archive_entry *entry;
            int status;
            while((status=archive_read_next_header(zip.get(),&entry))==ARCHIVE_OK) {
                auto name=archive_entry_pathname(entry);
                require(name && !archive_entry_symlink(entry) && !archive_entry_hardlink(entry),"Invalid ZIP entry");
                if(archive_entry_filetype(entry)==AE_IFDIR) continue;
                require(archive_entry_filetype(entry)==AE_IFREG,"Invalid ZIP file");
                if(string(name).rfind("__MACOSX/",0)==0) continue;
                save(name,[&](char *p,size_t len){return archive_read_data(zip.get(),p,len);});
            }
            require(status==ARCHIVE_EOF,"Incomplete pack ZIP");
        }
        require(manifests.size()==1,"Expected one manifest.json");
        Pack pack(manifests.front());
        require(expected.empty() || pack.id==expected,"Unexpected pack ID");
        require(version.empty() || pack.version==version,"Unexpected pack version");
        pack.fingerprint();
        auto target=base/pack.id,backup=base/(stage.filename().string()+".previous");
        if(fs::exists(target)) fs::rename(target,backup);
        try {fs::rename(pack.root,target);}
        catch(...) {if(fs::exists(backup)) fs::rename(backup,target);throw;}
        pack.root=target;
        std::error_code ec;
        fs::remove_all(stage,ec);fs::remove_all(backup,ec);
        return pack;
    } catch(...) {std::error_code ec;fs::remove_all(stage,ec);throw;}
}
Entries matches(const fs::path &dir,const Game &game,const string &id) {
    Entries result;
    if(!fs::is_directory(dir/"packs")) return result;
    for(auto &f:fs::directory_iterator(dir/"packs")) {
        if(!valid(f.path().filename().string()) || f.is_symlink() || !f.is_directory()) continue;
        try {
            Pack pack(f.path());
            if(pack.id==f.path().filename() && pack.matches(game.code,std::stoul(id,nullptr,16)))
                result.push_back({pack.name,pack.id,pack.writes});
        } catch(const std::exception &e) {SDL_Log("Pack: %s",e.what());}
    }
    std::sort(result.begin(),result.end(),[](auto &a,auto &b){return a.name<b.name;});
    return result;
}
}
