#include "ambient.h"
#include "pack_runtime.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
using namespace packs;

namespace {
Json retain(Obj obj) {
    return own(json_object_get(obj));
}
void put(Obj obj, const char *key, const string &value) {
    json_object_object_add(obj, key, json_object_new_string(value.c_str()));
}
void put(Obj obj, const char *key, int64_t value) {
    json_object_object_add(obj, key, json_object_new_int64(value));
}
void merge(Obj dest, Obj source) {
    if (!json_object_is_type(source, json_type_object)) return;
    json_object_object_foreach(source, k, v) {
        json_object_object_add(dest, k, json_object_get(v));
    }
}
void push(lua_State *L, Obj obj) {
    switch (json_object_get_type(obj)) {
    case json_type_boolean:
        lua_pushboolean(L, json_object_get_boolean(obj));
        break;
    case json_type_int:
        lua_pushinteger(L, json_object_get_int64(obj));
        break;
    case json_type_double:
        lua_pushnumber(L, json_object_get_double(obj));
        break;
    case json_type_string:
        lua_pushstring(L, json_object_get_string(obj));
        break;
    default:
        lua_pushnil(L);
    }
}
void pushUi(lua_State *L, void *data) {
    Obj obj = static_cast<Obj>(data);
    lua_newtable(L);
    json_object_object_foreach(obj, k, v) {
        push(L, v);
        lua_setfield(L, -2, k);
    }
}
void pushArgs(lua_State *L, void *data) {
    Obj obj = static_cast<Obj>(data);
    for (int i = 0; i < std::min(16, count(obj)); ++i)
        push(L, at(obj, i));
}
Json fromLua(char *data) {
    std::unique_ptr<char, decltype(&free)> text(data, free);
    return data ? parse(data) : Json{};
}
Obj lookup(Obj root, const string &path) {
    for (size_t i = 0; root && i < path.size();) {
        if (path[i] == '.') {
            ++i;
            continue;
        }
        if (path[i] == '[') {
            auto end = path.find(']', i + 1);
            if (end == string::npos) return nullptr;
            root = at(root, SDL_atoi(path.substr(i + 1, end - i - 1).c_str()));
            i = end + 1;
        } else {
            auto end = path.find_first_of(".[", i);
            root = get(root, path.substr(i, end - i).c_str());
            i = end;
        }
    }
    return root;
}
int64_t readValue(Obj spec) {
    auto address = get(spec, "addr");
    uint32_t a = address ? hex(address) : gbaduo_bus_read32(hex(get(spec, "ptr"))) + number(spec, "offset");
    string type = field(spec, "type");
    int64_t v;
    if (type == "s8")
        v = int8_t(gbaduo_bus_read8(a));
    else if (type == "u8")
        v = gbaduo_bus_read8(a);
    else if (type == "s16")
        v = int16_t(gbaduo_bus_read16(a));
    else if (type == "u16")
        v = gbaduo_bus_read16(a);
    else if (type == "s32")
        v = int32_t(gbaduo_bus_read32(a));
    else if (type == "u32")
        v = gbaduo_bus_read32(a);
    else
        throw std::runtime_error("Invalid value type");
    if (auto mask = get(spec, "mask")) v &= hex(mask);
    return v >> (number(spec, "shift") & 63);
}
} // namespace

