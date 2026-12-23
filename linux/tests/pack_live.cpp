#include "handheld.h"
// Optional integration test. Reads a separate gbaduo-companions checkout.
#include "pack_runtime.h"
#include "view.h"
#include "ambient.h"
#include "shader.h"
extern "C" {
#include "layers.h"
}
#include <mgba/core/core.h>
#include <algorithm>
#include <fstream>
#include <iostream>

using namespace packs;
static void check(bool ok, const string &message) {
    if (!ok) throw std::runtime_error(message);
}

int main(int argc, char **argv) try {
    check(argc == 2 || (argc == 3 && string(argv[2]) == "--online"),
          "pack_live <gbaduo-companions> [--online]");
    const auto repo = fs::absolute(argv[1]);
    bool online = argc == 3;
    int width=960,height=540;
    check(handheld_init(&width,&height),SDL_GetError());
    check(SDL_Init(SDL_INIT_VIDEO), SDL_GetError());
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    check(handheld_active() ? handheld_window(&window,&renderer,width,height,false) :
          SDL_CreateWindowAndRenderer("Browser", width,height, SDL_WINDOW_HIDDEN, &window, &renderer),
          SDL_GetError());
    auto dir = fs::temp_directory_path() / ("duo-browser-" + std::to_string(SDL_GetPerformanceCounter()));
    check(fs::create_directory(dir), "scratch folder");
    struct Scratch {
        fs::path dir;
        ~Scratch() {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } scratch{dir};
    if (!online) {
        fs::copy_file(repo / "companions.json", dir / "companions.json");
        fs::last_write_time(dir / "companions.json", fs::file_time_type::clock::now());
        fs::create_directory(dir / "overview");
        for (auto &r : catalog(read(dir, "companions.json", 2 * 1024 * 1024))) {
            auto source = repo / "overview" / fs::path(r.overview).filename();
            if (fs::is_regular_file(source))
                fs::copy_file(source, dir / "overview" / digest(r.overview), fs::copy_options::skip_existing);
        }
    }
    Shelf s(dir, (repo / "ROMs").c_str());
    auto libraryStamp=fs::last_write_time(dir/"rom-index-v1");
    Shelf warm(dir,(repo/"ROMs").c_str());
    check(warm.games.size()==s.games.size() && fs::last_write_time(dir/"rom-index-v1")==libraryStamp,"warm ROM index");
    std::cerr<<"ROM index: "<<warm.games.size()<<" games, warm scan OK"<<std::endl;
    Settings m(dir);
    Picker picker;
    View view;
    auto &b = m.browser;
    auto send = [&](Action a) { m.input(a, s, picker); };
    auto wait = [&] {
        auto start = SDL_GetTicks();
        while (m.task.valid() || b.preview.valid() || b.download.background.valid()) {
            m.poll(s);
            check(SDL_GetTicks() - start < 40000, "Timeout");
            SDL_Delay(5);
        }
    };
    auto capture = [&](const string &name) {
        check(view.present(renderer, s, picker, &m), SDL_GetError());
        auto screen = SDL_RenderReadPixels(renderer, nullptr);
        check(screen && SDL_SaveBMP(screen, (name + ".bmp").c_str()), "Capture");
        SDL_DestroySurface(screen);
    };
    for (auto pair :
         std::map<string, string>{{"Pkmn FireRed v1.0 (Cleaned).gba", "pokemon-firered-companion"},
                                  {"Final Fantasy VI Advance (USA).gba", "final-fantasy-vi-advance-companion"},
                                  {"Apotris (World) (v3.4.5) (Aftermarket) (Unl).gba", "apotris-companion"}}) {
        const auto &file = pair.first, &key = pair.second;
        auto it = std::find_if(s.visible.begin(), s.visible.end(),
                               [&](int i) { return fs::path(s.games[i].path).filename() == file; });
        check(it != s.visible.end(), "Missing " + file);
        s.cursor = it - s.visible.begin();
        auto rom = s.current().path;
        std::cerr << file << " " << s.current().code << std::endl;
        check(s.current().checksum()==game_id(rom),"cached CRC");
        m.showPacks(s);
        send(Action::Next);
        send(Action::Play);
        wait();
        check(!b.failed && b.mode == Browser::Matches, "Catalog: " + m.notice);
        for (size_t i = 0; i < b.rows.size() && b.current() && b.current()->id != key; ++i)
            send(Action::Down);
        check(b.current() && b.current()->exact, "No exact pack for " + s.current().code);
        capture(key + "-catalog");
        send(Action::Right);
        for (size_t i = 0; i < b.rows.size() && i < 4; i++) {
            check(view.present(renderer, s, picker, &m), "Preview render");
            wait();
        }
        check(b.images.count(key), "Missing preview for " + key);
        capture(key + "-details");
        wait();
        if (online) {
            send(Action::Play);
            send(Action::Down);
            send(Action::Play);
            send(Action::Back);
            check(!m.open && b.download.background.valid(), "background download");
            int previous = s.cursor;
            s.cursor = (s.cursor + 1) % s.visible.size();
            wait();
            s.cursor = previous;
            check(assigned(dir, m.id) == key, "Background download: " + s.message);
        } else {
            auto pack =
                install(dir, key == "apotris-companion" ? repo / (key + "-0.1.0.zip") : repo / key, key);
            m.showPacks(s);
            send(Action::Right);
            while (b.current() && b.current()->id != key)
                send(Action::Right);
            check(b.current() && b.current()->local == pack.version, "Installed pack missing");
            send(Action::Play);
            check(!m.open && assigned(dir, m.id) == key, "Apply local pack: " + m.notice);
        }
        if (online) {
            // Simulate a previous install using only the scratch manifest.
            Pack local(dir / "packs" / key);
            json_object_object_add(local.manifest.get(), "version", json_object_new_string("0.0.1"));
            std::ofstream(local.root / "manifest.json") << str(local.manifest.get());
            m.showPacks(s);
            send(Action::Right);
            check(b.current() && b.current()->update && s.current().packUpdate, "Missing update");
            capture(key + "-update");
            send(Action::Play);
            send(Action::Down);
            send(Action::Play);
            wait();
            check(!m.open && !s.current().packUpdate && Pack(local.root).version == local.version,
                  "Update: " + m.notice);
        }
        m.showPacks(s);
        send(Action::Right);
        check(b.current() && b.current()->id == key && b.active == key, "Active selection");
        capture(key + "-browser");
        wait();
        auto core = mCoreFind(rom.c_str());
        check(core && core->init(core), "core");
        mCoreInitConfig(core, nullptr);
        check(mCoreLoadFile(core, rom.c_str()), "ROM");
        std::vector<color_t> pixels(240 * 160);
        core->setVideoBuffer(core, pixels.data(), 240);
        core->reset(core);
        core->runFrame(core);
        auto rt = pack_start(dir.c_str(), core, std::stoul(m.id, nullptr, 16));
        check(rt, pack_error(rt));
        for (int i = 0; i < 180; i++) {
            core->runFrame(core);
            pack_frame(rt, 720, 540);
        }
        auto screen = pack_surface(rt, 720, 540);
        check(screen && rt->reason.empty(), pack_error(rt));
        if (s.current().code == "BPRE") {
            check(rt->hits.size() == 1, "FireRed welcome");
            SDL_Event press{};
            press.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            press.gbutton.button=SDL_GAMEPAD_BUTTON_SOUTH;
            check(pack_input(rt,window,&press,true),"FireRed controller activate");
            screen = pack_surface(rt, 720, 540);
            check(screen && rt->reason.empty() && rt->hits.size() > 1, "Open FireRed: " + rt->reason);
        }
        check(SDL_SaveBMP(screen, (key + "-runtime.bmp").c_str()), "runtime capture");
        std::cerr << key << " v" << rt->pack.version << " CRC " << m.id << " 180 frames, " << rt->hits.size()
                  << " controls" << std::endl;
        pack_stop(rt);
        m.prefs.set("language", "2");
        rt = pack_start(dir.c_str(), core, std::stoul(m.id, nullptr, 16));
        check(rt, pack_error(rt));
        string translated = key == "apotris-companion"           ? "Nivel"
                            : key == "pokemon-firered-companion" ? "MOCHILA"
                                                                 : "Rapidez";
        check(str(rt->pack.layout.get()).find(translated) != string::npos, "Spanish text: " + key);
        check(pack_surface(rt, 720, 540) && rt->reason.empty(), "Spanish layout");
        check(SDL_SaveBMP(pack_surface(rt, 720, 540), (key + "-es.bmp").c_str()), "Spanish capture");
        std::cerr << key << " ES: " << translated << std::endl;
        pack_stop(rt);
        m.prefs.set("language", "1");
        mCoreConfigDeinit(&core->config);
        core->deinit(core);
        auto sd = dir / "mirror";
        fs::create_directories(sd);
        m.prefs.set("mirror", sd.string());
        Frontend frontend{window, renderer, nullptr, nullptr, dir.c_str(), 185, 0};
        for (auto k : {SDLK_F1, SDLK_DOWN, SDLK_DOWN, SDLK_RETURN, SDLK_DOWN, SDLK_RETURN}) {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = k;
            if(handheld_active()) {
                e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                e.gbutton.button=k==SDLK_F1?SDL_GAMEPAD_BUTTON_GUIDE:
                    k==SDLK_DOWN?SDL_GAMEPAD_BUTTON_DPAD_DOWN:SDL_GAMEPAD_BUTTON_SOUTH;
            }
            check(SDL_PushEvent(&e), "Quick Menu input");
        }
        check(run_rom(&frontend, rom.c_str()) == FINISHED, "player with pack");
        check(fs::file_size(dir / (m.id + ".slot2")) > 0, "save second slot via Quick Menu");
        bool copied = false;
        for (auto &entry : fs::recursive_directory_iterator(sd)) {
            if (entry.path().filename() == "slot2.ss" &&
                game_id(entry.path()) == game_id(dir / (m.id + ".slot2")))
                copied = true;
        }
        check(copied, "mirrored slot 2");
        check(load_options(dir.c_str(),std::stoul(m.id,nullptr,16)).slot==1,"menu keeps hotkey slot");
        m.prefs.set("mirror", "");
        std::cerr << key << " Quick Menu slot 2 + mirror OK" << std::endl;
        send(Action::Pack);
        check(assigned(dir, m.id).empty(), "detach");
        m.showPacks(s);
        send(Action::Folder);
        for (size_t i = 0; i < b.rows.size() && b.current() && b.current()->id != key; ++i)
            send(Action::Down);
        check(b.current(), "manage");
        send(Action::Favorite);
        check(m.confirming() && m.choice == 0, "cancel focused on removal");
        capture(key + "-remove");
        check(m.dialogHits.size()==2 && m.dialogHits[0].x<m.dialogHits[1].x, "alert action order");
        send(Action::Right);
        send(Action::Back);
        check(fs::exists(dir / "packs" / key), "cancel keeps the pack");
        send(Action::Favorite);
        send(Action::Down);
        send(Action::Play);
        check(!fs::exists(dir / "packs" / key), "remove " + m.notice);
    }
    // Field-only ambient() may return nil on the title screen. Exercise the GBA
    // layer probe independently without fabricating game memory or granting writes.
    for(const auto &game:s.games) {
        if(game.code!="AVSP" && game.code!="AVSE" && game.code!="AB4E")continue;
        auto folder=repo/(game.code=="AB4E"?"summon-night-swordcraft-companion":"sword-of-mana-companion");
        if(!fs::exists(folder/"manifest.json"))continue;
        auto id=game.checksum();
        auto installed=install(dir,folder);
        assign(dir,id,installed.id);
        m.prefs.set(id+".ambient","1");
        auto core=mCoreFind(game.path.c_str());
        check(core && core->init(core),"ambient core");
        mCoreInitConfig(core,nullptr);
        check(mCoreLoadFile(core,game.path.c_str()),"ambient ROM");
        std::vector<color_t> frame(240*160);
        core->setVideoBuffer(core,frame.data(),240);
        core->reset(core);
        core->runFrame(core);
        auto rt=pack_start(dir.c_str(),core,std::stoul(id,nullptr,16));
        check(rt && rt->hasAmbient && rt->ambient,"ambient pack "+id+" "+pack_error(rt));
        gbaduo_layers_set(core,true);
        for(int f=0;f<60;++f) {
            core->runFrame(core);
            pack_frame(rt,240,160);
            int w=240,h=160;
            AmbientFrame light{};
            check(pack_picture(rt,frame.data(),&w,&h,960,540,&light)!=nullptr,"ambient frame");
        }
        auto depth=gbaduo_layers_depth();
        check(depth && gbaduo_layers_frames()==60,"depth count");
        for(size_t i=0;i<frame.size();++i)check((frame[i]>>24)==depth[i],"depth alpha");
#ifdef GBADUO_SLANG
        if(SDL_getenv("GBADUO_TEST_GLES")) {
            // Exercise the real title frame and depth even if Lua intentionally
            // returns nil outside a field. Only the test light is supplied here.
            AmbientFrame testLight{};
            testLight.active=testLight.needsDepth=testLight.depth=true;
            gbaduo_layers_world(&testLight.x,&testLight.y);
            for(int i=AMB_SATURATION;i<=AMB_TINT_B;++i)testLight.values[i]=1;
            testLight.values[AMB_SHADOW]=.25f;
            testLight.values[AMB_SHADOW_LENGTH]=4;
            testLight.values[AMB_RIM]=.12f;
            testLight.values[AMB_SUN_X]=-.65f;
            Options options{};
            options.tilt=1;
            std::vector<Uint32> output(800*533);
            auto effect=effect_create(options);
            check(effect && effect_draw(effect,frame.data(),240,160,output.data(),800,533,&testLight),
                  "real frame GLES + fractional scale + tilt");
            effect_destroy(effect);
            std::cerr<<id<<" GLES real frame + test light OK"<<std::endl;
        }
#endif
        gbaduo_layers_set(core,false);
        check(!gbaduo_layers_on(),"probe detached");
        pack_stop(rt);
        mCoreConfigDeinit(&core->config);
        core->deinit(core);
        std::cerr<<installed.id<<" "<<id<<" ambient + layer probe OK"<<std::endl;
    }
    // Real writable frame hooks must ask without any click. Always deny in this test.
    m.prefs.set("writes", "1");
    for (const auto &game : s.games) {
        if (game.code != "BZME" && game.code != "BZMP" && game.code != "BPRE") continue;
        const string id = game.checksum();
        bool zelda = id == "abcebbb1" || id == "e8637292";
        if (!zelda && id != "d8900587") continue;
        for (string suffix : {"-companion", "-simple-companion"}) {
            auto folder = repo / ((zelda ? "zelda-the-minish-cap" : "pokemon-unbound") + suffix);
            if (!fs::exists(folder / "manifest.json")) continue;
            auto installed = install(dir, folder);
            assign(dir, id, installed.id);
            auto core = mCoreFind(game.path.c_str());
            check(core && core->init(core), "frame hook core");
            mCoreInitConfig(core, nullptr);
            check(mCoreLoadFile(core, game.path.c_str()), "frame hook ROM");
            std::vector<color_t> frame(240 * 160);
            core->setVideoBuffer(core, frame.data(), 240);
            core->reset(core);
            core->runFrame(core);
            auto rt = pack_start(dir.c_str(), core, std::stoul(id, nullptr, 16));
            check(rt, pack_error(rt));
            pack_frame(rt, 240, 160);
            check(rt->hasFrame && rt->asking && !rt->mayWrite(), "frame permission " + installed.id);
            auto prompt = pack_surface(rt, 960, 540);
            check(prompt && rt->promptShown, "consent visible");
            rt->click(0);
            for (int f = 0; f < 30; ++f) {
                core->runFrame(core);
                pack_frame(rt, 240, 160);
            }
            check(!rt->asking && rt->consent == "no" && !rt->mayWrite(), "frame denial");
            pack_stop(rt);
            mCoreConfigDeinit(&core->config);
            core->deinit(core);
            std::cerr << installed.id << " " << id << " frame prompt + deny OK" << std::endl;
        }
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    handheld_shutdown();
    SDL_Quit();
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
