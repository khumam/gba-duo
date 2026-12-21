#include "audio_control.h"
#include "quick.h"
#include "hotkeys.h"
#include "stretch.h"
#include "release.h"
#include "pack_store.h"
#include "achievements.h"
#include "settings.h"
#include <fstream>
#include <stdexcept>
#include <zlib.h>

static void check(bool ok,const char *message) {
    if (!ok) throw std::runtime_error(message);
}

static string read(const fs::path &file) {
    std::ifstream in(file,std::ios::binary);
    return string(std::istreambuf_iterator<char>(in),{});
}

static void write(const fs::path &file,const string &data) {
    std::ofstream(file,std::ios::binary)<<data;
}

static string crc(const string &bytes) {
    auto v=crc32(0,reinterpret_cast<const Bytef *>(bytes.data()),bytes.size());
    return {char(v),char(v>>8),char(v>>16),char(v>>24)};
}

static void test_patches(const fs::path &tmp,const fs::path &rom) {
    auto ips=tmp/"ips.ips";
    write(ips,string("PATCH\0\0\1\0\1XEOF",14));
    check(read(patch_copy(rom,ips))=="aXc","IPS");
    for (bool ups:{true,false}) {
        auto patch=tmp/(ups?"ups.ups":"bps.bps");
        string data=ups?string("UPS1\x83\x83\x81\x3a\0",9):string("BPS1\x83\x83\x80\x89" "aXc",11);
        data+=crc("abc")+crc("aXc");
        data+=crc(data);
        write(patch,data);
        check(read(patch_copy(rom,patch))=="aXc","UPS / BPS");
        data[5]^=1;
        write(patch,data);
        bool failed=false;
        try { patch_copy(rom,patch); } catch(const std::exception &) {failed=true;}
        check(failed && read(rom)=="abc","invalid patch or changed source ROM");
    }
}

