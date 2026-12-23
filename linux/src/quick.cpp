#include "handheld.h"
#include "quick.h"
#include "pixels.h"
#include "settings.h"
#include "achievements.h"
#include <algorithm>
#include <ctime>
#include <locale.h>
#include <memory>
#include <sys/stat.h>

struct QuickMenu {
    struct Row {
        QuickAction action;
        string title;
        int slot = 0;
    };
    fs::path dir;
    string id;
    AchievementSet achievements;
    bool systemTime = false;
    bool spanish = false, exiting = false, showFocus = false;
    PixelCanvas panel;
    SDL_Rect dialog{};
    int first = 0;
    std::vector<SDL_Rect> hits;
    std::vector<Row> main, sub;
    int cursor = 0, parent = 0;
    SDL_FRect panelBounds{};
    bool tracking = false;
    SDL_Point origin{};
    SDL_FingerID fingerId = 0;
    QuickAction page = Q_NONE;
    const std::vector<Row> &rows() const { return page == Q_NONE ? main : sub; }

    void enter(QuickAction action) {
        parent = cursor;
        page = action;
        cursor = 0;
        sub.clear();
        if (page == Q_LIST) {
            for (auto &a : achievements.items)
                sub.push_back({Q_NONE, a.name + " · " + a.score(spanish)});
            return;
        }
        // Let the system choose regional date order and 12/24-hour time.
        // C-only handheld images fall back to the app language below.
        locale_t regional=nullptr;
        if(systemTime) {
            const char *name=SDL_getenv("LC_ALL");
            if(!name || !*name)name=SDL_getenv("LC_TIME");
            if(!name || !*name)name=SDL_getenv("LANG");
            if(name && *name && name[0]!='C' && SDL_strcmp(name,"POSIX"))
                regional=newlocale(LC_TIME_MASK,name,nullptr);
        }
        for (int i = 1; i <= (page == Q_LOAD ? 11 : 10); ++i) {
            string file = i == 11   ? "before-pack"
                          : i == 10 ? "auto"
                          : i == 1  ? "quick"
                                    : "slot" + std::to_string(i);
            struct stat st{};
            bool exists = !stat((dir / (id + "." + file)).c_str(), &st) && S_ISREG(st.st_mode);
            if (!exists && i > 9) continue;
            char stamp[64];
            SDL_strlcpy(stamp, spanish ? "vacía" : "empty", sizeof stamp);
            std::tm t{};
            if (exists && localtime_r(&st.st_mtime, &t)) {
                static const char *en[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
                static const char *es[] = {"ene", "feb", "mar",  "abr", "may", "jun",
                                           "jul", "ago", "sept", "oct", "nov", "dic"};
                if (regional && strftime_l(stamp, sizeof stamp, "%x %X", &t, regional)) {
                    // Formatted by LC_TIME.
                } else if (spanish)
                    SDL_snprintf(stamp, sizeof stamp, "%d %s %d %d:%02d:%02d", t.tm_mday, es[t.tm_mon],
                                 1900 + t.tm_year, t.tm_hour, t.tm_min, t.tm_sec);
                else
                    SDL_snprintf(stamp, sizeof stamp, "%s %d, %d, %d:%02d:%02d %s", en[t.tm_mon], t.tm_mday,
                                 1900 + t.tm_year, (t.tm_hour + 11) % 12 + 1, t.tm_min, t.tm_sec,
                                 t.tm_hour < 12 ? "AM" : "PM");
            }
            string label = i == 11   ? (spanish ? "Antes de cambios del pack" : "Before pack changes")
                           : i == 10 ? "Auto"
                                     : (spanish ? "Ranura " : "Slot ") + std::to_string(i);
            sub.push_back({page, label + " — " + stamp, i});
        }
        if(regional)freelocale(regional);
    }
};

static string gameId(Uint32 crc) {
    char id[9];
    SDL_snprintf(id, sizeof id, "%08x", crc);
    return id;
}



QuickMenu *quick_confirm_exit(const char *dir) try {
    auto m = std::make_unique<QuickMenu>();
    m->exiting = true;
    m->spanish = Preferences(dir).spanish();
    m->main = {{Q_RESUME, m->spanish ? "SEGUIR JUGANDO" : "KEEP PLAYING"},
               {Q_QUIT, m->spanish ? "SALIR" : "QUIT"}};
    return m.release();
} catch (const std::exception &e) {
    SDL_Log("Exit confirmation: %s", e.what());
    return nullptr;
}

QuickMenu *quick_open(const char *dir, Uint32 crc, const Options *o, bool companion, int fast,
                      int rewind) try {
    auto m = std::make_unique<QuickMenu>();
    m->dir = dir;
    m->id = gameId(crc);
    auto &items = m->main;
    Preferences prefs(dir);
    m->systemTime=prefs.index("language",3)==0;
    const bool es = m->spanish = prefs.spanish();
    items.push_back({Q_RESUME, es ? "Continuar" : "Resume"});
    if (companion) items.push_back({Q_COMPANION, es ? "Pantalla companion" : "Companion screen"});
    if (!o->hardcore) {
        items.push_back({Q_SAVE, es ? "Guardar estado" : "Save state"});
        items.push_back({Q_LOAD, es ? "Cargar estado" : "Load state"});
        items.push_back({Q_FAST, (es ? "Avance rápido: " : "Fast-forward: ") + std::to_string(fast) + "x"});
        if (o->actions[4] >= 0)
            items.push_back({Q_REWIND, (es ? "Rebobinado: " : "Rewind: ") + std::to_string(rewind) + "x"});
    }
    m->achievements = ra_list(dir, m->id, prefs.get("raUser"));
    if (!m->achievements.items.empty())
        items.push_back({Q_LIST, string(m->spanish ? "Logros " : "Achievements ") +
                                     std::to_string(m->achievements.unlocked) + "/" +
                                     std::to_string(m->achievements.items.size())});
    const char *shaders[] = {es ? "No" : "Off", "LCD Grid", "Scanlines", "Scale2x"};
    const char *tilts[] = {es ? "No" : "Off", es ? "Suave" : "Light", es ? "Fuerte" : "Strong"};
    items.push_back({Q_SHADER, string("Shader: ") + (o->preset[0] ? fs::path(o->preset).stem().string()
                                                                  : shaders[o->shader])});
    items.push_back({Q_TILT, string("Tilt-shift: ") + tilts[o->tilt]});
    items.push_back({Q_SCALE, es ? (o->integer ? "Escalado entero: Sí" : "Escalado entero: No")
                                 : (o->integer ? "Integer scaling: On" : "Integer scaling: Off")});
    items.push_back({Q_QUIT, es ? "Salir" : "Quit"});
    return m.release();
} catch (const std::exception &e) {
    SDL_Log("Quick menu: %s", e.what());
    return nullptr;
}

void quick_close(QuickMenu *m) { delete m; }

bool quick_picture(const char *dir, Uint32 crc, QuickAction action, Options *o) try {
    Preferences prefs(dir);
    if (action == Q_SHADER) {
        int shader = o->preset[0] ? 0 : (o->shader + 1) % 4;
        prefs.set(gameId(crc) + ".shader", std::to_string(shader));
        o->shader = shader;
        o->preset[0] = o->library[0] = 0;
    } else if (action == Q_TILT) {
        prefs.set("tilt", std::to_string((o->tilt + 1) % 3));
        o->tilt = (o->tilt + 1) % 3;
    } else if (action == Q_SCALE) {
        prefs.set("integer", o->integer ? "0" : "1");
        o->integer = !o->integer;
    } else
        return false;
    return true;
} catch (const std::exception &e) {
    SDL_Log("Picture: %s", e.what());
    return false;
}

namespace {
constexpr int menuWidth = 380;
}
QuickAction quick_input(QuickMenu *m, SDL_Renderer *renderer, const SDL_Event *event, int *slot) try {
    int b = event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event->gbutton.button : -1;
    auto k = event->type == SDL_EVENT_KEY_DOWN ? event->key.key : 0;
    if (b == SDL_GAMEPAD_BUTTON_EAST || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
        if (m->page != Q_LIST) return Q_RESUME;
        m->page = Q_NONE;
        m->cursor = m->parent;
        return Q_NONE;
    }
    auto &items = m->rows();
    int count = items.size();
    int delta = (b == SDL_GAMEPAD_BUTTON_DPAD_DOWN || k == SDLK_DOWN) -
                (b == SDL_GAMEPAD_BUTTON_DPAD_UP || k == SDLK_UP);
    if (event->type == SDL_EVENT_MOUSE_WHEEL) delta = event->wheel.y > 0 ? -1 : 1;
    if (m->exiting) {
        if (delta || b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT || k == SDLK_RIGHT ||
            b == SDL_GAMEPAD_BUTTON_DPAD_LEFT || k == SDLK_LEFT)
            m->showFocus = true;
        if (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT || k == SDLK_RIGHT) m->cursor = 1;
        if (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT || k == SDLK_LEFT) m->cursor = 0;
    }
    if (delta) m->cursor = (m->cursor + count + delta) % count;
    bool select = b == SDL_GAMEPAD_BUTTON_SOUTH || (k == SDLK_RETURN && !event->key.repeat);
    if (event->type == SDL_EVENT_FINGER_CANCELED) m->tracking = false;
    bool finger = event->type == SDL_EVENT_FINGER_UP || event->type == SDL_EVENT_FINGER_DOWN;
    if (finger || ((event->type == SDL_EVENT_MOUSE_BUTTON_UP || event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) &&
                   event->button.which != SDL_TOUCH_MOUSEID && event->button.button == SDL_BUTTON_LEFT)) {
        SDL_Event e = *event;
        const auto &bounds = m->panelBounds;
        if (bounds.w <= 0 || !SDL_ConvertEventToRenderCoordinates(renderer, &e)) return Q_NONE;
        int x = int(((finger ? e.tfinger.x : e.button.x) - bounds.x) * m->panel.surface->w / bounds.w);
        int y = int(((finger ? e.tfinger.y : e.button.y) - bounds.y) * m->panel.surface->h / bounds.h);
        auto id = finger ? e.tfinger.fingerID : 0;
        if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            m->tracking = true;
            m->origin = {x, y};
            m->fingerId = id;
            return Q_NONE;
        }
        if (!m->tracking || m->fingerId != id) return Q_NONE;
        m->tracking = false;
        int dy = y - m->origin.y;
        if (std::abs(dy) > 10 || std::abs(x - m->origin.x) > 10) {
            if (std::abs(dy) > 10)
                m->cursor =
                    std::clamp(m->cursor - (dy > 0 ? 1 : -1) * std::max(1, std::abs(dy) / 50), 0, count - 1);
            return Q_NONE;
        }
        SDL_Point point{x, y};
        auto it = std::find_if(m->hits.begin(), m->hits.end(),
                               [&](auto &r) { return SDL_PointInRect(&point, &r); });
        if (it == m->hits.end()) {
            if (SDL_PointInRect(&point, &m->dialog)) return Q_NONE;
            if (m->page != Q_LIST) return Q_RESUME;
            m->page = Q_NONE;
            m->cursor = m->parent;
            return Q_NONE;
        }
        m->cursor = m->first + int(it - m->hits.begin());
        if (m->cursor >= count) return Q_NONE;
        select = true;
    }
    if (!select) return Q_NONE;
    auto &item = items[m->cursor];
    if (m->page == Q_NONE && (item.action == Q_SAVE || item.action == Q_LOAD || item.action == Q_LIST)) {
        m->enter(item.action);
        return Q_NONE;
    }
    *slot = item.slot;
    return item.action;
} catch (const std::exception &e) {
    SDL_Log("Quick menu: %s", e.what());
    return Q_ERROR;
}

