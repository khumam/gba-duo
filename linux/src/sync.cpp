#include "settings.h"
#include "rom_archive.h"
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <algorithm>
#include <json-c/json.h>
#include <memory>
#include <unistd.h>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <sys/file.h>
#include <fcntl.h>
#include <chrono>

namespace {
string digest(const fs::path &path) {
    if (fs::is_symlink(path)) throw std::runtime_error("Save path is a symbolic link");
    if (!fs::exists(path)) return {};
    if (!fs::is_regular_file(path) || fs::file_size(path)>64*1024*1024)
        throw std::runtime_error("Invalid save file");
    return std::to_string(fs::file_size(path))+"-"+game_id(path);
}

string lower(string value) {
    for(auto &c:value) c=std::tolower((unsigned char)c);
    return value;
}
void directory(const fs::path &path) {
    if(fs::is_symlink(path)) throw std::runtime_error("Unsafe save directory");
    fs::create_directory(path);
}
fs::path game_folder(const fs::path &root,const string &id,const string &rom) {
    fs::path name=fs::path(rom).filename();
    auto platform=lower(name.extension().string());
    if(platform!=".gba" && platform!=".gbc" && platform!=".gb") return {};
    auto parent=root/platform.substr(1);
    directory(parent);
    string tag=id;
    for(auto &c:tag) c=std::toupper((unsigned char)c);
    for(auto &entry:fs::directory_iterator(parent)) {
        auto title=entry.path().filename().string();
        if(title.size()>=10 && title.substr(title.size()-9)==tag+"]" &&
           (title[title.size()-10]=='[' || title[title.size()-10]=='-') &&
           !entry.is_symlink() && entry.is_directory()) return entry.path();
    }
    auto title=name.stem().string();
    for(auto &c:title) if((unsigned char)c<32 || string(":*?<>|").find(c)!=string::npos) c='_';
    if(title.size()>200) title="Game";
    auto folder=parent/(title+" ["+tag+"]");
    directory(folder);
    return folder;
}

// The sync record tracks only the selection. Consent belongs to this device.
string selection(const fs::path &path) {
    if(fs::is_symlink(path)) throw std::runtime_error("Unsafe pack assignment");
    if(!fs::exists(path)) return {};
    if(fs::is_regular_file(path) && fs::file_size(path)<=4096) {
        std::unique_ptr<json_object,decltype(&json_object_put)> doc(json_object_from_file(path.c_str()),json_object_put);
        json_object *field=nullptr;
        if(doc && json_object_object_get_ex(doc.get(),"packId",&field) && json_object_is_type(field,json_type_string)) {
            string id(json_object_get_string(field),json_object_get_string_len(field));
            if(!id.empty() && id.size()<=64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")==string::npos)
                return id;
        }
    }
    throw std::runtime_error("Invalid pack assignment");
}

void save_selection(const fs::path &path,const string &id) {
    if(id.empty()) { fs::remove(path);return; }
    string tmp=path.string()+".XXXXXX";
    string data="{\"packId\":\""+id+"\"}";
    int fd=mkstemp(tmp.data());
    if(fd<0) throw std::runtime_error("Cannot create pack assignment");
    bool ok=write(fd,data.data(),data.size())==ssize_t(data.size());
    if(close(fd) || !ok || rename(tmp.c_str(),path.c_str())) {
        unlink(tmp.c_str());
        throw std::runtime_error("Cannot sync pack assignment");
    }
}

void sync_selection(const fs::path &a,const fs::path &b,string &base,bool outgoing) {
    string left=selection(a),right=selection(b);
    if(left==right) { base=left;return; }
    bool conflict=left!=base && right!=base && !left.empty() && !right.empty();
    bool pull=left==base || (right!=base && (left.empty() ||
        (conflict && !outgoing && fs::last_write_time(b)>fs::last_write_time(a))));
    if(outgoing && pull)return;
    if(conflict)save_selection(b.string()+".conflict-"+std::to_string(SDL_GetPerformanceCounter()),pull?left:right);
    save_selection(pull?a:b,pull?right:left);
    base=pull?right:left;
}

void reconcile(const fs::path &local,const fs::path &remote,const string &id,bool outgoing=false) {
    // A previous session can still be finishing a slow SD write after its timeout.
    struct SyncLock {
        int fd;
        ~SyncLock(){if(fd>=0)close(fd);}
    } lock{open((local/(id+".sync-lock")).c_str(),O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600)};
    if(lock.fd<0 || flock(lock.fd,LOCK_EX|LOCK_NB))throw std::runtime_error("Save sync busy");
    if (!fs::is_directory(remote) || fs::equivalent(local,remote))
        throw std::runtime_error("Save folder unavailable");
    string rom;
    std::ifstream(local/(id+".game"))>>std::quoted(rom);
    auto folder=game_folder(remote,id,rom);
    if(!folder.empty()) {
        directory(folder/"states");
        if(!outgoing && !fs::exists(local/(id+".sav")) && !fs::exists(folder/"game.sav") && !fs::exists(remote/(id+".sav"))) {
            auto loose=lower(fs::path(rom).stem().string()+".sav");
            for(auto &parent:{remote,folder.parent_path()}) {
                for(auto &entry:fs::directory_iterator(parent)) {
                    if(lower(entry.path().filename().string())==loose && !entry.is_symlink() &&
                       entry.is_regular_file() && entry.file_size()>0 && entry.file_size()<=1024*1024) {
                        sync_file(entry.path(),local/(id+".sav"),false);
                        break;
                    }
                }
                if(fs::exists(local/(id+".sav"))) break;
            }
        }
    }
    auto record=local/(id+".sync");
    std::ifstream in(record);
    string root,key,value;
    std::map<string,string> base;
    if ((in>>std::quoted(root)) && root==remote.string())
        while (in>>key>>value) base[key]=value;
    // An offline import must not be undone by an old auto state on reconnect.
    auto pending=local/(id+".import");
    string mirror;
    bool imported=(std::ifstream(pending)>>std::quoted(mirror)) && mirror==remote.string() &&
        !digest(local/(id+".sav")).empty();
    if(imported && folder.empty())return;
    if(imported) {
        sync_file(local/(id+".sav"),folder/"game.sav",true);
    }
    std::vector<string> types={"sav","quick"};
    for(int slot=2;slot<=9;++slot) types.push_back("slot"+std::to_string(slot));
    for (auto &type:types) {
        auto name=id+"."+type;
        auto a=local/name,b=remote/name;
        if(!folder.empty()) {
            auto legacy=b;
            b=type=="sav"?folder/"game.sav":folder/"states"/((type=="quick"?"slot1":type)+".ss");
            if(!fs::exists(b) && !digest(legacy).empty()) sync_file(legacy,b,false);
        }
        string left=digest(a),right=digest(b);
        if (left==right) { base[type]=left; continue; }
        bool conflict=!left.empty() && !right.empty() && left!=base[type] && right!=base[type];
        bool pull=left.empty() || (!right.empty() && (left==base[type] ||
            (conflict && !outgoing && fs::last_write_time(b)>fs::last_write_time(a))));
        if(outgoing && pull) continue;
        if(conflict) {
            auto backup=b.string()+".conflict-"+std::to_string(SDL_GetPerformanceCounter());
            // OUT always keeps the live session. BOTH uses the newest copy.
            fs::copy_file(pull?a:b,backup);
            if(digest(backup)!=(pull?left:right)) throw std::runtime_error("Conflict backup verification failed");
            SDL_Log("Save conflict archived at %s",backup.c_str());
            // An exit-time conflict must remain visible on the next launch.
            int notice=open((local/(id+".sync-conflict")).c_str(),O_CREAT|O_WRONLY|O_NOFOLLOW|O_CLOEXEC,0600);
            if(notice>=0)close(notice);
        }
        sync_file(pull?b:a,pull?a:b,false);
        base[type]=pull?right:left;
    }
    if(!folder.empty()) {
        try { sync_selection(local/(id+".pack"),folder/"pack.json",base["pack"],outgoing); }
        catch(const std::exception &e) { SDL_Log("Pack sync: %s",e.what()); }
    }
    auto tmp=record.string()+".tmp";
    std::ofstream out(tmp);
    out<<std::quoted(remote.string())<<'\n';
    for(auto &[type,sum]:base) if (!sum.empty()) out<<type<<" "<<sum<<'\n';
    out.close();
    if(!out) throw std::runtime_error("Cannot save sync record");
    fs::rename(tmp,record);
    if(imported)fs::remove(pending);
}
}

bool import_game_save(const fs::path &file,const fs::path &dir,const string &id,const fs::path &remote) {
    import_save(file,dir/(id+".sav"));
    auto pending=dir/(id+".import");
    if(remote.empty()) { fs::remove(pending);return true; }
    if(fs::is_symlink(pending)) throw std::runtime_error("Unsafe import path");
    std::ofstream out(pending);
    out<<std::quoted(remote.string());
    out.close();
    if(!out)throw std::runtime_error("Cannot record imported save");
    try { reconcile(dir,remote,id,true); }
    catch(const std::exception &e) { SDL_Log("Save imported offline: %s",e.what());return false; }
    return !fs::exists(pending);
}

void sync_library(const fs::path &dir,const fs::path &remote) {
    std::set<string> ids;
    for (auto &root:{dir,remote}) {
        for (auto &entry:fs::directory_iterator(root)) {
            auto name=entry.path().stem().string();
            if(name.size()==8 && name.find_first_not_of("0123456789abcdef")==string::npos)
                ids.insert(name);
        }
    }
    for(auto &id:ids) reconcile(dir,remote,id);
}

// Retain the old Android files as a backup. Record individually consumed
// inputs, so a later explicit unassignment cannot resurrect a previous pack.
void migrate_legacy(const fs::path &dir, const string &id, const fs::path &rom) try {
    if (id.size() != 8 || id.find_first_not_of("0123456789abcdef") != string::npos) return;
    auto name = roms::archived(rom) ? roms::unpack(rom, true).filename.filename() : rom.filename();
    auto marker = dir / (id + ".migrated");
    if (fs::is_symlink(marker)) return;
    std::set<string> done;
    std::ifstream input(marker);
    string key;
    while (input >> key)
        done.insert(key);
    auto mark = [&](const string &key) {
        std::ofstream out(marker, std::ios::app);
        if (!(out << key << std::endl)) throw std::runtime_error("Cannot record legacy migration");
        done.insert(key);
    };
    auto copy = [&](const fs::path &src, const string &suffix) {
        if (done.count(suffix) || fs::is_symlink(src) || !fs::is_regular_file(src)) return;
        auto dst = dir / (id + "." + suffix);
        if (fs::is_symlink(dst)) return;
        if (!fs::exists(dst)) {
            auto size = fs::file_size(src);
            if (!size || size > 64 * 1024 * 1024) return;
            auto tmp = dir / (id + ".legacy-" + std::to_string(SDL_GetPerformanceCounter()));
            fs::copy_file(src, tmp);
            try {
                if (digest(src) != digest(tmp)) throw std::runtime_error("Legacy save verification failed");
                // Atomic no-replace on the local filesystem.
                if (link(tmp.c_str(), dst.c_str()) != 0 && errno != EEXIST) {
                    if (!fs::copy_file(tmp, dst, fs::copy_options::skip_existing) && !fs::exists(dst))
                        throw std::runtime_error("Cannot import legacy save");
                }
            } catch (...) {
                fs::remove(tmp);
                throw;
            }
            fs::remove(tmp);
        }
        if (fs::is_regular_file(dst)) mark(suffix);
    };
    if (!fs::is_symlink(dir / "saves")) copy(dir / "saves" / (name.stem().string() + ".sav"), "sav");
    auto states = dir / "states" / id;
    if (!fs::is_symlink(dir / "states") && !fs::is_symlink(states) && fs::is_directory(states)) {
        for (int n = 1; n <= 9; ++n) {
            string slot = "slot" + std::to_string(n);
            copy(states / (slot + ".ss"), n == 1 ? "quick" : slot);
        }
        copy(states / "auto.ss", "auto");
        copy(states / "before-pack-write.ss", "before-pack");
    }
    auto legacy = dir / "pack_assignments.json";
    if (!done.count("pack") && !fs::is_symlink(legacy) && fs::is_regular_file(legacy) &&
        fs::file_size(legacy) <= 4 * 1024 * 1024) {
        std::unique_ptr<json_object, decltype(&json_object_put)> doc(json_object_from_file(legacy.c_str()),
                                                                     json_object_put);
        json_object *field = nullptr;
        if (doc && json_object_object_get_ex(doc.get(), name.c_str(), &field) &&
            json_object_is_type(field, json_type_string)) {
            string pack(json_object_get_string(field), json_object_get_string_len(field));
            if (!pack.empty() && pack.size() <= 64 &&
                pack.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == string::npos) {
                auto dst = dir / (id + ".pack");
                if (!fs::is_symlink(dst) && !fs::exists(dst)) save_selection(dst, pack);
                if (fs::is_regular_file(dst)) mark("pack");
            }
        }
    }
} catch (const std::exception &e) {
    SDL_Log("Legacy data: %s", e.what());
}

bool mirror_saves(const char *dir,Uint32 crc,const char *rom,bool outgoing) {
    try {

        char id[9];
        SDL_snprintf(id,sizeof id,"%08x",crc);
        if(rom) {
            auto name=roms::archived(rom)?roms::unpack(rom,true).filename:fs::path(rom);
            auto path=fs::path(dir)/(string(id)+".game");
            if(fs::is_symlink(path))throw std::runtime_error("Unsafe game metadata");
            std::ofstream metadata(path);
            metadata<<std::quoted(name.filename().string());
        }
        auto path=Preferences(dir).get("mirror");
        if (!path.empty()) reconcile(dir, path, id, outgoing);
        return true;
    } catch (const std::exception &e) {
        SDL_Log("Save sync: %s", e.what());
        return false;
    }
}

// The worker owns no emulator objects. A request during an active copy schedules
// one more pass, even if the first pass failed because the source was changing.
struct MirrorState {
    fs::path dir, save;
    Uint32 crc;
    unsigned frames = 0, noticeTicks = 0;
    using Stamp = std::pair<uintmax_t, fs::file_time_type>;
    Stamp stamp;
    std::mutex lock;
    std::condition_variable wake;
    bool pending = false, closing = false, finished = false;
    std::atomic_bool failed{false};
    bool warned = false;

