#include "handheld.h"
#include "release.h"
#include <ctime>
#include "view.h"
#include <algorithm>
#include <cstdio>

static Action button(int key) {
    switch (key) {
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Action::Left;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Action::Right;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return Action::Up;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return Action::Down;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return Action::Prev;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return Action::Next;
    case SDL_GAMEPAD_BUTTON_SOUTH: return Action::Play;
    case SDL_GAMEPAD_BUTTON_EAST: return Action::Back;
    case SDL_GAMEPAD_BUTTON_NORTH: return Action::Pack;
    case SDL_GAMEPAD_BUTTON_WEST: return Action::Use;
    case SDL_GAMEPAD_BUTTON_BACK: return Action::View;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return Action::Favorite;
    case SDL_GAMEPAD_BUTTON_START: return Action::Folder;
    default: return Action::None;
    }
}

static Action keyboard(SDL_Keycode key) {
    switch (key) {
    case SDLK_LEFT: return Action::Left;
    case SDLK_RIGHT: return Action::Right;
    case SDLK_UP: return Action::Up;
    case SDLK_DOWN: return Action::Down;
    case SDLK_PAGEUP: return Action::Prev;
    case SDLK_PAGEDOWN: return Action::Next;
    case SDLK_RETURN: return Action::Play;
    case SDLK_ESCAPE: return Action::Back;
    case SDLK_Y: return Action::Pack;
    case SDLK_X: return Action::Use;
    case SDLK_TAB: return Action::View;
    case SDLK_F: return Action::Favorite;
    case SDLK_O: return Action::Folder;
    case SDLK_Q: return Action::FilterPrev;
    case SDLK_E: return Action::FilterNext;
    default: return Action::None;
    }
}

static bool repeatable(Action a) {
    return a >= Action::Up && a <= Action::Next;
}

// Keep the cartridge library on the main panel while the second panel owns pack input.
struct PackDisplay {
    SDL_Window *window=nullptr;
    SDL_Renderer *renderer=nullptr;
    View view;
    bool attempted=false;
    std::time_t minute=-1;
    void close(){
        if(renderer)SDL_DestroyRenderer(renderer);
        if(window)SDL_DestroyWindow(window);
        renderer=nullptr;window=nullptr;attempted=false;minute=-1;
    }
    ~PackDisplay(){close();}
    bool show(SDL_Window *main){
        if(attempted)return renderer;
        attempted=true;
        int count=0;
        auto displays=SDL_GetDisplays(&count);
        for(int i=0;i<count && !renderer;++i){
            SDL_Rect bounds;
            if(displays[i]==SDL_GetDisplayForWindow(main) || !SDL_GetDisplayBounds(displays[i],&bounds))continue;
            if(!SDL_CreateWindowAndRenderer("Companion packs",bounds.w,bounds.h,
                SDL_WINDOW_BORDERLESS|SDL_WINDOW_HIDDEN|SDL_WINDOW_NOT_FOCUSABLE,&window,&renderer))continue;
            SDL_SetWindowPosition(window,bounds.x,bounds.y);
            SDL_ShowWindow(window);
        }
        SDL_free(displays);
        return renderer;
    }
};

static Result playGame(Frontend *app, Shelf &shelf, Settings &settings, View &view, const Game &game) {
    const int mode = settings.prefs.index("companion", 3);
    if (mode != 2) app->companion = view.companion(game, mode == 1);
    auto result = run_rom(app, game.path.c_str());
    SDL_DestroySurface(app->companion);
    app->companion = nullptr;
    settings.prefs = Preferences(app->save_dir);
    if (result != FAILED) {
        auto elapsed = SDL_strtoull(settings.prefs.get("playtimeMs").c_str(), nullptr, 10);
        settings.prefs.update({{"playtimeMs", std::to_string(elapsed + app->played_ms)},
                               {"lastPlayedTitle", game.title}});
        shelf.played(game.path);
    }
    return result;
}

Result run_external(Frontend *app, const char *source) try {
    // Load marks and configured folders without rescanning or changing the library selection.
    Shelf shelf(app->save_dir, nullptr, false);
    shelf.games.push_back(Shelf::describe(fs::absolute(source).lexically_normal()));
    Settings settings(app->save_dir);
    settings.covers(shelf);
    shelf.refreshPacks();
    View view;
    return playGame(app, shelf, settings, view, shelf.games.front());
} catch (const std::exception &e) {
    SDL_Log("External launch: %s", e.what());
    return FAILED;
}

