#include <SDL3/SDL.h>
#include "rom_archive.h"
#include "settings.h"
#include <mutex>
#include <map>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>

static string lower(string s) {
    for (auto &c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}

// Match Android's GameTitle and RomHeader without opening an emulator.
Game Shelf::describe(const fs::path &file) {
    unsigned char h[0x150] = {};
    fs::path nameInArchive=file;
    size_t length=0;
    if(roms::archived(file)){
        auto entry=roms::unpack(file,true);
        nameInArchive=entry.filename;
        std::copy(entry.bytes.begin(),entry.bytes.end(),h);
        length=entry.bytes.size();
    }else{
        std::ifstream input(file,std::ios::binary);
        input.read(reinterpret_cast<char *>(h), sizeof h);
        length=input.gcount();
    }
    auto ascii = [&](int offset, int count) {
        string s;
        for (int i = offset; i < offset + count && h[i]; ++i)
            if (h[i] >= 32 && h[i] <= 126) s += h[i];
        return s;
    };
    string platform = lower(nameInArchive.extension().string()).substr(1);
    if (h[0x104] == 0xce && h[0x105] == 0xed &&
        h[0x106] == 0x66 && h[0x107] == 0x66)
        platform = h[0x143] == 0x80 || h[0x143] == 0xc0 ? "gbc" : "gb";
    else if (h[0xb2] == 0x96) platform = "gba";
    for (auto &c : platform) c -= 'a' - 'A';
    bool gba = platform == "GBA", maker = h[0x14b] == 0x33;
    string code = ascii(0xac, 4);
    if (!gba) {
        string id = maker ? ascii(0x13f, 4) : "";
        id.resize(4, '?');
        code = length < sizeof h ? "" : (h[0x143] == 0xc0 ? "CGB-" : "DMG-") + id;
    }
    static const std::regex tags(R"(\s*[(\[][^)\]]*[)\]])"), spaces("[_[:space:]]+");
    static const std::regex article("^(.+), (The|A|An)$", std::regex::icase);
    string name = std::regex_replace(std::regex_replace(nameInArchive.stem().string(), tags, ""), spaces, " ");
    string title;
    size_t start = 0;
    int parts = 0;
    while (start < name.size()) {
        auto end = name.find(" - ", start);
        string part = name.substr(start, end - start);
        if (!part.empty() && part.front() == ' ') part.erase(0, 1);
        if (!part.empty() && part.back() == ' ') part.pop_back();
        if (!part.empty()) {
            if (parts) title += parts == 1 ? ": " : " - ";
            ++parts;
            title += std::regex_replace(part, article, "$2 $1");
        }
        if (end == string::npos) break;
        start = end + 3;
    }
    if (title.empty()) title = gba ? ascii(0xa0, 12) : ascii(0x134, maker ? 11 : 15);
    if (title.empty()) title = file.filename().string();
    return {file.string(), title, platform, code};
}

// Only library ROMs use this index. Saves and conflict copies always get a fresh digest.
class RomIndex {
    struct Entry {
        uintmax_t size = 0;
        int64_t modified = 0;
        string title, platform, code, crc;
        bool empty = false;
    };
    std::map<string, Entry> files;
    fs::path path;
    std::mutex mutex;
    bool dirty = false;

    Entry &current(const fs::path &file) {
        auto size = fs::file_size(file);
        auto modified = fs::last_write_time(file).time_since_epoch().count();
        auto &e = files[file.string()];
        if (e.size != size || e.modified != modified) {
            e = {};
            e.size = size;
            e.modified = modified;
            dirty = true;
        }
        return e;
    }
    void flush() {
        if (!dirty) return;
        auto tmp = path.string() + ".tmp-" + std::to_string(SDL_GetPerformanceCounter());
        std::error_code ec;
        if (fs::is_symlink(tmp, ec)) return;
        std::ofstream out(tmp);
        for (auto &[key, e] : files)
            out << std::quoted(key) << ' ' << e.size << ' ' << e.modified << ' ' << e.empty << ' '
                << std::quoted(e.title) << ' ' << std::quoted(e.platform) << ' ' << std::quoted(e.code) << ' '
                << std::quoted(e.crc) << '\n';
        out.close();
        if (out) fs::rename(tmp, path, ec);
        if (out && !ec)
            dirty = false;
        else
            fs::remove(tmp, ec);
    }

  public:
    explicit RomIndex(const fs::path &root) : path(root / "rom-index-v1") {
        std::ifstream in(path);
        string key;
        Entry e;
        while (in >> std::quoted(key) >> e.size >> e.modified >> e.empty >> std::quoted(e.title) >>
               std::quoted(e.platform) >> std::quoted(e.code) >> std::quoted(e.crc)) {
            if (!e.crc.empty() &&
                (e.crc.size() != 8 || e.crc.find_first_not_of("0123456789abcdef") != string::npos))
                e.crc.clear();
            files[key] = e;
        }
    }
    bool header(const fs::path &file, Game &game) {
        std::lock_guard<std::mutex> lock(mutex);
        auto &e = current(file);
        if (e.empty) return false;
        if (e.platform.empty()) {
            try {
                game = Shelf::describe(file);
                e.title = game.title;
                e.platform = game.platform;
                e.code = game.code;
            } catch (const roms::NoRom &) {
                e.empty = dirty = true;
                return false;
            }
            dirty = true;
        } else
            game = {file.string(), e.title, e.platform, e.code};
        return true;
    }
    string checksum(const fs::path &file) {
        std::unique_lock<std::mutex> lock(mutex);
        auto &e = current(file);
        if (!e.crc.empty()) return e.crc;
        auto size = e.size;
        auto modified = e.modified;
        lock.unlock();
        auto result = game_id(file);
        lock.lock();
        auto &now = current(file);
        if (now.size != size || now.modified != modified)
            throw std::runtime_error("ROM changed while reading");
        now.crc = result;
        dirty = true;
        flush();
        return result;
    }
    void finish(const std::set<fs::path> &keep) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = files.begin(); it != files.end();) {
            if (keep.count(it->first))
                ++it;
            else {
                it = files.erase(it);
                dirty = true;
            }
        }
        flush();
    }
};

