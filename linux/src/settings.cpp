#include "achievements.h"
#include "settings.h"
#include <fstream>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace {
constexpr unsigned yellow=0xf3c234, mint=0xa8e6b0, pink=0xf25c8a, coral=0xf2707a, purple=0x7b6bb5;
const std::vector<string> shaders={"Off","LCD Grid","Scanlines","Scale2x"};
const std::vector<string> colors={"Off","GBA screen","Game Boy Color screen"};

string extension(const fs::path &file) {
    string s=file.extension().string();
    for (auto &c:s) c=SDL_tolower((unsigned char)c);
    return s;
}
}

void Settings::show(const Shelf &s,bool game) {
    history.clear(); page.clear();
    id=game?s.current().checksum():"";
    if(game)migrate_legacy(prefs.dir,id,s.current().path);
    if(game && !prefs.get("mirror").empty())
        mirror_saves(prefs.dir.c_str(),std::stoul(id,nullptr,16),s.current().path.c_str(),false);
    cursor=scroll=0;
    binding=-1;
    items.clear();
    paths.clear();
    pending.clear();
    notice.clear();
    rebuild(s);
    open=true;
}

void Settings::rebuild(const Shelf &s) {
    cards.clear();
    intro.clear();
    status.clear();
    if (!page.empty()) { pageCards(s); return; }
    title=id.empty()?"Settings":"Game settings";
    auto add=[&](string key,string title,string summary,int icon,unsigned tile,string group="",
                 std::vector<string> choices={},bool disabled=false) {
        int index=prefs.index(key,choices.size());
        cards.push_back({key,title,summary,icon,tile,group,choices,index,disabled});
    };
    auto option=[&](string key,string title,unsigned tile,std::vector<string> options,string group="") {
        string current=options[prefs.index(key,options.size())];
        if(key=="shader" && prefs.get(key).size()>41) current=fs::path(prefs.get(key)).stem().string();
        if (!id.empty()) {
            options[0]="Default ("+current+")";
            key=id+"."+key;
            current=options[prefs.index(key,options.size())];
            if(key==id+".shader" && prefs.get(key).size()>41) current=fs::path(prefs.get(key)).stem().string();
        } else if (key!="autoSave" && key!="autoLoad" && key!="integer") current="Default: "+current;
        add(key,title,current,key=="autoSave"||key=="autoLoad"?2:1,tile,group,options);
    };
    if (!id.empty()) {
        option("shader","Shader",yellow,shaders);
        option("color","Color correction",mint,colors);
        add("cover","Cover",coverStatus(s.current()),1,pink);
        add("cheats","Cheats",prefs.index(id+".cheats",2)?"Cheats enabled":"Browse and manage cheats for this game",1,mint);
        achievements=ra_list(prefs.dir,id,prefs.get("raUser"));
        bool noList=achievements.items.empty() && achievements.warning.empty();
        add("achievements","Achievements",noList?"No list yet: play it logged in to RetroAchievements. Not every game has one":
            achievements.items.empty()?achievements.warning:std::to_string(achievements.unlocked)+" of "+std::to_string(achievements.items.size())+" achievements unlocked",1,yellow,"",{},noList);
        add("patch","Apply a patch","Make a patched copy from an IPS, UPS or BPS file",0,yellow,"Patch");
        add("import","Load .sav file","Replace this game's save with a .sav file",2,coral,"Save data");
        return;
    }
    add("folders","ROM folders",s.folder.empty()?"No folders yet":"Where GBADuo looks for games",0,yellow,"Games");
    add("art","Scraping",prefs.get("art").empty()?"Find covers for your games":prefs.get("art"),1,pink);
    add("mirror","Save folder",prefs.get("mirror").empty()?"Saves stay on this device":"Mirrored to "+prefs.get("mirror"),2,coral,"Saves");
    option("autoSave","Auto save",mint,{"Off","On: leaving a game saves its state"});
    option("autoLoad","Auto load",yellow,{"Off","On: opening a game loads its auto state, if any"});
    add("controls","Controller","Buttons and hotkeys",1,mint,"Controls");
    option("shader","Shader",yellow,shaders,"Picture");
    option("color","Color correction",mint,colors);
    option("aspect","Aspect ratio",coral,{"Original","4:3","16:9","Stretch to screen"});
    option("tilt","Tilt-shift blur",yellow,{"Off","Light","Strong"});
    option("integer","Integer scaling",purple,{"Off: full size picture","On: exact pixels, smaller picture"});
    option("perf","Performance overlay",mint,{"Off","FPS","FPS + CPU"});
    const string modes[]={"Active","Blank with art","Off"};
    add("companion","Companion screen",modes[prefs.index("companion",3)],1,purple,"Companion",
        {"Active · The game's companion pack, as usual","Blank with art · Black, with the game's cartridge faded in the middle. No touch",
         "Off · Leave the second screen to other apps, like YouTube"});
    bool locked=prefs.index("hardcore",2);
    add("writes","Packs can change games",locked?"Off: hardcore mode is on":prefs.index("writes",2)?
        "On: each pack asks first, per game":"Off: packs only read the game",1,purple,"",
        {"Off: packs only read the game","On: each pack asks first, per game"},locked);
    std::vector<string> languages={"System default","English","Español"};
    add("language","Language",languages[prefs.index("language",3)],1,yellow,"More",languages);
    add("ra","RetroAchievements",prefs.get("raToken").empty()?"Not logged in":
        "Logged in as "+prefs.get("raName")+" · "+prefs.get("raScore")+" points",3,mint);
    add("about","About","Play GBA, GBC and GB games with a companion screen on a dual-screen handheld.",4,pink);
}

