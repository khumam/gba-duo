#include "release.h"
#include "settings.h"
#include <algorithm>
#include <stdexcept>

namespace {
constexpr unsigned yellow=0xf3c234, mint=0xa8e6b0, pink=0xf25c8a, coral=0xf2707a, lavender=0xf1eefb;
const char *names[]={"A","B","Select","Start","Right","Left","Up","Down","R","L","Quick save state",
    "Quick load state","Fast-forward","Exit game","Rewind (hold)","Next save slot","Previous save slot","Open quick menu","Hotkey button","Show or hide companion"};
const int defaults[]={SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_BACK,
    SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,-1,-1,RIGHT_TRIGGER,-1,LEFT_TRIGGER,-1,-1,-1,-1,-1};
int mapped(const Preferences &p,int i) {
    string key="button"+std::to_string(i);
    if(p.get(key)=="-1") return -1;
    int saved=p.index(key,RIGHT_TRIGGER+2);
    return saved?saved-1:defaults[i];
}
string buttonName(int n) {
    if(n<0) return "Not set";
    for(int i=0;i<10;++i) if(n==defaults[i]) return i==8?"R1":i==9?"L1":names[i];
    if(n==LEFT_TRIGGER || n==RIGHT_TRIGGER) return n==LEFT_TRIGGER?"L2":"R2";
    auto name=SDL_GetGamepadStringForButton(SDL_GamepadButton(n));
    return name?name:"Not set";
}
}

