#include "pack_store.h"
#include <algorithm>

void Settings::showPacks(Shelf &s) {
    browser.mode = packs::Browser::Closed;
    browser.tracking=false;browser.drag=0;
    s.refreshPacks();
    show(s, true);
    page = "pack";
    cards = {{"pickPack", "Companion pack", "", 0, 0, "", {}, 0, false}};
    results = packs::matches(prefs.dir, s.current(), id);
    auto active = packs::assigned(prefs.dir, id);
    int selected = 0;
    std::vector<string> rows = {"None"};
    for (auto &entry : results) {
        bool used = entry.value == active;
        if (used) selected = rows.size();
        rows.push_back((used ? "* " : "") + entry.name +
                       (!entry.enabled               ? ""
                        : prefs.index("hardcore", 2) ? (prefs.spanish()?" · Bloqueado en modo hardcore":" · Blocked by Hardcore mode")
                        : (prefs.spanish()?" · puede modificar el juego":" · can modify the game")));
    }
    rows.push_back("Import pack...");
    rows.push_back("Get from the web...");
    choose("Companion pack", rows, selected);
}
void Settings::usePack(const string &packId, Shelf &s, bool otherRegion) {
    string approval;
    if (!packId.empty()) {
        packs::Pack pack(prefs.dir / "packs" / packId);
        if (pack.id != packId ||
            !pack.matches(s.current().code, std::stoul(id, nullptr, 16), -1, nullptr, otherRegion))
            throw std::runtime_error("Installed, but this pack does not match this ROM");
        if (otherRegion) approval = pack.fingerprint();
        if (pack.writes && prefs.index("hardcore", 2)) throw std::runtime_error("Blocked by Hardcore mode");
    }
    packs::assign(prefs.dir, id, packId, approval);
    mirror_saves(prefs.dir.c_str(),std::stoul(id,nullptr,16),s.current().path.c_str(),true);
    if(browser.download.background.valid() && browser.download.crc==id)browser.download.apply=false;
    s.message = packId.empty() ? "No companion pack" : packs::Pack(prefs.dir / "packs" / packId).name;
    items.clear();
    paths.clear();
    open = false;
}
using packs::Browser;
void Settings::browsePacks(Shelf &s, Browser::Mode mode, bool force) {
    auto &b = browser;
    string keep = force && b.current() ? b.current()->id : "";
    if (!force) {
        b.detail = false;
        b.refreshImages = false;
    } else {
        b.attempted.clear();
        b.refreshImages = true;
    }
    items.clear();
    paths.clear();
    dialog.clear();
    b.rebuild(s, id, mode, keep);
    auto file = prefs.dir / "companions.json";
    std::error_code ec;
    auto stamp = fs::last_write_time(file, ec);
    if (force || (mode != Browser::Installed &&
                  (ec || b.failed || decltype(stamp)::clock::now() - stamp >= std::chrono::hours(6)))) {
        if (b.updates.valid()) {
            operation = "packCatalog";
            cancel = false;
            task = std::move(b.updates);
        } else
            runJob("packCatalog", s);
        notice = "Loading packs…";
    }
}
void Settings::packMenu(Action a, Shelf &s) {
    auto &b = browser;
    if (b.mode != Browser::Closed) {
        auto r = b.current();
        if (!items.empty()) {
            if (a == Action::Up || a == Action::Down) choice = 1 - choice;
            if (a == Action::Back || a == Action::Play) {
                items.clear();
                if (a == Action::Play && choice) {
                    if (dialog == "Remove from all games?") {
                        if(b.download.background.valid() && r && b.download.item.id==r->id)throw std::runtime_error("Download in progress");
                        b.remove(prefs.dir);
                        s.refreshPacks();
                        b.detail = false;
                        b.rebuild(s, id, b.mode);
                        notice = "Pack removed";
                    } else if (r && dialog == "Different game region" && !r->downloadable()) {
                        usePack(r->id, s, true);
                    } else if (r && r->downloadable()) {
                        runJob("webPack", s, r->download);
                        notice = prefs.spanish() ? "Descargando " + r->title + "…   B Segundo plano   X Cancelar"
                                                  : "Downloading " + r->title + "…   B Background   X Cancel";
                    }
                }
                dialog.clear();
            }
            return;
        }
        if (a == Action::Back) {
            if (b.detail) {
                b.detail = false;
                b.scroll = 0;
            } else if (b.mode == Browser::All)
                browsePacks(s, Browser::Matches);
            else
                showPacks(s);
            return;
        }
        if (a == Action::Use) {
            browsePacks(s, b.mode, true);
            return;
        }
        if (a == Action::Pack) {
            usePack("", s);
            return;
        }
        if (a == Action::Folder) {
            browsePacks(s, b.mode == Browser::Installed ? Browser::ShelfView : Browser::Installed);
            return;
        }
        if (a == Action::View) {
            browsePacks(s, b.mode == Browser::ShelfView ? Browser::All : Browser::ShelfView);
            return;
        }
        if (a == Action::Favorite && r && !r->local.empty()) {
            confirm("Remove from all games?", "Remove", r->title);
            return;
        }
        if (a == Action::Play) {
            if (!r) {
                if (b.mode == Browser::ShelfView || b.mode == Browser::Installed) {
                    showPacks(s);
                    files(fs::path(s.current().path).parent_path());
                } else if (b.failed)
                    browsePacks(s, b.mode, true);
                else if (b.mode == Browser::Matches)
                    browsePacks(s, Browser::All);
                return;
            }
            if (r->blocked) {
                notice = "Needs GBADuo v" + r->minimum;
                return;
            }
            if (r->related && b.mode != Browser::Installed) {
                if (r->writes && prefs.index("hardcore", 2))
                    throw std::runtime_error("Blocked by Hardcore mode");
                confirm("Different game region",r->downloadable() ? "Download and use anyway" : "Use anyway");
                string codes = *r->codes.begin() + ", " + (prefs.spanish()?"juego: ":"game: ") + s.current().code;
                dialogMessage = prefs.spanish()
                    ? "Este pack está preparado para una región distinta a la de tu juego (pack: " + codes + "), así que puede dar problemas o fallos. Avísame si tienes algún problema."
                    : "This pack is mapped for a different region than your game (pack: " + codes + "), so it may have an issue or glitch. Please let me know if you have an issue.";
                if (r->writes) dialogMessage += prefs.spanish()
                    ? "\n\nEste pack puede cambiar la memoria del juego. En otra región sus direcciones pueden ser incorrectas y podrían dañar tu partida, así que haz una copia de seguridad."
                    : "\n\nThis pack can change the game's memory. On another region its addresses may be wrong and could damage your save, so keep a backup.";
            } else if (r->downloadable()) {
                confirm(r->update ? "Update pack?" : "Download pack?", r->update ? "Update" : "Download",
                        r->title + " v" + r->version);
                if (!r->exact) dialogMessage += prefs.spanish()
                    ? "\nSolo instalar · Esta ROM tiene un código de juego distinto"
                    : "\nInstall only · This ROM has a different game code";
            } else
                usePack(r->id, s);
            return;
        }
        if (b.carousel() && (a == Action::Up || a == Action::Down)) {
            b.scroll = std::clamp(b.scroll + (a == Action::Up ? -48 : 48), 0, b.maxScroll);
            return;
        }
        if (!b.carousel() && (a == Action::Right || a == Action::Left) && r) {
            b.detail = true;
            b.scroll = 0;
            return;
        }
        int delta = a == Action::Up || a == Action::Left      ? -1
                    : a == Action::Down || a == Action::Right ? 1
                    : a == Action::Prev                       ? -5
                    : a == Action::Next                       ? 5
                                                              : 0;
        int last = int(b.rows.size());
        if (b.detail || b.mode == Browser::All || (b.mode == Browser::Matches && last && b.rows.front().exact))
            --last;
        b.index = std::clamp(b.index + delta, 0, std::max(0, last));
        b.scroll = b.shownScroll = b.scrollTarget = b.scrollOrigin = 0;
        return;
    }
    if (dialog == "Companion pack") {
        if (a == Action::View || a == Action::Right) {
            browsePacks(s, Browser::ShelfView);
            return;
        }
        if (a == Action::Folder) {
            browsePacks(s, Browser::Installed);
            return;
        }
    }
    if (a == Action::Back) {
        if (dialog == "Companion pack") {
            open = false;
            items.clear();
        } else
            showPacks(s);
        return;
    }
    if (a != Action::Play) {
        int d = a == Action::Up     ? -1
                : a == Action::Down ? 1
                : a == Action::Prev ? -5
                : a == Action::Next ? 5
                                    : 0;
        choice = std::clamp(choice + d, 0, int(items.size()) - 1);
        return;
    }
    if (dialog == "Companion pack") {
        if (choice == 0)
            usePack("", s);
        else if (choice <= int(results.size()))
            usePack(results[choice - 1].value, s);
        else if (choice == int(results.size()) + 1)
            files(fs::path(s.current().path).parent_path());
        else
            browsePacks(s, packs::Browser::Matches);
    } else if (dialog == "Install or replace this pack?") {
        if (!choice) {
            showPacks(s);
            return;
        }
        auto pack = packs::install(prefs.dir, pending);
        showPacks(s);
        usePack(pack.id, s);
    } else {
        auto path = paths.at(choice);
        if (fs::is_directory(path) && (!choice || path != location)) {
            files(path);
            return;
        }
        pending = path;
        confirm("Install or replace this pack?", "Install", path.filename().string());
    }
}

