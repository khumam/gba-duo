#pragma once
#include "providers.h"
#include <map>
#include <memory>
#include <SDL3/SDL.h>

namespace packs {
struct Listing {
    string id, title, version, author, description, minimum, download, checksum, overview, local;
    std::set<string> codes;
    bool official = false, writes = false, blocked = false, exact = false, related = false, update = false;
    fs::path image;
    bool downloadable() const { return !blocked && !download.empty() && (local.empty() || update); }
};
std::vector<Listing> catalog(const string &data);
struct Browser {
    enum Mode { Closed, Matches, All, ShelfView, Installed };
    Mode mode = Closed;
    struct Transfer {
        Listing item;
        string crc,code,previous;
        bool apply=false;
        std::atomic_bool cancel{false};
        std::future<Entries> background;
    } download;
    SDL_FingerID finger=0;
    bool tracking=false;
    float startX=0,startY=0,drag=0;
    int startScroll=0, shownScroll=0, scrollOrigin=0, scrollTarget=0;
    Uint64 scrollStart=0, spinStart=0;
    long long ageMinutes=0;
    bool detail = false, offline = false, failed = false, refreshImages = false;
    int index = 0, scroll = 0, maxScroll = 0;
    string active, status;
    std::vector<Listing> rows;
    std::vector<std::pair<SDL_Rect, int>> hits;
    Listing *current() { return index >= 0 && index < int(rows.size()) ? &rows[index] : nullptr; }
    bool carousel() const { return detail || mode == ShelfView; }
    void rebuild(const Shelf &, const string &crc, Mode, const string &keep = {});
    void remove(const fs::path &dir);
    void request(const fs::path &dir);
    bool poll();
    std::map<string, std::shared_ptr<SDL_Surface>> images;
    std::set<string> attempted;
    void checkUpdates(const fs::path &dir);
    std::atomic_bool checkingCancelled{false};
    std::future<Entries> updates;
    std::atomic_bool stop{false};
    std::future<std::pair<string, std::shared_ptr<SDL_Surface>>> preview;
    ~Browser() {
        download.cancel = true;
        stop = true;
        checkingCancelled = true;
    }
};
} // namespace packs