void Settings::push(const string &next,const Shelf &s) {
    history.push_back({page,cursor,scroll});
    page=next;
    if(page=="ra") {username=prefs.get("raUser"); password.clear();}
    if(page=="codes") search.clear();
    if(page=="touchLayout") {
        layout=decode_layout(prefs.get("positions"));
        dragging=false;
        selected=-1;
    }
    cursor=scroll=0;
    if(page=="ra" && prefs.get("raToken").empty()) cursor=2;
    rebuild(s);
}
void Settings::pop(const Shelf &s) {
    if(page=="ra") password.clear();
    if(history.empty()) { open=false; return; }
    auto last=history.back();
    history.pop_back();
    page=last.page;
    scroll=last.scroll;
    rebuild(s);
    cursor=std::min(last.cursor,int(cards.size())-1);
}
void Settings::updateBindings() {
    for(auto &row:cards) if(row.bind>=0) {
        int n=mapped(prefs,row.bind);
        row.summary=(row.bind==18 && n<0)?"None":buttonName(n);
        if(n>=0 && prefs.index("chord"+std::to_string(row.bind),2) && mapped(prefs,18)>=0)
            row.summary=buttonName(mapped(prefs,18))+" + "+row.summary;
    }
}
void Settings::clearBinding(int target) {
    std::map<string,string> changes;
    for(int i=10;i<20;++i) {
        auto key=std::to_string(i);
        if(target==i || (target==18 && prefs.index("chord"+key,2))) {
            changes["button"+key]="-1";
            changes["chord"+key]="";
        }
    }
    prefs.update(changes);
    updateBindings();
}
void Settings::resetBindings(bool buttons) {
    std::map<string,string> changes;
    for(int i=buttons?0:10;i<(buttons?10:20);++i) {
        auto key=std::to_string(i);
        changes["button"+key]="";
        changes["chord"+key]="";
    }
    for(int i=10;i<20;++i) if(i!=18) {
        auto key=std::to_string(i);
        if(buttons && prefs.index("chord"+key,2)) continue;
        for(int n=0;n<10;++n)
            if((buttons?mapped(prefs,i):defaults[i])==(buttons?defaults[n]:mapped(prefs,n)))
                changes["button"+key]="-1";
    }
    if(!buttons) changes["toggle"]="";
    prefs.update(changes);
}
void Settings::capture(int button) {
    int target=binding;
    if(target<0) return;
    if(target>=10 && target!=18 && button==mapped(prefs,18)) {
        modifierHeld=true;
        notice="Hold and press a second button";
        return;
    }
    binding=-1;
    notice.clear();
    if(button==SDL_GAMEPAD_BUTTON_GUIDE) return;
    try {
        int mod=mapped(prefs,18);
        if (target!=18 && button==mod) throw std::runtime_error("That's the hotkey button");
        bool combo=target>=10 && target!=18 && mod>=0 && modifierHeld;
        int old=mapped(prefs,target);
        auto key=std::to_string(target);
        bool sameKind=combo==bool(prefs.index("chord"+key,2));
        std::map<string,string> changes;
        string dropped;
        for(int i=0;i<20;++i) {
            if(i==18 || i==target || mapped(prefs,i)!=button) continue;
            if(target==18 && i<10) continue;
            if(target==18) {
                if (!dropped.empty()) dropped += ", ";
                dropped += names[i];
            }
            auto other=std::to_string(i);
            if(target!=18 && combo!=bool(prefs.index("chord"+other,2))) continue;
            if(i<10 && (old<0 || !sameKind)) throw std::runtime_error("Already used by "+string(names[i]));
            int swap=target==18 || !sameKind?-1:old;
            changes["button"+other]=swap<0?"-1":std::to_string(swap+1);
            if(swap<0) changes["chord"+other]="";
        }
        changes["button"+key]=std::to_string(button+1);
        changes["chord"+key]=combo?"1":"";
        if (!dropped.empty()) {
            confirm("Hotkey button","Use it",buttonName(button)+(prefs.spanish()
                ? " está asignado a "+dropped+". ¿Hacerlo el botón de atajos y borrar esa asignación?"
                : " is set for "+dropped+". Make it the hotkey button and clear that?"));
            pendingBindings=std::move(changes);
            return;
        }
        prefs.update(changes);
        updateBindings();
    } catch(const std::exception &e) {notice=e.what();}
}
void Settings::pageCards(const Shelf &s) {
    int y=94;
    auto add=[&](string key,string name,string desc="",unsigned tile=yellow,int icon=1,int bind=-1) {
        cards.push_back({key,name,desc,icon,tile,"",{},0,false,y,bind});
        y+=icon<0?62:92;
    };
    auto button=[&](string key,string name,unsigned color=yellow){add(key,name,"",color,-1);};
    auto art=prefs.get("art");
    bool hasKey=!prefs.get("apiKey").empty();
    if (page=="controls") {
        title="Controller";
        add("mapping","Button mapping","Which button does what in the game");
        add("hotkeys","Hotkeys","Quick save, fast-forward and more",mint);
        add("touch","Touch controller",prefs.index("touch",2)?"On: GBA buttons over the game screen":"Off: play with the built-in buttons",coral);
        add("touchLayout","Touch layout","Move the on-screen buttons",coral);
    } else if(page=="mapping" || page=="hotkeys") {
        auto bind=[&](int n){add("bind",names[n],"",n==18?pink:yellow,1,n);};
        if(page=="mapping") {
            title="Button mapping";
            for(int i:{0,1,9,8,3,2,6,7,5,4}) bind(i);
            button("resetButtons","Reset to default",lavender);
        } else {
            title="Hotkeys";
            bind(18); bind(17);
            bind(19);
            bind(12);
            y-=6;
            button("ffMode",prefs.index("toggle",2)?"Fast-forward: Toggle":"Fast-forward: Hold",lavender);
            for(int i:{14,10,11,15,16,13}) bind(i);
            if(mapped(prefs,18)>=0) button("clearModifier","Clear hotkey button",lavender);
            button("resetKeys","Reset to default",lavender);
        }
        updateBindings();
    } else if(page=="touchLayout") {
        title="Touch layout";
        button("saveLayout","Save");
    } else if(page=="art") {
        title="Scraping";
        intro="Find a cover for each game's cartridge. Set where covers come from under Providers.";
        y=114;
        add("providers","Providers",art.empty()?(hasKey?"SteamGridDB":"None set up"):(hasKey?"Artwork folder, SteamGridDB":"Artwork folder"),yellow,0);
        y=245;
        button("replace",replace?"Replace existing covers: On":"Replace existing covers: Off",lavender);
        y-=2;
        button("scrape",task.valid()?"Cancel":"Scrape library");
        y=403;
        button("removeAll","Remove all covers",coral);
    } else if(page=="providers") {
        title="Providers"; intro="Where covers come from. A scrape tries them from the top.";
        y=114;
        add("artwork","Artwork folder",art.empty()?"Not set up":art,yellow,0);
        add("steam","SteamGridDB",hasKey?"Key saved":"Not set up",pink);
    } else if(page=="steam") {
        title="SteamGridDB";
        if(!hasKey) cursor=1;
        intro="Free key: steamgriddb.com > Profile > Preferences > API. Only game titles are sent.";
        y=131;
        button("editKey",hasKey?"********":"",lavender);
        ++y;
        button("testKey","Test key");
        if(hasKey) button("clearKey","Clear key",coral);
    } else if(page=="artwork" || page=="mirror") {
        bool saves=page=="mirror";
        title=saves?"Save folder":"Artwork folder";
        intro=saves?"Keep a copy of every game's saves in a folder you choose, such as the SD card or a synced folder. To back up or move your saves, copy that folder.":"Read only. Images are matched by ROM name, title, game code or checksum. Screenshots and logos are skipped.";
        string path=saves?prefs.get("mirror"):art;
        status=path.empty()?(saves?"None, saves stay on this device":"None"):path;
        y=saves?194:170;
        button(saves?"pickMirror":"pickArt","Choose folder");
        if(!path.empty()) cards.back().title="Change folder";
        if(!path.empty()) button(saves?"stopMirror":"stopArt","Stop using folder",lavender);
    } else if(page=="cover") {
        title="Cover";
        status=coverStatus(s.current());
        y=158;
        add("find","Find on SteamGridDB",hasKey?"Search and choose a cover":"Needs a SteamGridDB key (Scraping > Providers)",pink);
        add("match","Use artwork folder",art.empty()?"Needs an artwork folder (Scraping > Providers)":"Look for this game's cover in your artwork folder",yellow,0);
        add("removeCover","Remove cover","Deletes it. Scrape library skips this game until you reset it",coral);
        add("autoCover","Reset to automatic","Scrape library can set this game's cover again",mint);
        add("pickCover","Choose image","PNG / JPEG");
    } else if(page=="cheats") {
        title="Cheats"; y=130;
        add("database","Browse database","Search for cheat lists by game and region",mint,0);
        if(fs::exists(prefs.dir/(id+".codes"))) add("cheatList","Cheat list","Open cheat configuration",mint);
        y=std::max(y,526);
        button("importCodes","Import .cht");
        if(prefs.index(id+".cheats",2)) button("disableCodes","Disable cheats",coral);
    } else if(page=="codes") {
        title="Cheats";
        button("searchCodes","Search codes",lavender);
        button("saveCodes","Save changes");
        for(size_t i=0;i<codes.size();++i) {
            auto &code=codes[i];
            if(!search.empty() && !SDL_strcasestr(code.name.c_str(),search.c_str())) continue;
            add("code",code.name,code.enabled?"On":"Off",code.enabled?mint:yellow);
            cards.back().entry=i;
        }
    } else if(page=="shader") {
        title="Shader";
        int current=prefs.index(id.empty()?"shader":id+".shader",4);
        int global=prefs.index("shader",4);
        const string names[]={"Off","LCD Grid","Scanlines","Scale2x"};
        auto raw=prefs.get(id.empty()?"shader":id+".shader");
        auto fallback=prefs.get("shader");
        bool follow=!id.empty() && (raw=="0" || raw=="off" || raw.empty());
        if(follow) raw=fallback;
        status=raw=="off"?"Off":raw.size()>41?fs::path(raw).stem().string():names[current?current:global];
        intro=status=="Off"?"No shader is on":(!id.empty() && !follow)?"Set for this game":"Default for every game";
        y=189;
        for(int i=0;i<4;++i) {
            auto globalName=fallback.size()>41?fs::path(fallback).stem().string():names[global];
            add("preset",!i&&!id.empty()?"Default ("+globalName+")":names[i],
                (follow?global:current)==i && raw.size()<=41?"In use":"");
            y-=4;
        }
        y+=39;
#ifdef GBADUO_SLANG
        add("catalog","libretro shaders","Browse the library and download shaders",mint,0);
#else
        add("catalog","libretro shaders","Requires the OpenGL ES 3 Linux build",mint,0);
        cards.back().disabled=true;
#endif
        cards.back().group="libretro library";
    } else if(page.rfind("catalog",0)==0) {
        auto prefix=page.size()==7?string():page.substr(8);
        title=prefix.empty()?"Library":fs::path(prefix).filename().string();
        std::set<string> folders,files;
        if(!prefix.empty()) prefix+="/";
        for(auto &entry:listing) {
            if(entry.name.rfind(prefix,0)) continue;
            auto path=entry.name.substr(prefix.size());
            auto slash=path.find('/');
            if(slash!=string::npos) folders.insert(path.substr(0,slash));
            else files.insert(path);
        }
        for(auto &dir:folders) {add("catalog/"+prefix+dir,dir,"",mint,0);y-=4;}
        for(auto &file:files) {
            auto full=listing.front().value+"/"+prefix+file;
            auto chosen=prefs.get(id.empty()?"shader":id+".shader");
            if(chosen.empty() || chosen=="off" || chosen=="0") chosen=prefs.get("shader");
            bool active=chosen==full;
            bool ready=fs::exists(prefs.dir/"shaders"/(full+".ready"));
            add("get/"+prefix+file,fs::path(file).stem().string(),active?"In use":ready?"Downloaded: tap to use":"Tap to download and use");
            y-=4;
        }
        if(prefix.empty() || cards.empty()) button("refresh","Refresh list",lavender);
    } else if(page=="folders") {
        title="ROM folders"; intro="Where GBADuo looks for games"; y=128;
        button("addFolder","Add ROM folder");
        if(!s.folder.empty()) add("removeFolder",s.folder.string(),"Remove folder",coral,0);
        for(auto &dir:s.extra) add("removeFolder",dir.string(),"Remove folder",coral,0);
    } else if(page=="ra") {
        title="RetroAchievements";
        intro="Earn achievements while you play, with your retroachievements.org account.";
        if(prefs.get("raToken").empty()) {
            y=131; button("username",username,lavender);
            y=211; button("password",string(password.size(),'*'),lavender);
            y=278; button("login","Log in");
        } else {
            status=prefs.get("raName")+"   "+prefs.get("raScore")+" points";
            y=170; button("logout","Log out",coral);
        }
        y+=2;
        add("hardcore","Hardcore mode",prefs.index("hardcore",2)?
            "On: cheats, save states, rewind, fast-forward and packs that change games are blocked":
            "Off: cheats, save states, rewind, fast-forward and pack writes allowed",coral,3);
    } else if(page=="achievements") {
        title="Achievements";
        std::stable_partition(achievements.items.begin(),achievements.items.end(),[](auto &a){return a.enabled;});
        for(auto &a:achievements.items)add("achievement",a.name,a.value,a.enabled?mint:lavender,3);
        if(cards.empty())add("achievement",achievements.warning,achievements.detail);
    } else if(page=="about") {
        title="About"; y=281;
        button("updates","Check for updates");
        if(!release::runningImage().empty()){
            button("autoUpdate",prefs.index("autoUpdate",2)?"Automatic updates · On":"Automatic updates · Off");
            cards.back().choices={"Off","Install verified AppImage releases at startup"};
            cards.back().selected=prefs.index("autoUpdate",2);
        }
        y-=2;
        button("source","Source on GitHub");
        y-=2;
        button("support","Support on Ko-fi");
    } else {
        title=page=="database"?"Browse database":"SteamGridDB";
        button("search","Search");
        for(auto &row:results) add("result",row.name,"",mint);
    }
}

