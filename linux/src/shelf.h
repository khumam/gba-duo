#pragma once
#include <filesystem>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using std::string;

class RomIndex;
struct Game {
    string path, title, platform, code, cover;
    bool hasPack=false,packAvailable=false,packUpdate=false;
    std::shared_ptr<RomIndex> index;
    string fileName() const { return fs::path(path).filename().string(); }
    string checksum() const;
};

struct Shelf {
    fs::path state, folder;
    std::shared_ptr<RomIndex> index;
    std::vector<Game> games;
    std::vector<fs::path> extra;
    std::vector<int> visible;
    std::set<string> favorites;
    std::vector<string> recent;
    int cursor = 0, filter = 0;
    bool split = false;
    string message, savedSelection;
    bool external = false;
    static constexpr const char *filters[] = {"All", "Recent", "Favorites", "GBA", "GBC", "GB", "Packs"};

    explicit Shelf(const fs::path &dir, const char *root, bool scanFolders=true);
    static Game describe(const fs::path &file);
    void scan(const fs::path &root, const string &keep = {});
    void refresh(const string &keep = {});
    void refreshPacks();
    void cycle(int direction);
    void favorite();
    void played(const string &path);
    void save();
    const Game &current() const { return games[visible[cursor]]; }
};

struct Picker {
    bool open = false;
    fs::path path;
    std::vector<string> folders;
    int cursor = 0;
    void enter(const fs::path &dir);
};