int main() {
    auto tmp=fs::temp_directory_path()/("settings-"+std::to_string(SDL_GetPerformanceCounter()));
    auto root=tmp/"games";
    fs::create_directories(root);
    {
        Options opt{};
        int slot=0;
        QuickMenu *menu=nullptr;
        auto key=[&](SDL_Keycode k){
            SDL_Event e{};
            e.type=SDL_EVENT_KEY_DOWN;
            e.key.key=k;
            return quick_input(menu,nullptr,&e,&slot);
        };
        for(bool hardcore:{false,true}) {
            opt.hardcore=hardcore;
            menu=quick_open(tmp.c_str(),1,&opt,false,2,1);
            check(menu!=nullptr,"quick menu");
            key(SDLK_DOWN);
            if(hardcore) check(key(SDLK_RETURN)==Q_SHADER,"Hardcore skips states and speed controls");
            else {
                check(key(SDLK_RETURN)==Q_NONE,"open save picker");
                key(SDLK_DOWN);
                check(key(SDLK_RETURN)==Q_SAVE && slot==2,"save slot 2");
                check(key(SDLK_ESCAPE)==Q_RESUME,"cancel slot picker resumes");
            }
            quick_close(menu);
        }
        menu=quick_confirm_exit(tmp.c_str());
        check(menu && key(SDLK_RETURN)==Q_RESUME && key(SDLK_ESCAPE)==Q_RESUME,"safe exit default");
        key(SDLK_RIGHT);
        check(key(SDLK_RETURN)==Q_QUIT,"explicit exit");
        quick_close(menu);
        Hotkeys keys{};
        opt.modifier=SDL_GAMEPAD_BUTTON_BACK;
        opt.actions[0]=SDL_GAMEPAD_BUTTON_SOUTH;
        opt.chords=1;
        auto pressButton=[&](int b,bool down){hotkey_event(&keys,&opt,b,down);};
        pressButton(opt.modifier,true);
        check(!game_buttons(&keys,&opt),"hold modifier");
        pressButton(opt.modifier,false);
        for(int n=0;n<3;++n)check(game_buttons(&keys,&opt)==key_mask(opt.modifier),"three-frame tap");
        check(!game_buttons(&keys,&opt),"tap over");
        pressButton(opt.modifier,true);
        pressButton(opt.actions[0],true);
        check(keys.edges==1 && !game_buttons(&keys,&opt),"chord without game input");
        pressButton(opt.modifier,false);
        check(!game_buttons(&keys,&opt),"release modifier first");
        pressButton(opt.actions[0],false);
        check(!keys.actions && !game_buttons(&keys,&opt),"release chord");
        pressButton(opt.modifier,true);
        pressButton(SDL_GAMEPAD_BUTTON_EAST,true);
        pressButton(SDL_GAMEPAD_BUTTON_EAST,false);
        pressButton(opt.modifier,false);
        check(!game_buttons(&keys,&opt),"unused chord is consumed");
        Stretch stretch{};
        stretch_init(&stretch);
        for(int speed=2;speed<=4;++speed) {
            int frames=0;
            for(int i=0;i<speed*12;++i) {
                short samples[256];
                for(auto &v:samples)v=1234;
                int n=stretch_pcm(&stretch,samples,128,speed);
                frames+=n;
                for(int j=0;j<n*2;++j)check(abs(samples[j]-1234)<=1,"overlap gain");
            }
            check(frames==1024,"audio speed and reset");
        }
    }
    {
        auto control=audio_control(96000,512);
        check(control.rate==48000 && control.target==2400,"50ms target with fallback rate");
        check(SDL_fabs(audio_rate(&control,0)-48240)<0.001 && SDL_fabs(audio_rate(&control,4800)-47760)<0.001,"audio drift limit");
        audio_stall(&control,100);
        audio_stall(&control,2099);
        check(control.target==2880,"10ms raise and two second cooldown");
        for(int i=1;i<=8;++i)audio_stall(&control,100+i*2000);
        check(control.target==4800 && audio_rate(&control,4800)==48000,"bounded target");
        check(audio_control(44100,3000).target==3000,"device minimum");
        check(ra_pause_now(nullptr,true,false),"offline pause");
        ra_time_jumped(nullptr);
    }
    check(!ra_hardcore(false) && ra_hardcore(true)==bool(EXPECT_HARDCORE),"RA approval gate");
    string bytes(256,0);
    bytes.replace(0,6,"\x7f" "ELF\2\1",6);
    bytes.replace(8,3,"AI\2",3);
    bytes[18]=release::filename().find("aarch64")!=string::npos?char(183):char(62);
    auto image=tmp/release::filename();
    write(image,bytes);
    fs::permissions(image,fs::perms::owner_all);
    auto updated=bytes+"v2";
    auto hash=packs::digest(updated);
    auto name=release::filename();
    string metadata=R"({"tag_name":"v9.0.0","assets":[{"name":")"+name+
        R"(","browser_download_url":"https://github.com/khumam/gba-duo/releases/download/v9.0.0/)"+name+
        R"(","digest":"sha256:)"+hash+R"("}]})";
    auto candidate=release::select(metadata);
    check(candidate.available() && candidate.sha256==hash,"release selection");
    check(!release::select(R"({"tag_name":"v0.0.1","assets":[]})").available(),"no downgrade");
    bool rejected=false;
    try{release::replaceImage(image,updated,"wrong");}catch(...){rejected=true;}
    check(rejected && read(image)==bytes,"failed update preserves executable");
    release::replaceImage(image,updated,hash);
    check(read(image)==updated && read(image.string()+".previous")==bytes,"update and backup");
    auto rom=root/"Alpha.gba";
    write(rom,"abc");
    write(root/"Beta.gb","def");
    Shelf shelf(tmp,root.c_str());
    {
        check(shelf.current().checksum()=="352441c2","ROM checksum");
        auto cache=tmp/"rom-index-v1";
        auto stamp=fs::last_write_time(cache);
        Shelf warm(tmp,root.c_str());
        check(warm.current().checksum()=="352441c2" && fs::last_write_time(cache)==stamp,"persistent ROM index hit");
        auto original=fs::last_write_time(rom);
        write(rom,"xyz");
        fs::last_write_time(rom,original+std::chrono::seconds(2));
        check(warm.current().checksum()==game_id(rom) && game_id(rom)!="352441c2","same-size ROM change");
        write(rom,"abc");
        shelf.scan(root);
        check(shelf.current().checksum()=="352441c2","restore ROM");
    }
    Settings menu(tmp);
    Picker picker;
    auto press=[&](Action a){menu.input(a,shelf,picker);};
    menu.show(shelf,false);
    check(menu.cards.size()==17,"global page");
    menu.cursor=6;
    press(Action::Play);
    press(Action::Down);
    press(Action::Back);
    check(load_options(tmp.c_str(),0).shader==0,"cancel");
    press(Action::Play);
    press(Action::Down);
    press(Action::Play);
    check(load_options(tmp.c_str(),0).shader==1,"global preset");
    menu.show(shelf,true);
    check(menu.cards.size()==7 && menu.cards.front().summary=="Default (LCD Grid)","game page");
    auto id=std::stoul(game_id(rom),nullptr,16);
    press(Action::Play);
    press(Action::Down);
    press(Action::Down);
    press(Action::Play);
    check(load_options(tmp.c_str(),id).shader==2 && load_options(tmp.c_str(),0).shader==1,"game override");
    press(Action::Play);
    press(Action::Up);
    press(Action::Up);
    press(Action::Play);
    check(load_options(tmp.c_str(),id).shader==1,"follow default");
    menu.prefs.set(game_id(rom)+".shader","off");
    check(load_options(tmp.c_str(),id).shader==1,"legacy Off follows default");
    menu.show(shelf,true);
    press(Action::Play);
    check(menu.cards.front().title=="Default (LCD Grid)" && menu.cards[1].summary=="In use" &&
          menu.cards[4].key=="catalog","per-game default label, active row and library");
    menu.show(shelf,false);
    menu.cursor=5;
    press(Action::Play);
    press(Action::Play);
    press(Action::Play);
    menu.capture(SDL_GAMEPAD_BUTTON_EAST);
    auto options=load_options(tmp.c_str(),id);
    check(options.buttons[0]==SDL_GAMEPAD_BUTTON_EAST && options.buttons[1]==SDL_GAMEPAD_BUTTON_SOUTH,"button swap");
    press(Action::Back);
    check(menu.page=="controls" && menu.cursor==0,"mapping back");
    press(Action::Down);
    press(Action::Play);
    press(Action::Play);
    menu.capture(RIGHT_TRIGGER);
    check(menu.confirming() && !menu.dialogMessage.empty(),"warn before removing fast-forward");
    press(Action::Back);
    check(load_options(tmp.c_str(),id).actions[2]==RIGHT_TRIGGER,"keep binding on cancel");
    press(Action::Play);
    menu.capture(SDL_GAMEPAD_BUTTON_BACK);
    press(Action::Down);
    press(Action::Play);
    menu.capture(SDL_GAMEPAD_BUTTON_BACK);
    menu.capture(SDL_GAMEPAD_BUTTON_SOUTH);
    options=load_options(tmp.c_str(),id);
    check(options.modifier==SDL_GAMEPAD_BUTTON_BACK && options.actions[7]==SDL_GAMEPAD_BUTTON_SOUTH &&
          options.chords==128 && options.actions[4]==LEFT_TRIGGER && options.actions[2]==RIGHT_TRIGGER,"chord");
    press(Action::Pack);
    check(load_options(tmp.c_str(),id).actions[7]<0,"clear hotkey");
    press(Action::Back);
    press(Action::Down);
    press(Action::Play);
    press(Action::Down);
    press(Action::Play);
    press(Action::Next);
    press(Action::Right);
    press(Action::Play);
    options=load_options(tmp.c_str(),id);
    check(options.touch && options.layout.pos[0].x>0 && menu.page=="controls","touch layout save");
    Layout layout{};
    check(touch_hit(&layout,960,540,900,398)==1 && touch_hit(&layout,960,540,150,390)==80 &&
          touch_hit(&layout,960,540,48,116)==TOUCH_MENU,"touch geometry");
    save_slot(tmp.c_str(),id,8);
    check(load_options(tmp.c_str(),id).slot==8,"slot");
    auto codes=parse_codes("cheats = 2\ncheat0_desc = \"Test\"\ncheat0_code = \"12345678 1234+ABCDEF00 2345\"\ncheat1_code = \"bad\"",true);
    check(codes.size()==1 && !codes[0].enabled && codes[0].name=="Test","parse");
    codes[0].enabled=true;
    save_codes(tmp,"alpha",codes);
    check(read(tmp/"alpha.cht")=="# Test\n12345678 1234\nABCDEF00 2345\n" && load_codes(tmp,"alpha")[0].enabled,"cheat export");
    check(parse_codes("cheats=1\ncheat0_code = ABCD:12",false)[0].value=="0112CDAB\n","GB raw");
    fs::create_directories(tmp/"catalog/gba");
    write(tmp/"catalog/gba/index.json",R"({"schemaVersion":1,"platform":"gba","entries":[{"title":"First","file":"a.cht"},{"romName":"Second","file":"b.cht","crc32s":["352441C2"]}]})");
    Job db{"database","","GBA","",game_id(rom),tmp,{}};
    std::atomic_bool cancel{false};
    auto results=db.run(cancel);
    check(results.size()==2 && results.front().enabled && results.front().value=="b.cht","offline database");
    menu.prefs.set(game_id(rom)+".cheats","1");
    menu.show(shelf,false);
    menu.cursor=15;
    press(Action::Play);
    check(menu.page=="ra" && menu.cursor==2,"account page");
    press(Action::Down);
    press(Action::Play);
    press(Action::Down);
    press(Action::Play);
    options=load_options(tmp.c_str(),id);
    check(options.hardcore && !options.cheats && options.actions[2]<0 && options.actions[4]<0,"hardcore");
    menu.prefs.set("hardcore","");
    check(parse_codes("cheats=1\ncheat0_code = 012+ABC+DEF",false)[0].value=="012-ABC-DEF\n","GB Genie");
    check(menu.alphabet().size()==50,"controller keyboard");
    menu.editing="username";
    SDL_Event event{};
    event.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    for(auto button:{SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_START}) {
        event.gbutton.button=button;
        menu.textInput(event,shelf);
    }
    check(menu.username=="1" && menu.editing.empty(),"gamepad text entry");