string Settings::coverStatus(const Game &g) const {
    if(prefs.get("cover:"+g.path)=="-") return "No cover (you removed it)";
    if(g.cover.empty()) return "No cover";
    if(prefs.get("picked:"+g.path)=="1") return "Cover chosen by you";
    if(fs::path(g.cover).parent_path()==prefs.dir/"covers") return "Cover from SteamGridDB";
    return "Cover from your artwork folder";
}

void Settings::covers(Shelf &s) {
    auto art=prefs.get("art");
    for(auto &g:s.games) {
        g.cover=prefs.get("cover:"+g.path);
        if (g.cover=="-") g.cover.clear();
        else if (g.cover.empty() && !art.empty() && prefs.get("scrapedOnly").empty()) {
            auto file=fs::path(art)/(fs::path(g.path).stem().string()+".png");
            std::error_code ec;
            if (fs::is_regular_file(file,ec)) g.cover=file.string();
        }
    }
}

void Settings::choose(string title,std::vector<string> labels,int current) {
    confirmation=false;
    pendingBindings.clear();
    dialog=title;
    dialogMessage.clear();
    dialogHits.clear();
    dialogBounds={};
    items=std::move(labels);
    choice=current;
}

void Settings::confirm(string title,string action,string message) {
    choose(title,{"Cancel",action});
    confirmation=true;
    dialogMessage=std::move(message);
}

void Settings::files(const fs::path &folder) {
    const auto &key=cards[cursor].key;
    bool directory=key=="pickMirror" || key=="pickArt";
    std::vector<fs::path> entries;
    for (const auto &entry:fs::directory_iterator(folder)) {
        if (entry.path().filename().string().front()=='.') continue;
        std::error_code ec;
        auto ext=extension(entry.path());
        if (entry.is_directory(ec) || (entry.is_regular_file(ec) &&
            ((key=="pickPack" && ext==".zip") || (key=="pickCover" && (ext==".png" || ext==".jpeg" || ext==".jpg")) || (key=="importCodes" && ext==".cht") ||
             (key=="import" && ext==".sav") || (key=="patch" && (ext==".ips" || ext==".ups" || ext==".bps")))))
            entries.push_back(entry.path());
    }
    std::sort(entries.begin(),entries.end());
    location=folder;
    paths={folder.parent_path()};
    std::vector<string> labels={".."};
    if (directory || (key=="pickPack" && fs::is_regular_file(folder/"manifest.json"))) {
        paths.push_back(folder);
        labels.push_back(key=="pickPack"?"Import this pack":"Use this folder");
    }
    for (auto &entry:entries) {
        paths.push_back(entry);
        labels.push_back((fs::is_directory(entry)?"> ":"")+entry.filename().string());
    }
    choose(folder.string(),labels);
}

