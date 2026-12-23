#pragma once
#include "settings.h"
#include <json-c/json.h>
#include <memory>

namespace packs {
using Obj=json_object *;
using Json=std::shared_ptr<json_object>;
inline Json own(Obj obj) {return Json(obj,json_object_put);}
inline Obj get(Obj obj,const char *key) {return json_object_object_get(obj,key);}
inline int count(Obj obj) {return json_object_is_type(obj,json_type_array)?int(json_object_array_length(obj)):0;}
inline Obj at(Obj obj,int i) {return i>=0 && i<count(obj)?json_object_array_get_idx(obj,i):nullptr;}
inline string str(Obj obj,const string &fallback={}) {auto s=json_object_get_string(obj);return s?s:fallback;}
inline string field(Obj obj,const char *key,const string &fallback={}) {return str(get(obj,key),fallback);}
inline int number(Obj obj,const char *key,int fallback=0) {auto v=get(obj,key);return v?json_object_get_int(v):fallback;}
string read(const fs::path &dir,const string &file,size_t limit=1024*1024);
Json parse(const string &data);
uint32_t hex(Obj value);
struct Pack {
    fs::path root;
    Json manifest,layout;
    string id,name,script,gameScript,version;
    std::vector<std::pair<fs::path,string>> stylesheets;
    int hz;
    bool writes;
    explicit Pack(const fs::path &path);
    bool matches(const string &code,Uint32 crc,int version=-1,string *variant=nullptr,bool otherRegion=false) const;
    string fingerprint() const;
};
// Android release whose pack format and sandbox this port implements.
inline constexpr char compatibilityVersion[]="1.0.7";
bool newer(string candidate,string installed);
string digest(const string &bytes);
string assigned(const fs::path &dir,const string &id);
void assign(const fs::path &dir,const string &id,const string &pack,const string &regionFingerprint={});
bool regionApproved(const fs::path &dir,const string &id,const string &fingerprint);
Pack install(const fs::path &dir,const fs::path &source,const string &expected={},const string &version={});
Entries matches(const fs::path &dir,const Game &game,const string &id);
}