// Translate only literal widget strings before binding Lua values. Action
// arguments, state keys, page names and the files used for consent stay intact.
void packs::translateLayout(Pack &pack, int language) {
    auto locale = SDL_getenv("LANG");
    if (language != 2 && (language || !locale || SDL_strncasecmp(locale, "es", 2) != 0)) return;
    auto base = SDL_GetBasePath();
    if (!base) return;
    auto load = [&](const string &file) -> Json {
        try {
            return parse(read(fs::path(base) / "lang", file));
        } catch (const std::exception &) {
            return {};
        }
    };
    auto common = load("es.json"), specific = load("es/" + pack.id + ".json");
    if (!common && !specific) return;
    if (pack.layout.use_count() > 1) pack.layout = parse(str(pack.layout.get()));
    auto translate = [&](Obj node, const char *key) {
        auto value = get(node, key);
        if (!json_object_is_type(value, json_type_string)) return;
        auto label = str(value);
        auto translated = get(specific.get(), label.c_str());
        if (!translated) translated = get(common.get(), label.c_str());
        if (json_object_is_type(translated, json_type_string)) put(node, key, str(translated));
    };
    std::function<void(Obj)> visit = [&](Obj node) {
        if (!json_object_is_type(node, json_type_object)) return;
        auto type = field(node, "type");
        if (type == "text" || type == "button") translate(node, "text");
        if (type == "input") translate(node, "placeholder");
        for (auto key : {"child", "template"})
            visit(get(node, key));
        for (auto key : {"children", "tabs", "pages"}) {
            auto list = get(node, key);
            for (int i = 0; i < count(list); i++) {
                auto child = at(list, i);
                if (type == "tabs" && !SDL_strcmp(key, "tabs")) translate(child, "title");
                visit(child);
            }
        }
    };
    visit(pack.layout.get());
}

PackRuntime::PackRuntime(Pack p, const fs::path &root, const string &crc)
    : pack(std::move(p)), id(crc), dir(root) {
    Preferences prefs(dir);
    spanish = prefs.spanish();
    translateLayout(pack,prefs.index("language",3));
    integer = prefs.index("integer", 2);
    if (pack.writes && prefs.index("hardcore", 2)) throw std::runtime_error(spanish ? "Pack bloqueado en modo hardcore" : "Pack blocked by Hardcore mode");
    writable = pack.writes && prefs.index("writes", 2);
    auto fingerprint = pack.fingerprint();
    permissionKey = id + ".permission." + pack.id + "." + fingerprint;
    consent = prefs.get(permissionKey);
    char code[9] = {};
    gbaduo_bus_game_code(code);
    auto revision = gbaduo_bus_read8(gbaduo_bus_platform() == GBADUO_BUS_GBA ? 0x080000bc : 0x14c);
    string variant;
    if (!pack.matches(code, gbaduo_bus_crc32(), revision, &variant) &&
        !(regionApproved(prefs.dir, id, fingerprint) && pack.matches(code, gbaduo_bus_crc32(), revision, &variant, true)))
        throw std::runtime_error("Unsupported ROM or revision");
    if (pack.root.string().size() >= 1024) throw std::runtime_error("Pack path too long");
    gbaduo_script_set_variant(variant.c_str());
    if (!pack.script.empty()) {
        if (!gbaduo_script_load(read(pack.root, pack.script).c_str(), pack.root.c_str()))
            throw std::runtime_error(gbaduo_script_last_error());
        char why[512] = {};
        int probe = gbaduo_script_probe(why, sizeof why);
        if (probe < 0) throw std::runtime_error(gbaduo_script_last_error());
        if (!probe)
            throw std::runtime_error(*why ? why : "Unsupported game");
    }
    if (!pack.gameScript.empty()) {
        if (!gbaduo_game_load(read(pack.root, pack.gameScript).c_str(), pack.root.c_str()))
            throw std::runtime_error(gbaduo_game_last_error());
        hasFrame = gbaduo_game_has("frame");
        hasAmbient = gbaduo_game_has("ambient");
        hasWide = gbaduo_bus_platform() == GBADUO_BUS_GBA && gbaduo_game_has("wide");
        mode = hasWide ? prefs.index(id + ".wide", 3) : 0;
        ambient = hasAmbient && prefs.index(id + ".ambient", 2);
    }
    // Android creates page and zoom state before the first Lua update.
    std::function<void(Obj)> init = [&](Obj obj) {
        if (!obj) return;
        auto type = field(obj, "type");
        if (type == "pages") {
            auto state = field(obj, "state", "page");
            auto page = field(obj, "initial", field(at(get(obj, "pages"), 0), "name"));
            if (initial.emplace(state, page).second) put(ui.get(), state.c_str(), page);
        }
        if (auto z = get(obj, "zoom");
            z && (json_object_is_type(z, json_type_object) || json_object_get_boolean(z))) {
            auto &zoom = zooms[field(z, "state", "zoom")];
            if (auto v = get(z, "min")) zoom.min = std::clamp(float(json_object_get_double(v)), .01f, 100.f);
            zoom.max = std::max(zoom.min, zoom.max);
            if (auto v = get(z, "max"))
                zoom.max = std::clamp(float(json_object_get_double(v)), zoom.min, 100.f);
            zoom.scale = zoom.min;
        }
        for (auto key : {"child", "template"})
            init(get(obj, key));
        for (auto key : {"pages", "tabs", "children"}) {
            auto children = get(obj, key);
            for (int i = 0; i < count(children); ++i)
                init(at(children, i));
        }
    };
    init(pack.layout.get());
    canvas = packs::canvas(pack);
    tick();
}

