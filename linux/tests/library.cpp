#include "view.h"
#include "pack_store.h"
#include "quick.h"
#include "ra_ui.h"
#include <fstream>
#include <stdexcept>

static void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

static void press(SDL_GamepadButton button) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    e.gbutton.button = button;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    SDL_PushEvent(&e);
}

static void trigger() {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    for (int value : {22000, 30000, 0}) {
        e.gaxis.value = value;
        SDL_PushEvent(&e);
    }
}

static void capture(Frontend &app, Shelf &s, const char *file, Settings *menu=nullptr) {
    View view;
    view.clockVisible=string(file)=="clock.bmp";
    check(view.present(app.renderer, s, {}, menu), "Render failed");
    auto pixels = SDL_RenderReadPixels(app.renderer, nullptr);
    check(pixels && SDL_SaveBMP(pixels, file), "Capture failed");
    SDL_DestroySurface(pixels);
}

int main() {
    check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "SDL init");
    auto tmp = fs::temp_directory_path() / ("gbaduo-test-" + std::to_string(SDL_GetPerformanceCounter()));
    fs::create_directories(tmp / "roms" / "sub");
    auto root = tmp / "roms";
    for (auto name : {"Echo.gba", "Aerial Drift (USA).GBA", "Blue River.gbc", "Coral Bay.gb",
                      "Daybreak.gba", "Flame Runner.gbc", "Green Valley.gba", "skip.txt"})
        std::ofstream(root / name).put(' ');
    std::ofstream(root / "sub" / "Island, The - Beyond [!].gb").put(' ');
    // A synthetic ARM branch-to-self cartridge for the actual library -> player -> library loop.
    string rom(32768, '\0');
    rom.replace(0, 4, "\xfe\xff\xff\xea");
    rom[0xb2] = char(0x96);
    rom.replace(0xac, 4, "TEST");
    std::ofstream(root / "Daybreak.gba", std::ios::binary) << rom;
    Frontend app{};
    app.save_dir = tmp.c_str();
    check(SDL_CreateWindowAndRenderer("test", 960, 540, 0, &app.window, &app.renderer), "window");
    Shelf s(tmp, root.c_str());
    check(s.visible.size() == 8 && s.current().title == "Aerial Drift", "scan and sort");
    s.cursor = 7;
    check(s.current().title == "The Island: Beyond", "title cleanup");
    s.cursor = 3;
    capture(app, s, "shelf.bmp");
    if (const char *fixtures = SDL_getenv("GBADUO_REAL_LIBRARY")) {
        fs::path source(fixtures), state = tmp / "real", games = state / "games";
        fs::create_directories(games);
        auto rom = source / "ROMs" / "Pkmn FireRed v1.0 (Cleaned).gba";
        fs::copy_file(rom, games / rom.filename());
        fs::copy_file(source / "companions.json", state / "companions.json");
        auto pack = packs::install(state, source / "pokemon-firered-companion");
        Shelf library(state, games.c_str());
        check(library.visible.size() == 1 && library.current().code == "BPRE", "FireRed header");
        auto crc = library.current().checksum();
        packs::assign(state, crc, pack.id, "");
        library.refreshPacks();
        check(library.current().hasPack, "real pack assigned");
        capture(app, library, "real-shelf.bmp");
        Settings settings(state);
        settings.showPacks(library);
        capture(app, library, "real-picker.bmp", &settings);
        settings.items.clear();
        auto &browser = settings.browser;
        browser.offline = true;
        browser.rebuild(library, crc, packs::Browser::ShelfView, pack.id);
        check(browser.current() && browser.current()->id == pack.id, "real pack catalog");
        for (auto &item : browser.rows) {
            browser.attempted.insert(item.id);
            auto image = source / "overview" / (item.id + "-overview.png");
            if (auto preview=read_cover(image)) browser.images[item.id].reset(preview,SDL_DestroySurface);
        }
        check(browser.images.count(pack.id), "local FireRed overview");
        capture(app, library, "real-browser.bmp", &settings);
    }
    {
        auto scratch = tmp / "ra";
        fs::create_directory(scratch);
        auto id = s.current().checksum();
        Settings account(scratch);
        account.prefs.set("raUser", "Tester");
        auto file = scratch / (id + ".achievements");
        std::ofstream(file) << R"({"format":2,"user":"tester","achievements":[
            {"title":"Treasure hunter","description":"Collect every treasure in the forest, then return to the village.","points":10,"unlocked":false,"progress":"7/12"},
            {"title":"First steps","description":"Finish the first level.","points":5,"unlocked":true,"progress":"1/1"},
            {"title":"Perfect score","description":"Complete the final stage without losing a life.","points":25,"unlocked":false,"progress":"25%"}]})";
        check(ra_list(scratch, id, "Other").items.empty(), "account isolation");
        account.show(s, true);
        Picker picker;
        account.cursor = 4;
        account.input(Action::Play, s, picker);
        auto &set = account.achievements;
        check(account.page == "achievements" && set.unlocked == 1 && set.earned == 5 && set.points == 40,
              "achievement points");
        check(set.items.front().enabled && set.items[0].score() == "5 pts" &&
                  set.items[1].score() == "10 pts · 7/12",
              "unlock sort and progress");
        capture(app, s, "achievements.bmp", &account);
        account.input(Action::Down, s, picker);
        account.input(Action::Play, s, picker);
        check(account.cursor == 1 && account.items.empty(), "read-only achievement card");
        Options opt{};
        opt.hardcore = true;
        auto q = quick_open(scratch.c_str(), std::stoul(id, nullptr, 16), &opt, false, 2, 1);
        int selected = 0;
        auto key = [&](SDL_Keycode k) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.key = k;
            return quick_input(q, app.renderer, &event, &selected);
        };
        check(q && key(SDLK_DOWN) == Q_NONE && key(SDLK_RETURN) == Q_NONE, "open Quick Menu achievements");
        SDL_SetRenderLogicalPresentation(app.renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderDrawColor(app.renderer, 60, 85, 125, 255);
        SDL_RenderClear(app.renderer);
        check(quick_draw(q, app.renderer), "render achievement list");
        auto save = [&](const char *name) {
            auto image = SDL_RenderReadPixels(app.renderer, nullptr);
            check(image && SDL_SaveBMP(image, name), "save achievement test");
            SDL_DestroySurface(image);
        };
        save("achievement-dialog.bmp");
        auto dialog = SDL_RenderReadPixels(app.renderer, nullptr);
        Uint8 r, g, b, alpha;
        check(dialog && SDL_ReadSurfacePixel(dialog, 630, 194, &r, &g, &b, &alpha) &&
                  r == 243 && g == 194 && b == 52, "centered Quick Menu selection");
        SDL_DestroySurface(dialog);
        SDL_Event tap{};
        tap.tfinger.type = SDL_EVENT_FINGER_DOWN;
        tap.tfinger.x = .5f;
        tap.tfinger.y = .4f;
        check(quick_input(q, app.renderer, &tap, &selected) == Q_NONE, "touch down");
        tap.tfinger.type = SDL_EVENT_FINGER_UP;
        check(quick_input(q, app.renderer, &tap, &selected) == Q_NONE, "touch first achievement");
        check(key(SDLK_RETURN) == Q_NONE && key(SDLK_ESCAPE) == Q_NONE && key(SDLK_ESCAPE) == Q_RESUME,
              "return to Quick Menu");
        quick_close(q);
        auto confirm = quick_confirm_exit(scratch.c_str());
        SDL_SetRenderDrawColor(app.renderer, 60, 85, 125, 255);
        SDL_RenderClear(app.renderer);
        check(confirm && quick_draw(confirm, app.renderer),"render exit confirmation");
        save("exit-dialog.bmp");
        quick_close(confirm);
        Options normal{};
        auto pause = quick_open(tmp.c_str(), 0, &normal, true, 2, 1);
        SDL_SetRenderDrawColor(app.renderer, 60, 85, 125, 255);
        SDL_RenderClear(app.renderer);
        check(pause && quick_draw(pause, app.renderer), "render Quick Menu");
        save("quick-menu.bmp");
        quick_close(pause);
        for (int index : {2,3}) {
            q=quick_open(tmp.c_str(), 0, &normal, true, 2, 1);
            check(q!=nullptr,"open slot menu");
            for (int i=0;i<index;++i) check(key(SDLK_DOWN)==Q_NONE,"choose state action");
            check(key(SDLK_RETURN)==Q_NONE,"enter slot picker");
            SDL_SetRenderDrawColor(app.renderer,60,85,125,255);
            SDL_RenderClear(app.renderer);
            check(quick_draw(q,app.renderer),"render slot picker");
            save(index==2 ? "save-slots.bmp" : "load-slots.bmp");
            for (int i=0;i<8;++i) check(key(SDLK_DOWN)==Q_NONE,"scroll slots");
            check(quick_draw(q,app.renderer),"render scrolled slots");
            check(key(SDLK_RETURN)==(index==2?Q_SAVE:Q_LOAD) && selected==9,"last slot reachable");
            quick_close(q);
        }
        PopupQueue popups;
        auto badge = std::make_shared<Badge>();
        std::ifstream png(fs::path(SDL_GetBasePath()) / "test-badge.png", std::ios::binary);
        badge->decode(string(std::istreambuf_iterator<char>(png), {}));
        check(badge->image != nullptr, "decode PNG badge");
        popups.pending.push_back(
            {"Achievement unlocked", "First steps", "Finish the first level.", 5, 5000, {}});
        popups.pending.push_back({"RetroAchievements", "Connection restored", "", 0, 2500});
        SDL_SetRenderDrawColor(app.renderer, 60, 85, 125, 255);
        SDL_RenderClear(app.renderer);
        popups.draw(app.renderer, 10);
        popups.draw(app.renderer, 250);
        check(popups.texture && popups.pending.size() == 2, "first popup");
        save("achievement-popup.bmp");
        popups.pending.front().badge = badge;
        SDL_RenderClear(app.renderer);
        popups.draw(app.renderer, 300);
        check(popups.hasImage, "loaded badge updates active popup");
        save("achievement-badge.bmp");
        popups.draw(app.renderer,5230);
        check(popups.pending.size()==1 && popups.pending.front().title=="Connection restored","queue order");
        popups.draw(app.renderer,7950);
        check(popups.pending.empty(),"popup timeout");
        std::ofstream(file)<<"\"Tester\"\n\"Old\" \"Description\" 1\n";
        check(ra_list(scratch,id,"Tester").unlocked==1,"legacy achievement cache");
    }
    Settings menu(tmp);
    Shelf empty(tmp,nullptr);
    {
        PixelCanvas controls;
        check(controls.resize(960,540),"touch canvas");
        check(std::abs(controls.trackedWidth("Aé",11,0,.06f)-controls.measure("Aé",11,0)-1.32f)<.001f,
              "letter spacing counts UTF-8 glyphs");
        SDL_FillSurfaceRect(controls.surface,nullptr,0);
        draw_touch(controls,Layout{},960,540,32,-1);
        auto sample=[&](int x,int y) {
            return reinterpret_cast<Uint32 *>(static_cast<char *>(controls.surface->pixels)+y*controls.surface->pitch)[x];
        };
        check(sample(55,428)!=sample(169,428) && sample(169,428)==0x6e241a45,
              "only held direction lights up");
        check(sample(50,200)==0,"transparent outside touch controls");
    }
    {
        View view;
        Picker picker;
        s.split=true;
        auto tap=[&](float x,float y,float move=0) {
            check(view.present(app.renderer,s,picker,&menu),"touch render");
            Action action=Action::None;
            SDL_Event e{};
            e.tfinger.x=x/960;
            e.tfinger.y=y/540;
            e.type=SDL_EVENT_FINGER_DOWN;
            check(view.pointer(app.renderer,e,s,picker,menu,action) && action==Action::None,"tap down");
            e.tfinger.y+=move/540;
            e.type=SDL_EVENT_FINGER_UP;
            check(view.pointer(app.renderer,e,s,picker,menu,action),"tap up");
            return action;
        };
        check(tap(500,97)==Action::None && s.cursor==0,"first tap selects");
        check(tap(500,97)==Action::Play,"second tap plays");
        check(tap(500,97,-50)==Action::Down,"swipe does not launch");
        check(tap(870,34)==Action::Folder,"settings touch");
        s.split=false;
        check(view.present(app.renderer,s,picker,&menu),"carousel render");
        SDL_Event drag{};
        Action action=Action::None;
        drag.tfinger.x=.85f;drag.tfinger.y=.4f;
        drag.type=SDL_EVENT_FINGER_DOWN;
        check(view.pointer(app.renderer,drag,s,picker,menu,action),"carousel press");
        drag.tfinger.x=.28f;
        drag.type=SDL_EVENT_FINGER_MOTION;
        check(view.pointer(app.renderer,drag,s,picker,menu,action) && action==Action::None,"carousel drag");
        check(view.present(app.renderer,s,picker,&menu),"carousel drag render");
        drag.type=SDL_EVENT_FINGER_UP;
        check(view.pointer(app.renderer,drag,s,picker,menu,action) && s.cursor>=3 &&
              action==Action::None && view.animating(),"carousel multi-step snap");
        s.split=true;
        menu.show(s,true);
        check(tap(55,36)==Action::Back,"settings back");
        s.split=false;
        s.cursor=3;
    }
    {
        Settings writes(tmp);
        Picker picker;
        writes.show(empty,false);
        for (auto &card : writes.cards) if (card.key=="writes") writes.cursor=int(&card-writes.cards.data());
        auto press=[&](Action a){writes.input(a,empty,picker);};
        press(Action::Play);
        check(writes.items.size()==2 && writes.choice==1,"pack writes off by default");
        capture(app,empty,"writes-picker.bmp",&writes);
        press(Action::Up);
        press(Action::Play);
        check(writes.confirming() && !writes.dialogMessage.empty(),"show pack writes warning");
        press(Action::Right);
        capture(app,empty,"writes-confirm.bmp",&writes);
        check(writes.choice==1 && !writes.dialogMessage.empty(),"keep warning while navigating");
        press(Action::Left);
        press(Action::Play);
        check(!writes.prefs.index("writes",2) && writes.items.empty(),"cancel does not grant writes");
    }
    menu.show(empty,false);
    capture(app,empty,"settings.bmp",&menu);
    menu.show(s,true);
    capture(app,s,"game-settings.bmp",&menu);
    Picker picker;
    menu.input(Action::Play,s,picker);
    capture(app,s,"shader-choice.bmp",&menu);
    menu.input(Action::Back,s,picker);
    for (int i=0;i<6;++i) menu.input(Action::Down,s,picker);
    check(menu.cursor==6,"disabled achievement row should be skipped");
    capture(app,s,"game-settings-save.bmp",&menu);
    for(string name:{"controller","mapping","hotkeys","cover","scraping","providers","artwork",
                     "touchLayout","ra","steam","mirror","cheats","shader","folders","about"}) {
        bool game=name=="cover" || name=="cheats" || name=="shader";
        Shelf &source=game?s:empty;
        menu.show(source,game);
        menu.push(name=="controller"?"controls":name=="scraping"?"art":name,source);
        capture(app,source,(name+".bmp").c_str(),&menu);
    }
    capture(app,s,"clock.bmp",&menu);
    s.split = true;
    SDL_SetWindowSize(app.window, 720, 540);
    capture(app, s, "list.bmp");
    SDL_SetWindowSize(app.window, 640, 480);
    capture(app, s, "compact-list.bmp");
    menu.show(s,false);
    for(int i=0;i<8;++i) menu.input(Action::Down,s,picker);
    capture(app,s,"compact-picture.bmp",&menu);
    s.split = false;
    capture(app, s, "compact-shelf.bmp");

    // A bad ROM must leave the shelf usable and must not appear in Recent.
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_START);
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_WEST);
    press(SDL_GAMEPAD_BUTTON_EAST);
    press(SDL_GAMEPAD_BUTTON_EAST);
    press(SDL_GAMEPAD_BUTTON_WEST);
    press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_EAST);
    press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    press(SDL_GAMEPAD_BUTTON_BACK);
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);
    press(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    trigger();
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_GUIDE);
    press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    press(SDL_GAMEPAD_BUTTON_SOUTH);
    press(SDL_GAMEPAD_BUTTON_EAST);
    check(library(&app, root.c_str()) == 0, "library run");
    Shelf restored(tmp, nullptr);
    auto selected=game_id(root/"Aerial Drift (USA).GBA");
    check(Preferences(tmp).index(selected+".color",3)==1,"X did not persist the game override");
    string launched = (root/"Daybreak.gba").string();
    check(restored.recent.size() == 1 && restored.recent.front() == "Daybreak.gba", "wrong game launched");
    check(restored.split && restored.filter == 2 && restored.visible.size() == 1 &&
          restored.current().path == launched, "view, filter and favorite persistence");
    restored.played((root/"moved"/"Daybreak.gba").string());
    check(restored.recent.size()==1 && restored.favorites.count("Daybreak.gba"), "marks survive a move");
    restored.favorite();
    check(restored.filter == 0 && restored.visible.size() == 8, "empty favorites fallback");
    restored.cycle(1);
    check(restored.filter == 1 && restored.current().path == launched, "recent");
    restored.cycle(1);
    check(restored.filter == 3 && restored.visible.size() == 4, "platform filter");
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    fs::remove_all(tmp);
}
