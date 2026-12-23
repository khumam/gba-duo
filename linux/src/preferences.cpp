#include "rom_archive.h"
#include "settings.h"
#ifdef __linux__
#include <sys/vfs.h>
#endif
#include <charconv>
#include <fstream>
#include <iomanip>
#include <png.h>
#include <jpeglib.h>
#include <csetjmp>
#include <zlib.h>

bool Preferences::spanish() const {
    int language=index("language",3);
    const char *locale=SDL_getenv("LANG");
    return language==2 || (!language && locale && !SDL_strncasecmp(locale,"es",2));
}

Preferences::Preferences(const fs::path &root) : dir(root) {
    std::ifstream in(dir/"preferences-v1");
    string key, value;
    while (in >> std::quoted(key) >> std::quoted(value)) values[key] = value;
}

string Preferences::get(const string &key) const {
    auto it = values.find(key);
    return it == values.end() ? "" : it->second;
}

int Preferences::index(const string &key, int count) const {
    string s = get(key);
    int n = 0;
    auto r = std::from_chars(s.data(),s.data()+s.size(),n);
    return r.ec == std::errc{} && r.ptr == s.data()+s.size() && n >= 0 && n < count ? n : 0;
}

void Preferences::set(const string &key, const string &value) {
    update({{key,value}});
}

void Preferences::update(const std::map<string,string> &changes) {
    auto next = values;
    for(auto &[key,value]:changes) {
        if(value.empty()) next.erase(key);
        else next[key]=value;
    }
    if(next==values) return;
    auto temp = dir/"preferences-v1.tmp";
    if(fs::is_symlink(temp)) throw std::runtime_error("Invalid preferences path");
    std::ofstream out(temp);
    std::error_code mode;
    fs::permissions(temp,fs::perms::owner_read|fs::perms::owner_write,mode);
#ifdef __linux__
    // FAT and exFAT use a volume-wide mode. Preserve strict errors on POSIX volumes.
    struct statfs volume{};
    if (mode && SDL_getenv("GBADUO_HANDHELD") && statfs(temp.c_str(),&volume)==0 &&
        (volume.f_type==0x4d44 || volume.f_type==0x2011bab0)) {
        SDL_Log("Preferences use SD card permissions");
        mode.clear();
    }
#endif
    if (mode) throw fs::filesystem_error("Preferences permissions",temp,mode);
    for (auto &[k,v] : next) out << std::quoted(k) << ' ' << std::quoted(v) << '\n';
    out.close();
    if (!out) throw std::runtime_error("Could not write preferences");
    fs::rename(temp,dir/"preferences-v1");
    values.swap(next);
}

static string hex_id(Uint32 crc) {
    char id[9];
    SDL_snprintf(id,sizeof id,"%08x",crc);
    return id;
}

string game_id(const fs::path &path) {
    if(roms::archived(path)) {
        auto rom=roms::unpack(path);
        return hex_id(crc32(0,rom.bytes.data(),rom.bytes.size()));
    }
    std::ifstream rom(path,std::ios::binary);
    if (!rom) throw std::runtime_error("Cannot open ROM");
    unsigned char buffer[65536];
    Uint32 crc = 0;
    while (rom) {
        rom.read(reinterpret_cast<char *>(buffer),sizeof buffer);
        crc = crc32(crc,buffer,rom.gcount());
    }
    if (!rom.eof()) throw std::runtime_error("Cannot read ROM");
    return hex_id(crc);
}