void Settings::select(Shelf &s,Picker &picker) {
    const auto &card=cards[cursor];
    auto key=card.key;
    if(items.empty()) {
        if(card.disabled) return;
        if (page.empty() && (key=="shader" || key==id+".shader")) { push("shader",s); return; }
        for(auto target:{"controls","mapping","hotkeys","touchLayout","art","providers","artwork","steam",
                         "folders","mirror","about","cover","cheats","ra","achievements"}) {
            if(key==target) { push(key,s); return; }
        }
        if (!card.choices.empty()) {
            auto choices=card.choices;
            int selected=card.selected;
            if (key=="autoSave" || key=="autoLoad" || key=="integer" || key=="writes") {
                std::reverse(choices.begin(),choices.end());
                selected=1-selected;
            }
            choices[selected]="* "+choices[selected];
            choose(card.title,choices,selected);
            return;
        }
        if(key=="addFolder") {
            auto path=s.folder;
            if (!fs::is_directory(path)) {
                auto home=SDL_GetUserFolder(SDL_FOLDER_HOME);
                path=home?fs::path(home):fs::current_path();
            }
            picker.enter(path);
            return;
        }
        if(key=="removeFolder") {
            pending=cursor==1?s.folder:s.extra.at(cursor-2);
            confirm("Remove from library?","Remove folder",pending.string());
            return;
        }
        if(key=="patch" || key=="import" || key=="pickCover" || key=="importCodes" ||
           key=="pickMirror" || key=="pickArt") {
            files(!id.empty()?fs::path(s.current().path).parent_path():s.folder.empty()?prefs.dir:s.folder);
            return;
        }
        if(key=="catalog" || key=="refresh") {runJob("catalog",s,key);return;}
        if(key.rfind("catalog/",0)==0) {push(key,s);return;}
        if(key.rfind("get/",0)==0) {runJob("downloadShader",s,key.substr(4));return;}
        if (key=="preset") {
            prefs.set(id.empty()?"shader":id+".shader",std::to_string(cursor));
            pop(s);
            return;
        }
        if (key=="replace") replace=!replace;
        else if (key=="stopArt") prefs.set("art","");
        else if (key=="stopMirror") prefs.set("mirror","");
        else if (key=="touch") prefs.set("touch",prefs.index("touch",2)?"0":"1");
        else if (key=="ffMode") prefs.set("toggle",prefs.index("toggle",2)?"0":"1");
        else if (key=="resetButtons" || key=="resetKeys") {
            resetBindings(key=="resetButtons");
        } else if(card.bind>=0) {
            binding=card.bind; modifierHeld=false;
            notice="Press a button for "+card.title+" (Esc to cancel)";
            return;
        } else if(key=="clearModifier") clearBinding(18);
        else if(key=="removeCover") prefs.set("cover:"+s.current().path,"-");
        else if(key=="autoCover") {
            prefs.set("cover:"+s.current().path,"");
            prefs.set("picked:"+s.current().path,"");
        }
        else if(key=="match") {
            auto match=artwork_match(prefs.get("art"),s.current());
            if(match.empty()) throw std::runtime_error("No matching image in the folder");
            prefs.set("cover:"+s.current().path,match);
            prefs.set("picked:"+s.current().path,"1");
        } else if(key=="removeAll") {
            confirm("Remove all covers?","Remove covers",prefs.spanish()
                ? "¿Quitar la portada de todos los juegos? Tu carpeta de imágenes y SteamGridDB no se tocan."
                : "Remove the cover from every game? Your artwork folder and SteamGridDB are not touched.");
            return;
        } else if(key=="scrape" || key=="testKey" || key=="database" || key=="updates") {
            runJob(key,s); return;
        } else if(key=="editKey" || key=="searchCodes" || key=="username" || key=="password" || key=="find" || key=="search") {
            if(key=="find" && prefs.get("apiKey").empty()) throw std::runtime_error("Needs a SteamGridDB key (Scraping > Providers)");
            editing=key;
            draft=key=="find"?s.current().title:key=="username"?username:"";
            keyboardIndex=-1;
            upper=false;
            if(auto window=SDL_GetKeyboardFocus()) SDL_StartTextInput(window);
            return;
        } else if(key=="login") {
            if(username.empty() || password.empty()) throw std::runtime_error("Enter your username and password");
            cancel=false;
            operation="login";
            task=std::async(std::launch::async,[this,user=username,pass=std::move(password)]{return ra_login(user,pass,cancel);});
            password.clear();
            notice="Logging in...";
            return;
        } else if(key=="logout") {
            for(auto k:{"raToken","raName","raScore"}) prefs.set(k,"");
            cursor=0;
        } else if(key=="hardcore") {
            if(!prefs.index("hardcore",2)) {
                confirm("Disable cheats for all games?","Enable Hardcore mode",prefs.spanish()
                    ? "Se borrarán las selecciones de trucos de todos los juegos. Las restricciones se aplicarán al iniciar el siguiente juego."
                    : "Turning Hardcore on disables cheats immediately and clears their enabled status for all games. Restrictions on saving and loading states, rewind, fast-forward and packs that can change games apply from the next game you start.");
                return;
            }
            prefs.set("hardcore","");
        } else if(key=="achievement") {
            return;
        } else if(key=="clearKey") prefs.set("apiKey","");
        else if(key=="cheatList") {
            codes=load_codes(prefs.dir,id);
            if(!prefs.index(id+".cheats",2)) for(auto &row:codes) row.enabled=false;
            push("codes",s); return;
        } else if(key=="code") {
            auto &code=codes.at(card.entry);
            code.enabled=!code.enabled;
        } else if(key=="saveCodes") {
            if(prefs.index("hardcore",2)) throw std::runtime_error("Cheats blocked by Hardcore mode");
            save_codes(prefs.dir,id,codes);
            bool enabled=std::any_of(codes.begin(),codes.end(),[](auto &c){return c.enabled;});
            prefs.set(id+".cheats",enabled?"1":"");
            pop(s); return;
        } else if(key=="disableCodes") prefs.set(id+".cheats","");
        else if(key=="source" || key=="support") {
            if(!SDL_OpenURL(key=="source"?"https://github.com/khumam/gba-duo":"https://ko-fi.com/khumam"))
                notice=SDL_GetError();
        } else if(key=="result") {
            auto value=results.at(cursor-1).value;
            if(page=="database" && !results.at(cursor-1).enabled) {
                confirm("ROM checksum differs or unknown","Use this list",prefs.spanish()
                    ? "Esta lista es para una ROM con otro checksum. Los trucos pueden comportarse distinto en tu copia."
                    : "This list is for a different ROM checksum. Cheats may behave differently on your copy.");
                return;
            }
            if(page=="database") runJob("downloadCodes",s,value);
            else if(page=="find") runJob("grids",s,value);
            else runJob("preview",s,value);
            return;
        }
    } else if(key=="bind" && confirming()) {
        if(choice) prefs.update(pendingBindings);
        pendingBindings.clear();
    } else if(key=="updates") {
        items.clear();
        if(choice)runJob("installUpdate",s,results.at(0).value);
        return;
    } else if(key=="result" && page=="grids") {
        if(choice) {
            auto dest=prefs.dir/"covers"/(id+".image");
            fs::rename(pending,dest);
            prefs.set("cover:"+s.current().path,dest.string());
            prefs.set("picked:"+s.current().path,"1");
            pop(s);
        }
        pending.clear();
    } else if(key=="result" && page=="database") {
        items.clear();
        if(choice) runJob("downloadCodes",s,results.at(cursor-1).value);
        return;
    } else if(key=="hardcore") {
        if(choice) {
            std::map<string,string> changes={{"hardcore","1"}};
            for(auto &[k,v]:prefs.values) if(k.size()==15 && k.substr(8)==".cheats") changes[k]="";
            prefs.update(changes);
            notice=ra_hardcore(true)?"Hardcore mode enabled":"Hardcore restrictions enabled. Unlocks count as softcore.";
        }
    } else if (key=="removeFolder") {
        if (choice==1) {
            if (s.folder==pending) {
                s.folder=s.extra.empty()?fs::path{}:s.extra.front();
                if (!s.extra.empty()) s.extra.erase(s.extra.begin());
            } else s.extra.erase(std::remove(s.extra.begin(),s.extra.end(),pending),s.extra.end());
            s.scan(s.folder);
            s.save();
        }
    } else if(key=="removeAll") {
        if(choice) {
            std::map<string,string> changes={{"scrapedOnly","1"}};
            for(auto &game:s.games) {
                changes["cover:"+game.path]="";
                changes["picked:"+game.path]="";
            }
            prefs.update(changes);
        }
    } else if (!paths.empty()) {
        auto path=paths.at(choice);
        if (choice==1 && path==location && (key=="pickMirror" || key=="pickArt")) {
            if (key=="pickMirror") {
                if (fs::equivalent(path,prefs.dir)) throw std::runtime_error("Choose a different save folder");
                sync_library(prefs.dir,path);
            }
            if(key=="pickArt") prefs.set("scrapedOnly","1");
            prefs.set(key=="pickArt"?"art":"mirror",path.string());
        } else if (fs::is_directory(path)) { files(path); return; }
        else if (key=="patch") {
            auto source=s.current().path;
            auto dest=patch_copy(source,path);
            s.scan(s.folder,source);
            if (s.visible.empty()) { open=false; return; }
            notice="Created "+dest.filename().string();
        } else if (key=="pickCover") {
            auto img=read_cover(path);
            if (!img) throw std::runtime_error("Cannot open cover");
            SDL_DestroySurface(img);
            prefs.set("cover:"+s.current().path,path.string());
            prefs.set("picked:"+s.current().path,"1");
        } else if (key=="importCodes") {
            if (!fs::file_size(path) || fs::file_size(path)>2*1024*1024) throw std::runtime_error("Invalid cheat file");
            std::ifstream in(path);
            string raw((std::istreambuf_iterator<char>(in)),{});
            if(raw.find("cheats")!=string::npos && raw.find('=')!=string::npos) {
                codes=parse_codes(raw,s.current().platform=="GBA");
                items.clear(); paths.clear(); push("codes",s); return;
            }
            if(prefs.index("hardcore",2)) throw std::runtime_error("Cheats blocked by Hardcore mode");
            sync_file(path,prefs.dir/(id+".cht"));
            prefs.set(id+".cheats","1");
        } else {
            pending=path;
            paths.clear();
            confirm("Replace save and archive auto state?","Back up and replace",prefs.spanish()
                ? "Cargar este archivo sobrescribirá la partida actual de este juego. Antes se hace una copia de seguridad de la partida actual."
                : "Loading this file will overwrite the current save of this game. The current save is backed up first.");
            return;
        }
    } else if (key=="import") {
        if (choice==1) {
            auto remote=prefs.get("mirror");
            notice=import_game_save(pending,prefs.dir,id,remote)?
                "Save imported":"Save imported locally. Sync pending.";
        }
    } else if(key=="writes") {
        if (confirming()) {
            if (choice && !prefs.index("hardcore",2)) prefs.set(key,"1");
        } else if (choice==1) {
            prefs.set(key,"0");
        } else if (!prefs.index("writes",2)) {
            confirm("Let packs change games?","Turn on");
            dialogMessage=prefs.spanish()
                ? "Algunos packs companion pueden cambiar la memoria de un juego al tocarlos, por ejemplo para equipar un objeto.\n\nCada pack sigue preguntando antes de su primer cambio en cada juego, y solo actúa cuando lo tocas. Un cambio erróneo puede bloquear un juego o estropear una partida."
                : "Some companion packs can change a game's memory when you tap them, for example to equip an item.\n\nEach pack still asks before its first change in each game, and only acts on your taps. A bad change can crash a game or spoil a save.";
            return;
        }
    } else if (!card.choices.empty()) {
        int value=(key=="autoSave" || key=="autoLoad" || key=="integer")?1-choice:choice;
        prefs.set(key,std::to_string(value));
    }
    paths.clear();
    items.clear();
    covers(s);
    rebuild(s);
    cursor=std::min(cursor,int(cards.size())-1);
}

