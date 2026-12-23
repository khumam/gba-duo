#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "frontend.h"
#include "rom_archive.h"
#include <string>
#include <filesystem>
#include <cstring>
#ifdef __linux__
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstddef>
#include <limits.h>
#endif

// One foreground player per Linux user and save directory. Kernel-scoped
// addresses disappear on exit, including crashes. No network listener.
namespace {
std::string queued;
#ifdef __linux__
int listener = -1;

bool playable(const std::filesystem::path &file) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || access(file.c_str(), R_OK)) return false;
    auto ext = file.extension().string();
    return roms::archived(file) || !SDL_strcasecmp(ext.c_str(), ".gba") ||
           !SDL_strcasecmp(ext.c_str(), ".gb") || !SDL_strcasecmp(ext.c_str(), ".gbc");
}
#endif
} // namespace

int launcher_start(const char *dir, const char *rom) {
#ifdef __linux__
    struct stat info{};
    if (stat(dir, &info)) return 0;
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    int n =
        SDL_snprintf(address.sun_path + 1, sizeof address.sun_path - 1, "gbaduo-%u-%llu-%llu",
                     unsigned(getuid()), (unsigned long long)info.st_dev, (unsigned long long)info.st_ino);
    socklen_t length = offsetof(sockaddr_un, sun_path) + 1 + n;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    int yes = 1;
    if (!setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &yes, sizeof yes) &&
        bind(fd, reinterpret_cast<sockaddr *>(&address), length) == 0) {
        listener = fd;
        return 0;
    }
    int result = 0;
    if (errno == EADDRINUSE && rom) {
        std::error_code ec;
        auto path = std::filesystem::absolute(rom, ec);
        if (!ec && playable(path)) {
            auto &s = path.native();
            result = s.size() < PATH_MAX &&
                             sendto(fd, s.data(), s.size(), 0, reinterpret_cast<sockaddr *>(&address),
                                    length) == ssize_t(s.size())
                         ? 1
                         : -1;
        }
    }
    close(fd);
    return result;
#else
    return 0;
#endif
}

bool launcher_pending() {
#ifdef __linux__
    if (listener < 0) return false;
    for (int i = 0; i < 16; ++i) {
        char path[PATH_MAX];
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(ucred))];
        iovec data{path, sizeof path - 1};
        msghdr msg{};
        msg.msg_iov = &data;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof control;
        auto size = recvmsg(listener, &msg, MSG_DONTWAIT);
        if (size < 0) break;
        if (!size || (msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) || path[0] != '/' || memchr(path, 0, size))
            continue;
        auto h = CMSG_FIRSTHDR(&msg);
        if (!h || h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_CREDENTIALS ||
            h->cmsg_len != CMSG_LEN(sizeof(ucred)))
            continue;
        ucred from{};
        memcpy(&from, CMSG_DATA(h), sizeof from);
        if (from.uid != getuid()) continue;
        path[size] = 0;
        if (playable(path)) queued = path;
    }
#endif
    return !queued.empty();
}

char *launcher_next() {
    if (queued.empty()) return nullptr;
    auto path = SDL_strdup(queued.c_str());
    queued.clear();
    return path;
}

void launcher_stop() {
#ifdef __linux__
    if (listener >= 0) close(listener);
    listener = -1;
#endif
}
