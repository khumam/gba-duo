#include "rom_archive.h"
// See library/RomPatch.kt. Never write into an existing ROM.
#include <algorithm>
#include "settings.h"
#include <fstream>
#include <zlib.h>

namespace {
using Bytes = std::vector<unsigned char>;
constexpr size_t limit = 64*1024*1024;
void require(bool valid) {
    if (!valid) throw std::runtime_error("Patch is damaged or for another ROM");
}
Bytes read(const fs::path &file) {
    auto n=fs::file_size(file);
    require(n>0 && n<=limit);
    Bytes bytes(n);
    std::ifstream in(file,std::ios::binary);
    require(bool(in.read(reinterpret_cast<char *>(bytes.data()),n)));
    return bytes;
}
struct Reader {
    const Bytes &data;
    size_t pos, end;
    unsigned byte() { require(pos<end); return data[pos++]; }
    unsigned big(int n) {
        unsigned result=0;
        while(n--) result=result*256+byte();
        return result;
    }
    size_t number() {
        size_t result=0;
        for(size_t factor=1;factor<=1u<<28;factor*=128) {
            unsigned c=byte();
            result+=(c&127)*factor;
            require(result<=limit*4);
            if (c&128) return result;
            result+=factor*128;
        }
        throw std::runtime_error("Invalid patch number");
    }
};
Bytes apply_bytes(const Bytes &rom,const Bytes &patch) {
    string magic(patch.begin(),patch.begin()+std::min<size_t>(5,patch.size()));
    if (magic=="PATCH") {
        Bytes out=rom;
        Reader in{patch,5,patch.size()};
        while(true) {
            unsigned offset=in.big(3);
            if (offset==0x454f46) {
                if (in.end-in.pos==3) {
                    unsigned cut=in.big(3);
                    if(cut && cut<out.size()) out.resize(cut);
                }
                require(in.pos==in.end);
                return out;
            }
            unsigned length=in.big(2);
            bool run=!length;
            if(run) length=in.big(2);
            unsigned value=run?in.byte():0;
            if(out.size()<offset+length) out.resize(offset+length);
            for(unsigned i=0;i<length;++i) out[offset+i]=run?value:in.byte();
        }
    }
    bool ups=magic.substr(0,4)=="UPS1";
    require(patch.size()>=16 && (ups || magic.substr(0,4)=="BPS1"));
    Reader in{patch,4,patch.size()-12};
    auto little=[&](size_t i) {
        return unsigned(patch[i]) | unsigned(patch[i+1])<<8 | unsigned(patch[i+2])<<16 | unsigned(patch[i+3])<<24;
    };
    require(crc32(0,patch.data(),patch.size()-4)==little(in.end+8));
    auto source=in.number(),target=in.number();
    auto from=little(in.end),to=little(in.end+4);
    auto crc=crc32(0,rom.data(),rom.size());
    if (ups && crc==to && rom.size()==target) {
        std::swap(source,target);
        std::swap(from,to);
    }
    require(source==rom.size() && crc==from && target>0 && target<=limit);
    Bytes out(target);
    size_t pos=0;
    if(ups) {
        std::copy_n(rom.begin(),std::min(source,target),out.begin());
        while(in.pos<in.end) {
            pos+=in.number();
            while(auto c=in.byte()) {
                require(pos<std::max(source,target));
                if (pos<target) out[pos]^=c;
                ++pos;
            }
            ++pos;
        }
    } else {
        auto skip=in.number();
        require(skip<=in.end-in.pos);
        in.pos+=skip;
        int64_t offsets[2]={};
        while(in.pos<in.end) {
            auto cmd=in.number(),op=cmd&3,count=(cmd>>2)+1;
            require(count<=target-pos);
            if (op>=2) {
                auto delta=in.number();
                offsets[op-2]+=(delta&1?-1:1)*int64_t(delta>>1);
            }
            while(count--) {
                if(op==0) { require(pos<source); out[pos]=rom[pos]; }
                else if(op==1) out[pos]=in.byte();
                else {
                    auto at=offsets[op-2]++;
                    require(at>=0 && size_t(at)<(op==2?source:pos));
                    out[pos]=op==2?rom[at]:out[at];
                }
                ++pos;
            }
        }
        require(pos==target);
    }
    require(crc32(0,out.data(),out.size())==to);
    return out;
}
}

fs::path patch_copy(const fs::path &rom,const fs::path &patch) {
    auto source=roms::archived(rom)?roms::unpack(rom):roms::Entry{rom,read(rom)};
    auto data=apply_bytes(source.bytes,read(patch));
    auto dest=rom.parent_path()/(rom.stem().string()+" - "+patch.stem().string()+source.filename.extension().string());
    auto f=std::fopen(dest.c_str(),"wbx");
    if (!f) throw std::runtime_error("Cannot create patched copy. Check name and permissions.");
    bool ok=std::fwrite(data.data(),1,data.size(),f)==data.size();
    if (std::fclose(f)!=0 || !ok) {
        fs::remove(dest);
        throw std::runtime_error("Could not write patched ROM");
    }
    return dest;
}