#ifdef GBADUO_SLANG
    auto shaders=tmp/"shaders";
    string revision(40,'a');
    fs::create_directory(shaders);
    write(shaders/"catalog",revision+"\ncrt/Test.slangp\n../bad.slangp\n");
    Job shaderJob{"catalog","","","","",tmp,{}};
    auto presets=shaderJob.run(cancel);
    check(presets.size()==1 && presets[0].name=="crt/Test.slangp","offline shader catalog");
    menu.listing=presets;
    menu.push("catalog",shelf);
    press(Action::Play);
    check(menu.page=="catalog/crt" && menu.cards[0].key=="get/crt/Test.slangp","shader navigation");
#endif
    auto mirror=tmp/"mirror";
    fs::create_directory(mirror);
    auto local=tmp/(game_id(rom)+".sav");
    menu.prefs.set("mirror",mirror.string());
    write(mirror/"Alpha.sav","loose");
    mirror_saves(tmp.c_str(),id,rom.c_str(),false);
    auto remote=mirror/"gba/Alpha [352441C2]/game.sav";
    check(read(local)=="loose" && read(remote)=="loose","import loose save");
    auto packFile=remote.parent_path()/"pack.json";
    auto keyId=game_id(rom);
    packs::assign(tmp,keyId,"first","local-only");
    mirror_saves(tmp.c_str(),id,nullptr,true);
    check(read(packFile)==R"({"packId":"first"})","only export pack ID");
    sync_library(tmp,mirror);
    check(packs::regionApproved(tmp,keyId,"local-only"),"preserve local approval");
    write(packFile,R"({"packId":"second","regionApproval":"foreign","write":true})");
    sync_library(tmp,mirror);
    check(read(tmp/(keyId+".pack"))==R"({"packId":"second"})","ignore foreign consent");
    fs::remove(packFile);
    sync_library(tmp,mirror);
    check(!fs::exists(tmp/(keyId+".pack")),"remote unassign");
    packs::assign(tmp,keyId,"first","");
    sync_library(tmp,mirror);
    packs::assign(tmp,keyId,"","");
    sync_library(tmp,mirror);
    check(!fs::exists(packFile),"local unassign");
    write(remote,"changed");
    sync_library(tmp,mirror);
    check(read(local)=="changed","restore remote");
    write(local,"ours");
    write(remote,"theirs");
    fs::last_write_time(remote,fs::last_write_time(local)+std::chrono::seconds(6));
    sync_library(tmp,mirror);
    check(read(local)=="theirs","newest save");
    bool conflict=false;
    for(auto &f:fs::directory_iterator(remote.parent_path()))
        if(f.path().string().find(".conflict-")!=string::npos && read(f.path())=="ours") conflict=true;
    check(conflict,"conflict copy");
    write(local,"session");
    write(remote,"external");
    fs::last_write_time(remote,fs::last_write_time(local)+std::chrono::seconds(4));
    write(tmp/(keyId+".auto"),"session state");
    check(mirror_saves(tmp.c_str(),id,nullptr,true) && read(remote)=="session","OUT keeps session");
    check(!fs::exists(mirror/(keyId+".auto")),"auto stays local");
    conflict=false;
    for(auto &f:fs::directory_iterator(remote.parent_path()))
        if(f.path().string().find(".conflict-")!=string::npos && read(f.path())=="external") conflict=true;
    check(conflict,"OUT preserves external conflict");
    sync_library(tmp,mirror);
    check(read(local)=="session","next start keeps session");
    write(remote,"remote only");
    check(mirror_saves(tmp.c_str(),id,nullptr,true) && read(remote)=="remote only","OUT skips remote-only change");
    sync_library(tmp,mirror);
    check(read(local)=="remote only","next start imports remote-only change");
    auto art=tmp/"art";
    fs::create_directories(art/"logos");
    write(art/"logos/Alpha.png","ignored");
    write(art/"352441c2.jpeg","candidate");
    check(artwork_match(art,shelf.current())==(art/"352441c2.jpeg").string(),"art by checksum");
    auto box=screen_fit(960,540,240,160,1,true);
    check(box.w==720 && box.h==480 && box.x==120 && box.y==30,"viewport");
    auto save=tmp/"test.sav";
    write(save,"first");
    write(tmp/"test.auto","resume");
    write(tmp/"other.sav","second");
    import_save(tmp/"other.sav",save);
    check(read(save)=="second" && !fs::exists(tmp/"test.auto"),"save import");
    int backups=0;
    for (auto &entry:fs::directory_iterator(tmp))
        if(entry.path().string().find(".bak-")!=string::npos) ++backups;
    check(backups==2,"backup");
    write(mirror/(keyId+".auto"),"old state");
    fs::rename(mirror,tmp/"offline");
    check(!import_game_save(tmp/"other.sav",tmp,keyId,mirror) && read(local)=="second","offline import");
    fs::rename(tmp/"offline",mirror);
    sync_library(tmp,mirror);
    check(read(remote)=="second" && !fs::exists(tmp/(keyId+".auto")) &&
          read(mirror/(keyId+".auto"))=="old state" && !fs::exists(tmp/(keyId+".import")),"resume offline import");
    {
        auto worker=mirror_start(tmp.c_str(),id,rom.c_str());
        check(worker && !mirror_warning(worker),"mirror session");
        write(local,"changed SRAM");
        for(int i=0;i<179;++i)mirror_frame(worker);
        check(read(remote)=="second","no premature scan");
        mirror_frame(worker);
        for(int i=0;i<200 && read(remote)!="changed SRAM";++i)SDL_Delay(5);
        check(read(remote)=="changed SRAM","background SRAM copy before exit");
        write(tmp/(keyId+".slot4"),"state");
        for(int i=0;i<50;++i)mirror_request(worker);
        mirror_finish(worker);
        check(read(remote.parent_path()/"states/slot4.ss")=="state","drain coalesced requests");
        fs::rename(mirror,tmp/"offline");
        worker=mirror_start(tmp.c_str(),id,rom.c_str());
        check(mirror_warning(worker) && !mirror_warning(worker),"warn once on missing SD");
        write(local,"local while offline");
        fs::rename(tmp/"offline",mirror);
        mirror_finish(worker);
        check(read(remote)=="local while offline","flush on reconnect");
    }
    auto extra=tmp/"second";
    fs::create_directory(extra);
    write(extra/"Gamma.gbc","ghi");
    shelf.extra.push_back(extra);
    shelf.save();
    Shelf restored(tmp,nullptr);
    check(restored.games.size()==3,"multiple folders");
    test_patches(tmp,rom);
    fs::remove_all(tmp);
}
