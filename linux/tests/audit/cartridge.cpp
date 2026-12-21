// One isolated ROM + optional pack per process. Never open a save in the source tree.
#include "pack_runtime.h"
#include <mgba/core/core.h>
#include <fstream>
#include <iostream>
#include <memory>
using namespace packs;

static void exportSprites(Obj obj,const fs::path &out,std::set<string> &seen) {
    if(json_object_is_type(obj,json_type_object)){
        json_object_object_foreach(obj,k,v){exportSprites(v,out,seen);}
    }else if(json_object_is_type(obj,json_type_array)){
        for(int i=0;i<count(obj);i++)exportSprites(at(obj,i),out,seen);
    }else if(json_object_is_type(obj,json_type_string)){
        auto key=str(obj);
        if(key.rfind("gfx:",0)!=0 || !seen.insert(key).second)return;
        int w=0,h=0;
        auto data=gbaduo_script_image(key.c_str(),&w,&h);
        if(data){
            std::ofstream sprite(out/digest(key),std::ios::binary);
            sprite.write((char*)&w,4);sprite.write((char*)&h,4);
            sprite.write((char*)data,w*h*4);free(data);
        }
    }
}

int main(int argc,char **argv) try {
    if(argc!=5 || !SDL_Init(SDL_INIT_VIDEO))throw std::runtime_error("audit ROM PACK_OR_DASH WORK OUT");
    fs::path rom=argv[1],dir=argv[3],out=argv[4];
    auto crc=game_id(rom);
    auto core=mCoreFind(rom.c_str());
    if(!core || !core->init(core))throw std::runtime_error("unrecognized ROM");
    mCoreInitConfig(core,nullptr);
    if(!mCoreLoadFile(core,rom.c_str()))throw std::runtime_error("load ROM");
    Uint32 hash=0;
    core->checksum(core,&hash,mCHECKSUM_CRC32);
    if(hash!=std::stoul(crc,nullptr,16))throw std::runtime_error("CRC differs from mGBA");
    if(fs::exists(dir/"copy.sav") && !mCoreLoadSaveFile(core,(dir/"copy.sav").c_str(),false))
        throw std::runtime_error("save load");
    std::vector<color_t> pixels(256*256);
    core->setVideoBuffer(core,pixels.data(),256);
    core->reset(core);
    core->runFrame(core);
    PackRuntime *rt=nullptr;
    if(string(argv[2])!="-"){
        auto p=install(dir,argv[2]);
        assign(dir,crc,p.id);
        rt=pack_start(dir.c_str(),core,hash);
        if(!rt)throw std::runtime_error(pack_error(nullptr));
    }
    // Layout-only comparison for local packs without a matching cartridge.
    // Start with the script-free Classic fixture. No code from the inspected
    // pack is loaded or evaluated, and no ROM data is passed to its layout.
    if (auto layout = SDL_getenv("AUDIT_LAYOUT_ONLY")) {
        if (!rt || rt->pack.id != "example-classic") throw std::runtime_error("Expected Classic fixture");
        rt->pack = Pack(layout);
        rt->ui = parse("{}");
        rt->snapshot = parse("{}");
        auto renderer = canvas(rt->pack);
        auto image = renderer->render(*rt, 538, 468);
        if (!image || !SDL_SaveBMP(image, (out/"linux.bmp").c_str())) throw std::runtime_error(SDL_GetError());
        std::ofstream(out/"snapshot.json") << "{}";
        std::ofstream(out/"ui.json") << "{}";
        std::ofstream(out/"pass") << rt->hits.size();
        pack_stop(rt);
        core->deinit(core);
        return 0;
    }
    int hits=0;
    for(int i=1;i<=360;++i){
        core->runFrame(core);
        if(!rt)continue;
        pack_frame(rt,240,160);
        if(!rt->reason.empty())throw std::runtime_error(rt->reason);
        if(i==180 || i==360){
            auto image=pack_surface(rt,538,468);
            if(!image || !rt->reason.empty())throw std::runtime_error(rt->reason);
            hits=rt->hits.size();
            if(i==360){
                if(SDL_getenv("AUDIT_OPEN") && rt->hits.size()==1 && str(rt->hits[0].action.get()).find("openEarly")!=string::npos){
                    rt->activateHit(0,nullptr);
                    image=pack_surface(rt,538,468);
                    if(!image || !rt->reason.empty())throw std::runtime_error("open: "+rt->reason);
                    hits=rt->hits.size();
                    std::ofstream(out/"opened")<<hits;
                }
                // A transient Lua error can leave a frame containing only emulator metadata.
                if (rt->failures) throw std::runtime_error("Lua update failed during visual capture");
                std::set<string> seen;
                exportSprites(rt->snapshot.get(),out,seen);
                exportSprites(rt->ui.get(),out,seen);
                if(!SDL_SaveBMP(image,(out/"linux.bmp").c_str()))throw std::runtime_error(SDL_GetError());
                std::ofstream(out/"snapshot.json")<<str(rt->snapshot.get());
                std::ofstream(out/"ui.json")<<str(rt->ui.get());
            }
        }
    }
    if(rt){
        auto landscape=pack_surface(rt,960,540);
        auto portrait=pack_surface(rt,540,619);
        if(!landscape || !portrait || !rt->reason.empty())throw std::runtime_error("resize: "+rt->reason);
        pack_stop(rt);
    }
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
    std::ofstream(out/"pass")<<hits;
    return 0;
} catch(const std::exception &e){std::cerr<<"AUDIT: "<<e.what()<<std::endl;return 1;}
