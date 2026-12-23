#include "pack_store.h"
#include <algorithm>
#include <chrono>
#include <regex>

namespace packs {
namespace {
const string base = "https://raw.githubusercontent.com/khumam/gba-duo-companions/refs/heads/main/";
string code(string v) {
    auto start = v.find_first_not_of(" \r\n\t");
    if (start == string::npos) return {};
    v = v.substr(start, v.find_last_not_of(" \r\n\t") - start + 1);
    for (char &c : v)
        c = SDL_toupper((unsigned char)c);
    return v;
}
fs::path overview(const fs::path &root) {
    auto folder = root / "overview";
    std::error_code ec;
    if (fs::is_symlink(folder, ec)) return {};
    std::set<fs::path> files;
    for (fs::directory_iterator it(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        auto p = it->path();
        auto ext = code(p.extension().string());
        if (!it->is_symlink() && it->is_regular_file() && p.filename().string().front() != '.' &&
            (ext == ".PNG" || ext == ".JPG" || ext == ".JPEG" || ext == ".WEBP"))
            files.insert(p);
    }
    return files.empty() ? fs::path{} : *files.begin();
}
} // namespace

std::vector<Listing> catalog(const string &data) {
    auto obj = parse(data);
    auto list = get(obj.get(), "companions");
    if (field(obj.get(), "formatVersion") != "1" || !json_object_is_type(list, json_type_array))
        throw std::runtime_error("Unsupported pack catalog");
    static const std::regex valid("[a-z0-9-]{1,64}");
    std::set<string> seen;
    std::vector<Listing> rows;
    for (int i = 0; i < count(list); ++i) {
        auto o = at(list, i);
        Listing r;
        r.id = field(o, "id");
        r.title = field(o, "title");
        r.version = field(o, "version");
        r.download = field(o, "download");
        if (!std::regex_match(r.id, valid) || r.title.empty() || r.version.empty() ||
            r.download.rfind("https://", 0) != 0 || !seen.insert(r.id).second)
            continue;
        r.minimum = field(o, "minAppVersion");
        r.blocked = newer(r.minimum, compatibilityVersion);
        r.author = field(o, "author");
        r.description = field(o, "description");
        r.official = number(o, "official");
        r.writes = number(o, "canModifyGame");
        r.checksum = field(o, "sha256");
        r.overview = field(o, "overview");
        if (!r.overview.empty() && r.overview.rfind("https://", 0) != 0)
            r.overview = r.overview.front() != '/' && r.overview.find("..") == string::npos &&
                                 r.overview.find(':') == string::npos
                             ? base + r.overview
                             : "";
        auto games = get(o, "games");
        for (int j = 0; j < count(games); ++j) {
            auto c = code(field(at(games, j), "gameCode"));
            if (!c.empty()) r.codes.insert(c);
        }
        if (!r.codes.empty())
            rows.push_back(std::move(r));
        else
            seen.erase(r.id);
    }
    return rows;
}

void Browser::rebuild(const Shelf &s, const string &crc, Mode next, const string &keep) {
    auto dir = s.state.parent_path();
    auto game = code(s.current().code);
    active = assigned(dir, crc);
    mode = next;
    index = scroll = maxScroll = shownScroll = scrollTarget = scrollOrigin = 0;
    rows.clear();
    hits.clear();
    std::map<string, Listing> all;
    failed = false;
    try {
        for (auto &r : catalog(read(dir, "companions.json", 2 * 1024 * 1024)))
            all[r.id] = std::move(r);
        using namespace std::chrono;
        auto time = fs::last_write_time(dir / "companions.json");
        auto mins = duration_cast<minutes>(decltype(time)::clock::now() - time).count();
        ageMinutes = mins;
        status = offline ? "Offline · Saved packs"
                         : string("Updated ") + (mins < 1      ? "just now"
                                                 : mins < 60   ? std::to_string(mins) + "m ago"
                                                 : mins < 1440 ? std::to_string(mins / 60) + "h ago"
                                                               : std::to_string(mins / 1440) + "d ago");
    } catch (const std::exception &) {
        failed = true;
        status = "Offline · No saved catalog";
    }
    std::error_code ec;
    auto root = dir / "packs";
    if (!fs::is_symlink(root, ec))
        for (fs::directory_iterator it(root, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            try {
                if (it->is_symlink() || !it->is_directory() || it->path().filename().string().front() == '.')
                    continue;
                Pack p(it->path());
                if (p.id != it->path().filename()) continue;
                auto &r = all[p.id];
                r.id = p.id;
                r.local = p.version.empty() ? "0" : p.version;
                r.update = !r.blocked && newer(r.version, r.local);
                r.image = overview(p.root);
                if (!r.update && (mode == Installed || mode == ShelfView || r.download.empty())) {
                    r.title = p.name;
                    r.author = field(p.manifest.get(), "author", r.author);
                    r.version = r.local;
                    r.writes = p.writes;
                    r.blocked = false;
                    r.description = field(p.manifest.get(), "description", r.description);
                    r.codes.clear();
                    auto collect = [&](Obj m) {
                        auto codes = get(m, "gameCode");
                        for (int i = 0; i < std::max(1, count(codes)); ++i) {
                            auto c = code(str(count(codes) ? at(codes, i) : codes));
                            if (!c.empty()) r.codes.insert(c);
                        }
                    };
                    auto match = get(p.manifest.get(), "match"), variants = get(match, "variants");
                    collect(match);
                    for (int j = 0; j < count(variants); ++j)
                        collect(at(variants, j));
                    if (p.matches(s.current().code, std::stoul(crc, nullptr, 16))) r.exact = true;
                }
            } catch (const std::exception &e) {
                SDL_Log("Installed pack: %s", e.what());
            }
    bool matched = false;
    for (auto &[key, r] : all) {
        r.exact = r.exact || r.codes.count(game);
        if (!r.exact && game.size() == 4 && game.find('-') == string::npos)
            for (auto &c : r.codes)
                if (c.size() == 4 && c.find('-') == string::npos && game.compare(0, 3, c, 0, 3) == 0)
                    r.related = true;
        if (mode == Installed   ? r.local.empty()
            : mode == ShelfView ? r.blocked || (!r.exact && !r.related)
                                : r.download.empty())
            continue;
        if (mode == Matches && !r.exact && !r.related) continue;
        matched |= r.exact;
        rows.push_back(std::move(r));
    }
    if (mode == Matches && matched)
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](auto &r) { return !r.exact; }), rows.end());
    std::sort(rows.begin(), rows.end(), [&](auto &a, auto &b) {
        auto rank = [&](auto &r) {
            return mode == ShelfView ? 2 * int(r.downloadable()) + int(!r.exact) : int(!r.official);
        };
        return rank(a) != rank(b) ? rank(a) < rank(b) : SDL_strcasecmp(a.title.c_str(), b.title.c_str()) < 0;
    });
    auto target = keep.empty() && mode == ShelfView ? active : keep;
    for (int i = 0; i < int(rows.size()); ++i)
        if (rows[i].id == target) index = i;
}

void Browser::remove(const fs::path &dir) {
    auto r = current();
    if (!r || r->local.empty()) return;
    auto root = dir / "packs";
    if (fs::is_symlink(root) || fs::is_symlink(root / r->id))
        throw std::runtime_error("Invalid pack directory");
    std::vector<string> assignments;
    for (auto &f : fs::directory_iterator(dir)) {
        auto stem = f.path().stem().string();
        if (f.path().extension() == ".pack" && stem.size() == 8 &&
            stem.find_first_not_of("0123456789abcdef") == string::npos && !f.is_symlink() &&
            assigned(dir, stem) == r->id)
            assignments.push_back(stem);
    }
    fs::rename(root / r->id, root / (".removed-" + r->id + "-" + std::to_string(SDL_GetPerformanceCounter())));
    for (auto &crc : assignments) {
        assign(dir, crc, "");
        mirror_saves(dir.c_str(),std::stoul(crc,nullptr,16),nullptr,true);
    }
}

void Browser::checkUpdates(const fs::path &dir) {
    std::error_code ec;
    auto stamp = fs::last_write_time(dir / "companions.json", ec);
    auto now = decltype(stamp)::clock::now();
    if (!ec && now >= stamp && now - stamp < std::chrono::hours(12)) return;
    auto failedAt = fs::last_write_time(dir / "catalog.retry", ec);
    if (!ec && now >= failedAt && now - failedAt < std::chrono::minutes(30)) return;
    updates = std::async(std::launch::async, [this, dir] {
        Job job{"packCatalog", "", "", "background", "", dir, {}};
        return job.run(checkingCancelled);
    });
}

void Browser::request(const fs::path &dir) {
    if (preview.valid() || !carousel()) return;
    for (int d : {0, -1, 1, -2, 2, -3, 3}) {
        int n = index + d;
        if (n < 0 || n >= int(rows.size())) continue;
        auto &r = rows[n];
        if ((r.image.empty() && r.overview.empty()) || !attempted.insert(r.id).second) continue;
        preview = std::async(std::launch::async, [this, dir, item = r, refresh = refreshImages] {
            std::shared_ptr<SDL_Surface> image;
            if (!item.image.empty()) image.reset(read_cover(item.image), SDL_DestroySurface);
            if (!image && !item.overview.empty()) {
                auto cache = dir / "overview" / digest(item.overview);
                if (!refresh) image.reset(read_cover(cache), SDL_DestroySurface);
                if (!image) {
                    try {
                        Job job{"packPreview", "", "", item.overview, "", dir, {}};
                        job.run(stop);
                    } catch (const std::exception &e) {
                        if (!stop) SDL_Log("Overview: %s", e.what());
                    }
                    image.reset(read_cover(cache), SDL_DestroySurface);
                }
            }
            // Bound the decoded cache even for 4096 px overview collages.
            if (image && (image->w > 468 || image->h > 240)) {
                auto thumb = SDL_CreateSurface(468, 240, SDL_PIXELFORMAT_RGBA32);
                if (thumb) {
                    SDL_Rect crop{0, 0, std::min(image->w, std::max(1, image->h * 468 / 240)),
                                  std::min(image->h, std::max(1, image->w * 240 / 468))};
                    crop.x = (image->w - crop.w) / 2;
                    SDL_ClearSurface(thumb, 0, 0, 0, 0);
                    if (SDL_BlitSurfaceScaled(image.get(), &crop, thumb, nullptr, SDL_SCALEMODE_LINEAR))
                        image.reset(thumb, SDL_DestroySurface);
                    else
                        SDL_DestroySurface(thumb);
                }
            }
            return std::make_pair(item.id, image);
        });
        break;
    }
}

bool Browser::poll() {
    if (!preview.valid() || preview.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return false;
    try {
        auto [key, img] = preview.get();
        if (img) {
            if (images.size() >= 9) {
                for (auto it = images.begin(); it != images.end(); ++it) {
                    bool visible = false;
                    for (int i = std::max(0, index - 3); i < std::min(int(rows.size()), index + 4); ++i)
                        visible |= rows[i].id == it->first;
                    if (!visible) {
                        attempted.erase(it->first);
                        images.erase(it);
                        break;
                    }
                }
            }
            images[key] = std::move(img);
        }
    } catch (const std::exception &e) {
        SDL_Log("Overview: %s", e.what());
    }
    return true;
}
} // namespace packs