bool Settings::pointer(SDL_Renderer *renderer,SDL_Event &event,Shelf &s,Picker &picker) {
    if(open && page=="pack"){
        if(event.type==SDL_EVENT_MOUSE_WHEEL){
            input(event.wheel.y>0?Action::Up:Action::Down,s,picker);
            return true;
        }
        bool touch=event.type==SDL_EVENT_FINGER_DOWN || event.type==SDL_EVENT_FINGER_MOTION ||
                   event.type==SDL_EVENT_FINGER_UP || event.type==SDL_EVENT_FINGER_CANCELED;
        if(!touch && event.type!=SDL_EVENT_MOUSE_BUTTON_DOWN)return false;
        if(!touch && event.button.which==SDL_TOUCH_MOUSEID)return true;
        SDL_ConvertEventToRenderCoordinates(renderer,&event);
        SDL_Point p{int(touch?event.tfinger.x:event.button.x),int(touch?event.tfinger.y:event.button.y)};
        auto &b=browser;
        if(task.valid()){
            if((!touch || event.type==SDL_EVENT_FINGER_DOWN) && p.x<120 && p.y<64)input(Action::Back,s,picker);
            return true;
        }
        if(touch){
            if(event.type==SDL_EVENT_FINGER_DOWN){
                if(b.tracking)return true;
                b.tracking=true;b.finger=event.tfinger.fingerID;
                b.startX=p.x;b.startY=p.y;b.startScroll=b.scroll;b.drag=0;
                return true;
            }
            if(!b.tracking || event.tfinger.fingerID!=b.finger)return true;
            float dx=p.x-b.startX,dy=p.y-b.startY;
            bool strip=items.empty() && b.carousel() && b.startY>=116 && b.startY<274;
            bool details=items.empty() && b.carousel() && b.startY>=274;
            if(event.type==SDL_EVENT_FINGER_MOTION){
                if(strip)b.drag=std::clamp(dx,-268.f,268.f);
                if(details)b.scroll=std::clamp(b.startScroll-int(dy),0,b.maxScroll);
                return true;
            }
            b.tracking=false;b.drag=0;
            if(event.type==SDL_EVENT_FINGER_CANCELED)return true;
            if(strip && std::abs(dx)>36 && std::abs(dx)>std::abs(dy))
                input(dx<0?Action::Right:Action::Left,s,picker);
            if(std::abs(dx)>10 || std::abs(dy)>10)return true;
        }
        if(!items.empty()){
            for(int i=0;i<int(dialogHits.size());++i) {
                if(!SDL_PointInRect(&p,&dialogHits[i]))continue;
                choice=i;
                input(Action::Play,s,picker);
                return true;
            }
            if(!SDL_PointInRect(&p,&dialogBounds))input(Action::Back,s,picker);
        }else if(p.y<64 && p.x<120)input(Action::Back,s,picker);
        else if(browser.carousel() && p.y>=78 && p.y<=114 && p.x>viewportW-132 && p.x<viewportW-34){
            input(p.x>viewportW-82?Action::Use:Action::Pack,s,picker);
        }else if(p.y>=64 && p.y<viewportH-34){
            for(auto [rect,index]:browser.hits)if(SDL_PointInRect(&p,&rect)){
                bool apply=index==browser.index || !browser.carousel();
                browser.index=index;browser.scroll=browser.shownScroll=browser.scrollTarget=browser.scrollOrigin=0;
                if(apply)input(Action::Play,s,picker);
                break;
            }
        }
        return true;
    }
    if(!open || page!="touchLayout") return false;
    bool down=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_FINGER_DOWN;
    if(event.type==SDL_EVENT_MOUSE_BUTTON_UP || event.type==SDL_EVENT_FINGER_UP ||
       event.type==SDL_EVENT_FINGER_CANCELED) {dragging=false; return true;}
    if(!down && event.type!=SDL_EVENT_MOUSE_MOTION && event.type!=SDL_EVENT_FINGER_MOTION) return false;
    SDL_ConvertEventToRenderCoordinates(renderer,&event);
    bool finger=event.type==SDL_EVENT_FINGER_DOWN || event.type==SDL_EVENT_FINGER_MOTION;
    float x=finger?event.tfinger.x:down?event.button.x:event.motion.x;
    float y=finger?event.tfinger.y:down?event.button.y:event.motion.y;
    if(down && y<64) {
        if(x<120) input(Action::Back,s,picker);
        else if(x>viewportW-112) input(Action::Play,s,picker);
        else if(x>viewportW-230) input(Action::Use,s,picker);
        return true;
    }
    float scale=(viewportH-108)/viewportH;
    x=(x-viewportW*(1-scale)/2)/scale;
    y=(y-96)/scale;
    if(down) {
        int target=touched_button(layout,viewportW,viewportH,x,y);
        dragging=target>=0;
        if(dragging) selected=target;
    } else if(dragging) move_button(layout,selected,viewportW,viewportH,x-lastX,y-lastY);
    lastX=x; lastY=y;
    return dragging;
}
