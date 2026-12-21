#include "rom_archive.h"
#include <archive.h>
#include <archive_entry.h>
#include <memory>
#include <stdexcept>
#include <SDL3/SDL.h>

namespace roms {
static bool extension(const fs::path &file, const char *ext) {
    return SDL_strcasecmp(file.extension().c_str(), ext) == 0;
}
bool archived(const fs::path &file) {
    return extension(file, ".zip") || extension(file, ".7z");
}

// Only a generated path is ever used for extraction. Ignore the archive's paths and permissions.
Entry unpack(const fs::path &file, bool headerOnly) {
    constexpr size_t limit = 32 * 1024 * 1024;
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    auto a = reader.get();
    if (!a) throw std::runtime_error("Archive reader unavailable");
    archive_read_support_format_zip(a);
    archive_read_support_format_7zip(a);
    if (archive_read_open_filename(a, file.c_str(), 65536) != ARCHIVE_OK)
        throw std::runtime_error("Cannot open ROM archive");
    archive_entry *entry = nullptr;
    for (int i = 0; i < 4096; ++i) {
        int status=archive_read_next_header(a,&entry);
        if(status==ARCHIVE_EOF)throw NoRom("No supported ROM in archive");
        if(status!=ARCHIVE_OK)throw std::runtime_error("Cannot read ROM archive");
        auto raw = archive_entry_pathname(entry);
        if (!raw || archive_entry_filetype(entry) != AE_IFREG || archive_entry_hardlink(entry) ||
            archive_entry_symlink(entry) || !SDL_strncmp(raw, "__MACOSX/", 9))
            continue;
        auto name = fs::path(raw).filename();
        if (name.string().rfind("._", 0) == 0 ||
            !(extension(name, ".gba") || extension(name, ".gbc") || extension(name, ".gb")))
            continue;
        auto size = archive_entry_size(entry);
        if (archive_entry_is_encrypted(entry) > 0 || size > static_cast<int64_t>(limit))
            throw std::runtime_error("Encrypted or oversized ROM");
        Entry result{name, {}};
        auto &bytes = result.bytes;
        unsigned char buffer[65536];
        if (!headerOnly && size > 0) bytes.reserve(size);
        while (true) {
            auto count = archive_read_data(a, buffer, headerOnly ? 0x150 - bytes.size() : sizeof buffer);
            if (count < 0 || bytes.size() + count > limit) throw std::runtime_error("Damaged or oversized ROM");
            if (!count) break;
            bytes.insert(bytes.end(), buffer, buffer + count);
            if (headerOnly && bytes.size() == 0x150) break;
        }
        if (bytes.empty() || (!headerOnly && size > 0 && bytes.size() != size))
            throw std::runtime_error("Truncated ROM");
        return result;
    }
    throw std::runtime_error("No supported ROM in archive");
}
} // namespace roms