string Game::checksum() const { return index ? index->checksum(path) : game_id(path); }

Shelf::Shelf(const fs::path &dir, const char *root, bool scanFolders) : state(dir / "library-v1") {
    std::ifstream in(state);
    string last, selected, path;
    char type;
    if (in >> split >> filter >> std::quoted(last) >> std::quoted(selected)) {
        while (in >> type >> std::quoted(path)) {
            if (type == 'D' && !path.empty()) extra.emplace_back(path);
            // Older library-v1 files stored absolute paths. Collapse duplicates newest first.
            auto name = fs::path(path).filename().string();
            if (type == 'F') favorites.insert(name);
            if (type == 'R' && recent.size() < 20 && std::find(recent.begin(),recent.end(),name)==recent.end())
                recent.push_back(name);
        }
    }
    if (filter < 0 || filter >= int(std::size(filters))) filter = 0;
    if (!scanFolders) {
        external = true;
        folder = last;
        savedSelection = selected;
        return;
    }
    // Seed the first library only. A user's folder choices take precedence.
    if (!root && last.empty()) {
        if (const char *dirs = SDL_getenv("GBADUO_ROM_DIRS")) {
            std::istringstream paths(dirs);
            while (std::getline(paths, path, ':')) {
                std::error_code ec;
                if (!fs::is_directory(path,ec)) continue;
                if (last.empty()) last = path;
                else if (last != path && std::find(extra.begin(),extra.end(),path)==extra.end())
                    extra.emplace_back(path);
            }
        }
    }
    if (root || !last.empty()) {
        fs::path target = fs::absolute(root ? root : last).lexically_normal();
        if (target != last) { filter = 0; extra.clear(); }
        scan(target, selected);
    }
}