// As in LibraryActivity, the shelf matches by code. Check the CRC when picking
// a pack, and the revision against the loaded ROM before running Lua.
void Shelf::refreshPacks() {
    using namespace packs;
    auto dir = state.parent_path();
    auto normalize = [](string s) {
        for (auto &c : s)
            c = SDL_toupper(static_cast<unsigned char>(c));
        return s;
    };
    std::set<string> available, installed, updates;
    std::map<string, string> versions;
    std::error_code ec;
    if (fs::exists(dir / "companions.json", ec)) try {
            for (auto &item : catalog(read(dir, "companions.json", 2 * 1024 * 1024))) {
                available.insert(item.codes.begin(), item.codes.end());
                if (!item.blocked) versions[item.id] = item.version;
            }
        } catch (const std::exception &e) {
            SDL_Log("Pack catalog: %s", e.what());
        }
    fs::directory_iterator it(dir / "packs", ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
        try {
            if (it->is_symlink() || !it->is_directory() || it->path().filename().string().front() == '.')
                continue;
            Pack pack(it->path());
            if (pack.id != it->path().filename()) continue;
            bool update = newer(versions[pack.id], pack.version);
            auto collect = [&](Obj match) {
                auto codes = get(match, "gameCode");
                for (int j = 0; j < std::max(1, count(codes)); ++j) {
                    auto code = normalize(str(count(codes) ? at(codes, j) : codes));
                    installed.insert(code);
                    if (update) updates.insert(code);
                }
            };
            auto match = get(pack.manifest.get(), "match"), variants = get(match, "variants");
            collect(match);
            for (int i = 0; i < count(variants); ++i)
                collect(at(variants, i));
        } catch (const std::exception &e) {
            SDL_Log("Pack: %s", e.what());
        }
    for (auto &game : games) {
        auto code = normalize(game.code);
        game.hasPack = !code.empty() && installed.count(code);
        game.packAvailable = game.hasPack || (!code.empty() && available.count(code));
        game.packUpdate = game.hasPack && updates.count(code);
    }
}