Json PackRuntime::resolve(string path, const Scope &scope) const {
    if (!path.empty() && path.front() == '$') path.erase(0, 1);
    if (path == "@index") return own(json_object_new_int(scope.index));
    if (path.rfind("ui.", 0) == 0) return retain(lookup(ui.get(), path.substr(3)));
    for (auto s = &scope; s; s = s->outer)
        if (auto value = lookup(s->item, path)) return retain(value);
    return retain(lookup(snapshot.get(), path));
}
string PackRuntime::text(string value, const Scope &scope) const {
    if (!value.empty() && value[0] == '$') return str(resolve(value, scope).get());
    string out;
    size_t start = 0;
    while (start < value.size()) {
        auto a = value.find('{', start), b = a == string::npos ? string::npos : value.find('}', a);
        if (b == string::npos) {
            out += value.substr(start);
            break;
        }
        out += value.substr(start, a - start) + str(resolve(value.substr(a + 1, b - a - 1), scope).get());
        if (out.size() > 16384) break;
        start = b + 1;
    }
    return out.substr(0, 16384);
}
Json PackRuntime::bind(Obj v, const Scope &scope) const {
    if (json_object_is_type(v, json_type_array)) {
        auto out = own(json_object_new_array());
        for (int i = 0; i < count(v); ++i)
            json_object_array_add(out.get(), json_object_get(bind(at(v, i), scope).get()));
        return out;
    }
    if (json_object_is_type(v, json_type_object)) {
        auto out = own(json_object_new_object());
        json_object_object_foreach(v, k, item) {
            json_object_object_add(out.get(), k, json_object_get(bind(item, scope).get()));
        }
        return out;
    }
    if (!json_object_is_type(v, json_type_string)) return retain(v);
    auto s = str(v);
    if (!s.empty() && s[0] == '$') return resolve(s, scope);
    if (s.size() > 2 && s[0] == '{' && s.find('}') == s.size() - 1)
        return resolve(s.substr(1, s.size() - 2), scope);
    return own(json_object_new_string(text(s, scope).c_str()));
}
void PackRuntime::tick() {
    next = frame + std::max(1, 60 / pack.hz);
    auto data = own(json_object_new_object());
    auto values = get(pack.manifest.get(), "values");
    if (json_object_is_type(values, json_type_object)) {
        json_object_object_foreach(values, key, spec) {
            put(data.get(), key, readValue(spec));
        }
    }
    put(data.get(), "_frameCounter", frame);
    put(data.get(), "_wide", mode != 0);
    put(data.get(), "_wideMode", mode);
    put(data.get(), "_wideLabel", !hasWide ? "N/A" : mode == 2 ? "XL" : mode ? "ON" : "OFF");
    put(data.get(), "_ambient", ambient);
    put(data.get(), "_ambientLabel", !hasAmbient ? "N/A" : ambient ? "ON" : "OFF");
    put(data.get(), "_writePerm", writable && consent == "yes");
    put(data.get(), "_writePermLabel",
        !pack.writes       ? "N/A"
        : !writable        ? "OFF"
        : consent == "yes" ? "ALLOWED"
        : consent == "no"  ? "DENIED"
                           : "NOT ASKED");
    if (!pack.script.empty()) {
        gbaduo_script_set_ui(pushUi, ui.get());
        auto result = fromLua(gbaduo_script_tick());
        if (result) {
            failures = 0;
            merge(data.get(), result.get());
            if (auto action = get(result.get(), "ui")) perform(action, false);
        } else if (++failures >= 5)
            reason = gbaduo_script_last_error();
    }
    snapshot = std::move(data);
    dirty = true;
}
bool PackRuntime::mayWrite() {
    if (!writable || consent != "yes") return false;
    if (!protectedSave && backup) protectedSave = backup(userdata);
    return protectedSave;
}
void PackRuntime::perform(Obj action, bool trusted) {
    if (!action) return;
    dirty = true;
    if (json_object_is_type(action, json_type_array)) {
        for (int i = 0; i < std::min(count(action), 128) && !asking; ++i)
            perform(at(action, i), trusted);
        return;
    }
    if (auto step = field(action, "zoom"); step == "in" || step == "out" || step == "reset") {
        auto key = field(action, "state", "zoom");
        auto &z = zooms[key];
        auto v = get(ui.get(), key.c_str());
        float current = v ? json_object_get_double(v) : z.min;
        z.move(step == "in" ? current * 1.5f : step == "out" ? current / 1.5f : z.min, z.w / 2.f, z.h / 2.f);
        setZoom(key);
        return;
    }
    auto state = field(action, "state", "page");
    auto back = get(action, "back");
    if (json_object_is_type(back, json_type_string)) state = str(back);
    auto page = field(action, "navigate");
    if (auto updates = get(action, "set"); json_object_is_type(updates, json_type_object)) {
        json_object_object_foreach(updates, key, value) {
            // Lua's UI table accepts scalar values only. Never retain a reference
            // to the UI object itself through a bound action.
            if (json_object_is_type(value, json_type_array) || json_object_is_type(value, json_type_object))
                continue;
            if (json_object_object_length(ui.get()) >= 512 && !get(ui.get(), key)) continue;
            json_object_object_add(ui.get(), key, json_object_get(value));
        }
    }
    if (!page.empty() || json_object_get_boolean(back) || str(action) == "back") {
        auto &stack = history[state];
        if (!page.empty()) {
            auto before = field(ui.get(), state.c_str());
            if (!before.empty() && before != page) {
                if (stack.size() >= 64) stack.erase(stack.begin());
                stack.push_back(before);
            }
        } else if (!stack.empty()) {
            page = stack.back();
            stack.pop_back();
        }
        if (page.empty()) page = initial[state];
        put(ui.get(), state.c_str(), page);
        focus = -1;
        scroll = 0;
    }
    string call = field(action, "call");
    if (!trusted || call.empty()) return;
    auto args = get(action, "args");
    Json single;
    if (args && !json_object_is_type(args, json_type_array)) {
        single = own(json_object_new_array());
        json_object_array_add(single.get(), json_object_get(args));
        args = single.get();
    }
    auto arg = str(at(args, 0));
    if (call == "ambientView" || call == "wideView") {
        if (call == "ambientView" && hasAmbient) {
            nextLook=0;
            hasLook=false;
            ambient = arg == "on" || (arg != "off" && !ambient);
            Preferences(dir).set(id + ".ambient", ambient ? "1" : "");
        } else if (call == "wideView" && hasWide) {
            mode = arg == "on" ? 1 : arg == "extra" ? 2 : arg == "off" ? 0 : (mode + 1) % 3;
            gate = {};
            Preferences(dir).set(id + ".wide", std::to_string(mode));
        }
        return;
    }
    if (call == "writePermission" || (writable && consent.empty())) {
        requestConsent(call == "writePermission" ? Json{} : retain(action));
        return;
    }
    if (pack.script.empty()) return;
    gbaduo_script_set_ui(pushUi, ui.get());
    auto result =
        fromLua(gbaduo_script_action(call.c_str(), pushArgs, args, std::min(16, count(args)), mayWrite()));
    if (result)
        perform(result.get(), false);
    else if (*gbaduo_script_last_error())
        SDL_Log("Lua: %s", gbaduo_script_last_error());
}
void PackRuntime::requestConsent(Json action) {
    if (!writable || asking) return;
    asking = dirty = true;
    stopEditing();
    cancelPointer();
    promptShown = false;
    pending = std::move(action);
    focus = 0;
}
void PackRuntime::answer(bool allow) {
    if (!asking) return;
    auto value = allow ? "yes" : "no";
    Preferences(dir).set(permissionKey, value);
    consent = value;
    asking = pressed = promptShown = false;
    focus = -1;
    hits.clear();
    auto action = std::move(pending);
    if (action) perform(action.get(), true);
    tick();
}
void PackRuntime::click(int i) {
    if (asking) {
        if (promptShown && (i == 0 || i == 1)) answer(i == 1);
        return;
    }
    if (i < 0 || i >= int(hits.size())) return;
    if (!hits[i].tab.empty()) {
        tabs[hits[i].tab] = hits[i].index;
        dirty = true;
        return;
    }
    auto action = hits[i].action;
    perform(action.get(), true);
    tick();
}
static string lastError;
PackRuntime *pack_start(const char *dir, mCore *core, Uint32 crc) {
    lastError.clear();
    try {
        char key[9];
        SDL_snprintf(key, sizeof key, "%08x", crc);
        auto id = assigned(dir, key);
        if (id.empty()) return nullptr;
        pack_attach(core, crc);
        return new PackRuntime(Pack(fs::path(dir) / "packs" / id), dir, key);
    } catch (const std::exception &e) {
        lastError = e.what();
        SDL_Log("Companion: %s", e.what());
        pack_stop(nullptr);
        return nullptr;
    }
}
void pack_stop(PackRuntime *runtime) {
    if (runtime) runtime->stopEditing();
    delete runtime;
    gbaduo_script_unload();
    gbaduo_game_unload();
    gbaduo_script_set_variant(nullptr);
    wide_forget();
    pack_attach(nullptr, 0);
}
void pack_backup(PackRuntime *r, bool (*save)(void *), void *userdata) {
    if (r) {
        r->backup = save;
        r->userdata = userdata;
    }
}
const char *pack_error(PackRuntime *r) {
    return r ? r->reason.c_str() : lastError.c_str();
}
bool pack_asking(PackRuntime *r) {
    return r && r->asking;
}
bool pack_confirm(PackRuntime *r) {
    return r && r->writable && r->consent == "yes" && gbaduo_script_take_confirm();
}
void pack_frame(PackRuntime *r, int width, int height) {
    if (!r || !r->reason.empty()) return;
    try {
        ++r->frame;
        if (r->hasFrame && gbaduo_game_enabled()) {
            if (r->consent.empty()) r->requestConsent();
            gbaduo_game_frame(r->frame, r->mode ? r->viewW : width, r->mode ? r->viewH : height,
                              r->mode ? r->viewX : 0, r->mode ? r->viewY : 0, r->mayWrite());
        }
        if (r->frame >= r->next) r->tick();
    } catch (const std::exception &e) {
        r->reason = e.what();
    }
}
SDL_Surface *pack_surface(PackRuntime *r, int width, int height) {
    if (!r) return nullptr;
    try {
        r->hold();
        if (r->dirty || r->animate || !r->last || r->last->w != width || r->last->h != height) {
            r->animate = false;
            r->last = r->canvas->render(*r, width, height);
            r->promptShown = r->asking && r->last && r->hits.size() == 2;
            r->dirty = false;
        }
        return r->last;
    } catch (const std::exception &e) {
        r->reason = e.what();
        r->last = nullptr;
        return nullptr;
    }
}
const Uint32 *pack_picture(PackRuntime *r, const Uint32 *source, int *width, int *height, int outW, int outH, AmbientFrame *ambient) {
    if (!r || !r->reason.empty() || !gbaduo_game_enabled()) return source;
    const Uint32 *image = source;
    if (r->mode && *width == 240 && *height == 160 && outW > 0 && outH > 0) {
        int rows = r->mode == 2 ? 240 : 160, scale = std::max(1, outH / rows);
        int w = r->integer ? outW / scale : outW * rows / outH;
        int h = r->mode == 1 ? 160 : w < 240 ? outH * 240 / outW : r->integer ? outH / scale : rows;
        w = std::clamp(w & ~1, 240, r->mode == 1 ? 400 : 480);
        h = std::clamp(h & ~1, 160, 320);
        int left = (w - 240) / 2, top = (h - 160) / 2;
        WideWorld world{};
        bool have = gbaduo_game_wide(w, h, left, top, r->match, &world);
        r->match = have ? wide_seam_match(&world, source, 240, 0, 0, h > 160) : 0;
        if (have) wide_clamp_frame(&world, w, h, &left, &top);
        r->viewW = w;
        r->viewH = h;
        r->viewX = left;
        r->viewY = top;
        if (wide_gate_step(&r->gate, have, r->match) && have) {
            r->pixels.resize(w * h);
            for (int y = 0; y < 160; ++y)
                SDL_memcpy(r->pixels.data() + (y + top) * w + left, source + y * 240, 240 * sizeof(Uint32));
            wide_paint(&world, r->pixels.data(), w, left, w - 240 - left, top, h - 160 - top);
            *width = w;
            *height = h;
            image = r->pixels.data();
        }
    }
    if (!r->ambient) return image;
    // Android polls ambient() every 15 game frames. A Lua error leaves the
    // last good grade in place, while a nil result explicitly clears it.
    if (r->frame>=r->nextLook) {
        r->nextLook=r->frame+15;
        float sample[AMB_FIELDS];
        int status=gbaduo_game_ambient(sample);
        if(status==1) std::copy_n(sample,AMB_FIELDS,r->lookValues);
        if(status>=0) r->hasLook=status==1;
    }
    if(!r->hasLook)return image;
    const float *look=r->lookValues;
    if (ambient) {
        std::copy_n(look, AMB_FIELDS, ambient->values);
        ambient->active = true;
        ambient->needsDepth = look[AMB_SHADOW] || look[AMB_RIM] || look[AMB_CREASE] || look[AMB_HAZE] || look[AMB_CLOUDS];
        return image;
    }
    if (source == image) r->pixels.resize((*width) * (*height));
    for (int y = 0; y < *height; ++y)
        for (int x = 0; x < *width; ++x) {
            auto index = y * (*width) + x;
            auto c = image[index];
            float lum = .299f * (c & 255) + .587f * ((c >> 8) & 255) + .114f * ((c >> 16) & 255);
            float u = (x + .5f) / (*width) - .5f, v = .5f - (y + .5f) / (*height);
            float sun = 1 + look[AMB_SUN_SLOPE] * (u * look[AMB_SUN_X] + v) * .7071f /
                                std::sqrt(1 + look[AMB_SUN_X] * look[AMB_SUN_X]);
            float edge = std::clamp((std::sqrt(u * u + 1.21f * v * v) * 1.45f - .38f) / .62f, 0.f, 1.f);
            edge = edge * edge * (3 - 2 * edge) * look[AMB_VIGNETTE];
            Uint32 result = 0;
            for (int i = 0; i < 3; ++i) {
                auto channel = lum + (((c >> (8 * i)) & 255) - lum) * look[AMB_SATURATION];
                auto grade = ((channel - 127.5f) * look[AMB_CONTRAST] + 127.5f) * look[AMB_BRIGHTNESS] *
                             look[AMB_TINT_R + i] * sun;
                result |= Uint32(std::clamp(grade * (1 + edge * (look[AMB_VIGNETTE_R + i] - 1)), 0.f, 255.f))
                          << (8 * i);
            }
            r->pixels[index] = result;
        }
    return r->pixels.data();
}
