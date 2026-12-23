#include <unistd.h>
#include "frontend.h"
#include "rom_archive.h"
#include <fstream>
#include <cstdlib>

extern "C" Result run_cartridge(Frontend *, const char *, const char *);

Result run_rom(Frontend *app, const char *source) {
    namespace fs = std::filesystem;
    try {
        if (!roms::archived(source)) return run_cartridge(app, source, source);
        auto pattern = (fs::temp_directory_path() / "gbaduo-rom-XXXXXX").string();
        if (!mkdtemp(pattern.data())) throw std::runtime_error("Cannot create private ROM folder");
        struct Temporary {
            fs::path dir;
            ~Temporary() {
                std::error_code ec;
                fs::remove_all(dir, ec);
            }
        } temp{pattern};
        fs::path path;
        {
            auto rom = roms::unpack(source);
            path = temp.dir / ("game" + rom.filename.extension().string());
            std::ofstream output(path, std::ios::binary);
            output.write(reinterpret_cast<const char *>(rom.bytes.data()), rom.bytes.size());
            output.close();
            if (!output) throw std::runtime_error("Cannot unpack game");
        }
        return run_cartridge(app, path.c_str(), source);
    } catch (const std::exception &e) {
        SDL_Log("ROM: %s", e.what());
        return FAILED;
    }
}
