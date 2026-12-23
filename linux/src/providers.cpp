#include "release.h"
#include "pack_store.h"
#include "shader.h"
#include "settings.h"
#include <curl/curl.h>
#include <json-c/json.h>
#include <zlib.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <regex>
#include <iomanip>
#include <sys/stat.h>

namespace {
const string api="https://www.steamgriddb.com/api/v2/";
const string cheats="https://raw.githubusercontent.com/khumam/gba-duo-cheats/main/";
string lower(string s) {
    for(char &c:s) c=SDL_tolower((unsigned char)c);
    return s;
}
string normalized(string s) {
    s=lower(s);
    s.erase(std::remove_if(s.begin(),s.end(),[](unsigned char c){return c<128&&!std::isalnum(c);}),s.end());
    return s;
}
void writeFile(const fs::path &path,const string &body) {
    auto tmp=path.string()+".part";
    std::ofstream out(tmp,std::ios::binary);
    out<<body;
    out.close();
    if(!out) throw std::runtime_error("File write failed");
    fs::rename(tmp,path);
}
string escaped(const string &text) {
    auto p=curl_easy_escape(nullptr,text.c_str(),text.size());
    if(!p) throw std::runtime_error("Invalid request");
    string value=p; curl_free(p); return value;
}
struct Response { string bytes; size_t limit; };
size_t receive(char *data,size_t size,size_t n,void *ptr) {
    auto &r=*static_cast<Response*>(ptr);
    if(size*n>r.limit-r.bytes.size()) return 0;
    r.bytes.append(data,size*n); return size*n;
}
int abortRequest(void *p,curl_off_t,curl_off_t,curl_off_t,curl_off_t) {
    return static_cast<std::atomic_bool*>(p)->load();
}
string get(const string &url,std::atomic_bool &cancel,const string &key="",size_t limit=2*1024*1024) {
    if(cancel) throw std::runtime_error("Cancelled");
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> handle(curl_easy_init(),curl_easy_cleanup);
    CURL *h=handle.get();
    if(!h) throw std::runtime_error("Cannot initialize HTTP");
    Response result{"",limit};
    curl_easy_setopt(h,CURLOPT_URL,url.c_str());
    if(key.empty() && url.rfind("https://",0)==0) {
        curl_easy_setopt(h,CURLOPT_MAXREDIRS,4L);
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(h,CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
        curl_easy_setopt(h,CURLOPT_REDIR_PROTOCOLS,CURLPROTO_HTTPS);
#endif
        curl_easy_setopt(h,CURLOPT_FOLLOWLOCATION,1L);
    }
    curl_easy_setopt(h,CURLOPT_USERAGENT,"GBADuo-Linux");
    curl_easy_setopt(h,CURLOPT_CONNECTTIMEOUT,8L);
    curl_easy_setopt(h,CURLOPT_TIMEOUT,25L);
    curl_easy_setopt(h,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(h,CURLOPT_WRITEDATA,&result);
    curl_easy_setopt(h,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(h,CURLOPT_XFERINFOFUNCTION,abortRequest);
    curl_easy_setopt(h,CURLOPT_XFERINFODATA,&cancel);
    curl_slist *headers=nullptr;
    if(url.rfind(api,0)==0) {
        if(key.empty() || key.find_first_of("\r\n")!=string::npos) throw std::runtime_error("Enter your key first");
        headers=curl_slist_append(nullptr,("Authorization: Bearer "+key).c_str());
        curl_easy_setopt(h,CURLOPT_HTTPHEADER,headers);
    }
    auto resultCode=curl_easy_perform(h);
    curl_slist_free_all(headers);
    long code=0; curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&code);
    if(cancel) throw std::runtime_error("Cancelled");
    if(code==401 || code==403) throw std::runtime_error("Key not accepted");
    if(code==429) throw std::runtime_error("Too many requests. Try again later.");
    if(resultCode || code!=200) throw std::runtime_error("Could not download data");
    return result.bytes;
}
using Json=std::unique_ptr<json_object,decltype(&json_object_put)>;
Json parse(const string &s) {
    Json obj(json_tokener_parse(s.c_str()),json_object_put);
    if(!obj) throw std::runtime_error("Invalid JSON");
    return obj;
}
string field(json_object *obj,const char *key) {
    const char *s=json_object_get_string(json_object_object_get(obj,key));
    return s?s:"";
}
string cached(const fs::path &path,const string &url,std::atomic_bool &cancel) {
    string previous;
    if(fs::is_regular_file(path) && fs::file_size(path)<=2*1024*1024) {
        std::ifstream in(path);
        previous.assign(std::istreambuf_iterator<char>(in),{});
        if(fs::file_time_type::clock::now()-fs::last_write_time(path)<std::chrono::hours(24)) return previous;
    }
    try {
        auto body=get(url,cancel);
        if(path.extension()==".json") parse(body);
        writeFile(path,body);
        return body;
    } catch(...) { if(!cancel && !previous.empty()) return previous; throw; }
}

#ifdef GBADUO_SLANG
const string repo="khumam/gba-duo-slang-shaders";
bool relative_file(const fs::path &path) {
    if(path.empty() || path.is_absolute() || path.string().size()>480 ||
       path.string().find_first_of("\r\n\\")!=string::npos || path.string().find('\0')!=string::npos) return false;
    for(auto &part:path) if(part==".." || part=="." || part.empty()) return false;
    return true;
}
Entries shader_catalog(const fs::path &root,std::atomic_bool &cancel,bool refresh) {
    fs::create_directories(root);
    auto index=root/"catalog";
    Entries result;
    auto load=[&] {
        std::ifstream in(index);
        string sha,path;
        std::getline(in,sha);
        if(!std::regex_match(sha,std::regex("[0-9a-f]{40}"))) return;
        while(std::getline(in,path)) if(relative_file(path) && fs::path(path).extension()==".slangp")
            result.push_back({path,sha});
    };
    if(!refresh && fs::is_regular_file(index) &&
       fs::file_time_type::clock::now()-fs::last_write_time(index)<std::chrono::hours(24)) load();
    if(!result.empty()) return result;
    try {
        const auto apiRoot="https://api.github.com/repos/"+repo;
        auto commit=parse(get(apiRoot+"/commits/master",cancel));
        string sha=field(commit.get(),"sha");
        if(!std::regex_match(sha,std::regex("[0-9a-f]{40}"))) throw std::runtime_error("Invalid revision");
        auto tree=parse(get(apiRoot+"/git/trees/"+sha+"?recursive=1",cancel,"",10*1024*1024));
        auto entries=json_object_object_get(tree.get(),"tree");
        if(!json_object_is_type(entries,json_type_array) || field(tree.get(),"truncated")=="true")
            throw std::runtime_error("Incomplete shader list");
        string list=sha+"\n";
        for(size_t i=0;i<json_object_array_length(entries);++i) {
            auto entry=json_object_array_get_idx(entries,i);
            auto path=field(entry,"path");
            if(relative_file(path) && fs::path(path).extension()==".slangp" && field(entry,"type")=="blob")
                list+=path+"\n";
        }
        if(list.size()<=41) throw std::runtime_error("Empty library");
        writeFile(index,list);
    } catch(...) {
        if(cancel || refresh || !fs::exists(index)) throw;
    }
    load();
    return result;
}
void shader_download(const fs::path &base,const string &sha,const string &preset,std::atomic_bool &cancel) {
    if(!std::regex_match(sha,std::regex("[0-9a-f]{40}")) || !relative_file(preset))
        throw std::runtime_error("Invalid preset");
    auto root=base/sha;
    std::vector<fs::path> queue={preset};
    std::set<fs::path> visited={preset};
    size_t total=0;
    const std::regex include(R"reg(^\s*#(?:reference|include)\s+"?([^"\r\n]+?)"?\s*$)reg");
    const std::regex assign(R"reg(^\s*([[:alnum:]_]+)\s*=\s*"?([^"\r\n]+?)"?\s*$)reg");
    const std::regex shader("shader[0-9]+");
    for(size_t i=0;i<queue.size();++i) {
        if(cancel || queue.size()>120) throw std::runtime_error("Shader download cancelled or too large");
        auto path=queue[i];
        auto file=root/path;
        auto dir=base;
        string url="https://raw.githubusercontent.com/"+repo+"/"+sha;
        for(auto &part:path) url+="/"+escaped(part);
        for(auto &part:fs::path(sha)/path) {
            dir/=part;
            if(fs::is_symlink(dir)) throw std::runtime_error("Unsafe shader path");
        }
        string body;
        if(fs::is_regular_file(file) && fs::file_size(file)<=8*1024*1024) {
            std::ifstream in(file,std::ios::binary);
            body.assign(std::istreambuf_iterator<char>(in),{});
        } else {
            body=get(url,cancel,"",8*1024*1024);
            fs::create_directories(file.parent_path());
            writeFile(file,body);
        }
        if((total+=body.size())>32*1024*1024) throw std::runtime_error("Shader too large");
        auto ext=path.extension();
        if(ext!=".slangp" && ext!=".slang" && ext!=".inc" && ext!=".h") continue;
        auto enqueue=[&](const string &value) {
            auto dep=(path.parent_path()/value).lexically_normal();
            if(!relative_file(dep)) throw std::runtime_error("Invalid dependency");
            if(visited.insert(dep).second) queue.push_back(dep);
        };
        std::map<string,string> values;
        std::istringstream lines(body);
        string line;
        while(std::getline(lines,line)) {
            if(line.size()>4096) throw std::runtime_error("Invalid shader source");
            std::smatch parts;
            if(std::regex_match(line,parts,include)) enqueue(parts[1]);
            if(ext==".slangp" && std::regex_match(line,parts,assign)) {
                values[parts[1]]=parts[2];
                if(std::regex_match(parts[1].str(),shader)) enqueue(parts[2]);
            }
        }
        std::istringstream ids(values["textures"]);
        while(std::getline(ids,line,';')) {
            line.erase(std::remove_if(line.begin(),line.end(),[](unsigned char c){return std::isspace(c);}),line.end());
            if(values.count(line)) enqueue(values[line]);
        }
    }
    string error;
    if(!verify_effect(root,preset,error)) throw std::runtime_error(error);
    writeFile((root/preset).string()+".ready","ok");
}
#endif
Entries grids(const string &query,bool search,const string &key,std::atomic_bool &cancel) {
    Entries out;
    string path=search?"search/autocomplete/"+escaped(query):"grids/game/"+escaped(query)+"?types=static&nsfw=false&humor=false&epilepsy=false&mimes=image/png,image/jpeg";
    for(int pass=0;pass<(search?1:2);++pass) {
        auto obj=parse(get(api+path+(!search&&!pass?"&dimensions=600x900,342x482,660x930":""),cancel,key));
        auto data=json_object_object_get(obj.get(),"data");
        if(!json_object_is_type(data,json_type_array)) throw std::runtime_error("Invalid search response");
        for(size_t i=0;i<std::min<size_t>(200,json_object_array_length(data));++i) {
            auto item=json_object_array_get_idx(data,i);
            if(search) out.push_back({field(item,"name"),field(item,"id")});
            else {
                auto url=field(item,"url");
                if(url.rfind("https://cdn2.steamgriddb.com/",0)==0 || url.rfind("https://cdn.steamgriddb.com/",0)==0)
                    out.push_back({field(item,"width")+" x "+field(item,"height")+"  #"+field(item,"id"),url});
            }
        }
        if(!out.empty()) break;
    }
    return out;
}
string download(const fs::path &dir,const string &id,const string &url,std::atomic_bool &cancel) {
    if(url.rfind("https://cdn2.steamgriddb.com/",0)!=0 && url.rfind("https://cdn.steamgriddb.com/",0)!=0)
        throw std::runtime_error("Unexpected image URL");
    fs::create_directories(dir/"covers");
    auto dest=dir/"covers"/(id+".image");
    auto tmp=dest.string()+".download";
    writeFile(tmp,get(url,cancel,"",10*1024*1024));
    auto image=read_cover(tmp);
    if(!image) throw std::runtime_error("Cannot decode cover");
    SDL_DestroySurface(image);
    fs::rename(tmp,dest);
    return dest.string();
}
}

string artwork_match(const fs::path &dir,const Game &g) {
    if(dir.empty() || !fs::is_directory(dir)) return {};
    auto stem=normalized(fs::path(g.path).stem().string());
    string title=normalized(g.title),code=normalized(g.code),found,crc;
    int best=10;
    std::error_code error;
    fs::recursive_directory_iterator it(dir,fs::directory_options::skip_permission_denied,error);
    for(;!error && it!=fs::recursive_directory_iterator();it.increment(error)) {
        auto path=it->path();
        if(it->is_directory(error)) {
            auto name=lower(path.filename().string());
            if(name.find("logo")!=string::npos || name.find("screenshot")!=string::npos || name=="named_snaps")
                it.disable_recursion_pending();
            continue;
        }
        auto ext=lower(path.extension().string());
        if(ext!=".jpg" && ext!=".png" && ext!=".jpeg") continue;
        auto name=path.stem().string();
        name=normalized(name.substr(0,name.find("__cocoon_")));
        int rank=10;
        if(name==stem) rank=0;
        else if(name==title) rank=1;
        else if(!code.empty() && name==code) rank=2;
        else if(name.size()==8) {
            if(crc.empty()) crc=g.checksum();
            if(name==crc) rank=3;
        }
        if(rank<best) {found=path.string();best=rank;}
        if(!best) break;
    }
    return found;
}

Entries Job::run(std::atomic_bool &cancel) {
    static const auto init=curl_global_init(CURL_GLOBAL_DEFAULT);
    if(init!=CURLE_OK) throw std::runtime_error("HTTP unavailable");
#ifdef GBADUO_SLANG
    if(kind=="catalog") return shader_catalog(dir/"shaders",cancel,query=="refresh");
    if(kind=="downloadShader") {
        shader_download(dir/"shaders",key,query,cancel);
        return {{query,key}};
    }
#endif
    if(kind=="packCatalog") {
        try {
            auto data=get("https://raw.githubusercontent.com/khumam/gba-duo-companions/refs/heads/main/companions.json",cancel);
            packs::catalog(data);
            if(!cancel) writeFile(dir/"companions.json",data);
        } catch(...) {
            if(!cancel && query=="background") writeFile(dir/"catalog.retry","");
            throw;
        }
        return {};
    }
    if(kind=="webPack" || kind=="packPreview") {
        if(query.rfind("https://",0)!=0) throw std::runtime_error("Invalid pack URL");
        auto data=get(query,cancel,"",8*1024*1024);
        if(cancel) throw std::runtime_error("Cancelled");
        if(kind=="webPack") {
            if(!key.empty() && packs::digest(data)!=lower(key)) throw std::runtime_error("Pack checksum mismatch");
            return {{id,std::move(data)}};
        }
        auto folder=dir/"overview";
        if(fs::is_symlink(folder))throw std::runtime_error("Unsafe preview folder");
        fs::create_directories(folder);
        auto path=folder/packs::digest(query);
        auto tmp=path.string()+".new";
        writeFile(tmp,data);
        auto image=read_cover(tmp);
        if(!image) {fs::remove(tmp);throw std::runtime_error("Invalid preview");}
        SDL_DestroySurface(image);
        fs::rename(tmp,path);
        return {};
    }
    if(kind=="updates" || kind=="installUpdate" || kind=="autoUpdate") {
        auto asset=release::select(get("https://api.github.com/repos/khumam/gba-duo/releases/latest",cancel));
        auto image=release::runningImage();
        if(kind=="updates")return {{asset.tag,asset.sha256,asset.available() && !image.empty()}};
        if(!asset.available() || image.empty()){
            if(kind=="autoUpdate")return {};
            throw std::runtime_error("No compatible AppImage update");
        }
        if(kind=="installUpdate" && query!=asset.sha256)throw std::runtime_error("Release changed. Check again.");
        auto bytes=get(asset.url,cancel,"",128*1024*1024);
        if(cancel)return {};
        release::replaceImage(image,bytes,asset.sha256);
        return {{"Installed "+asset.tag+". Restart GBADuo to use it.",""}};
    }
    if(kind=="testKey" || kind=="find" || kind=="grids")
        return grids(kind=="testKey"?"zelda":query,kind!="grids",key,cancel);
    if(kind=="preview") return {{"",download(dir,"preview",query,cancel)}};
    if(kind=="scrape") {
        Entries matches;
        for(auto &game:games) {
            if(cancel) throw std::runtime_error("Cancelled");
            auto hit=artwork_match(query,game);
            if(hit.empty() && !key.empty()) {
                auto found=grids(game.title,true,key,cancel);
                if(found.empty() && game.title.find(':')!=string::npos)
                    found=grids(game.title.substr(0,game.title.find(':')),true,key,cancel);
                if(!found.empty()) {
                    auto choices=grids(found.front().value,false,key,cancel);
                    if(!choices.empty()) hit=download(dir,game.checksum(),choices.front().value,cancel);
                }
            }
            if(!hit.empty()) matches.push_back({game.path,hit});
        }
        return matches;
    }
    auto cache=dir/"catalog"/lower(platform);
    fs::create_directories(cache);
    auto root=cheats+lower(platform)+"/";
    if(kind=="downloadCodes") {
        if(query.size()<5 || query.size()>255 || lower(query.substr(query.size()-4))!=".cht" || query.find_first_of("/\\\r\n")!=string::npos) throw std::runtime_error("Invalid file");
        auto file=cache/(std::to_string(crc32(0,reinterpret_cast<const Bytef*>(query.data()),query.size()))+".cht");
        return parse_codes(cached(file,root+escaped(query),cancel),platform=="GBA");
    }
    auto index=cached(cache/"index.json",root+"index.json",cancel);
    if(index.compare(0,3,"\xef\xbb\xbf")==0) index.erase(0,3);
    auto obj=parse(index);
    auto entries=json_object_object_get(obj.get(),"entries");
    if(field(obj.get(),"schemaVersion")!="1" || field(obj.get(),"platform")!=lower(platform) ||
       !json_object_is_type(entries,json_type_array) || json_object_array_length(entries)>10000)
        throw std::runtime_error("Invalid cheat index");
    Entries result;
    for(size_t i=0;i<json_object_array_length(entries);++i) {
        auto row=json_object_array_get_idx(entries,i);
        auto name=field(row,"romName");
        if(name.empty()) name=field(row,"title");
        if(!query.empty() && normalized(name).find(normalized(query))==string::npos) continue;
        auto format=field(row,"format");
        if(!format.empty()) name+=" - "+format;
        auto checksums=json_object_object_get(row,"crc32s");
        bool match=false;
        if(json_object_is_type(checksums,json_type_array)) for(size_t n=0;n<json_object_array_length(checksums);++n) {
            auto digest=json_object_get_string(json_object_array_get_idx(checksums,n));
            if(digest && lower(digest)==id) match=true;
        }
        result.push_back({name+(match?" - ROM match":""),field(row,"file"),match});
    }
    std::stable_partition(result.begin(),result.end(),[](auto &e){return e.enabled;});
    return result;
}

void Settings::runJob(const string &kind,const Shelf &s,string query) {
    Job job{kind,prefs.get("apiKey"),id.empty()?"":s.current().platform,query,id,prefs.dir,{}};
    if(kind=="webPack") {
        auto &d=browser.download;
        if(d.background.valid()) throw std::runtime_error("Another pack is downloading");
        d.item=*browser.current();
        d.crc=id;
        d.code=s.current().code;
        d.previous=packs::assigned(prefs.dir,id);
        d.apply=browser.mode!=packs::Browser::Installed && (d.item.exact || d.item.related);
        d.cancel=false;
        job.key=d.item.checksum;
        job.id=d.item.id;
        operation=kind;
        cancel=false;
        task=std::async(std::launch::async,[&d,job=std::move(job)]() mutable {return job.run(d.cancel);});
        return;
    }
    if(kind=="downloadShader") job.key=listing.at(0).value;
    if(kind=="scrape") {
        job.query=prefs.get("art");
        if(job.query.empty() && job.key.empty()) throw std::runtime_error("Set up a provider first");
        for(auto &g:s.games) {
            auto setting=prefs.get("cover:"+g.path);
            if(setting=="-" || prefs.get("picked:"+g.path)=="1" || (!replace && !g.cover.empty())) continue;
            job.games.push_back(g);
        }
    }
    cancel=false;
    operation=kind;
    task=std::async(std::launch::async,[this,job=std::move(job)]() mutable {return job.run(cancel);});
    notice="Loading...  B Cancel";
}

// Install on the library thread, never while an emulator is reading the old pack.
static void finishDownload(Settings &menu,Shelf &s,const Entries &rows,bool background) {
    auto &b=menu.browser;
    const auto &d=b.download;
    const auto &item=d.item;
    auto dir=menu.prefs.dir;
    if(d.cancel)return;
    if(rows.at(0).name!=item.id)throw std::runtime_error("Pack selection changed");
    auto path=dir/("download-"+std::to_string(SDL_GetPerformanceCounter())+".zip");
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove(path,ec);fs::remove(path.string()+".part",ec);}
    } cleanup{path};
    writeFile(path,rows.front().value);
    auto target=dir/"packs"/item.id;
    if(background && fs::exists(target) && packs::Pack(target).version!=item.local)
        throw std::runtime_error("Local pack changed during download");
    auto pack=packs::install(dir,path,item.id,item.version);
    b.attempted.erase(item.id);
    b.images.erase(item.id);
    s.refreshPacks();
    bool apply=d.apply && packs::assigned(dir,d.crc)==d.previous;
    if(apply) {
        if(item.related && pack.writes && !item.writes)throw std::runtime_error("Pack can modify memory. Review before applying.");
        if(!pack.matches(d.code,std::stoul(d.crc,nullptr,16),-1,nullptr,item.related))
            throw std::runtime_error("Installed, but this pack does not match this ROM");
        if(pack.writes && menu.prefs.index("hardcore",2))throw std::runtime_error("Blocked by Hardcore mode");
        packs::assign(dir,d.crc,item.id,item.related?pack.fingerprint():"");
        mirror_saves(dir.c_str(),std::stoul(d.crc,nullptr,16),nullptr,true);
        if(!background) menu.open=false;
    }
    if(menu.open && menu.page=="pack" && b.mode==packs::Browser::Closed && menu.dialog=="Companion pack"){
        menu.showPacks(s);
    }else if(menu.open && menu.page=="pack" && b.mode!=packs::Browser::Closed){
        string keep=b.current()?b.current()->id:"";
        b.rebuild(s,menu.id,b.mode,keep);
    }
    auto message="Installed "+pack.name;
    if(menu.open) menu.notice=message;
    else s.message=message;
}

bool Settings::poll(Shelf &s) {
    bool changed=browser.poll();
    auto &background=browser.download.background;
    bool busyPicker=open && page=="pack" && ((!items.empty() && dialog!="Companion pack") || task.valid());
    if(background.valid() && !busyPicker &&
       background.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try {finishDownload(*this,s,background.get(),true);}
        catch(const std::exception &e){if(open)notice=e.what();else s.message=e.what();}
        changed=true;
    }
    if(browser.updates.valid() && browser.updates.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try {
            browser.updates.get();
            s.refreshPacks();
            if(!open && s.filter==6)s.refresh(s.visible.empty()?"":string(s.current().path));
            changed=true;
        }catch(const std::exception &){browser.offline=true;}
    }
    if(!task.valid() || task.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return changed;
    try {
        auto rows=task.get();
        notice.clear();
        if(cancel) return true;
        if(operation=="packCatalog") {
            s.refreshPacks();
            auto &b=browser;
            string keep=b.current()?b.current()->id:"";
            b.offline=false;
            b.rebuild(s,id,b.mode,keep);
        } else if(operation=="webPack") {
            finishDownload(*this,s,rows,false);
        } else if(operation=="catalog") {
            if(rows.empty()) throw std::runtime_error("No presets found");
            listing=std::move(rows);
            if(page=="catalog") {cursor=0;rebuild(s);}
            else push("catalog",s);
        } else if(operation=="downloadShader") {
            auto key=id.empty()?string("shader"):id+".shader";
            prefs.set(key,rows.at(0).value+"/"+rows.at(0).name);
            while(page.rfind("catalog",0)==0) pop(s);
            pop(s);
        } else if(operation=="login") {
            prefs.update({{"raUser",rows.at(0).name},{"raName",rows.at(1).name},
                          {"raScore",rows.at(1).value},{"raToken",rows.at(0).value}});
            cursor=0;
            rebuild(s);
        } else if(operation=="testKey") notice="Key works";
        else if(operation=="updates") {
            auto &release=rows.at(0);
            if(release.enabled) {
                results=std::move(rows);
                confirm("Install "+results.front().name+"?","Update AppImage");
            }else notice="Latest release: "+release.name+(release.value.empty()?" · No newer AppImage":" · Use the AppImage to update");
        } else if(operation=="installUpdate" && !rows.empty())notice=rows.front().name;
        else if(operation=="downloadCodes") {
            codes=std::move(rows); pop(s); push("codes",s);
        } else if(operation=="preview") {
            pending=rows.at(0).value;
            choose("Use this cover?",{"Cancel","Use cover"},1);
        } else if(operation=="scrape") {
            std::map<string,string> changes;
            for(auto &row:rows) changes["cover:"+row.name]=row.value;
            prefs.update(changes);
            covers(s);

            rebuild(s);
            notice=std::to_string(rows.size())+" covers saved";
        } else {
            if(rows.empty()) { notice="No results"; return true; }
            if(page=="database" || page=="find" || page=="grids") pop(s);
            results=std::move(rows);
            push(operation,s);
        }
    } catch(const std::exception &e) {
        notice=cancel?"":e.what();
        if(operation=="packCatalog") {
            browser.offline=true;
            browser.status=browser.failed?"Offline":"Offline · Saved packs";
        }
    }
    return true;
}

string Settings::alphabet() const {
    return controllerAlphabet(upper);
}

bool Settings::textInput(const SDL_Event &e,Shelf &s) {
    if(editing.empty()) return false;
    if(e.type==SDL_EVENT_TEXT_INPUT && draft.size()<240) {
        draft+=e.text.text;
        if(draft.size()>240) draft.resize(240);
    }
    bool erase=false;
    if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        auto button=e.gbutton.button;
        if(button>=SDL_GAMEPAD_BUTTON_DPAD_UP && button<=SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            int delta=button==SDL_GAMEPAD_BUTTON_DPAD_UP?-10:button==SDL_GAMEPAD_BUTTON_DPAD_DOWN?10:
                      button==SDL_GAMEPAD_BUTTON_DPAD_LEFT?-1:1;
            keyboardIndex=keyboardIndex<0?0:(keyboardIndex+delta+50)%50;
        }
        if(button==SDL_GAMEPAD_BUTTON_NORTH) upper=!upper;
        if(button==SDL_GAMEPAD_BUTTON_WEST) erase=true;
        if(button==SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && draft.size()<240) draft+=' ';
        if(button==SDL_GAMEPAD_BUTTON_SOUTH && keyboardIndex>=0) {
            if(draft.size()<240) draft+=alphabet().at(keyboardIndex);
            return true;
        }
    }
    bool confirm=(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_RETURN) ||
                 (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button==SDL_GAMEPAD_BUTTON_SOUTH || e.gbutton.button==SDL_GAMEPAD_BUTTON_START));
    bool back=(e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_ESCAPE) ||
              (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button==SDL_GAMEPAD_BUTTON_EAST);
    if((erase || (e.type==SDL_EVENT_KEY_DOWN && e.key.key==SDLK_BACKSPACE)) && !draft.empty()) {
        auto i=draft.size()-1;
        while(i && (draft[i]&192)==128) --i;
        draft.resize(i);
    }
    if(!back&&!confirm) return true;
    if(auto window=SDL_GetKeyboardFocus()) SDL_StopTextInput(window);
    try {
        if(confirm) {
            if(editing=="editKey") {
                if(!std::regex_match(draft,std::regex("[A-Za-z0-9_-]{8,128}"))) throw std::runtime_error("Invalid API key");
                prefs.set("apiKey",draft);
                rebuild(s);
            } else if(editing=="searchCodes") {
                search=draft;
                cursor=0;
                rebuild(s);
            } else if(editing=="username" || editing=="password") {
                if(editing=="username") username=draft;
                else password=draft;
                rebuild(s);
                cursor=editing=="username"?1:2;
            } else runJob(page=="database"?"database":"find",s,draft);
        }
    } catch(const std::exception &err) {notice=err.what();}
    draft.clear(); editing.clear(); keyboardIndex=-1;
    return true;
}