void Shelf::save() {
    auto tmp = state;
    tmp += ".tmp";
    std::ofstream out(tmp);
    out << split << ' ' << filter << ' ' << std::quoted(folder.string()) << ' '
        << std::quoted(visible.empty() ? savedSelection : current().path) << '\n';
    for (auto &p : extra) out << "D " << std::quoted(p.string()) << '\n';
    for (auto &p : favorites) out << "F " << std::quoted(p) << '\n';
    for (auto &p : recent) out << "R " << std::quoted(p) << '\n';
    out.close();
    std::error_code ec;
    if (out) fs::rename(tmp, state, ec);
    if (!out || ec) message = "Cannot save library settings";
}

void Shelf::scan(const fs::path &root, const string &keep) {
    folder = root;
    if(!index)index=std::make_shared<RomIndex>(state.parent_path());
    games.clear();
    std::set<fs::path> seen;
    auto collect=[&](const fs::path &dir) {
        std::error_code ec;
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            auto file = it->path();
            if (file.filename().string().front() == '.') {
                it.disable_recursion_pending();
                continue;
            }
            auto ext = lower(file.extension().string());
            std::error_code err;
            if ((ext == ".gba" || ext == ".gbc" || ext == ".gb" || roms::archived(file)) && it->is_regular_file(err) && seen.insert(file).second)
                try {
                    Game game;
                    if(index->header(file,game)) {
                        game.index=index;
                        games.push_back(std::move(game));
                    }
                }
                catch(const std::exception &e){SDL_Log("%s: %s",file.c_str(),e.what());}
        }
        if (ec) message = "Could not read the entire folder";
    };
    if (!folder.empty()) collect(folder);
    for (const auto &dir:extra) collect(dir);
    index->finish(seen);
    std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) {
        auto x = lower(a.title), y = lower(b.title);
        return x == y ? a.path < b.path : x < y;
    });
    refreshPacks();
    refresh(keep);
    if (visible.empty() && filter) { filter = 0; refresh(keep); }
}

void Shelf::refresh(const string &keep) {
    visible.clear();
    auto rank = [&](int i) { return std::find(recent.begin(), recent.end(), games[i].fileName()); };
    for (int i = 0; i < int(games.size()); ++i) {
        auto &g = games[i];
        if (!filter || (filter == 1 && rank(i) != recent.end()) ||
            (filter == 2 && favorites.count(g.fileName())) || (filter == 6 && g.packAvailable) || g.platform == filters[filter])
            visible.push_back(i);
    }
    if (filter == 1)
        std::stable_sort(visible.begin(), visible.end(), [&](int a, int b) { return rank(a) < rank(b); });
    cursor = 0;
    for (int i = 0; i < int(visible.size()); ++i)
        if (games[visible[i]].path == keep) cursor = i;
}

void Shelf::cycle(int direction) {
    if (visible.empty()) return;
    string keep = current().path;
    // Preserve the numeric platform IDs stored in library-v1.
    constexpr int order[] = {0,1,2,6,3,4,5};
    int n = std::size(order);
    int index = std::find(order,order+n,filter)-order;
    do {
        index = (index + direction + n) % n;
        filter = order[index];
        refresh(keep);
    } while (visible.empty());
}

void Shelf::favorite() {
    string path = current().path;
    auto name=current().fileName();
    if (!favorites.erase(name)) favorites.insert(name);
    refresh(path);
    if (visible.empty()) { filter = 0; refresh(path); }
    save();
}

void Shelf::played(const string &path) {
    auto name=fs::path(path).filename().string();
    recent.erase(std::remove(recent.begin(), recent.end(), name), recent.end());
    recent.insert(recent.begin(), name);
    if (recent.size() > 20) recent.resize(20);
    if (!external) refresh(path);
    save();
}

void Picker::enter(const fs::path &dir) {
    path = dir;
    open = true;
    folders.clear();
    cursor = 0;
    std::error_code ec;
    fs::directory_iterator it(path, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code err;
        auto name = it->path().filename().string();
        if (name.front() != '.' && it->is_directory(err)) folders.push_back(name);
    }
    std::sort(folders.begin(), folders.end());
}
