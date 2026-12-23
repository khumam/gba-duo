#include "release.h"
#include "pack_store.h"
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>

namespace release {
namespace {
#if defined(__aarch64__) || defined(__arm64__)
constexpr unsigned machine = 183;
#elif defined(__x86_64__)
constexpr unsigned machine = 62;
#else
constexpr unsigned machine = 0;
#endif
bool valid(const char *p) {
    return machine && static_cast<unsigned char>(p[0]) == 127 && !SDL_memcmp(p + 1, "ELF", 3) && p[4] == 2 &&
           p[5] == 1 && !SDL_memcmp(p + 8, "AI\x02", 3) && static_cast<unsigned char>(p[18]) == machine &&
           p[19] == 0;
}
void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
} // namespace

string filename() {
    return string("GBADuo-") + (machine == 183 ? "aarch64" : "x86_64") + ".AppImage";
}

fs::path runningImage() {
#ifdef __linux__
    auto path = SDL_getenv("APPIMAGE"), dir = SDL_getenv("APPDIR");
    if (!path || !dir || !SDL_GetBasePath() || !fs::path(path).is_absolute()) return {};
    std::error_code ec;
    if (fs::equivalent(SDL_GetBasePath(), fs::path(dir) / "usr/bin", ec) && !ec) return path;
#endif
    return {};
}

Asset select(const string &metadata) {
    auto data = packs::parse(metadata);
    auto root = data.get();
    Asset result;
    result.tag = packs::field(root, "tag_name");
    require(!result.tag.empty(), "Missing release version");
    string version = result.tag.front() == 'v' ? result.tag.substr(1) : result.tag;
    if (!machine || version.empty() || version.size() > 32 ||
        version.find_first_not_of("0123456789.") != string::npos || packs::number(root, "draft") ||
        packs::number(root, "prerelease") || !packs::newer(version, packs::compatibilityVersion))
        return result;
    auto assets = packs::get(root, "assets");
    auto url = "https://github.com/khumam/gba-duo/releases/download/" + result.tag + "/" + filename();
    for (int i = 0; i < packs::count(assets); ++i) {
        auto a = packs::at(assets, i);
        if (packs::field(a, "name") != filename() || packs::field(a, "browser_download_url") != url) continue;
        auto hash = packs::field(a, "digest");
        require(hash.size() == 71 && hash.rfind("sha256:", 0) == 0 &&
                    hash.find_first_not_of("0123456789abcdef", 7) == string::npos,
                "Release has no valid SHA-256");
        result.url = url;
        result.sha256 = hash.substr(7);
        break;
    }
    return result;
}

// Never write into the mounted AppDir or replace a system installation.
// Stage on the same filesystem so the old executable remains usable until rename.
void replaceImage(const fs::path &target, const string &bytes, const string &expected) {
    require(bytes.size() >= 64 && valid(bytes.data()) && packs::digest(bytes) == expected,
            "AppImage architecture or checksum mismatch");
    struct stat st{};
    char header[64];
    require(!lstat(target.c_str(), &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                (st.st_mode & S_IXUSR) && std::ifstream(target, std::ios::binary).read(header, sizeof header) &&
                valid(header),
            "Expected an AppImage owned by this user");
    auto temp = (target.parent_path() / ".gbaduo-update-XXXXXX").string();
    require(mkdtemp(temp.data()), "AppImage directory is read-only");
    struct Stage {
        fs::path path;
        ~Stage() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } stage{temp};
    auto next = stage.path / "next", previous = stage.path / "previous";
    std::ofstream out(next, std::ios::binary);
    out.write(bytes.data(), bytes.size());
    out.close();
    require(out.good() && !chmod(next.c_str(), st.st_mode & 0777), "Could not stage update");
    struct stat current{};
    require(!lstat(target.c_str(), &current) && current.st_dev == st.st_dev && current.st_ino == st.st_ino,
            "AppImage changed during update");
    std::error_code ec;
    fs::create_hard_link(target, previous, ec);
    if (ec) fs::copy_file(target, previous);
    fs::rename(previous, target.string() + ".previous");
    fs::rename(next, target);
}
} // namespace release