static void drawExit(QuickMenu *m) {
    auto &c = m->panel;
    const char *message = m->spanish
                              ? "Se pierde el progreso desde tu último guardado en el juego, salvo que "
                                "tengas un estado guardado."
                              : "Progress since your last in-game save is lost unless you have a save state.";
    m->dialog = c.alert(m->spanish ? "¿Salir del juego?" : "Quit the game?", message,
                        {m->main[0].title,m->main[1].title}, m->showFocus ? m->cursor : -1,
                        m->hits, 0);
}

bool quick_draw(QuickMenu *m, SDL_Renderer *renderer) {
    auto &c = m->panel;
    auto &items = m->rows();
    bool list = m->page == Q_LIST;
    int outputWidth, outputHeight;
    if (!SDL_GetRenderOutputSize(renderer, &outputWidth, &outputHeight)) return false;
    const int height = std::clamp(outputHeight, 360, 540);
    if (outputWidth <= 0 || outputHeight <= 0) return false;
    const int width = m->exiting
                          ? std::clamp(outputWidth * height / outputHeight - 32, 300, m->spanish ? 730 : 570)
                          : menuWidth;
    float availableWidth = outputWidth * (m->exiting ? 1.f : .9f);
    const float scale = std::min(availableWidth / width, float(outputHeight) / height);
    m->panelBounds = {(outputWidth - width * scale) / 2, (outputHeight - height * scale) / 2, width * scale,
                      height * scale};
    if (!c.resize(width, height)) return false;
    SDL_ClearSurface(c.surface, 0, 0, 0, 0);
    if (m->exiting) {
        drawExit(m);
    } else if (!list) {
        string title = m->page == Q_SAVE ? (m->spanish ? "Guardar estado" : "Save state")
                     : m->page == Q_LOAD ? (m->spanish ? "Cargar estado" : "Load state")
                                         : (m->spanish ? "En pausa" : "Paused");
        std::vector<string> labels;
        for (auto &item : items) labels.push_back(item.title);
        m->first = 0;
        m->dialog = c.picker(0, title, labels, m->cursor, m->hits);
    } else {
        constexpr int top = 72, line = 18;
        const int space = height * 8 / 10 - 75;
        auto lines = [&](int i) {
            auto head = c.wrap(items[i].title, 13, 2, 298, 3);
            auto detail = c.wrap(m->achievements.items[i].value, 13, 2, 315, 6);
            head.insert(head.end(), detail.begin(), detail.end());
            return head;
        };
        auto rowHeight = [&](int i) { return 30 + (35 * int(lines(i).size())) / 2; };
        // Keep the focused achievement visible and clip the adjacent rows.
        // Only measure the rows around the cursor, even for a large set.
        int used = 0, offset = 0, last = m->cursor + 1;
        m->first = m->cursor;
        for (int i = m->cursor; i >= 0 && used < space; --i) {
            used += rowHeight(i);
            m->first = i;
        }
        if (used > space) offset = used - space;
        while (last < int(items.size()) && used < space)
            used += rowHeight(last++);
        used = std::min(used, space);
        int h = top + used + 21, y = (height - h) / 2;
        c.rect(0, y, 380, h, 0x7b6bb5);
        c.rect(3, y + 3, 374, h - 6, 0x241a45);
        m->dialog = {0,y,380,h};
        c.text(16, y + 24, m->spanish ? "Logros" : "Achievements", 15, 0xf3c234, 1, 343, false, .08f);
        c.text(16, y + 54, m->achievements.summary(m->spanish), 13, 0xb3abd3, 3, 343, false);
        SDL_Rect clip{16,y+top,343,used};
        SDL_SetSurfaceClipRect(c.surface, &clip);
        y = clip.y - offset;
        m->hits.clear();
        for (int i = m->first; i < last; ++i) {
            auto words = lines(i);
            int rh = rowHeight(i);
            bool selected = i == m->cursor;
            SDL_Rect bounds{16,y+6,343,rh-6}, hit{};
            SDL_GetRectIntersection(&bounds, &clip, &hit);
            m->hits.push_back(hit);
            c.rect(16, y + 6, 343, rh - 6, selected ? 0xf25c8a : 0x5b4b95);
            c.rect(18, y + 8, 339, rh - 10, selected ? 0xf3c234 : 0x3d2f6e);
            unsigned color = selected ? 0x241a45 : 0xf1eefb;
            int cy = y + 18 + line / 2;
            {
                if (m->achievements.items[i].enabled) {
                    for (int k = 0; k < 4; ++k)
                        c.rect(30 + k, cy + k, 2, 2, color);
                    for (int k = 0; k < 8; ++k)
                        c.rect(33 + k, cy + 3 - k, 2, 2, color);
                } else
                    for (int degree = 0; degree < 360; degree += 10) {
                        float angle = degree * SDL_PI_F / 180;
                        c.rect(34 + int(3 * SDL_cosf(angle)), cy + int(3 * SDL_sinf(angle)), 1, 1, color);
                    }
            }
            for (size_t j = 0; j < words.size(); ++j) {
                int dx = !j ? 16 : 0;
                c.text(30 + dx, cy, words[j], 13, color, 2, 315 - dx, false);
                cy += !j ? 17 : line;
            }
            y += rh;
        }
        SDL_SetSurfaceClipRect(c.surface, nullptr);
    }
    auto texture = SDL_CreateTextureFromSurface(renderer, c.surface);
    if (!texture) return false;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, m->exiting ? 128 : 77);
    SDL_RenderFillRect(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    bool ok = SDL_RenderTexture(renderer, texture, nullptr, &m->panelBounds);
    SDL_DestroyTexture(texture);
    return ok && frontend_present(renderer);
}
