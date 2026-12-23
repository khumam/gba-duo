#pragma once
#include "shelf.h"
#include "achievements.h"
#include "options.h"
#include "pack_browser.h"
#include <map>

enum class Action { None, Back, Play, Up, Down, Left, Right, Prev, Next, View, Favorite,
                    Folder, Use, Pack, FilterPrev, FilterNext };

struct Preferences {
    fs::path dir;
    std::map<string,string> values;
    explicit Preferences(const fs::path &root);
    string get(const string &key) const;
    int index(const string &key, int count) const;
    bool spanish() const;
    void set(const string &key, const string &value);
    void update(const std::map<string,string> &changes);
};

string game_id(const fs::path &path);
fs::path patch_copy(const fs::path &rom, const fs::path &patch);
void import_save(const fs::path &file, const fs::path &dest);
void sync_file(const fs::path &source, const fs::path &target,bool backup=true);
bool import_game_save(const fs::path &file,const fs::path &dir,const string &id,const fs::path &remote);
void migrate_legacy(const fs::path &dir,const string &id,const fs::path &rom);
void sync_library(const fs::path &dir,const fs::path &remote);
SDL_Surface *read_cover(const fs::path &file);

struct Card {
    string key, title, summary;
    int icon;
    unsigned tile;
    string group;
    std::vector<string> choices;
    int selected;
    bool disabled;
    int top=0, bind=-1, entry=-1;
};

inline string controllerAlphabet(bool upper) {
    return upper?"1234567890QWERTYUIOPASDFGHJKL:ZXCVBNM_@.!#$%&*?+=-":
                 "1234567890qwertyuiopasdfghjkl:zxcvbnm_@.!#$%&*?+=-";
}

struct Settings {
    Preferences prefs;
    packs::Browser browser;
    void browsePacks(Shelf &,packs::Browser::Mode,bool force=false);
    struct Location { string page; int cursor, scroll; };
    std::vector<Location> history;
    string page, title, intro, status, editing, draft, search;
    Entries results, codes, listing;
    AchievementSet achievements;
    string username,password;
    int keyboardIndex=-1;
    bool upper=false;
    string alphabet() const;
    Layout layout{};
    int selected=0;
    bool dragging=false;
    float lastX=0,lastY=0,viewportW=960,viewportH=540;
    bool pointer(SDL_Renderer *,SDL_Event &,Shelf &,Picker &);
    bool replace=false, modifierHeld=false;
    std::atomic_bool cancel{false};
    std::future<Entries> task;
    string operation;
    void push(const string &next,const Shelf &s);
    void pop(const Shelf &s);
    void pageCards(const Shelf &s);
    void runJob(const string &kind,const Shelf &s,string query="");
    bool poll(Shelf &s);
    bool textInput(const SDL_Event &event,Shelf &s);
    void updateBindings();
    void resetBindings(bool buttons);
    void clearBinding(int target);
    string id, dialog, notice, dialogMessage;
    SDL_Rect dialogBounds{};
    std::vector<SDL_Rect> dialogHits;
    bool confirming() const { return !items.empty() && confirmation; }
    int cursor = 0, choice = 0, scroll = 0, binding = -1;
    std::vector<Card> cards;
    std::vector<string> items;
    fs::path pending, location;
    std::vector<fs::path> paths;
    bool open = false;
    ~Settings() { browser.download.cancel=true; cancel=true; browser.checkingCancelled=true; browser.stop=true; }
    explicit Settings(const fs::path &dir) : prefs(dir) {}
    void showPacks(Shelf &);
    void packMenu(Action,Shelf &);
    void usePack(const string &,Shelf &,bool otherRegion=false);
    void show(const Shelf &s, bool game);
    void rebuild(const Shelf &s);
    void input(Action a, Shelf &s, Picker &picker);
    void capture(int button);
    string coverStatus(const Game &) const;
    void covers(Shelf &s);
private:
    bool confirmation=false;
    std::map<string,string> pendingBindings;
    void confirm(string title,string action,string message={});
    void choose(string title, std::vector<string> labels, int current = 0);
    void files(const fs::path &folder);
    void select(Shelf &s, Picker &picker);
};