    Stamp current() const {
        std::error_code ec;
        auto size = fs::file_size(save, ec);
        if (ec) return {};
        auto modified = fs::last_write_time(save, ec);
        return ec ? Stamp{} : Stamp{size, modified};
    }
    void run() {
        std::unique_lock<std::mutex> guard(lock);
        for (;;) {
            wake.wait(guard, [&] { return pending || closing; });
            bool final = closing;
            pending = false;
            guard.unlock();
            if (!mirror_saves(dir.c_str(), crc, nullptr, true)) failed = true;
            guard.lock();
            if (final) break;
        }
        finished = true;
        wake.notify_all();
    }
};

struct SaveMirror {
    std::shared_ptr<MirrorState> state = std::make_shared<MirrorState>();
    std::thread worker;
};

SaveMirror *mirror_start(const char *dir, Uint32 crc, const char *rom) try {
    char key[9];
    SDL_snprintf(key,sizeof key,"%08x",crc);
    migrate_legacy(dir,key,rom);
    bool ok = mirror_saves(dir, crc, rom, false);
    if (Preferences(dir).get("mirror").empty()) return nullptr;
    auto session = std::make_unique<SaveMirror>();
    auto m = session->state;
    char name[16];
    SDL_snprintf(name, sizeof name, "%08x.sav", crc);
    m->dir = dir;
    m->crc = crc;
    m->save = m->dir / name;
    m->stamp = m->current();
    m->failed = !ok;
    session->worker = std::thread([m] { m->run(); });
    return session.release();
} catch (const std::exception &e) {
    SDL_Log("Cannot start save mirror: %s", e.what());
    return nullptr;
}

void mirror_request(SaveMirror *session) {
    if (!session) return;
    auto m = session->state.get();
    std::lock_guard<std::mutex> guard(m->lock);
    m->pending = true;
    m->wake.notify_one();
}
void mirror_frame(SaveMirror *session) {
    if (!session) return;
    auto m = session->state.get();
    if (++m->frames < 180) return;
    m->frames = 0;
    auto stamp = m->current();
    if (stamp == m->stamp) return;
    m->stamp = stamp;
    mirror_request(session);
}
bool mirror_conflict(SaveMirror *session) {
    if(!session || ++session->state->noticeTicks % 60 != 1)return false;
    auto &m=*session->state;
    char name[32];
    SDL_snprintf(name,sizeof name,"%08x.sync-conflict",m.crc);
    return unlink((m.dir/name).c_str())==0;
}

bool mirror_warning(SaveMirror *session) {
    if (!session) return false;
    auto m = session->state.get();
    if (m->warned || !m->failed) return false;
    m->warned = true;
    return true;
}
void mirror_finish(SaveMirror *session) {
    if (!session) return;
    auto m = session->state;
    std::unique_lock<std::mutex> guard(m->lock);
    m->closing = true;
    m->wake.notify_one();
    bool done = m->wake.wait_for(guard, std::chrono::seconds(3), [&] { return m->finished; });
    guard.unlock();
    if (done)
        session->worker.join();
    else
        session->worker.detach();
    delete session;
}
