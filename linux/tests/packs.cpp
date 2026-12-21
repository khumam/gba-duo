#include "pack_runtime.h"
#include "pack_effects.h"
#include "frontend.h"
#include "view.h"
#include <png.h>
#include <archive.h>
#include <archive_entry.h>
#include <mgba/core/core.h>
#include <fstream>
#include <stdexcept>
using namespace packs;
static void check(bool ok, const string &why) {
    if (!ok) throw std::runtime_error(why);
}
static void write(const fs::path &file, const string &data) {
    std::ofstream(file, std::ios::binary) << data;
}
static void zip(const fs::path &path, const std::map<string, string> &entries, bool seven = false) {
    auto a = archive_write_new();
    if (seven)
        archive_write_set_format_7zip(a);
    else
        archive_write_set_format_zip(a);
    check(archive_write_open_filename(a, path.c_str()) == ARCHIVE_OK, "create fixture");
    for (auto &[name, data] : entries) {
        auto entry = archive_entry_new();
        archive_entry_set_pathname(entry, name.c_str());
        archive_entry_set_size(entry, data.size());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        check(archive_write_header(a, entry) == ARCHIVE_OK, " ZIP header");
        archive_write_data(a, data.data(), data.size());
        archive_entry_free(entry);
    }
    archive_write_free(a);
}
static void capture(PackRuntime &runtime, const char *name) {
    runtime.dirty = true;
    auto screen = pack_surface(&runtime, 540, 619);
    check(screen && SDL_SaveBMP(screen, name), "Capture: " + runtime.reason);
}
static void widgets(PackRuntime &rt, SDL_Window *window, const fs::path &scratch) {
    using namespace packs::css;
    Units u{360, 413, 16, 14};
    check(u.resolve("calc(50% - 1rem + 2 * 1em)", 200) == 118, "mixed CSS units");
    check(u.resolve("clamp(12px, 10vw, 22px)") == 22, "clamp");
    check(media("(300px <= width < 500px) and (orientation: portrait)", u), "media range");
    check(!media("(min-width: 30em)", u) && media("(max-aspect-ratio: 1/1)", u), "media aspect ratio");
    check(nth("-n+3", 3) && !nth("-n+3", 4) && nth("2n+1", 5), "nth");
    check(color("hsla(120,100%,50%,.5)") == 0x8000ff00 && color("#abc4") == 0x44aabbcc, "CSS colors");
    Style shorthand;
    css::set(shorthand, "flex", "2 25%");
    check(shorthand["flex-grow"] == "2" && shorthand["flex-shrink"] == "1" &&
              shorthand["flex-basis"] == "25%",
          "flex grow with basis");
    css::set(shorthand, "flex", "18px");
    check(shorthand["flex-grow"] == "1" && shorthand["flex-basis"] == "18px", "basis-only flex");
    Motion motion;
    Style state = {{"opacity", "1"}, {"transition", "opacity .2s linear 50ms"}};
    motion.apply(state, u, 1);
    state["opacity"] = "0";
    motion.apply(state, u, 2);
    state["opacity"] = "0";
    check(motion.apply(state, u, 152) && std::abs(scalar(state["opacity"]) - .5) < .001, "transition delay");
    capture(rt, "widgets.bmp");
    check(rt.hits.size() == 6, "input, grid, pin and zoom buttons");
    auto paint = [&]() { check(pack_surface(&rt, 540, 619), "repaint"); };
    auto send = [&](SDL_Event event) { check(pack_input(&rt, window, &event, true), "SDL widget event"); };
    auto mouse = [&](Uint32 type, int x, int y) {
        SDL_Event e{};
        e.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            e.motion.windowID = SDL_GetWindowID(window);
            e.motion.x = x;
            e.motion.y = y;
        } else {
            e.button.windowID = SDL_GetWindowID(window);
            e.button.button = SDL_BUTTON_LEFT;
            e.button.x = x;
            e.button.y = y;
        }
        send(e);
    };
    auto centre = [&](int i) {
        auto box = rt.hits.at(i).rect;
        return SDL_Point{box.x + box.w / 2, box.y + box.h / 2};
    };
    auto input = centre(0);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, input.x, input.y);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP, input.x, input.y);
    SDL_Event text{};
    text.type = SDL_EVENT_TEXT_INPUT;
    text.text.windowID = SDL_GetWindowID(window);
    text.text.text = "éclairX";
    send(text);
    check(field(rt.ui.get(), "query") == "éclair", "Unicode field limit");
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = SDLK_BACKSPACE;
    send(key);
    key.key.key = SDLK_RETURN;
    send(key);
    check(!rt.keyboard && field(rt.ui.get(), "result") == "éclai", "submit text to action");
    paint();
    rt.activateHit(0, window);
    SDL_Event pad{};
    pad.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    for (auto button : {SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_NORTH,
                        SDL_GAMEPAD_BUTTON_SOUTH}) {
        pad.gbutton.button = button;
        send(pad);
    }
    paint();
    pad.gbutton.button = SDL_GAMEPAD_BUTTON_START;
    send(pad);
    check(field(rt.ui.get(), "result") == "éclaiQ", "controller text keyboard");
    auto from = centre(1);
    SDL_Point to{};
    for (auto &area : rt.regions)
        if (area.drop) to = {area.rect.x + area.rect.w / 2, area.rect.y + area.rect.h / 2};
    check(to.x > from.x && to.y == from.y, "auto-fit columns");
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, from.x, from.y);
    rt.downAt -= 550;
    paint();
    mouse(SDL_EVENT_MOUSE_MOTION, to.x, to.y);
    paint();
    check(rt.dropping && !rt.over.empty(), "drag and drop states");
    auto lifted = rt.hits.back().rect;
    check(SDL_PointInRect(&to, &lifted), "lifted slot follows the pointer");
    mouse(SDL_EVENT_MOUSE_BUTTON_UP, to.x, to.y);
    check(number(rt.ui.get(), "item") == 7 && !get(rt.ui.get(), "tapped"), "typed drop payload, no tap");
    paint(); // The lifted slot returns to its original stacking order on release.
    auto before = rt.hits.at(3).rect;
    rt.click(5);
    paint();
    check(rt.zooms.at("zoom").scale == 1.5 && rt.hits.at(3).rect.w > before.w, "zoom in and transformed hit");
    rt.click(2);
    paint();
    check(rt.zooms.at("zoom").scale == 1, "reset zoom");
    auto touch = [&](Uint32 type, int id, float x) {
        SDL_Event finger{};
        finger.type = type;
        finger.tfinger.windowID = SDL_GetWindowID(window);
        finger.tfinger.fingerID = id;
        finger.tfinger.x = x;
        finger.tfinger.y = .49f;
        send(finger);
    };
    touch(SDL_EVENT_FINGER_DOWN, 1, .3f);
    touch(SDL_EVENT_FINGER_DOWN, 2, .6f);
    touch(SDL_EVENT_FINGER_MOTION, 2, .9f);
    touch(SDL_EVENT_FINGER_UP, 2, .9f);
    paint();
    check(rt.zooms.at("zoom").scale > 1.9, "pinch zoom");
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 120, 530);
    mouse(SDL_EVENT_MOUSE_MOTION, 120, 480);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP, 120, 480);
    paint();
    check(rt.scroll == 0 && !rt.offsets.empty() && rt.offsets.begin()->second > 0, "nested scrolling");

    // Same-size overlapping controls. Hidden layers and pointer-events must fall
    // through to the lower control even while opacity is transitioning.
    rt.pack.layout = parse(R"({"type":"box","children":[
        {"type":"button","id":"base","text":"Base","onClick":{"set":{"base":1}}},
        {"type":"button","class":"pass","onClick":{"set":{"base":2}}},
        {"type":"button","class":"off","onClick":{"set":{"base":3}}},
        {"type":"button","class":"hide","onClick":{"set":{"base":4}}},
        {"type":"button","class":"gone","onClick":{"set":{"base":5}}}
    ]})");
    rt.pack.stylesheets = {{{}, R"css(
        :root { display: stack; }
        #base { background: hsl(120 100% 50%); width: 80px; }
        button { width: 20px; height: 40px; background: red; }
        button.pass { pointer-events: none; opacity: .5; }
        .off { opacity: 0; }
        .hide { visibility: hidden; }
        .gone { display: none; }
        @media (min-width: 500px) { #base { width: 200px; } }
    )css"}};
    rt.canvas = canvas(rt.pack);
    rt.last = nullptr;
    paint();
    check(rt.hits.size() == 1 && rt.hits.front().rect.w == 120, "specificity and pointer fallthrough");
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 25, 25);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP, 25, 25);
    check(number(rt.ui.get(), "base") == 1, "underlying action");
    json_object_object_add(get(rt.pack.manifest.get(), "screen"), "fit", json_object_new_string("native"));
    rt.dirty = true;
    paint();
    check(rt.hits.front().rect.w == 200, "media recomputed after switching to native fit");

    auto layout = [&](const string &tree, const string &css) {
        rt.pack.layout = parse(tree);
        rt.pack.stylesheets = {{{}, css}};
        rt.canvas = canvas(rt.pack);
        rt.last = nullptr;
        rt.dirty = true;
        paint();
    };
    layout(R"({"type":"pages","pages":[{"name":"main","child":{"type":"box","children":[
        {"type":"box","class":"body","children":[{"type":"button","onClick":{"set":{"x":1}}}]},
        {"type":"box","class":"footer"}]}}]})",
           ".body { flex: 1; flex-direction: row; } button { flex: 1; } .footer { height: 54px; }");
    check(rt.hits.size() == 1 && rt.hits[0].rect.w == 540 && rt.hits[0].rect.h == 565,
          "stack and flex propagate available height through pages");
    const string pair = R"({"type":"box","children":[{"type":"button","onClick":{"set":{"x":1}}},
        {"type":"button","onClick":{"set":{"x":2}}}]})";
    layout(R"({"type":"box","children":[{"type":"button","onClick":{"set":{"x":1}}},
        {"type":"button","class":"cap","onClick":{"set":{"x":2}}}]})",
        ":root { flex-direction: row; } button { flex: 1; } .cap { max-width: 100px; }");
    check(rt.hits.size()==2 && rt.hits[0].rect.w==440 && rt.hits[1].rect.x==440,
          "clamped second item redistributes free space to first");
    layout(pair, ":root { flex-direction: row; flex-wrap: wrap-reverse; align-content: space-between; }"
                 "button { width: 300px; height: 40px; }");
    check(rt.hits.size() == 2 && rt.hits[0].rect.y == 579 && rt.hits[1].rect.y == 0,
          "wrap-reverse flips cross axis without reordering hit targets");
    layout(pair, ":root { display: grid; grid-template-columns: 100px; grid-template-rows: 40px 40px;"
                 "align-content: space-between; justify-content: end; }");
    check(rt.hits.size() == 2 && rt.hits[1].rect.x == 440 && rt.hits[1].rect.y == 579,
          "grid content alignment");
    layout(pair, ":root { padding: 20px; } button { position: absolute; left: 5px; top: 3px; }");
    check(rt.hits.size() == 2 && rt.hits[0].rect.x == 5 && rt.hits[0].rect.y == 3,
          "absolute children use the full parent box");
    layout(pair, "button { position: absolute; right: 6.504px; bottom: 6.504px;"
                 "width: 166.936px; height: 32.52px; }");
    check(rt.hits.size()==2 && rt.hits[0].rect.x==367 && rt.hits[0].rect.y==580,
          "round the final right and bottom origins, not each operand");
    layout(R"({"type":"box","children":[{"type":"box","class":"group","children":[
               {"type":"button","onClick":{"set":{"x":1}}}]}]})",
           ":root { background-color: #000; } .group { flex-direction: column; min-height: 80px;"
           "justify-content: center; background-color: #f00; opacity: 0.5; }"
           "button { width: 60px; height: 40px; min-height: 0; background-color: #fff; }");
    check(rt.hits.size()==1 && rt.hits[0].rect.y==20,"min-height leaves free space for centering");
    auto grouped = pack_surface(&rt,540,619);
    auto sample = reinterpret_cast<Uint32 *>(static_cast<char *>(grouped->pixels)+40*grouped->pitch)[30];
    check((sample & 0xffffff)==0x808080 || (sample & 0xffffff)==0x7f7f7f,
          "a translucent group composites its child and background together");
    // Three 2.5px repeats occupy 3, 2, then 3 pixels, with no cumulative drift.
    auto originalRoot = rt.pack.root;
    rt.pack.root = scratch;
    png_image tile{};
    tile.version = PNG_IMAGE_VERSION;
    tile.width = 1;
    tile.height = 2;
    tile.format = PNG_FORMAT_RGBA;
    const unsigned char pixels[] = {255,0,0,255, 0,0,0,0};
    check(png_image_write_to_file(&tile,(scratch/"tile.png").c_str(),0,pixels,0,nullptr), "tile fixture");
    layout(R"({"type":"box"})", ":root { background-color: #000; background-image: url(tile.png); "
           "background-position: left top; background-size: 8px 2.5px; background-repeat: repeat-y; "
           "image-rendering: pixelated; }");
    auto frame = pack_surface(&rt,540,619);
    auto red = [&](int y) {
        auto row = static_cast<unsigned char *>(frame->pixels) + y * frame->pitch;
        return (reinterpret_cast<Uint32 *>(row)[3] >> 16) & 255;
    };
    check(red(3)==255 && red(4)==0 && red(5)==255 && red(7)==0, "fractional tile boundaries");
    rt.pack.root = originalRoot;
    auto design=parse(R"({"width":240,"height":160,"fit":"contain"})");
    json_object_object_add(rt.pack.manifest.get(),"screen",json_object_get(design.get()));
    layout(pair,":root { flex-direction: row; } button { width: 80px; height: 40px; margin: 0; }");
    check(rt.canvasScale==2.25f && rt.hits.size()==2 && rt.hits[1].rect.x==180 &&
          rt.hits[1].rect.w==180 && std::abs(rt.hits[1].rect.y-130)<=1,
          "centered design scales touch targets together");
}
int main(int argc, char **argv) {
    check(argc == 3 && SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "SDL initialization");
    auto nested = [](size_t depth) { return string(depth, '[') + "1" + string(depth, ']'); };
    check(bool(parse(nested(36))), "deep pack layout");
    bool rejected = false;
    try {
        parse(nested(80));
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    check(rejected, "bounded JSON depth");
    auto dir = fs::temp_directory_path() / ("duo-pack-" + std::to_string(SDL_GetPerformanceCounter()));
    auto games = dir / "games";
    fs::create_directories(games);
    string data(32768, 0);
    data.replace(0, 4, "\xfe\xff\xff\xea");
    data[0xb2] = char(0x96);
    data.replace(0xac, 4, "BPRE");
    auto rom = games / "sample.gba";
    write(rom, data);
    string id = game_id(rom);
    auto crc = Uint32(std::stoul(id, nullptr, 16));
    auto archives = dir / "archives";
    fs::create_directory(archives);
    for (bool seven : {false, true}) {
        auto file = archives / (seven ? "test.7z" : "test.zip");
        zip(file, {{"nested/Daybreak.gba", data}}, seven);
        check(game_id(file) == id, "archive CRC");
    }
    Shelf zipped(dir, archives.c_str());
    check(zipped.games.size() == 2 && zipped.current().code == "BPRE" && zipped.current().title == "Daybreak",
          "archive library metadata");
    auto core = mCoreFind(rom.c_str());
    check(core && core->init(core), "core");
    mCoreInitConfig(core, nullptr);
    check(mCoreLoadFile(core, rom.c_str()), "load");
    std::vector<color_t> pixels(240 * 160);
    core->setVideoBuffer(core, pixels.data(), 240);
    core->reset(core);
    core->runFrame(core);
    auto window = SDL_CreateWindow("Test companion", 540, 619, SDL_WINDOW_HIDDEN);
    check(window, "companion input window");
    for (string example : {"classic", "party-css"}) {
        auto source = fs::path(argv[1]) / example;
        auto p = install(dir, source);
        assign(dir, id, p.id);
        auto rt = pack_start(dir.c_str(), core, crc);
        check(rt, pack_error(rt));
        // Android PackScreenshotTest renders these fixtures at 360x413 dp, hdpi.
        auto spec = json_object_new_object();
        json_object_object_add(spec, "width", json_object_new_int(360));
        json_object_object_add(spec, "height", json_object_new_int(413));
        json_object_object_add(rt->pack.manifest.get(), "screen", spec);
        // These layout examples have no live data provider. Reapply the Android
        // fixture after each tap, which triggers a fresh emulator snapshot.
        auto fixture = parse(read(source, "sample-snapshot.json"));
        rt->snapshot = fixture;
        if (example == "classic")
            capture(*rt, "classic.bmp");
        else {
            capture(*rt, "party-css-party.bmp");
            check(rt->hits.size() == 6, "tabs and four party members");
            SDL_Event event{};
            event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            auto press = [&](SDL_GamepadButton button) {
                event.gbutton.button = button;
                check(pack_input(rt, window, &event, true), "controller button");
            };
            press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
            press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
            press(SDL_GAMEPAD_BUTTON_SOUTH);
            check(rt->tabs.at(rt->hits[0].tab) == 1, "controller opens Bag");
            rt->focus = -1;
            rt->snapshot = fixture;
            capture(*rt, "party-css-bag.bmp");
            auto box = rt->hits[0].rect;
            event.type = SDL_EVENT_FINGER_DOWN;
            event.tfinger.windowID = SDL_GetWindowID(window);
            event.tfinger.x = (box.x + box.w / 2) / 540.f;
            event.tfinger.y = (box.y + box.h / 2) / 619.f;
            check(pack_input(rt, window, &event, true), "touch starts");
            event.type = SDL_EVENT_FINGER_UP;
            event.tfinger.y -= .1f;
            check(pack_input(rt, window, &event, true) && rt->tabs.at(rt->hits[0].tab) == 1, "drag never taps");
            event.type = SDL_EVENT_FINGER_DOWN;
            event.tfinger.y += .1f;
            check(pack_input(rt, window, &event, true), "tap starts");
            event.type = SDL_EVENT_FINGER_UP;
            check(pack_input(rt, window, &event, true) && !rt->tabs.at(rt->hits[0].tab), "tap opens Party");
            rt->snapshot = fixture;
            capture(*rt, "party-css-party.bmp");
            check(rt->hits.size() == 6, "party restored");
            rt->perform(rt->hits[3].action.get(), true);
            check(number(rt->ui.get(), "selected") == 1 && field(rt->ui.get(), "page") == "detail",
                  "scoped action");
            capture(*rt, "party-css-detail.bmp");
            rt->perform(rt->hits.at(0).action.get(), true);
            check(field(rt->ui.get(), "page") == "main", "back");
        }
        pack_stop(rt);
    }
    pack_attach(core, crc);
    {
        PackRuntime fixture(Pack(fs::path(argv[2])), dir, id);
        widgets(fixture, window, dir);
    }
    pack_stop(nullptr);
    SDL_DestroyWindow(window);
    auto file = games / "test.zip";
    zip(file, {{"../escape", "bad"}});
    bool refused = false;
    try {
        install(dir, file);
    } catch (...) {
        refused = true;
    }
    check(refused && !fs::exists(dir / "packs/escape"), "unsafe ZIP rejected");
    const string manifest =
        R"({"id":"test","formatVersion":5,"name":"Sample","match":{"variants":[{"id":"usa","gameCode":"BPRE","version":0}]},"permissions":["memory-write"],"script":"main.lua","gameScript":"game.lua","tickHz":30,"values":{"byte":{"addr":"02000002","type":"u8"}}})";
    for(string invalid:{R"("gameCode":[])",R"("gameCode":"BPRE","version":[0,256])",
                        R"("gameCode":"BPRE","crc32":"invalid")"}) {
        string bad=manifest;
        bad.replace(bad.find("\"gameCode\""),string(R"("gameCode":"BPRE","version":0)").size(),invalid);
        zip(file,{{"manifest.json",bad},{"layout.json","{}"},{"main.lua",""},{"game.lua",""}});
        bool rejected=false;
        try { install(dir,file); } catch(const std::exception &) { rejected=true; }
        check(rejected,"reject invalid pack variant");
    }
    const string script = R"lua(
        assert(io==nil and os==nil and debug==nil and game.variant=="usa")
        local title=pack.require("title")
        function probe() return game.code=="BPRE" end
        function update(ui)
            assert(not mem.write8(0x02000001,88))
            return {title=title,n=ui.n or 0,read=mem.u8(0x02000001)}
        end
        actions={apply=function(v)
            assert(not mem.write8(0x08000000,v))
            if mem.write8(0x02000001,v) then return {set={n=v}} end
        end}
    )lua";
    zip(file, {{"test/manifest.json", manifest},
               {"test/title.lua", "return 'Hello'"},
               {"test/main.lua", script},
               {"test/game.lua", "function frame(view) mem.write8(0x02000002,view.frame) end"},
               {"test/layout.json",
                R"({"type":"button","text":"{title} {n}","onClick":{"call":"apply","args":[42]}})"}});
    Shelf shelf(dir, games.c_str());
    Settings menu(dir);
    Picker picker;
    check(shelf.current().hasPack, "installed pack sticker");
    shelf.cycle(1);
    check(string(Shelf::filters[shelf.filter]) == "Packs", "packs filter");
    shelf.cycle(-1);
    check(!shelf.filter, "return to All");
    menu.showPacks(shelf);
    check(menu.items.size() == 5, "matching packs");
    menu.choice = 3;
    menu.input(Action::Play, shelf, picker);
    check(menu.items.back() == "test.zip", "ZIP picker");
    menu.choice = menu.items.size() - 1;
    menu.input(Action::Play, shelf, picker);
    menu.input(Action::Down, shelf, picker);
    menu.input(Action::Play, shelf, picker);
    check(!menu.open && assigned(dir, id) == "test", "menu install: " + menu.notice);
    write(
        dir / "companions.json",
        R"({"formatVersion":1,"companions":[{"id":"test","title":"Sample","version":"1.1","download":"https://example.invalid/test.zip","games":[{"gameCode":"BPRE"}]}]})");
    shelf.refreshPacks();
    check(shelf.current().packUpdate && newer("1.10", "1.9") && !newer("1", "1.0"), "catalog version");
    auto rt = pack_start(dir.c_str(), core, crc);
    check(rt, pack_error(rt));
    check(field(rt->snapshot.get(), "title") == "Hello", "require module");
    capture(*rt, "lua.bmp");
    rt->click(0);
    check(!rt->asking && !gbaduo_bus_read8(0x02000001), "global writes off");
    pack_stop(rt);
    Preferences(dir).set("writes", "1");
    rt = pack_start(dir.c_str(), core, crc);
    check(rt, pack_error(rt));
    capture(*rt, "lua.bmp");
    rt->click(0);
    check(rt->asking && !gbaduo_bus_read8(0x02000001), "pending permission");
    rt->click(1);
    check(rt->asking && rt->consent.empty(), "ignore clicks queued before permission dialog");
    capture(*rt, "permission.bmp");
    rt->click(0);
    check(!gbaduo_bus_read8(0x02000001), "denied");
    rt->perform(parse(R"({"call":"writePermission"})").get(), true);
    int saves = 0;
    pack_backup(
        rt,
        [](void *p) {
            ++*static_cast<int *>(p);
            return true;
        },
        &saves);
    capture(*rt, "permission.bmp");
    rt->click(1);
    capture(*rt, "lua.bmp");
    rt->click(0);
    check(gbaduo_bus_read8(0x02000001) == 42 && number(rt->snapshot.get(), "n") == 42, "tap write and UI");
    pack_frame(rt, 240, 160);
    pack_frame(rt, 240, 160);
    check(number(rt->snapshot.get(), "byte") == 2 && saves == 1, "game.lua and safety backup");
    pack_stop(rt);
    write(dir / "packs/test/title.lua", "return 'New version'");
    rt = pack_start(dir.c_str(), core, crc);
    check(rt && rt->consent.empty(), "changed pack invalidates access");
    pack_frame(rt,240,160);
    check(rt->hasFrame && rt->asking && !rt->mayWrite(), "frame hook requests first consent");
    rt->answer(false);
    pack_frame(rt,240,160);
    check(!rt->asking && !rt->mayWrite(),"no repeated frame prompt after denial");
    Preferences(dir).set(rt->permissionKey, "yes");
    pack_stop(rt);
    Preferences(dir).set("hardcore", "1");
    check(!pack_start(dir.c_str(), core, crc), "hardcore blocked");
    Preferences(dir).set("hardcore", "");
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
    Frontend app{};
    app.save_dir = dir.c_str();
    app.limit = 4;
    check(SDL_CreateWindowAndRenderer("pack", 960, 540, 0, &app.window, &app.renderer), "window");
    {
        View view;
        menu.showPacks(shelf);
        for (bool dialog : {false, true}) {
            check(view.present(app.renderer, shelf, picker, dialog ? &menu : nullptr), "draw pack shelf");
            auto screen = SDL_RenderReadPixels(app.renderer, nullptr);
            check(screen && SDL_SaveBMP(screen, dialog ? "pack-menu.bmp" : "pack-shelf.bmp"),
                  "capture pack shelf");
            SDL_DestroySurface(screen);
        }
    }
    {
        auto real = read(dir, "companions.json");
        auto sample = R"({"formatVersion":1,"companions":[
            {"id":"pocket","title":"Pocket Menu","author":"Sample","version":"1.0","description":"Map, party and items on the companion screen.","download":"https://example.invalid/menu.zip","games":[{"gameCode":" bpre "}]},
            {"id":"day","title":"Daybreak Companion","author":"Sample","version":"1.0","description":"Map, party and items on the companion screen.","download":"https://example.invalid/day.zip","games":[{"gameCode":"BPRE"}]},
            {"id":"region","title":"Other region","version":"1","download":"https://example.invalid/region.zip","games":[{"gameCode":"BPRJ"}]},
            {"id":"old","title":"Blocked","minAppVersion":"99","version":"1","download":"https://example.invalid/old.zip","games":[{"gameCode":"TEST"}]},
            {"id":"../invalid","title":"Invalid","version":"2","download":"https://example.invalid/invalid.zip","games":[{"gameCode":"BPRE"}]}
        ]})";
        write(dir / "companions.json", sample);
        menu.showPacks(shelf);
        auto &b = menu.browser;
        auto press = [&](Action a) { menu.input(a, shelf, picker); };
        menu.choice = menu.items.size() - 1;
        press(Action::Play);
        check(!menu.task.valid() && b.rows.size() == 2 && b.current()->id == "day", "filtered cached catalog");
        View view;
        check(view.present(app.renderer, shelf, picker, &menu), "catalog render");
        auto screen = SDL_RenderReadPixels(app.renderer, nullptr);
        check(screen && SDL_SaveBMP(screen, "pack-catalog.bmp"), "catalog screenshot");
        SDL_DestroySurface(screen);
        b.mode = Browser::ShelfView;
        b.status = "Updated just now";
        b.active.clear();
        check(view.present(app.renderer, shelf, picker, &menu), "browser render");
        screen = SDL_RenderReadPixels(app.renderer, nullptr);
        check(screen && SDL_SaveBMP(screen, "pack-browser.bmp"), "browser screenshot");
        SDL_DestroySurface(screen);
        auto swipe = [&](Uint32 type, float x) {
            SDL_Event e{};
            e.type = type;
            e.tfinger.windowID = SDL_GetWindowID(app.window);
            e.tfinger.x = x;
            e.tfinger.y = 0.36f;
            check(menu.pointer(app.renderer, e, shelf, picker), "swipe event");
        };
        swipe(SDL_EVENT_FINGER_DOWN, .35f);
        swipe(SDL_EVENT_FINGER_MOTION, .23f);
        swipe(SDL_EVENT_FINGER_UP, .09f);
        check(b.index == 1 && menu.items.empty(), "swipe moves without activation");
        press(Action::Left);
        b.mode = Browser::Matches;
        press(Action::Right);
        press(Action::Right);
        check(b.detail && b.current()->id == "pocket", "preview navigation");
        press(Action::Play);
        press(Action::Back);
        check(menu.items.empty() && !menu.task.valid(), "cancel confirmation");
        press(Action::Back);
        press(Action::View);
        check(b.rows.size() >= 3 && b.carousel(), "regional carousel");
        press(Action::View);
        check(b.rows.size() == 4 && b.current()->blocked, "all packs");
        press(Action::Play);
        check(!menu.notice.empty() && !menu.task.valid(), "unsupported release");
        write(dir / "companions.json", real);
        {
            Pack pack(dir / "packs" / "test");
            pack.layout = parse(
                R"({"type":"tabs","tabs":[{"title":"Back","child":{"type":"box","children":[{"type":"input","placeholder":"Back"},{"type":"button","text":"Speed","onClick":{"call":"Speed"}},{"type":"text","text":"{value}"}]}}]})");
            auto original = pack.layout;
            translateLayout(pack, 1);
            check(pack.layout == original, "English keeps original");
            translateLayout(pack, 2);
            auto tab = at(get(pack.layout.get(), "tabs"), 0);
            auto children = get(get(tab, "child"), "children");
            check(field(tab, "title") == "Atrás" && field(at(children, 0), "placeholder") == "Atrás" &&
                      field(at(children, 1), "text") == "Velocidad" &&
                      field(get(at(children, 1), "onClick"), "call") == "Speed" &&
                      field(at(children, 2), "text") == "{value}",
                  "translate only fixed text");
        }
        Pack installed(dir / "packs" / "test");
        auto prior = installed.fingerprint();
        check(!installed.matches("BPRJ", crc, 0) && installed.matches("BPRJ", crc, 0, nullptr, true) &&
                  !installed.matches("BPRJ", crc, 1, nullptr, true) &&
                  !installed.matches("ABCE", crc, 0, nullptr, true),
              "region override keeps revision and game constraints");
        assign(dir, id, "test", prior);
        check(regionApproved(dir, id, prior) && !regionApproved(dir, id, "different"), "region consent");
        assign(dir, id, "test");
        check(!regionApproved(dir, id, prior), "explicit assignment resets region consent");
        bool rejected = false;
        try {
            install(dir, games / "test.zip", "test", "999.0");
        } catch (const std::exception &e) {
            rejected = string(e.what()) == "Unexpected pack version";
        }
        check(rejected && Pack(dir / "packs" / "test").fingerprint() == prior, "update rollback");
    }
    check(run_rom(&app, (archives / "test.7z").c_str()) == FINISHED, "run archived game with companion");
    auto backup = dir / (id + ".before-pack");
    check(fs::is_regular_file(backup) && fs::file_size(backup) > 0, "player backed up first authorized frame");
    auto saved = read(dir, backup.filename().string(), 16 * 1024 * 1024);
    // Restore without replacing the original backup when the frame hook resumes.
    for (auto key : {SDLK_F1, SDLK_DOWN, SDLK_DOWN, SDLK_DOWN, SDLK_RETURN, SDLK_UP, SDLK_RETURN}) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = key;
        check(SDL_PushEvent(&event), "queue game menu action");
    }
    auto modified = fs::last_write_time(backup);
    check(run_rom(&app, rom.c_str()) == FINISHED, "restore safety state");
    check(fs::last_write_time(backup) == modified &&
              read(dir, backup.filename().string(), 16 * 1024 * 1024) == saved,
          "restoring before-pack preserves the first safety state");
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    fs::remove_all(dir);
}