Options load_options(const char *dir, Uint32 crc) {
    Preferences p(dir);
    string prefix = hex_id(crc)+".";
    Options o{};
    o.slot = p.index(prefix+"slot",10);
    if(!o.slot) o.slot=1;
    o.shader = p.index(prefix+"shader",4);
    if (!o.shader) o.shader = p.index("shader",4);
#ifdef GBADUO_SLANG
    for(auto key:{prefix+"shader",string("shader")}) {
        auto raw=p.get(key);
        if(p.index(key,4)) break;
        if(raw.size()<42 || raw[40]!='/' || raw.find_first_not_of("0123456789abcdef")!=40) continue;
        auto root=fs::path(dir)/"shaders"/raw.substr(0,40);
        auto name=raw.substr(41);
        std::error_code ec;
        if(name.find("..")!=string::npos || fs::path(name).is_absolute() ||
           name.size()>=sizeof o.preset || root.string().size()>=sizeof o.library ||
           !fs::is_regular_file(root/(name+".ready"),ec)) continue;
        SDL_strlcpy(o.preset,name.c_str(),sizeof o.preset);
        SDL_strlcpy(o.library,root.c_str(),sizeof o.library);
        break;
    }
#endif
    o.color = p.index(prefix+"color",3);
    if (!o.color) o.color = p.index("color",3);
    o.aspect = p.index("aspect",4);
    o.tilt = p.index("tilt",3);
    o.integer = p.index("integer",2);
    o.spanish = p.spanish();
    o.perf = p.index("perf",3);
    o.auto_save = p.index("autoSave",2);
    o.auto_load = p.index("autoLoad",2);
    o.cheats = p.index(prefix+"cheats",2);
    auto binding=[&](int i,int fallback) {
        string key="button"+std::to_string(i);
        int n=p.index(key,RIGHT_TRIGGER+2);
        return n?n-1:p.get(key)=="-1"?-1:fallback;
    };
    for(int i=0;i<10;++i) o.buttons[i]=binding(i,-1);
    o.modifier=binding(18,-1);
    for(int i=0;i<9;++i) {
        int target=i==8?19:i+10;
        o.actions[i]=binding(target,i==2?RIGHT_TRIGGER:i==4?LEFT_TRIGGER:-1);
        if(p.index("chord"+std::to_string(target),2)) {
            if(o.modifier<0) o.actions[i]=-1;
            o.chords|=1u<<i;
        }
    }
    o.toggle=p.index("toggle",2);
    o.touch=p.index("touch",2);
    o.companion=p.index("companion",3);
    o.layout=decode_layout(p.get("positions"));
    o.hardcore=p.index("hardcore",2);
    if(o.hardcore) {
        o.auto_save=o.auto_load=o.cheats=0;
        for(int i:{0,1,2,4,5,6}) o.actions[i]=-1;
    }
    return o;
}

// Explicit imports keep a backup. Reconciliation handles conflict copies separately.
void sync_file(const fs::path &source, const fs::path &target,bool backup) {
    if (fs::exists(target) && fs::equivalent(source,target)) return;
    if (fs::exists(target)) {
        if (fs::is_symlink(target) || !fs::is_regular_file(target)) throw std::runtime_error("Invalid save destination");
        if (fs::file_size(source)==fs::file_size(target) && game_id(source)==game_id(target)) return;
        if (backup) fs::copy_file(target,target.string()+".bak-"+std::to_string(SDL_GetPerformanceCounter()));
    }
    fs::path tmp = target.string()+".tmp-"+std::to_string(SDL_GetPerformanceCounter());
    fs::copy_file(source,tmp);
    if (game_id(source)!=game_id(tmp)) throw std::runtime_error("Save verification failed");
    fs::rename(tmp,target);
}

void import_save(const fs::path &file, const fs::path &dest) {
    auto size = fs::file_size(file);
    if (!size || size>1024*1024) throw std::runtime_error("Invalid save size");
    sync_file(file,dest);
    auto state = dest;
    state.replace_extension(".auto");
    if (fs::exists(state)) fs::rename(state,state.string()+".bak-"+std::to_string(SDL_GetPerformanceCounter()));
}

