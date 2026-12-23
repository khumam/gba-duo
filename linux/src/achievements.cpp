#include "settings.h"
#include "achievements.h"
#include "ra_control.h"
#include "ra_ui.h"
#include <json-c/json.h>
#include <algorithm>
#include <rc_consoles.h>
#include <rc_hash.h>
#include <curl/curl.h>
#include <fstream>
#include <iomanip>
#include <memory>

// Matches Android HardcoreMode.unlocksAsHardcore. Never submit unapproved unlocks.
bool ra_hardcore(bool requested) {
#if RA_HARDCORE_APPROVED
    return requested;
#else
    (void)requested;
    return false;
#endif
}
namespace {
struct Request {
    rc_client_server_callback_t callback = nullptr;
    void *data = nullptr;
    string body;
    std::weak_ptr<Badge> badge;
};
size_t receive(char *data, size_t size, size_t count, void *ptr) {
    auto &body = static_cast<Request *>(ptr)->body;
    if (size * count > 8 * 1024 * 1024 - body.size()) return 0;
    body.append(data, size * count);
    return size * count;
}
void request(const rc_api_request_t *, rc_client_server_callback_t, void *, rc_client_t *);
uint32_t read_memory(uint32_t, uint8_t *, uint32_t, rc_client_t *);
void event(const rc_client_event_t *, rc_client_t *);
} // namespace

struct Achievements {
    CURLM *http = curl_multi_init();
    rc_client_t *client = rc_client_create(read_memory, request);
    std::map<CURL *, std::unique_ptr<Request>> pending;
    void *core = nullptr;
    uint8_t (*read)(void *, uint32_t) = nullptr;
    unsigned console = 0;
    fs::path file;
    string hash;
    PopupQueue overlays;
    bool rules = false;
    void popup(RaPopup p, const string &url = {}) {
        if (closing) return;
        if (url.rfind("https://media.retroachievements.org/", 0) == 0 ||
            url.rfind("https://retroachievements.org/", 0) == 0) {
            p.badge = std::make_shared<Badge>();
            if (auto handle = curl_easy_init()) {
                auto &req = pending[handle];
                req = std::make_unique<Request>();
                req->badge = p.badge;
                curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
                curl_easy_setopt(handle, CURLOPT_TIMEOUT, 5L);
                curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive);
                curl_easy_setopt(handle, CURLOPT_WRITEDATA, req.get());
                if (curl_multi_add_handle(http, handle) != CURLM_OK) finish(handle, 0);
            }
        }
        overlays.pending.push_back(std::move(p));
    }
    int login = 0;
    bool closing = false, changed = false, active = false;

    explicit Achievements(bool hardcore = false) {
        if (!client || !http) throw std::runtime_error("RetroAchievements unavailable");
        rules = hardcore;
        rc_client_set_userdata(client, this);
        rc_client_set_hardcore_enabled(client, ra_hardcore(hardcore));
        rc_client_set_event_handler(client, event);
    }
    void finish(CURL *handle, int status) {
        auto req = std::move(pending.at(handle));
        pending.erase(handle);
        curl_multi_remove_handle(http, handle);
        curl_easy_cleanup(handle);
        rc_api_server_response_t response{req->body.data(), req->body.size(), status};
        if (req->callback)
            req->callback(&response, req->data);
        else if (status == 200)
            if (auto badge = req->badge.lock()) badge->decode(req->body);
    }
    ~Achievements() {
        closing = true;
        while (!pending.empty())
            finish(pending.begin()->first, RC_API_SERVER_RESPONSE_CLIENT_ERROR);
        rc_client_destroy(client);
        curl_multi_cleanup(http);
    }
    void poll() {
        int count;
        curl_multi_perform(http, &count);
        while (auto msg = curl_multi_info_read(http, &count)) {
            if (msg->msg != CURLMSG_DONE) continue;
            long status = 0;
            curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
            finish(msg->easy_handle,
                   msg->data.result == CURLE_OK ? int(status) : RC_API_SERVER_RESPONSE_CLIENT_ERROR);
        }
    }
    void cache() {
        auto user = rc_client_get_user_info(client);
        if (!user) return;
        auto list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
                                                      RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
        if (!list) return;
        auto mode = rc_client_get_hardcore_enabled(client) ? RC_CLIENT_ACHIEVEMENT_UNLOCKED_HARDCORE
                                                           : RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE;
        std::unique_ptr<json_object, decltype(&json_object_put)> root(json_object_new_object(),
                                                                      json_object_put);
        auto rows = json_object_new_array();
        json_object_object_add(root.get(), "format", json_object_new_int(2));
        json_object_object_add(root.get(), "user", json_object_new_string(user->username));
        json_object_object_add(root.get(), "achievements", rows);
        for (unsigned i = 0; i < list->num_buckets; ++i) {
            auto &bucket = list->buckets[i];
            for (unsigned j = 0; j < bucket.num_achievements; ++j) {
                auto a = bucket.achievements[j];
                bool warning = a->id >= 101000001;
                if (warning &&
                    (!SDL_strncmp(a->title, "Warning: ", 9) || json_object_object_get(root.get(), "notice")))
                    continue;
                auto row = json_object_new_object();
                json_object_object_add(row, "title", json_object_new_string(a->title));
                json_object_object_add(row, "description",
                                       json_object_new_string(a->description ? a->description : ""));
                if (warning) {
                    json_object_object_add(root.get(), "notice", row);
                    continue;
                }
                json_object_object_add(row, "points", json_object_new_int(a->points));
                json_object_object_add(row, "unlocked", json_object_new_boolean((a->unlocked & mode) != 0));
                json_object_object_add(row, "progress", json_object_new_string(a->measured_progress));
                json_object_array_add(rows, row);
            }
        }
        rc_client_destroy_achievement_list(list);
        auto tmp = file.string() + ".tmp";
        std::error_code ec;
        if (fs::is_symlink(tmp, ec)) return;
        std::ofstream out(tmp);
        out << json_object_to_json_string_ext(root.get(), JSON_C_TO_STRING_PLAIN);
        out.close();
        if (out) fs::rename(tmp, file, ec);
    }
};