void Settings::input(Action a,Shelf &s,Picker &picker) {
    if(task.valid()) {
        if(operation=="webPack"){
            if(a==Action::Back){
                browser.download.background=std::move(task);
                open=false;
                s.message="Downloading "+browser.download.item.title+"…";
                notice.clear();
            }else if(a==Action::Use)browser.download.cancel=true;
            return;
        }
        if(a==Action::Back) {
            cancel=true;
            if(operation=="packCatalog")browser.checkingCancelled=true;
        }
        return;
    }
    notice.clear();
    if (confirming() && (a==Action::Left || a==Action::Right)) {
        choice=a==Action::Right;
        return;
    }
    try {
        if(page=="pack") {packMenu(a,s);return;}
        if(page=="touchLayout" && a!=Action::Back) {
            if(a==Action::Play) { prefs.set("positions",encode_layout(layout)); pop(s); }
            else if(a==Action::Use) {layout={};selected=-1;}
            else if(a==Action::Next || a==Action::Prev) selected=(selected+(a==Action::Next?1:7))%8;
            else if(selected>=0) move_button(layout,selected,viewportW,viewportH,
                 a==Action::Left?-6:a==Action::Right?6:0,a==Action::Up?-6:a==Action::Down?6:0);
            return;
        }
        if (a==Action::Pack && items.empty() && page=="hotkeys" && cards[cursor].bind>=10) {
            int n=cards[cursor].bind;
            clearBinding(n);
            rebuild(s);
        } else if (a==Action::Back) {
            if(binding>=0) { binding=-1; return; }
            if (items.empty()) pop(s);
            items.clear(); paths.clear(); pending.clear(); pendingBindings.clear();
        } else if (a==Action::Play) select(s,picker);
        else if (a==Action::Up || a==Action::Down || a==Action::Next || a==Action::Prev) {
            int step=a==Action::Up || a==Action::Prev ? -1 : 1;
            int count=a==Action::Next || a==Action::Prev ? 5 : 1;
            if (!items.empty()) choice=std::clamp(choice+step*count,0,int(items.size())-1);
            else while(count--) {
                int next=cursor+step;
                while(next>=0 && next<int(cards.size()) && cards[next].disabled) next+=step;
                if (next>=0 && next<int(cards.size())) cursor=next;
            }
        }
    } catch (const std::exception &e) { notice=e.what(); }
}