struct JpegError {
    jpeg_error_mgr error;
    std::jmp_buf jump;
};
static SDL_Surface *jpeg_surface(FILE *input) {
    jpeg_decompress_struct reader{};
    JpegError err{};
    SDL_Surface *volatile image=nullptr;
    reader.err=jpeg_std_error(&err.error);
    err.error.error_exit=[](j_common_ptr c){std::longjmp(reinterpret_cast<JpegError *>(c->err)->jump,1);};
    if(setjmp(err.jump)) {
        SDL_DestroySurface(image);
        jpeg_destroy_decompress(&reader);
        return nullptr;
    }
    jpeg_create_decompress(&reader);
    jpeg_stdio_src(&reader,input);
    jpeg_read_header(&reader,TRUE);
    if(reader.image_width<=4096 && reader.image_height<=4096) {
        reader.out_color_space=JCS_RGB;
        jpeg_start_decompress(&reader);
        image=SDL_CreateSurface(reader.output_width,reader.output_height,SDL_PIXELFORMAT_RGB24);
        if(image) {
            while(reader.output_scanline<reader.output_height) {
                JSAMPROW row=static_cast<Uint8 *>(image->pixels)+reader.output_scanline*image->pitch;
                jpeg_read_scanlines(&reader,&row,1);
            }
            jpeg_finish_decompress(&reader);
        }
    }
    jpeg_destroy_decompress(&reader);
    return image;
}

// libwebp is optional on handheld distributions. Load it only for a WebP file.
static SDL_Surface *webp_surface(const fs::path &file) {
#ifdef __APPLE__
    static auto library=SDL_LoadObject("libwebp.7.dylib");
#else
    static auto library=SDL_LoadObject("libwebp.so.7");
#endif
    if(!library) return nullptr;
    using Info=int (*)(const Uint8 *,size_t,int *,int *);
    using Decode=Uint8 *(*)(const Uint8 *,size_t,Uint8 *,size_t,int);
    static auto info=reinterpret_cast<Info>(SDL_LoadFunction(library,"WebPGetInfo"));
    static auto decode=reinterpret_cast<Decode>(SDL_LoadFunction(library,"WebPDecodeRGBAInto"));
    std::error_code ec;
    auto n=fs::file_size(file,ec);
    if(!info || !decode || ec || n>16*1024*1024)return nullptr;
    std::vector<Uint8> bytes(n);
    std::ifstream in(file,std::ios::binary);
    int w=0,h=0;
    if(!in.read(reinterpret_cast<char *>(bytes.data()),n) || !info(bytes.data(),n,&w,&h) ||
        w<=0 || h<=0 || w>4096 || h>4096)return nullptr;
    auto image=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
    if(image && !decode(bytes.data(),n,static_cast<Uint8 *>(image->pixels),image->pitch*h,image->pitch)){
        SDL_DestroySurface(image);
        return nullptr;
    }
    return image;
}

SDL_Surface *read_cover(const fs::path &file) {
    FILE *input=fopen(file.c_str(),"rb");
    if(!input) return nullptr;
    if(fgetc(input)==255 && fgetc(input)==216) {
        rewind(input);
        auto image=jpeg_surface(input);
        fclose(input);
        return image;
    }
    rewind(input);
    char magic[12];
    bool webp=fread(magic,1,sizeof magic,input)==sizeof magic && !SDL_memcmp(magic,"RIFF",4) &&
              !SDL_memcmp(magic+8,"WEBP",4);
    fclose(input);
    if(webp)return webp_surface(file);
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&img,file.c_str())) return nullptr;
    SDL_Surface *surface = nullptr;
    if (img.width<=4096 && img.height<=4096) {
        img.format = PNG_FORMAT_RGBA;
        surface = SDL_CreateSurface(img.width,img.height,SDL_PIXELFORMAT_RGBA32);
        if (surface && !png_image_finish_read(&img,nullptr,surface->pixels,surface->pitch,nullptr)) {
            SDL_DestroySurface(surface);
            surface = nullptr;
        }
    }
    png_image_free(&img);
    return surface;
}

void save_slot(const char *dir,Uint32 crc,int slot) {
    try { Preferences(dir).set(hex_id(crc)+".slot",std::to_string(slot)); }
    catch(const std::exception &e) { SDL_Log("Save slot: %s",e.what()); }
}