namespace {
Achievements &state(rc_client_t *client) {
    return *static_cast<Achievements *>(rc_client_get_userdata(client));
}
// Network callbacks are dispatched on the emulator thread, between frames.
void request(const rc_api_request_t *api, rc_client_server_callback_t callback, void *data,
             rc_client_t *client) {
    auto &a = state(client);
    auto handle = !a.closing && string(api->url).rfind("https://retroachievements.org/", 0) == 0
                      ? curl_easy_init()
                      : nullptr;
    if (!handle) {
        rc_api_server_response_t failure{"", 0, RC_API_SERVER_RESPONSE_CLIENT_ERROR};
        callback(&failure, data);
        return;
    }
    auto &req = a.pending[handle];
    req = std::make_unique<Request>(Request{callback, data, {}});
    curl_easy_setopt(handle, CURLOPT_URL, api->url);
    if (api->post_data) curl_easy_setopt(handle, CURLOPT_COPYPOSTFIELDS, api->post_data);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "GBADuo/1.0.7 (Linux) rcheevos/12.5.0");
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 18L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, req.get());
    if (curl_multi_add_handle(a.http, handle) != CURLM_OK)
        a.finish(handle, RC_API_SERVER_RESPONSE_CLIENT_ERROR);
}
uint32_t read_memory(uint32_t address, uint8_t *out, uint32_t count, rc_client_t *client) {
    auto &a = state(client);
    auto regions = rc_console_memory_regions(a.console);
    if (!regions || !a.read) return 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned j = 0;
        for (; j < regions->num_regions; ++j) {
            auto &r = regions->region[j];
            if (address + i >= r.start_address && address + i <= r.end_address) {
                out[i] = a.read(a.core, r.real_address + address + i - r.start_address);
                break;
            }
        }
        if (j == regions->num_regions) return i;
    }
    return count;
}
void event(const rc_client_event_t *e, rc_client_t *client) {
    auto &a = state(client);
    bool es = a.overlays.spanish;
    auto game = rc_client_get_game_info(client);
    switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
        auto item = e->achievement;
        string title = item->title, description = item->description ? item->description : "";
        if (item->id >= 101000001) {
            if (title.rfind("Warning: ", 0) == 0) title.erase(0, 9);
            a.popup({es ? "Aviso" : "Warning", title, description, 0, 5000});
        } else {
            char url[512] = {};
            rc_client_achievement_get_image_url(item, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, url, sizeof url);
            a.popup({es ? "Logro desbloqueado" : "Achievement unlocked", title, description,
                     int(item->points), 5000},
                    url);
        }
        a.changed = true;
        break;
    }
    case RC_CLIENT_EVENT_GAME_COMPLETED:
        a.popup({es ? "Set completado" : "Set completed", game ? game->title : "", "", 0, 5000});
        a.changed = true;
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        a.popup({"RetroAchievements", e->server_error && e->server_error->error_message
                                          ? e->server_error->error_message
                                          : "Server error"});
        break;
    case RC_CLIENT_EVENT_DISCONNECTED:
        a.popup({"RetroAchievements", es ? "RetroAchievements: sin conexión, los logros se enviarán más tarde"
                                         : "RetroAchievements: offline, unlocks will be sent later"});
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        a.popup({"RetroAchievements",
                 es ? "RetroAchievements: de nuevo en línea" : "RetroAchievements: back online", "", 0,
                 2500});
        break;
    }
}
void loaded(int result, const char *error, rc_client_t *client, void *) {
    auto &a = state(client);
    bool es = a.overlays.spanish;
    auto game = rc_client_get_game_info(client);
    a.active = a.changed = result == RC_OK && game;
    if (result == RC_NO_GAME_LOADED) {
        a.popup({"RetroAchievements",
                 es ? "Esta ROM no se reconoce, así que los logros están desactivados. Los ROM hacks y los "
                      "volcados poco comunes normalmente no son compatibles."
                    : "This ROM isn't recognized, so achievements are off. ROM hacks and uncommon dumps "
                      "usually aren't supported.",
                 "", 0, 5000});
    } else if (!a.active)
        a.popup({"RetroAchievements", error ? error : "No achievements loaded"});
    else {
        rc_client_user_game_summary_t summary{};
        rc_client_get_user_game_summary(client, &summary);
        char url[512] = {};
        rc_client_game_get_image_url(game, url, sizeof url);
        string info = es ? "No hay logros para este juego" : "No achievements for this game";
        if (summary.num_core_achievements) {
            string mode = rc_client_get_hardcore_enabled(client) ? "Hardcore"
                          : !a.rules                             ? "Softcore"
                          : es ? "Reglas hardcore activas · los logros cuentan como softcore"
                               : "Hardcore rules on · unlocks count as softcore";
            info = std::to_string(summary.num_unlocked_achievements) + (es ? " de " : " of ") +
                   std::to_string(summary.num_core_achievements) +
                   (es ? " logros desbloqueados" : " achievements unlocked") + "\n" + mode;
        }
        a.popup({"RetroAchievements", game->title, info}, url);
    }
}
void logged_in(int result, const char *, rc_client_t *client, void *) {
    auto &a = state(client);
    a.login = result == RC_OK ? 1 : -1;
    if (a.login < 0)
        a.popup({"RetroAchievements",
                 a.overlays.spanish ? "Error al iniciar sesión" : "RetroAchievements login failed"});
    else if (!a.hash.empty() && !a.closing)
        rc_client_begin_load_game(client, a.hash.c_str(), loaded, nullptr);
}
} // namespace