static int browse(Frontend *app, const char *folder) {
    Shelf shelf(app->save_dir, folder);
    Picker picker;
    View view;
    Settings settings(app->save_dir);
    PackDisplay second;
    settings.covers(shelf);
    settings.browser.checkUpdates(settings.prefs.dir);
    struct AutoUpdate {
        std::atomic_bool stop{false};
        std::future<Entries> task;
        ~AutoUpdate(){stop=true;}
    } update;
    if(settings.prefs.index("autoUpdate",2) && !release::runningImage().empty()){
        update.task=std::async(std::launch::async,[&update]{
            Job job{"autoUpdate","","","","",{},{}};
            return job.run(update.stop);
        });
    }
    bool dirty = true, triggers[2] = {};
    Action held = Action::None;
    Uint64 next = 0;
    bool sleeping=false;
    while (true) {
        handheld_pump();
        if(launcher_pending())break;
        if(sleeping) {
            SDL_Event event{};
            if(SDL_WaitEventTimeout(&event,150)) {
                handle_pad(app,&event);
                if(event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) break;
                if(event.type==SDL_EVENT_DID_ENTER_FOREGROUND) {sleeping=false;dirty=true;}
            }
            continue;
        }
        if(settings.poll(shelf)) dirty=true;
        if(update.task.valid()){
            if(!settings.prefs.index("autoUpdate",2))update.stop=true;
            if(update.task.wait_for(std::chrono::seconds(0))==std::future_status::ready){
                try{
                    auto result=update.task.get();
                    if(!result.empty())shelf.message=result.front().name;
                }catch(const std::exception &e){SDL_Log("Automatic update: %s",e.what());}
                dirty=true;
            }
        }
        if(!handheld_active() && settings.prefs.index("companion",3)==0)second.show(app->window);
        else if(second.attempted)second.close();
        bool browsing=second.renderer && settings.open && settings.page=="pack";
        bool clockChanged=second.view.clockVisible==browsing || second.minute!=std::time(nullptr)/60;
        second.view.clockVisible=!browsing;
        if(second.renderer && ((dirty && browsing) || clockChanged)){
            second.minute=std::time(nullptr)/60;
            if(!second.view.present(second.renderer,shelf,{},&settings)){
                second.close();second.attempted=true;browsing=false;
            }
        }
        if (dirty && !view.present(app->renderer, shelf, picker, browsing?nullptr:&settings)) {
            fprintf(stderr, "Library: %s\n", SDL_GetError());
            return 1;
        }
        dirty = view.animating() || (browsing && second.view.animating());
        SDL_Event e{};
        Action a = Action::None;
        if (SDL_WaitEventTimeout(&e, !dirty && held == Action::None ? 250 : 16)) {
            handle_pad(app, &e);
            if(handheld_active() && e.type==SDL_EVENT_WILL_ENTER_BACKGROUND) {
                held=Action::None;
                triggers[0]=triggers[1]=false;
                sleeping=true;
                continue;
            }
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) break;
            if(e.type==SDL_EVENT_DISPLAY_ADDED || e.type==SDL_EVENT_DISPLAY_REMOVED){
                second.close();dirty=true;continue;
            }
            if(second.renderer && (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_WHEEL ||
                e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_FINGER_MOTION || e.type==SDL_EVENT_FINGER_UP) &&
                SDL_GetWindowFromEvent(&e)!=(browsing?second.window:app->window))continue;
            if(settings.pointer(browsing?second.renderer:app->renderer,e,shelf,picker)) { dirty=true; continue; }
            if(!browsing && view.pointer(app->renderer,e,shelf,picker,settings,a)) {
                dirty=true;
                held=Action::None;
                if(a==Action::None)continue;
            }
            if(settings.binding>=0 && e.type==SDL_EVENT_GAMEPAD_BUTTON_UP &&
               settings.prefs.index("button18",RIGHT_TRIGGER+2)==e.gbutton.button+1) settings.modifierHeld=false;
            if(settings.textInput(e,shelf)) { dirty=true; held=Action::None; continue; }
            if (e.type == SDL_EVENT_WINDOW_EXPOSED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                e.type == SDL_EVENT_RENDER_DEVICE_RESET) {dirty=true;second.minute=-1;}
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                held = Action::None;
                triggers[0] = triggers[1] = false;
            }
            if (e.type == SDL_EVENT_KEY_DOWN) {
                a = keyboard(e.key.key);
                if (e.key.repeat && !repeatable(a)) a = Action::None;
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                if (settings.binding>=0) {
                    settings.capture(e.gbutton.button);
                    dirty=true;
                    continue;
                }
                a = handheld_active() && e.gbutton.button==SDL_GAMEPAD_BUTTON_GUIDE
                    ? Action::Favorite : button(e.gbutton.button);
                if (repeatable(a)) {
                    held = a;
                    next = SDL_GetTicks() + 330;
                }
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && button(e.gbutton.button) == held)
                held = Action::None;
            if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
                int t = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
                if (e.gaxis.value < 8000) {
                    triggers[t] = false;
                    if(settings.prefs.index("button18",RIGHT_TRIGGER+2)==(t?RIGHT_TRIGGER:LEFT_TRIGGER)+1)
                        settings.modifierHeld=false;
                }
                if (!triggers[t] && e.gaxis.value > 16000) {
                    triggers[t] = true;
                    if(settings.binding>=0) {
                        settings.capture(t?RIGHT_TRIGGER:LEFT_TRIGGER);
                        dirty=true;
                        continue;
                    }
                    a = t ? Action::FilterNext : Action::FilterPrev;
                }
            }
        }
        if (a == Action::None && held != Action::None && SDL_GetTicks() >= next) {
            a = held;
            next = SDL_GetTicks() + 100;
        }
        if (a == Action::None) continue;
        dirty = true;
        shelf.message.clear();
        int delta = a == Action::Prev ? -5 : a == Action::Next ? 5 :
                    a == Action::Up || a == Action::Left ? -1 : 1;
        if (picker.open) {
            if (a == Action::Back) picker.open = false;
            else if (a == Action::Left) picker.enter(picker.path.parent_path());
            else if (a == Action::Play || a == Action::Right) {
                if (!picker.folders.empty()) picker.enter(picker.path / picker.folders[picker.cursor]);
            } else if (a == Action::Use) {
                shelf.filter = 0;
                if (shelf.folder.empty()) shelf.folder=picker.path;
                else if (shelf.folder!=picker.path &&
                         std::find(shelf.extra.begin(),shelf.extra.end(),picker.path)==shelf.extra.end())
                    shelf.extra.push_back(picker.path);
                shelf.scan(shelf.folder);
                settings.covers(shelf);
                settings.rebuild(shelf);
                shelf.save();
                picker.open = false;
            } else if (repeatable(a) && !picker.folders.empty())
                picker.cursor = std::clamp(picker.cursor+delta, 0, int(picker.folders.size())-1);
            continue;
        }
        if (settings.open) {
            if (settings.binding<0 || a==Action::Back) settings.input(a,shelf,picker);
            if(!settings.open)second.minute=-1;
            continue;
        }
        if (a == Action::Back) break;
        if (a == Action::Folder || (a==Action::Use && !shelf.visible.empty())) {
            try { settings.show(shelf,a==Action::Use); }
            catch (const std::exception &e) { shelf.message=e.what(); }
            continue;
        }
        if (a == Action::Play && shelf.visible.empty()) {
            std::error_code ec;
            auto path = shelf.folder;
            if (!fs::is_directory(path, ec)) {
                auto home = SDL_GetUserFolder(SDL_FOLDER_HOME);
                path = home ? fs::path(home) : fs::current_path();
            }
            picker.enter(path.lexically_normal());
            continue;
        }
        if (shelf.visible.empty()) continue;
        if (repeatable(a))
            shelf.cursor = std::clamp(shelf.cursor+delta, 0, int(shelf.visible.size())-1);
        if (a == Action::Pack) {
            try {
                settings.showPacks(shelf);
                if(!settings.prefs.index("companion",3) && second.show(app->window))
                    settings.browsePacks(shelf,packs::Browser::ShelfView);
            }
            catch(const std::exception &e) { settings.open=false;shelf.message=e.what(); }
            continue;
        }
        if (a == Action::Favorite) shelf.favorite();
        if (a == Action::View) shelf.split = !shelf.split;
        if (a == Action::FilterPrev || a == Action::FilterNext)
            shelf.cycle(a == Action::FilterPrev ? -1 : 1);
        if (a == Action::Play) {
            held = Action::None;
            triggers[0] = triggers[1] = false;
            shelf.save();
            second.close();
            auto result = playGame(app, shelf, settings, view, shelf.current());
            if (result == FAILED) shelf.message = "Could not start game. Check ROM and save folder.";
            if (result == CLOSED || app->limit) return result == FAILED;
        }
    }
    shelf.save();
    return 0;
}

int library(Frontend *app, const char *folder) {
    try {
        return browse(app, folder);
    } catch (const std::exception &e) {
        fprintf(stderr, "Library: %s\n", e.what());
        return 1;
    }
}