Entries ra_login(const string &user, const string &password, std::atomic_bool &cancel) {
    Achievements a;
    rc_client_begin_login_with_password(a.client, user.c_str(), password.c_str(), logged_in, nullptr);
    while (!a.login && !cancel && !a.pending.empty()) {
        a.poll();
        SDL_Delay(10);
    }
    auto u = rc_client_get_user_info(a.client);
    if (!u || cancel) throw std::runtime_error(cancel ? "Cancelled" : "Could not log in");
    return {{u->username, u->token}, {u->display_name, std::to_string(u->score)}};
}
AchievementSet ra_list(const fs::path &dir, const string &id, const string &user) {
    AchievementSet result;
    if (user.empty()) return result;
    auto path = dir / (id + (ra_hardcore(Preferences(dir).index("hardcore", 2)) ? ".hardcore.achievements"
                                                                                : ".achievements"));
    std::ifstream in(path);
    if (!in) return result;
    if (in.peek() != '{') {
        string account;
        Achievement row;
        if (in >> std::quoted(account) && !SDL_strcasecmp(user.c_str(), account.c_str()))
            while (in >> std::quoted(row.name) >> std::quoted(row.value) >> row.enabled)
                result.add(row);
        return result;
    }
    std::unique_ptr<json_object, decltype(&json_object_put)> root(json_object_from_file(path.c_str()),
                                                                  json_object_put);
    auto get = [](json_object *obj, const char *key) { return json_object_object_get(obj, key); };
    auto text = [&](json_object *obj, const char *key) {
        auto v = get(obj, key);
        return json_object_is_type(v, json_type_string) ? json_object_get_string(v) : "";
    };
    if (!root || json_object_get_int(get(root.get(), "format")) != 2 ||
        SDL_strcasecmp(user.c_str(), text(root.get(), "user")))
        return result;
    auto rows = get(root.get(), "achievements");
    if (!json_object_is_type(rows, json_type_array)) return result;
    auto notice = get(root.get(), "notice");
    result.warning = text(notice, "title");
    result.detail = text(notice, "description");
    for (size_t i = 0; i < json_object_array_length(rows); ++i) {
        auto row = json_object_array_get_idx(rows, i);
        result.add({text(row, "title"), text(row, "description"),
                    bool(json_object_get_boolean(get(row, "unlocked"))),
                    std::clamp(json_object_get_int(get(row, "points")), 0, 100000), text(row, "progress")});
    }
    return result;
}
Achievements *ra_start(const char *dir, uint32_t crc, const char *rom, int gba, void *core,
                       uint8_t (*read)(void *, uint32_t)) {
    try {
        Preferences p(dir);
        if (p.get("raToken").empty()) return nullptr;
        auto a = std::make_unique<Achievements>(p.index("hardcore", 2));
        char id[9], hash[33] = {};
        SDL_snprintf(id, sizeof id, "%08x", crc);
        a->file = p.dir / (string(id) + (rc_client_get_hardcore_enabled(a->client) ? ".hardcore.achievements"
                                                                                   : ".achievements"));
        auto lang = p.index("language", 3);
        auto locale = SDL_getenv("LANG");
        a->overlays.spanish = lang == 2 || (!lang && locale && !SDL_strncasecmp(locale, "es", 2));
        a->core = core;
        a->read = read;
        std::ifstream header(rom, std::ios::binary);
        header.seekg(0x143);
        a->console = gba                    ? RC_CONSOLE_GAMEBOY_ADVANCE
                     : (header.get() & 128) ? RC_CONSOLE_GAMEBOY_COLOR
                                            : RC_CONSOLE_GAMEBOY;
        if (!rc_hash_generate_from_file(hash, a->console, rom)) return nullptr;
        a->hash = hash;
        rc_client_begin_login_with_token(a->client, p.get("raUser").c_str(), p.get("raToken").c_str(),
                                         logged_in, nullptr);
        return a.release();
    } catch (const std::exception &e) {
        SDL_Log("%s", e.what());
        return nullptr;
    }
}
bool ra_pause_now(Achievements *a, bool requested, bool holding) {
    return ra_pause_gate(a && a->active ? a->client : nullptr, requested, holding);
}
void ra_time_jumped(Achievements *a) {
    if (a && a->active) ra_reset_progress(a->client);
}
void ra_idle(Achievements *a) {
    if (!a) return;
    a->poll();
    rc_client_idle(a->client);
    if (a->changed) {
        a->cache();
        a->changed = false;
    }
}
void ra_snapshot(Achievements *a) {
    if (a && a->active) a->cache();
}
void ra_frame(Achievements *a) {
    if (!a) return;
    a->poll();
    rc_client_do_frame(a->client);
    if (a->changed) {
        a->cache();
        a->changed = false;
    }
}
void ra_draw(Achievements *a, SDL_Renderer *renderer) {
    if (a) a->overlays.draw(renderer, SDL_GetTicks());
}
void ra_stop(Achievements *a) {
    if (!a) return;
    auto until = SDL_GetTicks() + 1500;
    while (!a->pending.empty() && SDL_GetTicks() < until) {
        a->poll();
        SDL_Delay(10);
    }
    ra_snapshot(a);
    delete a;
}
