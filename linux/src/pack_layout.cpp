#include "pack_runtime.h"
#include "pixels.h"
#include "pack_css.h"
#include "pack_effects.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace packs {
namespace {
using namespace css;
Color mix(Color a, Color b, int alpha) {
    if (alpha == 255) return b;
    Color c = 0xff000000;
    for (int i : {0, 8, 16})
        c |= ((((a >> i) & 255) * (255 - alpha) + ((b >> i) & 255) * alpha) / 255) << i;
    return c;
}
struct Node {
    string type, classes, id, text, src;
    bool active = false;
    int nth = 1, x = 0, y = 0, w = 0, h = 0, font = 0, left = 0, ascent = 0;
    float spaces = 0;
    float insetLeft = 0, insetTop = 0, insetRight = 0, insetBottom = 0;
    float ratio = 0;
    Style css;
    Hit hit;
    Region region;
    Obj source = nullptr;
    Style bindings;
    bool pressed = false, dragging = false, over = false, placeholder = false, transparent = false;
    int right = 0, bottom = 0, top = 0, overflow = 0, lineHeight = 0, trimLeading = 0;
    Units units;
    std::vector<string> lines;
    Node *parent = nullptr;
    std::vector<std::unique_ptr<Node>> children;
    string prop(const string &name, const string &fallback = "") const {
        auto i = css.find(name);
        return i == css.end() ? fallback : i->second;
    }
    bool is(const string &key) const {
        if (key == ":root") return !parent;
        if (key.empty()) return false;
        size_t a = 0;
        while (a < key.size()) {
            auto end = key.find_first_of(".#:", a + 1);
            auto sub = key.substr(a, end - a);
            if (sub[0] == '.') {
                if ((" " + classes + " ").find(" " + sub.substr(1) + " ") == string::npos) return false;
            } else if (sub[0] == '#') {
                if (id != sub.substr(1)) return false;
            } else if (sub == ":active") {
                if (!active) return false;
            } else if (sub == ":pressed") {
                if (!pressed) return false;
            } else if (sub == ":dragging") {
                if (!dragging) return false;
            } else if (sub == ":drop-over") {
                if (!over) return false;
            } else if (sub == ":empty") {
                if (!children.empty() || !text.empty()) return false;
            } else if (sub == ":disabled") {
                if (!number(source, "disabled")) return false;
            } else if (sub == ":root") {
                if (parent) return false;
            } else if (sub == ":first-child") {
                if (nth != 1) return false;
            } else if (sub == ":last-child") {
                if (parent && nth != int(parent->children.size())) return false;
            } else if (sub.rfind(":nth-child(", 0) == 0 || sub.rfind(":nth-last-child(", 0) == 0) {
                auto start = sub.find('(') + 1;
                int i =
                    sub.rfind(":nth-last-", 0) == 0 && parent ? int(parent->children.size()) + 1 - nth : nth;
                if (sub.back() != ')' || !css::nth(sub.substr(start, sub.size() - start - 1), i)) return false;
            } else if (sub != "*" && sub != type)
                return false;
            a = end;
        }
        return true;
    }
    bool matches(const Rule &rule) const {
        auto node = this;
        bool direct = true;
        for (auto it = rule.selector.rbegin(); it != rule.selector.rend(); ++it) {
            if (*it == ">") {
                direct = true;
                continue;
            }
            while (node && !node->is(*it)) {
                if (direct) return false;
                node = node->parent;
            }
            if (!node) return false;
            node = node->parent;
            direct = false;
        }
        return true;
    }
    string expand(string value) const {
        for (int i = 0; i < 10 && value.size() < 4096; ++i) {
            auto a = value.rfind("var(");
            if (a == string::npos) break;
            size_t b = a + 4;
            int nested = 1;
            while (b < value.size() && nested) {
                nested += (value[b] == '(') - (value[b] == ')');
                ++b;
            }
            if (nested) break;
            --b;
            auto args = split(value.substr(a + 4, b - a - 4), ',');
            if (args.empty()) break;
            value.replace(a, b - a + 1, prop(args[0], args.size() > 1 ? args[1] : ""));
        }
        return value;
    }
};
bool truth(Obj o) {
    if (json_object_is_type(o, json_type_array)) return count(o);
    if (json_object_is_type(o, json_type_object)) return json_object_object_length(o);
    return json_object_get_boolean(o);
}
struct Renderer final : Canvas {
    std::unique_ptr<PixelCanvas> dialog;
    fs::path root;
    FT_Library ft = nullptr;
    FT_Face faces[2] = {};
    Sheet sheet;
    std::map<string, Motion> motion;
    Uint64 generation = 0, now = 0;
    Units viewport;
    bool loaded = false;
    size_t builtIns = 0;
    std::map<string, FT_Face> fonts;
    size_t fontBytes = 0;
    SDL_Surface *screen = nullptr;
    std::map<string, SDL_Surface *> assets;
    size_t assetBytes = 0;
    PackRuntime *r = nullptr;
    float scale = 1;
    int nodes = 0, work = 0;
    size_t styleBytes = 0;
    explicit Renderer(const Pack &pack) : root(pack.root) {
        if (FT_Init_FreeType(&ft)) throw std::runtime_error("Cannot load fonts");
        for (int i = 0; i < 2; ++i) {
            auto path = fs::path(SDL_GetBasePath()) / "fonts" / (i ? "Roboto-Bold.ttf" : "Roboto-Regular.ttf");
            if (FT_New_Face(ft, path.c_str(), 0, &faces[i])) {
                if (faces[0]) FT_Done_Face(faces[0]);
                FT_Done_FreeType(ft);
                throw std::runtime_error("Missing companion fonts");
            }
        }
    }
    ~Renderer() {
        for (auto &[name, f] : fonts)
            if (f) FT_Done_Face(f);
        for (auto f : faces)
            FT_Done_Face(f);
        FT_Done_FreeType(ft);
        for (auto &[k, v] : assets)
            SDL_DestroySurface(v);
        SDL_DestroySurface(screen);
    }
    int px(float value) const { return int(std::round(std::clamp(value * scale, -8192.f, 8192.f))); }
    // Submit and drop actions bind their event argument at dispatch time.
    // Retain list items, since the renderer rebuilds the tree on every snapshot.
    std::function<Json(Obj)> defer(Obj action, string name, const Scope &scope) {
        std::vector<std::pair<Json, int>> items;
        for (auto s = &scope; s; s = s->outer)
            items.emplace_back(own(json_object_get(s->item)), s->index);
        return [runtime = r, action, name, items](Obj value) {
            std::vector<Scope> scopes;
            scopes.reserve(items.size());
            for (auto i = items.rbegin(); i != items.rend(); ++i)
                scopes.push_back({i->first.get(), i->second, scopes.empty() ? nullptr : &scopes.back()});
            auto extra = own(json_object_new_object());
            json_object_object_add(extra.get(), name.c_str(), json_object_get(value));
            return runtime->bind(action, {extra.get(), items.front().second, &scopes.back()});
        };
    }
    int length(const string &v, int parent, int fallback = 0) const {
        if (v.empty() || v == "auto" || v == "none") return fallback;
        return px(viewport.resolve(v, parent / scale, fallback / scale));
    }
    float precise(const string &v, float parent, float fallback = 0) const {
        if (v.empty() || v == "auto" || v == "none") return fallback;
        return std::clamp(viewport.resolve(v, parent / scale, fallback / scale) * scale, -8192.f, 8192.f);
    }
    static int pixel(float value) { return int(std::floor(value + .5f)); }
    float border(const Node &n, string side) {
        string key = "border-" + side + "-", kind = n.prop(key + "style", "none");
        if (kind == "none" || kind == "hidden") return 0;
        auto v = n.prop(key + "width", "medium");
        return std::clamp(scale * (v == "thin"     ? 1
                                   : v == "medium" ? 3
                                   : v == "thick"  ? 5
                                                   : n.units.resolve(v)),
                          0.f, 8192.f);
    }
    void style(Node &n) {
        auto obj = n.source;
        auto &s = n.css;
        n.units = n.parent ? n.parent->units : viewport;
        if (n.parent)
            for (auto &[k, v] : n.parent->css)
                if (k == "color" || k.rfind("font-", 0) == 0 || k == "text-align" || k == "white-space" ||
                    k == "line-height" || k == "text-transform" || k == "letter-spacing" || k == "visibility" ||
                    k == "pointer-events" || k == "image-rendering" || k == "text-shadow" || k.rfind("--", 0) == 0)
                    s[k] = v;
        Declarations decl;
        for (size_t i = 0; i <= sheet.rules.size(); ++i) {
            if (i == builtIns && n.type == "box" && get(obj, "child")) {
                decl.emplace_back("display", "stack");
                decl.emplace_back("place-items", "stretch");
                decl.emplace_back("align-self", "flex-start");
            }
            if (i == sheet.rules.size()) break;
            auto &rule = sheet.rules[i];
            if (!n.matches(rule)) continue;
            for (auto &kv : *rule.props) {
                styleBytes += kv.first.size() + kv.second.size() + 64;
                if (styleBytes > 16 * 1024 * 1024) throw std::runtime_error("Styles too complex");
                decl.push_back(kv);
            }
        }
        auto legacy = [&](const char *key, const char *property) {
            if (get(obj, key)) decl.emplace_back(property, field(obj, key));
        };
        legacy("width", "width");
        legacy("height", "height");
        legacy("padding", "padding");
        legacy("gap", "gap");
        legacy("cornerRadius", "border-radius");
        auto androidColor = [](string v) {
            if (!v.empty() && v[0] == '#' && (v.size() == 9 || v.size() == 5)) {
                int offset = (v.size() - 1) / 4;
                return "#" + v.substr(1 + offset) + v.substr(1, offset);
            }
            return v;
        };
        for (string key : {"background", "color"})
            if (get(obj, key.c_str()))
                decl.emplace_back(key == "background" ? "background-color" : "color",
                                  androidColor(field(obj, key.c_str())));
        if (number(obj, "borderWidth"))
            decl.emplace_back("border",
                              field(obj, "borderWidth") + " solid " + androidColor(field(obj, "borderColor")));
        if (n.type == "text") legacy("size", "font-size");
        if (get(obj, "font")) decl.emplace_back("font-family", "asset-font:" + field(obj, "font"));
        if (n.type == "image" || n.type == "spacer") {
            legacy("size", "width");
            legacy("size", "height");
        }
        if (get(obj, "bold")) decl.emplace_back("font-weight", number(obj, "bold") ? "bold" : "normal");
        if (auto props = get(obj, "style"); json_object_is_type(props, json_type_string)) {
            for (auto &kv : declarations(str(props)))
                decl.push_back(kv);
        } else if (json_object_is_type(props, json_type_object)) {
            json_object_object_foreach(props, k, v) {
                decl.emplace_back(k, str(v));
            }
        }
        decl.insert(decl.end(), n.bindings.begin(), n.bindings.end());
        for (auto &[k, v] : decl)
            if (k.rfind("--", 0) == 0) s[k] = v;
        for (auto &[k, v] : decl)
            if (k.rfind("--", 0) != 0) {
                auto resolved = n.expand(v);
                if (resolved == "inherit" && n.parent)
                    s[k] = n.parent->prop(k);
                else if (resolved == "initial" || resolved == "unset")
                    s.erase(k);
                else
                    css::set(s, k, resolved);
            }
        n.transparent = n.units.resolve(n.prop("opacity"), 1, 1) <= 0;
        if (s.count("transition")) {
            auto &m = motion[n.hit.key];
            m.seen = generation;
            r->animate |= m.apply(s, n.units, now);
        }
        n.units.em = std::clamp(n.units.resolve(n.prop("font-size"), n.units.em, n.units.em), 1.f, 512.f);
        if (!n.parent) n.units.rem = n.units.em;
        s["font-size"] = std::to_string(n.units.em);
        for (auto &[k, v] : s) {
            styleBytes += k.size() + v.size() + 64;
            if (styleBytes > 16 * 1024 * 1024) throw std::runtime_error("Styles too complex");
            if (v == "currentcolor") v = n.prop("color", "#ffffff");
            if (k == "height" || k == "width" || k == "left" || k == "right" || k == "top" || k == "bottom" ||
                k.rfind("margin-", 0) == 0 || k.rfind("min-", 0) == 0 || k.rfind("max-", 0) == 0 ||
                k == "flex-basis") {
                if (v.find('%') == string::npos && v != "none" && v != "auto")
                    v = std::to_string(n.units.resolve(v));
            }
        }
        n.font = std::clamp(px(n.units.em), 4, 160);
        n.spaces = std::clamp(scale * n.units.resolve(n.prop("letter-spacing")), -8192.f, 8192.f);
        auto transform = n.prop("text-transform");
        bool first = true;
        for (auto &c : n.text) {
            if (transform == "uppercase" || (transform == "capitalize" && first))
                c = SDL_toupper((unsigned char)c);
            if (transform == "lowercase") c = SDL_tolower((unsigned char)c);
            first = SDL_isspace(c);
        }
        auto padding = [&](string side) {
            return std::clamp(scale * n.units.resolve(n.prop("padding-" + side)), 0.f, 8192.f);
        };
        n.left = pixel(n.insetLeft = border(n, "left") + padding("left"));
        n.right = pixel(n.insetRight = border(n, "right") + padding("right"));
        n.top = pixel(n.insetTop = border(n, "top") + padding("top"));
        n.bottom = pixel(n.insetBottom = border(n, "bottom") + padding("bottom"));
        for (auto &child : n.children)
            style(*child);
        n.children.erase(std::remove_if(n.children.begin(), n.children.end(),
                                        [](auto &c) { return c->prop("display") == "none"; }),
                         n.children.end());
        std::stable_sort(n.children.begin(), n.children.end(),
                         [](auto &a, auto &b) { return scalar(a->prop("order")) < scalar(b->prop("order")); });
    }
    Node *append(Node &parent, string type, Obj obj, const Scope &scope, string label = "",
                 bool active = false) {
        if (++nodes > 2048) throw std::runtime_error("Too many widgets");
        if (auto condition = get(obj, "visibleIf");
            condition && !truth(r->resolve(str(condition), scope).get()))
            return nullptr;
        auto child = std::make_unique<Node>();
        auto n = child.get();
        if (!parent.type.empty()) n->parent = &parent;
        n->nth = int(parent.children.size()) + 1;
        n->source = obj;
        n->hit.key = n->region.key = parent.hit.key + "/" + std::to_string(n->nth);
        n->pressed = r->pressed && !r->dropping && r->held == n->hit.key;
        n->dragging = r->dropping && r->held == n->hit.key;
        n->over = r->over == n->hit.key;
        parent.children.push_back(std::move(child));
        n->type = type.empty() ? field(obj, "type") : type;
        n->classes = obj ? field(obj, "class") : n->type;
        n->id = field(obj, "id");
        n->active = active;
        if (auto cond = get(obj, "classIf"); json_object_is_type(cond, json_type_object)) {
            json_object_object_foreach(cond, k, v) {
                if (truth(r->resolve(str(v), scope).get())) n->classes += " " + string(k);
            }
        }
        n->text = label.empty() ? r->text(field(obj, "text"), scope) : label;
        n->src = r->text(field(obj, "src"), scope);
        if (auto props = get(obj, "bindStyle"); json_object_is_type(props, json_type_object)) {
            json_object_object_foreach(props, k, v) {
                n->bindings[k] = r->text(str(v), scope);
            }
        }
        if (auto action = get(obj, "onClick")) n->hit.action = r->bind(action, scope);
        if (auto action = get(obj, "onDrop")) n->region.drop = defer(action, "drag", scope);
        if (auto drag = get(obj, "drag");
            drag && (!get(obj, "dragIf") || truth(r->resolve(field(obj, "dragIf"), scope).get())))
            n->region.payload = r->bind(drag, scope);
        if (auto zoom = get(obj, "zoom");
            zoom && (json_object_is_type(zoom, json_type_object) || json_object_get_boolean(zoom)))
            n->region.zoom = field(zoom, "state", "zoom");
        if (n->type == "input") {
            n->hit.input = field(obj, "state", "input");
            n->hit.limit = std::clamp(number(obj, "maxLength", 200), 1, 16384);
            n->text = field(r->ui.get(), n->hit.input.c_str());
            if (n->text.empty()) {
                n->placeholder = true;
                n->text = field(obj, "placeholder");
            }
            if (auto action = get(obj, "onSubmit")) n->hit.submit = defer(action, "text", scope);
        }
        if (n->type == "button" && get(obj, "text")) {
            auto label = append(*n, "text", nullptr, scope, n->text);
            label->classes = "label";
            n->text.clear();
        }
        if (!obj) return n;
        auto children = get(obj, "children");
        if (n->type == "list") {
            auto list = r->resolve(field(obj, "items"), scope);
            if (!count(list.get()) && get(obj, "empty"))
                append(*n, "empty", nullptr, scope, field(obj, "empty"));
            for (int i = 0; i < count(list.get()); ++i)
                append(*n, "", get(obj, "template"), {at(list.get(), i), i, &scope});
        } else if (n->type == "pages") {
            auto pages = get(obj, "pages");
            string state = field(obj, "state", "page"), current = field(r->ui.get(), state.c_str());
            bool exists = false;
            for (int i = 0; i < count(pages); ++i)
                if (field(at(pages, i), "name") == current) exists = true;
            if (!exists) current = field(obj, "initial", field(at(pages, 0), "name"));
            for (int i = 0; i < count(pages); ++i)
                if (field(at(pages, i), "name") == current) {
                    n->hit.key += "/page" + std::to_string(i);
                    append(*n, "", get(at(pages, i), "child"), scope);
                    break;
                }
        } else if (n->type == "tabs") {
            auto tabs = get(obj, "tabs");
            auto state = n->hit.key;
            auto bar = append(*n, "tab-bar", nullptr, scope);
            int selected = r->tabs[state];
            if (bar)
                for (int i = 0; i < count(tabs); ++i) {
                    auto tab = append(*bar, "tab", nullptr, scope, field(at(tabs, i), "title"), i == selected);
                    if (!tab) continue;
                    tab->hit.tab = state;
                    tab->hit.index = i;
                }
            auto content = append(*n, "tab-content", nullptr, scope);
            content->hit.key += "/tab" + std::to_string(selected);
            if (content) append(*content, "", get(at(tabs, selected), "child"), scope);
        } else if (n->type == "bar") {
            double v = json_object_get_double(r->resolve(field(obj, "value"), scope).get());
            double max = get(obj, "maxKey")
                             ? json_object_get_double(r->resolve(field(obj, "maxKey"), scope).get())
                         : get(obj, "max") ? json_object_get_double(get(obj, "max"))
                                           : 1.;
            n->ratio = max > 0 && std::isfinite(v) ? std::clamp(v / max, 0., 1.) : 0;
            append(*n, "fill", nullptr, scope);
            if (get(obj, "label")) append(*n, "label", nullptr, scope, r->text(field(obj, "label"), scope));
        } else {
            if (auto one = get(obj, "child")) append(*n, "", one, scope);
            if (!get(obj, "child"))
                for (int i = 0; i < count(children); ++i)
                    append(*n, "", at(children, i), scope);
        }
        return n;
    }
    std::map<string, string> fontData;
    // Roboto benefits from subpixel advances. The pixel fonts supplied by
    // packs use whole device pixels for both sizing and glyph placement.
    bool systemFace(FT_Face f) const { return f == faces[0] || f == faces[1]; }
    int glyphFlags(FT_Face f) const { return systemFace(f) ? FT_LOAD_TARGET_LIGHT : FT_LOAD_DEFAULT; }
    float glyphWidth(FT_Face f) const {
        return systemFace(f) ? f->glyph->linearHoriAdvance / 65536.f : f->glyph->advance.x / 64.f;
    }
    FT_Face face(const Node &n) {
        bool bold = n.prop("font-weight") == "bold" || scalar(n.prop("font-weight")) >= 600;
        auto f = faces[bold];
        for (auto name : split(n.prop("font-family"), ',')) {
            name = unquote(name);
            string path;
            if (name.rfind("asset-font:", 0) == 0)
                path = "assets/" + name.substr(11);
            else {
                int best = 10000;
                bool wantItalic = n.prop("font-style", "normal") != "normal";
                auto weight = int(scalar(n.prop("font-weight"), bold ? 700 : 400));
                for (auto &candidate : sheet.fonts) {
                    if (SDL_strcasecmp(name.c_str(), candidate.family.c_str())) continue;
                    int distance =
                        std::abs(candidate.weight - weight) + (candidate.italic != wantItalic ? 2000 : 0);
                    if (distance < best) {
                        best = distance;
                        path = candidate.file;
                    }
                }
            }
            if (path.rfind("asset:", 0) == 0) path = "assets/" + path.substr(6);
            if (path.empty()) continue;
            if (!fonts.count(path) && fonts.size() < 16) {
                auto &custom = fonts[path];
                try {
                    auto &data = fontData[path];
                    data = read(root, path, std::min<size_t>(4 << 20, (16 << 20) - fontBytes));
                    fontBytes += data.size();
                    if (FT_New_Memory_Face(ft, reinterpret_cast<const FT_Byte *>(data.data()), data.size(), 0,
                                           &custom))
                        custom = nullptr;
                } catch (const std::exception &e) {
                    SDL_Log("Pack font: %s", e.what());
                }
            }
            if (fonts.count(path) && fonts.at(path)) {
                f = fonts.at(path);
                break;
            }
        }
        float size = n.hit.key.empty() ? n.font : std::clamp(n.units.em * scale, 4.f, 160.f);
        FT_Set_Char_Size(f, 0, systemFace(f) ? pixel(size * 64) : int(size) * 64, 72, 72);
        FT_Matrix italic{65536, 13500, 0, 65536};
        FT_Set_Transform(f,
                         n.prop("font-style", "normal") == "normal" || (f->style_flags & FT_STYLE_FLAG_ITALIC)
                             ? nullptr
                             : &italic,
                         nullptr);
        return f;
    }
    int advance(FT_Face f, Uint32 ch, float space) {
        if (FT_Load_Char(f, ch, glyphFlags(f))) return 0;
        return std::max(0, int(std::round(glyphWidth(f) + space)));
    }
    int measure(FT_Face f, const string &s, float spaces, std::vector<float> *advances = nullptr) {
        float w = 0;
        auto p = s.c_str();
        while (*p && w < 32768) {
            float step = FT_Load_Char(f, SDL_StepUTF8(&p, nullptr), glyphFlags(f))
                             ? 0.f : std::max(0.f, glyphWidth(f) + spaces);
            if (advances) advances->push_back(step);
            w += step;
        }
        return systemFace(f) ? pixel(w) : int(std::ceil(w));
    }
    int textWidth(const Node &n) { return measure(face(n), n.text, n.spaces); }
    int wrapText(Node &n, int width) {
        n.lines.clear();
        n.trimLeading = 0;
        if (n.type != "text" && n.text.empty() && n.hit.input.empty()) return 0;
        auto line = n.prop("line-height", "normal");
        float em = n.units.em;
        auto f = face(n);
        // Use the pack font's own ascender and descender. Compose trims
        // additional line spacing at the first and last text baselines.
        float unit = em / std::max<int>(1, f->units_per_EM);
        n.ascent = px(f->ascender * unit);
        n.lineHeight = std::max(1, n.ascent + px(-f->descender * unit));
        if (line != "normal" && n.text.empty()) {
            n.ascent = px(em * .928f);
            n.lineHeight = int(std::ceil(scale * em * .928f) + std::ceil(scale * em * .244f));
        }
        bool wrap =
            n.hit.input.empty() && n.prop("white-space") != "nowrap" && n.prop("white-space") != "pre";
        int limit = std::clamp(int(scalar(n.prop("line-clamp"), 256)), 1, 256);
        const char *p = n.text.c_str(), *start = p, *word = nullptr;
        int w = 0, maxW = 0;
        while (*p && int(n.lines.size()) < limit) {
            auto before = p;
            auto ch = SDL_StepUTF8(&p, nullptr);
            auto add = advance(f, ch, n.spaces);
            if (ch == '\n' || (wrap && w && w + add > width)) {
                auto end = before;
                if (ch != '\n') {
                    if (word && word > start) {
                        end = word;
                        p = word + 1;
                    } else
                        p = before;
                    while (*p == ' ')
                        ++p;
                }
                n.lines.emplace_back(start, end);
                w = 0;
                word = nullptr;
                start = p;
            } else {
                if (ch == ' ') word = before;
                w += add;
            }
        }
        bool clipped = int(n.lines.size()) == limit;
        if (!clipped) n.lines.emplace_back(start, p);
        for (auto &part : n.lines) {
            auto size = measure(f, part, n.spaces);
            if ((size > width && n.prop("text-overflow") == "ellipsis") ||
                (&part == &n.lines.back() && clipped)) {
                int ellipsis = advance(f, 0x2026, n.spaces);
                auto t = part.c_str();
                size = 0;
                while (*t) {
                    auto prev = t;
                    auto add = advance(f, SDL_StepUTF8(&t, nullptr), n.spaces);
                    if (size + add + ellipsis > width) {
                        t = prev;
                        break;
                    }
                    size += add;
                }
                part.resize(t - part.c_str());
                part += "…";
                size += ellipsis;
            }
            maxW = std::max(maxW, size);
        }
        if (line != "normal" && !n.text.empty()) {
            float requested = line.find_first_not_of("0123456789.") == string::npos
                                  ? scalar(line) * em
                                  : n.units.resolve(line, em, em);
            int pitch = std::max(1, px(requested));
            if (n.lines.size() > 1) {
                // The first ascent and last descent keep their natural extent.
                // Only the gaps between baselines use the requested pitch.
                n.trimLeading = pitch - n.lineHeight;
                n.lineHeight = pitch;
            }
        }
        // Compose reserves an extra intrinsic pixel for text with letter spacing.
        return maxW + (maxW>0 && n.spaces!=0 ? 1 : 0);
    }
    static float distribute(const string &align, float spare, int i = 0, int count = 1) {
        if (align == "center") return spare * .5f;
        if (align == "end" || align == "flex-end" || align == "right") return spare;
        if (align == "space-between" && count > 1 && spare > 0) return i * spare / (count - 1);
        if (align == "space-around") return spare > 0 ? (i + .5f) * spare / count : spare * .5f;
        if (align == "space-evenly") return spare > 0 ? (i + 1) * spare / (count + 1) : spare * .5f;
        return 0;
    }
    static int alignOffset(string align, int spare, int i = 0, int count = 1) {
        return pixel(distribute(align, spare, i, count));
    }
    std::vector<int> tracks(string spec, int span, int gap, int count) {
        std::vector<string> parts;
        for (auto token : split(spec)) {
            if (token.rfind("repeat(", 0) == 0 && token.back() == ')') {
                auto args = split(token.substr(7, token.size() - 8), ',');
                if (args.size() != 2) continue;
                int times = int(scalar(args[0]));
                if (args[0] == "auto-fill" || args[0] == "auto-fit") {
                    auto value = args[1];
                    if (value.rfind("minmax(", 0) == 0) value = value.substr(7, value.find(',') - 7);
                    times = (span + gap) / std::max(1, length(value, span) + gap);
                    if (args[0] == "auto-fit") times = std::min(times, count);
                }
                auto group = split(args[1]);
                for (int i = 0; i < std::clamp(times, 1, 64) && parts.size() < 64; ++i)
                    parts.insert(parts.end(), group.begin(), group.end());
            } else
                parts.push_back(token);
        }
        parts.resize(std::clamp<size_t>(parts.size(), 1, 64), "1fr");
        std::vector<int> sizes;
        std::vector<float> weights;
        int free = span - (int(parts.size()) - 1) * gap;
        float sum = 0;
        for (auto part : parts) {
            int min = 0;
            if (part.rfind("minmax(", 0) == 0 && part.back() == ')') {
                auto args = split(part.substr(7, part.size() - 8), ',');
                if (args.size() == 2) {
                    min = length(args[0], span);
                    part = args[1];
                }
            }
            float weight = part == "auto"                    ? 1
                           : part.find("fr") != string::npos ? std::max(0.f, scalar(part))
                                                             : 0;
            int size = std::max({0, min, weight ? 0 : length(part, span)});
            sizes.push_back(size);
            weights.push_back(weight);
            free -= size;
            sum += weight;
        }
        for (size_t i = 0; i < sizes.size() && sum > 0; ++i)
            if (weights[i]) {
                int extra =
                    std::clamp(int(std::round(std::max(free, 0) * std::min(1.f, weights[i] / sum))), 0, 8192);
                sizes[i] += extra;
                free -= extra;
                sum -= weights[i];
            }
        return sizes;
    }
    struct Placement {
        int start = -1, span = 1;
    };
    Placement placement(string v) {
        auto parts = split(v, '/');
        Placement p;
        if (parts.empty()) return p;
        if (parts.front().rfind("span", 0) == 0)
            p.span = int(scalar(parts.front().substr(4)));
        else
            p.start = int(scalar(parts.front())) - 1;
        if (parts.size() > 1)
            p.span = parts[1].rfind("span", 0) == 0 ? int(scalar(parts[1].substr(4)))
                                                    : int(scalar(parts[1])) - p.start - 1;
        return {std::clamp(p.start, -1, 63), std::clamp(p.span, 1, 64)};
    }
    int gridLayout(Node &n, int width, int height, int gx, int gy, bool definiteHeight) {
        auto cols = tracks(n.prop("grid-template-columns"), width, gx, n.children.size());
        int count = cols.size(), cursor = 0;
        auto rows = n.prop("grid-template-rows").empty()
                        ? std::vector<int>{}
                        : tracks(n.prop("grid-template-rows"), height, gy, n.children.size());
        std::vector<Uint64> occupied;
        struct Cell {
            Node *node;
            int row, span, width;
        };
        std::vector<Cell> cells;
        auto extent = [](const std::vector<int> &sizes, int begin, int num, int gap) {
            int total = (num - 1) * gap;
            for (int i = 0; i < num; ++i)
                total += sizes[begin + i];
            return total;
        };
        int freeWidth = width - extent(cols, 0, count, gx);
        auto colOffset = [&](int x) { return alignOffset(n.prop("justify-content"), freeWidth, x, count); };
        for (auto &child : n.children) {
            auto &c = *child;
            if (c.prop("position") == "absolute") continue;
            auto col = placement(c.prop("grid-column")), row = placement(c.prop("grid-row"));
            col.span = std::min(count, col.span);
            col.start = std::min(count - col.span, col.start);
            int index = row.start < 0 ? cursor : row.start * count;
            int x = 0, y = 0;
            while (true) {
                if (index > 4096 * count) throw std::runtime_error("Grid too large");
                x = col.start < 0 ? index % count : col.start;
                y = index / count;
                if (x + col.span > count) {
                    index = (y + 1) * count;
                    continue;
                }
                if (int(occupied.size()) < y + row.span) occupied.resize(y + row.span);
                Uint64 mask = (~Uint64(0) >> (64 - col.span)) << x;
                bool ok = true;
                for (int i = y; i < y + row.span; ++i)
                    if (occupied[i] & mask) ok = false;
                if (ok || (row.start >= 0 && col.start >= 0)) {
                    for (int i = y; i < y + row.span; ++i)
                        occupied[i] |= mask;
                    break;
                }
                index += col.start < 0 ? 1 : count;
            }
            if (row.start < 0) cursor = y * count + x + col.span;
            if (int(rows.size()) < y + row.span) rows.resize(y + row.span);
            int w = extent(cols, x, col.span, gx) + colOffset(x + col.span - 1) - colOffset(x);
            auto align = c.prop("justify-self", n.prop("justify-items", "stretch"));
            layout(c, w, height, align == "stretch" || align == "normal");
            c.x = extent(cols, 0, x, gx) + gx + colOffset(x) + alignOffset(align, w - c.w);
            int missing = c.h - extent(rows, y, row.span, gy);
            if (missing > 0) rows[y + row.span - 1] += missing;
            cells.push_back({&c, y, row.span, w});
        }
        int gridHeight = rows.empty() ? 0 : extent(rows, 0, rows.size(), gy);
        auto rowOffset = [&](int y) {
            return definiteHeight ? alignOffset(n.prop("align-content"), height - gridHeight, y, rows.size())
                                  : 0;
        };
        for (auto &cell : cells) {
            auto &c = *cell.node;
            int offset = rowOffset(cell.row);
            int h = extent(rows, cell.row, cell.span, gy) + rowOffset(cell.row + cell.span - 1) - offset;
            auto align = c.prop("align-self", n.prop("align-items", "stretch"));
            if ((align == "stretch" || align == "normal") && c.prop("height", "auto") == "auto" && h != c.h)
                layout(c, cell.width, h, true, c.w, h);
            c.y = extent(rows, 0, cell.row, gy) + gy + offset + alignOffset(align, h - c.h);
        }
        return gridHeight;
    }
    void layout(Node &n, int available, int height, bool stretch, int forceW = -1, int forceH = -1) {
        if (++work > 32768) throw std::runtime_error("Layout too complex");
        auto width = n.prop("width"), direction = n.prop("flex-direction", "row"),
             display = n.prop("display", "flex");
        int pw = n.left + n.right, ph = n.top + n.bottom;
        bool content = n.prop("box-sizing") == "content-box";
        int w =
            forceW >= 0 ? forceW : length(width, available, available) + (content && !width.empty() ? pw : 0);
        int h = forceH >= 0 ? forceH : length(n.prop("height"), height, -1);
        if (content && h >= 0 && forceH < 0) h += ph;
        int minW = length(n.prop("min-width"), available),
            maxW = length(n.prop("max-width"), available, 8192);
        int minH = length(n.prop("min-height"), height), maxH = length(n.prop("max-height"), height, 8192);
        auto aspect = n.units.resolve(n.prop("aspect-ratio"));
        if (aspect > .001f && width.empty() && h >= 0 && forceW < 0) w = int(std::min(8192.f, h * aspect));
        w = std::max(minW, std::min(maxW, w));
        if (aspect > .001f && h < 0) h = int(std::min(8192.f, w / aspect));
        int inner = std::max(0, w - pw), innerH = std::max(0, (h >= 0 ? h : height) - ph);
        int gx = std::max(0, px(n.units.resolve(n.prop("column-gap")))),
            gy = std::max(0, px(n.units.resolve(n.prop("row-gap"))));
        int natural = wrapText(n, inner), used = n.lineHeight * int(n.lines.size()) - n.trimLeading;
        bool row = display == "flex" && direction.rfind("row", 0) == 0, stack = display == "stack",
             grid = display == "grid";
        bool wrap = n.prop("flex-wrap", "nowrap") != "nowrap";
        bool scrolling = n.prop("overflow") == "auto" || n.prop("overflow") == "scroll";
        if (grid) {
            used = gridLayout(n, inner, innerH, gx, gy, h >= 0);
            natural = inner;
        }
        std::vector<Node *> flow;
        for (auto &c : n.children)
            if (!grid && c->prop("position") != "absolute") flow.push_back(c.get());
        auto margin = [&](Node &c, const char *side) {
            return length(c.prop(string("margin-") + side), inner);
        };
        if (stack) {
            for (auto c : flow) {
                auto justify = c->prop("justify-self", n.prop("justify-items", "stretch"));
                auto align = c->prop("align-self", n.prop("align-items", "stretch"));
                int mx = margin(*c, "left") + margin(*c, "right");
                int my = margin(*c, "top") + margin(*c, "bottom");
                bool tall = h >= 0 && align == "stretch" && c->prop("height", "auto") == "auto";
                layout(*c, std::max(0, inner - mx), innerH,
                       justify == "stretch" && (stretch || forceW >= 0 || !width.empty()), -1,
                       tall ? std::max(0, innerH - my) : -1);
                used = std::max(used, c->h + my);
                natural = std::max(natural, c->w + mx);
            }
        } else if (!flow.empty()) {
            // Resolve each line independently. A column measured with an unbounded
            // height (including a scroll viewport) keeps its intrinsic content.
            const bool definiteW = stretch || forceW >= 0 || (!width.empty() && width != "auto");
            bool fixedMain = row ? definiteW : h >= 0 && !scrolling;
            bool fixedCross = row ? h >= 0 : definiteW;
            float contentW = std::max(0.f, w - n.insetLeft - n.insetRight);
            float contentH = std::max(0.f, (h >= 0 ? h : height) - n.insetTop - n.insetBottom);
            float mainLimit = row ? contentW : contentH, crossLimit = row ? contentH : contentW;
            float step =
                std::clamp(scale * n.units.resolve(n.prop(row ? "column-gap" : "row-gap")), 0.f, 8192.f);
            auto dimension = [&](Node &child, bool horizontal, float limit, float fallback) {
                string axis = horizontal ? "width" : "height";
                float value = precise(child.prop(axis), limit, -1);
                if (value < 0) return fallback;
                if (child.prop("box-sizing") == "content-box")
                    value +=
                        horizontal ? child.insetLeft + child.insetRight : child.insetTop + child.insetBottom;
                return std::max(precise(child.prop("min-" + axis), limit),
                                std::min(value, precise(child.prop("max-" + axis), limit, 8192)));
            };
            int crossGap = row ? gy : gx;
            const char *first = row ? "left" : "top", *last = row ? "right" : "bottom";
            const char *before = row ? "top" : "left", *after = row ? "bottom" : "right";
            auto automatic = [](Node &c, const char *side) {
                return c.prop(string("margin-") + side) == "auto";
            };
            struct Item {
                Node *node;
                float start, end, before, after;
                float size, cross;
                float grow, shrink, base, minimum, maximum;
                bool stretch, measured, frozen=false;
                float target=0, violation=0;
            };
            struct Line {
                size_t start, end;
                int autos = 0;
                float main = 0, cross = 0;
            };
            std::vector<Item> items;
            std::vector<Line> lines;
            for (auto c : flow) {
                auto align = c->prop("align-self", n.prop("align-items", "stretch"));
                bool fill = (align == "stretch" || align == "normal") &&
                            c->prop(row ? "height" : "width", "auto") == "auto" && !automatic(*c, before) &&
                            !automatic(*c, after);
                auto sideMargin=[&](const char *side) {
                    return precise(c->prop(string("margin-")+side),contentW);
                };
                float a=sideMargin(first), b=sideMargin(last);
                float u=sideMargin(before), v=sideMargin(after);
                float grow = std::max(0.f, scalar(c->prop("flex-grow")));
                float base = precise(c->prop("flex-basis"), mainLimit, -1);
                float cross = fill && fixedCross && !wrap ? std::max(0.f, crossLimit - u - v) : -1;
                int space = std::max(0, pixel(contentW - (row ? a + b : u + v)));
                bool measure = base < 0 || !fixedMain;
                if (measure) layout(*c, space, innerH, !row && cross >= 0, -1, row ? pixel(cross) : -1);
                if(measure) base=dimension(*c,row,mainLimit,row?c->w:c->h);
                else if(c->prop("box-sizing")=="content-box")
                    base+=row?c->insetLeft+c->insetRight:c->insetTop+c->insetBottom;
                float minimum=std::max(0.f,precise(c->prop(row?"min-width":"min-height"),mainLimit));
                float maximum=std::max(minimum,precise(c->prop(row?"max-width":"max-height"),mainLimit,8192));
                float size=std::clamp(base,minimum,maximum);
                float shrink=std::max(0.f,scalar(c->prop("flex-shrink"),1));
                if (lines.empty() ||
                    (wrap && (row || fixedMain) && lines.back().main + step + size + a + b > mainLimit))
                    lines.push_back({items.size(), items.size()});
                auto &line = lines.back();
                line.main += (line.end > line.start ? step : 0) + size + a + b;
                line.end++;
                line.autos += automatic(*c, first) + automatic(*c, last);
                items.push_back({c, a, b, u, v, size, cross, grow, shrink, base, minimum, maximum, fill, measure});
            }
            float totalCross = 0, longest = 0;
            for (auto &line : lines) {
                float free = fixedMain || row ? mainLimit - line.main : 0;
                if (!fixedMain) free = std::min(0.f, free);
                bool grow = free > 0;
                // Match LayoutEngine.resolveFlexibleLengths. A later sibling that
                // hits a min/max can give space back to an earlier one.
                float available=free;
                for(size_t i=line.start;i<line.end;++i) {
                    auto &it=items[i];
                    available+=it.size;
                    it.frozen=grow ? (!it.grow || it.base>it.size) : (!it.shrink || it.base<it.size);
                    it.target=it.frozen?it.size:it.base;
                }
                float initial=0;
                for(size_t pass=0;pass<line.end-line.start;++pass) {
                    float remaining=available, factors=0, weights=0;
                    for(size_t i=line.start;i<line.end;++i) {
                        auto &it=items[i];
                        remaining-=it.frozen?it.target:it.base;
                        if(it.frozen)continue;
                        factors+=grow?it.grow:it.shrink;
                        weights+=grow?it.grow:it.shrink*it.base;
                    }
                    if(!factors)break;
                    if(!pass)initial=remaining;
                    if(factors<1 && std::abs(initial*factors)<std::abs(remaining))remaining=initial*factors;
                    float violation=0;
                    for(size_t i=line.start;i<line.end;++i) {
                        auto &it=items[i];
                        if(it.frozen)continue;
                        float weight=grow?it.grow:it.shrink*it.base;
                        float proposed=it.base+(weights>0?remaining*weight/weights:0);
                        it.target=std::clamp(proposed,it.minimum,it.maximum);
                        it.violation=it.target-proposed;
                        violation+=it.violation;
                    }
                    if(std::abs(violation)<.001f)break;
                    for(size_t i=line.start;i<line.end;++i)
                        if(items[i].violation*violation>0)items[i].frozen=true;
                }
                for (size_t i = line.start; i < line.end; ++i) {
                    auto &item = items[i];
                    auto &c = *item.node;
                    float target = std::clamp(item.target, 0.f, 8192.f);
                    int size = pixel(target);
                    if (!item.measured || size != (row ? c.w : c.h))
                        layout(c, row ? size : std::max(0, pixel(contentW - item.before - item.after)), innerH,
                               row || item.cross >= 0, row ? size : -1, row ? pixel(item.cross) : size);
                    int actual = row ? c.w : c.h;
                    float delta = (size == actual ? target : actual) - item.size;
                    item.size += delta;
                    line.main += delta;
                    float depth = dimension(c, !row, crossLimit, row ? c.h : c.w);
                    line.cross = std::max(line.cross, depth + item.before + item.after);
                }
                if (!wrap && fixedCross) line.cross = crossLimit;
                else if (!wrap && row) line.cross = std::max(line.cross, float(minH - ph));
                totalCross += line.cross + (line.start ? crossGap : 0);
                longest = std::max(longest, line.main);
            }
            float main = fixedMain ? mainLimit : row ? std::min(mainLimit, longest) : longest;
            // An auto-height column can have spare room from min-height.
            if (!row && !fixedMain && !scrolling) main = std::max(main, float(minH - ph));
            float cross = fixedCross ? crossLimit : totalCross;
            float spare = cross - totalCross;
            auto distribution = n.prop("align-content", "stretch");
            bool spread = wrap && spare > 0 && (distribution == "normal" || distribution == "stretch");
            float cursor = 0;
            int lineIndex = 0;
            for (auto &line : lines) {
                float offset = wrap && !spread ? distribute(distribution, spare, lineIndex, lines.size()) : 0;
                if (spread) {
                    float share = spare / (int(lines.size()) - lineIndex);
                    line.cross += share;
                    spare -= share;
                }
                float free = main - line.main;
                float share = line.autos ? std::max(0.f, free) / line.autos : 0;
                float pos = 0;
                for (size_t i = line.start; i < line.end; ++i) {
                    auto &item = items[i];
                    auto &c = *item.node;
                    float extent = std::max(0.f, line.cross - item.before - item.after);
                    bool constrain = !wrap && fixedCross && row && c.h > pixel(extent) &&
                                     c.prop("height","auto") == "auto" && c.prop("overflow") == "hidden";
                    if (constrain || (item.stretch && pixel(extent) != (row ? c.h : c.w))) {
                        int cw = pixel(row ? item.size : extent), ch = pixel(row ? extent : item.size);
                        layout(c, cw, innerH, true, cw, ch);
                    }
                    float depth =
                        item.stretch ? (row ? c.h : c.w) : dimension(c, !row, crossLimit, row ? c.h : c.w);
                    if (!wrap && fixedCross && c.prop(row ? "height" : "width", "auto") == "auto")
                        depth = std::min(depth, extent);
                    float room = extent - depth;
                    auto align = c.prop("align-self", n.prop("align-items"));
                    float shift = automatic(c, before)  ? (automatic(c, after) ? room / 2 : room)
                                  : automatic(c, after) ? 0
                                                        : distribute(align, room);
                    pos += item.start + (automatic(c, first) ? share : 0);
                    // Center the text's ink box on a whole-pixel baseline.
                    if (row && align == "center" && c.type == "text" &&
                        c.prop("line-height", "normal") != "normal" && !automatic(c, before) &&
                        !automatic(c, after) && room > 0 && shift - std::floor(shift) == .5f)
                        shift = std::floor(shift);
                    float along = pos + (line.autos ? 0
                                                    : distribute(n.prop("justify-content"), free,
                                                                 i - line.start, line.end - line.start));
                    float across = cursor + offset + item.before + shift;
                    if (direction.find("reverse") != string::npos) along = main - along - item.size;
                    if (n.prop("flex-wrap") == "wrap-reverse") across = cross - across - depth;
                    c.x = pixel(n.insetLeft + (row ? along : across)) - n.left;
                    c.y = pixel(n.insetTop + (row ? across : along)) - n.top;
                    pos += item.size + item.end + step + (automatic(c, last) ? share : 0);
                }
                cursor += line.cross + crossGap;
                ++lineIndex;
            }
            natural = std::max(
                natural, int(std::ceil((row ? longest : totalCross) + n.insetLeft + n.insetRight)) - pw);
            used = std::max(used,
                            int(std::ceil((row ? totalCross : longest) + n.insetTop + n.insetBottom)) - ph);
        }
        if (!stretch && width.empty() && forceW < 0 && aspect <= 0)
            w = std::max(minW, std::min(w, natural + pw));
        if (n.type == "bar" && !stretch && width.empty() && forceW < 0) w = 0;
        n.w = std::max(0, w);
        n.h = std::max({0, minH, std::min(maxH, h >= 0 ? h : used + ph)});
        inner = std::max(0, n.w - pw);
        innerH = std::max(0, n.h - ph);
        if (stack) {
            for (auto c : flow) {
                auto align = c->prop("align-self", n.prop("align-items"));
                auto justify = c->prop("justify-self", n.prop("justify-items"));
                int ml = margin(*c, "left"), mt = margin(*c, "top");
                c->x = ml + alignOffset(justify, inner - c->w - ml - margin(*c, "right"));
                c->y = mt + alignOffset(align, innerH - c->h - mt - margin(*c, "bottom"));
            }
        }
        for (auto &c : n.children) {
            auto pos = c->prop("position");
            if (pos == "absolute" || pos == "relative") {
                int left = length(c->prop("left"), inner), right = length(c->prop("right"), inner);
                int top = length(c->prop("top"), innerH), bottom = length(c->prop("bottom"), innerH);
                bool l = c->css.count("left"), t = c->css.count("top");
                if (pos == "absolute") {
                    bool wide = l && c->css.count("right") && !c->css.count("width");
                    bool tall = t && c->css.count("bottom") && !c->css.count("height");
                    left = length(c->prop("left"), n.w);
                    right = length(c->prop("right"), n.w);
                    top = length(c->prop("top"), n.h);
                    bottom = length(c->prop("bottom"), n.h);
                    int ml = margin(*c, "left"), mr = margin(*c, "right");
                    int mt = margin(*c, "top"), mb = margin(*c, "bottom");
                    layout(*c, n.w, n.h, false, wide ? std::max(0, n.w - left - right - ml - mr) : -1,
                           tall ? std::max(0, n.h - top - bottom - mt - mb) : -1);
                    // Resolve the far edge in CSS coordinates, then snap the final origin.
                    auto far = [&](const char *edge, const char *dimension, int limit, int actual, int margin) {
                        float size = precise(c->prop(dimension), limit, actual);
                        if (pixel(size) != actual) size = actual;
                        return pixel(limit - precise(c->prop(edge), limit) - size) - margin;
                    };
                    c->x = l ? left + ml - n.left : c->css.count("right")
                        ? far("right", "width", n.w, c->w, mr) - n.left : ml;
                    c->y = t ? top + mt - n.top : c->css.count("bottom")
                        ? far("bottom", "height", n.h, c->h, mb) - n.top : mt;
                } else {
                    c->x += l ? left : -right;
                    c->y += t ? top : -bottom;
                }
            }
            if (c->type == "fill") {
                c->w = int(inner * n.ratio + .5f);
                c->h = innerH;
                if (!c->css.count("background-color"))
                    c->css["background-color"] = n.prop("accent-color", "#6c4ab6");
            }
            if (c->type == "label") {
                c->w = inner;
                c->h = innerH;
                c->css["text-align"] = "center";
            }
            c->x += n.left;
            c->y += n.top;
        }
        n.overflow = scrolling ? std::max(0, used - innerH) : 0;
        if (!n.parent) r->maxScroll = scrolling ? 0 : std::max(0, used + ph - height);
    }
    Matrix matrix;
    SDL_Rect clip{};
    struct Clip {
        Matrix inverse;
        int w, h, radius;
    };
    std::vector<Clip> clips;
    size_t painted = 0, layerPixels = 0;
    static bool rounded(int x, int y, int w, int h, int r) {
        int u = std::min(x, w - 1 - x), v = std::min(y, h - 1 - y);
        if (u < 0 || v < 0) return false;
        if (u >= r || v >= r) return true;
        return (r - u) * (r - u) + (r - v) * (r - v) <= r * r + r;
    }
    // Inverse sampling keeps text, sprites and hit boxes in one coordinate system.
    template <typename Sample> void raster(int x, int y, int w, int h, float opacity, Sample sample) {
        if (w <= 0 || h <= 0 || opacity <= 0) return;
        auto bounds = matrix.bounds(x, y, w, h);
        SDL_Rect area;
        if (!SDL_GetRectIntersection(&clip, &bounds, &area)) return;
        painted += size_t(area.w) * area.h;
        if (painted > std::max<size_t>(64000000, size_t(screen->w) * screen->h * 32))
            throw std::runtime_error("Too many overlapping layers");
        auto inverse = matrix.inverse();
        for (int j = area.y; j < area.y + area.h; ++j) {
            auto row = static_cast<Uint32 *>(screen->pixels) + j * (screen->pitch / 4);
            for (int i = area.x; i < area.x + area.w; ++i) {
                auto p = inverse.point(i + .5f, j + .5f);
                int u = int(std::floor(p.x)) - x, v = int(std::floor(p.y)) - y;
                if (u < 0 || v < 0 || u >= w || v >= h) continue;
                bool outside = false;
                for (auto &mask : clips) {
                    auto q = mask.inverse.point(i + .5f, j + .5f);
                    if (!rounded(int(std::floor(q.x)), int(std::floor(q.y)), mask.w, mask.h, mask.radius)) {
                        outside = true;
                        break;
                    }
                }
                if (outside) continue;
                Color c = sample(u, v);
                if (c >> 24) row[i] = mix(row[i], c, int((c >> 24) * opacity)) | 0xff000000;
            }
        }
    }
    void rect(int x, int y, int w, int h, string background, int radius, float opacity) {
        auto c = color(background);
        radius = std::max(0, std::min({radius, w / 2, h / 2}));
        raster(x, y, w, h, opacity, [&](int i, int j) { return rounded(i, j, w, h, radius) ? c : 0u; });
    }
    struct Shadow {
        int dx = 0, dy = 0, blur = 0, spread = 0;
        float preciseX = 0;
        Color ink = 0;
    };
    Shadow shadow(const Node &n, string key) {
        Shadow sh;
        auto parts = split(n.prop(key), ',');
        if (parts.empty() || parts[0] == "none") return sh;
        std::vector<int> args;
        sh.ink = color(n.prop("color"), 0xffffffff);
        for (auto &p : split(parts[0])) {
            if (p == "inset") return {};
            float v = n.units.resolve(p, 0, -99999);
            if (v == -99999)
                sh.ink = color(p);
            else {
                if (args.empty()) sh.preciseX = std::clamp(scale * v, -8192.f, 8192.f);
                args.push_back(px(v));
            }
        }
        if (args.size() < 2) return {};
        sh.dx = args[0];
        sh.dy = args[1];
        if (args.size() > 2) sh.blur = std::clamp(args[2], 0, 128);
        if (args.size() > 3) sh.spread = args[3];
        return sh;
    }
    void background(Node &n, float opacity, int radius) {
        int w = n.w, h = n.h;
        auto sh = shadow(n, "box-shadow");
        if (sh.ink && w && h) {
            int d = sh.spread + sh.blur;
            raster(sh.dx - d, sh.dy - d, w + 2 * d, h + 2 * d, opacity, [&](int i, int j) {
                int x = i + sh.dx - d, y = j + sh.dy - d;
                if (x >= 0 && y >= 0 && x < w && y < h && rounded(x, y, w, h, radius)) return Uint32(0);
                float u = std::max(0, radius - std::min(i - d, w - 1 - i + d)),
                      v = std::max(0, radius - std::min(j - d, h - 1 - j + d));
                float distance = std::hypot(u, v) - radius - sh.spread;
                float a = sh.blur ? std::clamp(.5f - distance / (2 * sh.blur), 0.f, 1.f) : distance <= 0;
                return Uint32(sh.ink & 0xffffff) | (Uint32((sh.ink >> 24) * a * a * (3 - 2 * a)) << 24);
            });
        }
        auto base = color(n.prop("background-color"));
        Gradient gradient(n.prop("background-image"), w, h);
        int radii[4], edges[4];
        float widths[4], curves[4];
        Color inks[4];
        string styles[4];
        const char *corners[] = {"top-left", "top-right", "bottom-left", "bottom-right"};
        const char *sides[] = {"top", "right", "bottom", "left"};
        bool any = base || !gradient.stops.empty();
        for (int i = 0; i < 4; ++i) {
            auto key = string("border-") + sides[i];
            widths[i] = border(n, sides[i]);
            edges[i] = pixel(widths[i]);
            any |= edges[i] > 0;
            inks[i] = color(n.prop(key + "-color", n.prop("color")), 0xffffffff);
            styles[i] = n.prop(key + "-style");
            curves[i] = std::clamp(precise(n.prop(string("border-") + corners[i] + "-radius"),
                                           std::min(w,h),radius),0.f,std::min(w,h)*.5f);
            radii[i] = pixel(curves[i]);
        }
        // The image goes between the background color and the border.
        bool hasImage = !assetUrl(n.prop("background-image")).empty();
        if (hasImage) {
            if (base) rect(0, 0, w, h, n.prop("background-color"), radius, opacity);
            if (radius) clips.push_back({matrix.inverse(), w, h, radius});
            image(n, opacity, true);
            if (radius) clips.pop_back();
            base = 0;
        }
        // Coverage of the inner edge of a uniform fractional stroke.
        bool fractional = (widths[0] != edges[0] || radius) && styles[0] == "solid";
        for (int k = 1; k < 4 && fractional; ++k)
            fractional = widths[k] == widths[0] && inks[k] == inks[0] && styles[k] == styles[0];
        if (any)
            raster(0, 0, w, h, opacity, [&](int i, int j) -> Color {
                int corner = (j >= h / 2) * 2 + (i >= w / 2);
                if (fractional) {
                    int dx = std::min(i,w - 1 - i), dy = std::min(j,h - 1 - j);
                    float distance = std::min(dx,dy);
                    float r = curves[corner];
                    if (dx < r && dy < r)
                        distance = r - .5f - std::hypot(r - dx - .5f, r - dy - .5f);
                    if (distance <= -1) return 0;
                    float coverage = std::min({1.f, 1 + distance, widths[0] - distance});
                    if (coverage >= 1) return inks[0];
                    auto fill = gradient.stops.empty() ? base : gradient.sample(i - w / 2, j - h / 2);
                    if (coverage <= 0) return fill;
                    float a = coverage * (inks[0] >> 24);
                    float out = a + (fill >> 24) * std::min(1.f,1 + distance) * (1 - a / 255);
                    if (!out) return 0;
                    return (blend(fill, inks[0], a / out) & 0xffffff) | (Color(out + .5f) << 24);
                }
                if (!rounded(i, j, w, h, radii[corner])) return 0;
                int side = j < edges[0]           ? 0
                           : w - 1 - i < edges[1] ? 1
                           : h - 1 - j < edges[2] ? 2
                           : i < edges[3]         ? 3
                                                  : -1;
                if (side < 0 && edges[0] && edges[0] == edges[1] && edges[1] == edges[2] &&
                    edges[2] == edges[3]) {
                    int e = edges[0];
                    if (!rounded(i - e, j - e, w - 2 * e, h - 2 * e, std::max(0, radius - e))) side = 0;
                }
                if (side >= 0) {
                    int length = styles[side] == "dotted" ? 1 : styles[side] == "dashed" ? 3 : 0;
                    if (!length || !(((side % 2 ? j : i) / (length * edges[side])) % 2)) return inks[side];
                }
                return gradient.stops.empty() ? base : gradient.sample(i - w / 2, j - h / 2);
            });
    }
    void label(Node &n, int x, int y, float opacity) {
        auto f = face(n);
        auto ink = color(n.prop("color"), 0xffffffff);
        auto align = n.prop("text-align", n.prop("justify-content"));
        auto decoration = n.prop("text-decoration-line", n.prop("text-decoration"));
        bool editing = r->keyboard && n.hit.key == r->editing.key && !n.hit.input.empty();
        int left = x + n.left, right = x + n.w - n.right;
        auto sh = shadow(n, "text-shadow");
        float spacing = n.units.resolve(n.prop("letter-spacing")) * scale;
        int lineHeight = n.lineHeight ? n.lineHeight : n.h;
        if (n.lines.empty()) n.lines.push_back(n.text);
        int lineBox = n.h - n.top - n.bottom - lineHeight * (int(n.lines.size()) - 1);
        if (n.type == "text" || n.type == "input") lineBox = lineHeight;
        int baseline = y + n.top + lineBox / 2 +
                       (n.hit.key.empty() ? int(n.font * .36 + .5) : n.ascent - n.lineHeight / 2);
        // Keep the advances used for wrapping, but rasterize the pack's glyphs
        // at their fractional CSS size. FreeType accepts 26.6 fixed-point sizes.
        int layoutSize = f->size->metrics.y_ppem * 64;
        int drawSize = pixel(std::clamp(n.units.em * scale, 4.f, 160.f) * 64);
        bool fractional = !systemFace(f) && !n.hit.key.empty() && drawSize != layoutSize;
        std::vector<float> advances;
        for (auto &line : n.lines) {
            advances.clear();
            int size = measure(f, line, n.spaces, fractional ? &advances : nullptr);
            if (fractional) FT_Set_Char_Size(f, 0, drawSize, 72, 72);
            size_t index = 0;
            int start = left + alignOffset(align, right - left - size);
            if (editing && size > right - left - 2) start = right - 2 - size;
            float cursor = start + spacing / 2;
            // Center each wrapped line before rounding individual glyph origins.
            if (n.lines.size() > 1 && align == "center" && size <= right - left)
                cursor = left + pixel((right - left - size + spacing) * .5f) + spacing / 2 - pixel(spacing / 2);
            int pen = pixel(cursor);
            auto p = line.c_str();
            while (*p && pen < right) {
                auto ch = SDL_StepUTF8(&p, nullptr);
                float step = index < advances.size() ? advances[index++] : -1.f;
                if (FT_Load_Char(f, ch, FT_LOAD_RENDER | glyphFlags(f))) continue;
                auto g = f->glyph;
                auto draw = [&](int dx, int dy, Color c, float alpha) {
                    int gx = pen + g->bitmap_left + dx;
                    raster(gx, baseline - g->bitmap_top + dy, g->bitmap.width, g->bitmap.rows, alpha,
                           [&](int i, int j) {
                               if (gx + i < left || gx + i >= right ||
                                   g->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
                                   return Color(0);
                               auto cov = g->bitmap.buffer[g->bitmap.pitch * j + i];
                               return (c & 0xffffff) | ((((c >> 24) * cov) / 255) << 24);
                           });
                };
                if (sh.ink) {
                    // Approximate a blurred glyph using a bounded tent kernel.
                    int radius = std::min(4, (sh.blur + 1) / 2);
                    for (int j = -radius; j <= radius; ++j)
                        for (int i = -radius; i <= radius; ++i) {
                            float weight = float((radius + 1 - std::abs(i)) * (radius + 1 - std::abs(j))) /
                                           std::pow(radius + 1, 4);
                            draw(pixel(cursor + sh.preciseX) - pen + i, sh.dy + j, sh.ink, opacity * weight);
                        }
                }
                draw(0, 0, ink, n.placeholder ? opacity * .5f : opacity);
                cursor += step >= 0 ? step : std::max(0.f, glyphWidth(f) + spacing);
                pen = int(std::round(cursor));
            }
            if (fractional) FT_Set_Char_Size(f, 0, layoutSize, 72, 72);
            for (string kind : {"underline", "line-through"})
                if (decoration.find(kind) != string::npos)
                    raster(start, baseline + (kind == "underline" ? 2 : -n.font / 3),
                           std::min(size, right - left), std::max(1, n.font / 14), opacity,
                           [&](int, int) { return ink; });
            if (editing)
                raster(n.placeholder ? left : std::min(right - 2, pen), baseline - n.font * 4 / 5, 2, n.font, 1,
                       [&](int, int) { return ink; });
            baseline += lineHeight;
        }
    }
    void image(Node &n, float opacity, bool bg) {
        string src = bg ? assetUrl(n.prop("background-image")) : n.src;
        if (src.empty()) return;
        SDL_Surface *img = nullptr;
        bool generated = src.rfind("gfx:", 0) == 0;
        if (generated) {
            int w = 0, h = 0;
            auto pixels = gbaduo_script_image(src.c_str(), &w, &h);
            if (!pixels) return;
            img = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
            if (img) SDL_memcpy(img->pixels, pixels, w * h * 4);
            free(pixels);
        } else if (bg || src.rfind("asset:", 0) == 0) {
            auto file = src.rfind("asset:", 0) == 0 ? "assets/" + src.substr(6) : src;
            if (!assets.count(file)) {
                if (assets.size() >= 128) return;
                auto &stored = assets[file];
                try {
                    read(root, file, 16 * 1024 * 1024);
                    auto surface = read_cover(root / file);
                    if (surface) {
                        size_t bytes = size_t(surface->w) * surface->h * 4;
                        if (assetBytes + bytes <= 64 * 1024 * 1024) {
                            stored = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_ARGB8888);
                            assetBytes += bytes;
                        }
                        SDL_DestroySurface(surface);
                    }
                } catch (const std::exception &e) {
                    SDL_Log("Pack image: %s", e.what());
                }
            }
            img = assets[file];
        }
        if (!img) return;
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> owned(generated ? img : nullptr,
                                                                          SDL_DestroySurface);
        int left = bg ? 0 : n.left, top = bg ? 0 : n.top;
        int w = n.w - left - (bg ? 0 : n.right), h = n.h - top - (bg ? 0 : n.bottom);
        if (w <= 0 || h <= 0) return;
        float ax = float(w) / img->w, ay = float(h) / img->h;
        auto fit = bg ? n.prop("background-size", "auto") : n.prop("object-fit", "contain");
        float factor = fit == "cover"                   ? std::max(ax, ay)
                       : fit == "none" || fit == "auto" ? scale
                                                        : std::min(ax, ay);
        if (fit == "scale-down") factor = std::min(scale, factor);
        int dw = std::max(1, int(std::round(img->w * factor))),
            dh = std::max(1, int(std::round(img->h * factor)));
        if (fit == "fill") {
            dw = w;
            dh = h;
        }
        float tileW = dw, tileH = dh;
        if (bg && fit != "cover" && fit != "contain" && fit != "auto") {
            auto sizes = split(fit);
            if (!sizes.empty()) {
                tileW = precise(sizes.front(), w, -1);
                tileH = sizes.size() > 1 ? precise(sizes[1], h, -1) : -1;
                if (tileW < 0 && tileH < 0) { tileW = dw; tileH = dh; }
                else if (tileW < 0) tileW = tileH * img->w / img->h;
                else if (tileH < 0) tileH = tileW * img->h / img->w;
            }
        }
        if (tileW < 1 || tileH < 1) return;
        auto pos = split(bg ? n.prop("background-position", "0% 0%") : "center");
        auto repeat = bg ? n.prop("background-repeat", "repeat") : "no-repeat";
        // CssPainter rounds both edges of each tile. Rounding the pitch instead
        // accumulates drift down long runs of a fractional background pattern.
        auto axis = [&](int span, float pitch, float align, bool repeats, int source) {
            std::vector<float> coords(span, -1);
            float start = (span - pitch) * align;
            if (repeats) start -= pitch * std::ceil(start / pitch);
            for (int n = 0; n < (repeats ? 256 : 1) && start < span; ++n, start += pitch) {
                int first = pixel(start), end = pixel(start + pitch);
                for (int i = std::max(0, first); i < std::min(span, end); ++i)
                    coords[i] = (i - first + .5f) * source / (end - first);
            }
            return coords;
        };
        auto xs = axis(w, tileW, position(pos.empty() ? "center" : pos[0]),
                       repeat == "repeat" || repeat == "repeat-x", img->w);
        auto ys = axis(h, tileH, position(pos.size() > 1 ? pos[1] : "center"),
                       repeat == "repeat" || repeat == "repeat-y", img->h);
        auto rendering = n.prop("image-rendering", "auto");
        bool linear = rendering != "pixelated" && rendering != "crisp-edges";
        auto sample = [&](int x, int y) {
            return static_cast<Uint32 *>(
                img->pixels)[std::clamp(y, 0, img->h - 1) * img->pitch / 4 + std::clamp(x, 0, img->w - 1)];
        };
        raster(left, top, w, h, opacity, [&](int i, int j) -> Color {
            float u = xs[i], v = ys[j];
            if (u < 0 || v < 0) return 0;
            if (!linear) return sample(int(std::ceil(u)) - 1, int(std::ceil(v)) - 1);
            u -= .5f;
            v -= .5f;
            int x = int(std::floor(u)), y = int(std::floor(v));
            // Interpolate premultiplied colors so transparent texels do not darken edges.
            auto mix = [](Color a, Color b, float t) {
                float l = (a >> 24) * (1 - t), r = (b >> 24) * t;
                return l + r > 0 ? (blend(a, b, r / (l + r)) & 0xffffff) |
                                       (Color(l + r + .5f) << 24) : Color(0);
            };
            return mix(mix(sample(x, y), sample(x + 1, y), u - x),
                       mix(sample(x, y + 1), sample(x + 1, y + 1), u - x), v - y);
        });
    }
    void paint(Node &n, int x, int y, float alpha = 1, string scroll = "", bool interactive = true) {
        auto before = matrix;
        SDL_Rect saved = clip;
        auto masks = clips.size();
        auto origin = split(n.prop("transform-origin"));
        auto t = transform(n.prop("transform"), n.units, scale, n.w, n.h);
        if (!t.sx || !t.sy || n.prop("visibility") == "collapse") return;
        t.x += x + n.x;
        t.y += y + n.y;
        matrix = matrix.local(t, n.w * position(origin.empty() ? "center" : origin[0]),
                              n.h * position(origin.size() > 1 ? origin[1] : "center"));
        if (n.dragging) {
            matrix.x += r->current.x - r->origin.x;
            matrix.y += r->current.y - r->origin.y;
        }
        if (std::abs(matrix.a * matrix.d - matrix.b * matrix.c) < .000001f ||
            std::max({std::abs(matrix.a), std::abs(matrix.b), std::abs(matrix.c), std::abs(matrix.d)}) > 4096) {
            matrix = before;
            return;
        }
        auto opacity = alpha * std::clamp(n.units.resolve(n.prop("opacity"), 1, 1), 0.f, 1.f);
        auto box = matrix.bounds(0, 0, n.w, n.h);
        auto radius =
            std::clamp(length(n.prop("border-top-left-radius"), std::min(n.w, n.h)), 0, std::min(n.w, n.h) / 2);
        bool visible = n.prop("visibility") != "hidden" && opacity > 0;
        bool canHit = interactive && !n.transparent && visible && n.prop("pointer-events") != "none" &&
                      !number(n.source, "disabled");
        if (canHit && (n.hit.action || !n.hit.input.empty() || !n.hit.tab.empty())) {
            if (r->focus == int(r->hits.size())) rect(-3, -3, n.w + 6, n.h + 6, "#f3c234", radius + 3, 1);
            if (!SDL_GetRectIntersection(&box, &clip, &n.hit.target)) n.hit.target = {};
            n.hit.rect = box;
            n.hit.scroll = scroll;
            r->hits.push_back(n.hit);
        }
        auto &area = n.region;
        if (canHit && (area.payload || area.drop || n.overflow || !area.zoom.empty())) {
            if (!SDL_GetRectIntersection(&box, &clip, &area.rect)) area.rect = {};
            area.overflow = n.overflow;
            r->regions.push_back(area);
        }
        // Compose applies alpha once to the whole subtree. Preserve the backdrop
        // while painting the layer so overlapping text and backgrounds fade together.
        std::vector<Uint32> backdrop;
        int layerAlpha = pixel(255 * opacity);
        auto screenRow = [&](int y) {
            return static_cast<Uint32 *>(screen->pixels) + y * (screen->pitch / 4) + clip.x;
        };
        if (visible && opacity < 1 && !n.children.empty()) {
            SDL_Rect area{};
            if (SDL_GetRectIntersection(&clip, &box, &area)) {
                clip = area;
                size_t count = size_t(area.w) * area.h;
                if (layerPixels + count > 16 * 1024 * 1024)
                    throw std::runtime_error("Too many nested translucent layers");
                layerPixels += count;
                backdrop.resize(count);
                for (int j = 0; j < area.h; ++j)
                    std::copy_n(screenRow(area.y + j), area.w, backdrop.data() + j * area.w);
                opacity = 1;
            }
        }
        if (visible) background(n, opacity, radius);
        if (n.prop("overflow", "visible") != "visible" || !area.zoom.empty()) {
            SDL_Rect next{};
            if (!SDL_GetRectIntersection(&clip, &box, &next)) next = {};
            clip = next;
            if (radius || matrix.b || matrix.c) clips.push_back({matrix.inverse(), n.w, n.h, radius});
        }
        if (!area.zoom.empty()) {
            auto &z = r->zooms[area.zoom];
            z.w = n.w;
            z.h = n.h;
            auto v = get(r->ui.get(), area.zoom.c_str());
            if (r->pan != area.zoom) z.move(v ? float(json_object_get_double(v)) : z.min, n.w / 2.f, n.h / 2.f);
            matrix = matrix.then({z.scale, 0, 0, z.scale, z.x, z.y});
        }
        int offset = 0;
        if (n.overflow) {
            scroll = area.key;
            auto &value = r->offsets[scroll];
            offset = value = std::clamp(value, 0, n.overflow);
        }
        if (visible) {
            if (!n.text.empty() || !n.hit.input.empty()) label(n, 0, -offset, opacity);
            if (!n.src.empty()) image(n, opacity, false);
        }
        auto z = [&](const auto &node) {
            if (r->dropping && (node->hit.key == r->held || r->held.rfind(node->hit.key + "/", 0) == 0))
                return 10000.f;
            return scalar(node->prop("z-index"));
        };
        std::stable_sort(n.children.begin(), n.children.end(), [&](auto &a, auto &b) { return z(a) < z(b); });
        for (auto &c : n.children)
            paint(*c, 0, -offset, opacity, scroll, interactive && !n.transparent && opacity > 0);
        if (!backdrop.empty()) {
            for (int j = 0; j < clip.h; ++j) {
                auto row = screenRow(clip.y + j);
                for (int i = 0; i < clip.w; ++i)
                    row[i] = mix(backdrop[j * clip.w + i], row[i], layerAlpha);
            }
            layerPixels -= backdrop.size();
        }
        clips.resize(masks);
        clip = saved;
        matrix = before;
    }
    SDL_Surface *render(PackRuntime &runtime, int width, int height) override {
        r = &runtime;
        nodes = work = 0;
        styleBytes = 0;
        now = SDL_GetTicks();
        ++generation;
        matrix = {};
        clips.clear();
        painted = layerPixels = 0;
        if (width < 1 || height < 1 || width > 8192 || height > 8192) return nullptr;
        if (!screen || screen->w != width || screen->h != height) {
            SDL_DestroySurface(screen);
            screen = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
        }
        if (!screen) return nullptr;
        SDL_FillSurfaceRect(screen, nullptr, 0xff000000);
        auto spec = get(r->pack.manifest.get(), "screen");
        float best = -1;
        int w = width, h = height;
        float magnification=1;
        for (int i = 0; i < std::max(1, count(spec)); ++i) {
            auto item = count(spec) ? at(spec, i) : spec;
            int dw = number(item, "width", 538), dh = number(item, "height", 468);
            if (dw < 100 || dw > 4000) dw = 538;
            if (dh < 100 || dh > 4000) dh = 468;
            float z = std::min(float(width) / dw, float(height) / dh);
            float area = z * z * dw * dh;
            if (area > best) {
                best = area;
                bool native = field(item, "fit") == "native" ||
                              (std::abs(width - dw) <= dw * .03 && std::abs(height - dh) <= dh * .03);
                // A magnified design is laid out at its own resolution. Apply
                // one centered transform to drawing, clips and hit targets.
                // Below 2x retain subpixel layout and font hinting at display
                // density. At 2x and up the design pixel grid can be preserved.
                magnification=!native && z>=2 ? z : 1;
                scale=native?1:z/magnification;
                w = native ? width : px(dw);
                h = native ? height : std::min(height, px(dh));
            }
        }
        r->canvasScale=magnification;
        Units units;
        units.w = w / scale;
        units.h = h / scale;
        if (!loaded || std::abs(units.w - viewport.w) > .01 || std::abs(units.h - viewport.h) > .01) {
            sheet = {};
            viewport = units;
            sheet.parse(default_css, viewport);
            auto start = builtIns = sheet.rules.size();
            for (auto &[dir, css] : r->pack.stylesheets)
                sheet.parse(css, viewport, dir);
            auto byRank = [](auto &a, auto &b) { return a.rank < b.rank; };
            std::stable_sort(sheet.rules.begin(), sheet.rules.begin() + start, byRank);
            std::stable_sort(sheet.rules.begin() + start, sheet.rules.end(), byRank);
            loaded = true;
        }
        r->hits.clear();
        r->regions.clear();
        Node root;
        auto tree = append(root, "", r->pack.layout.get(), {});
        clip = {0, 0, width, height};
        if (tree) {
            style(*tree);
            SDL_FillSurfaceRect(screen, nullptr, color(tree->prop("background-color")) | 0xff000000);
            if (tree->prop("display") != "none") layout(*tree, w, h, true);
            r->scroll = std::clamp(r->scroll, 0, r->maxScroll);
            if(magnification>1)
                matrix={magnification,0,0,magnification,(width-w*magnification)*.5f,(height-h*magnification)*.5f};
            else
                matrix={1,0,0,1,float((width-w)/2),float((height-h)/2)};
            if (tree->prop("display") != "none") paint(*tree, 0, -r->scroll);
            matrix={};
            for (auto it = motion.begin(); it != motion.end();) {
                if (it->second.seen != generation)
                    it = motion.erase(it);
                else
                    ++it;
            }
            if (r->keyboard && std::none_of(r->hits.begin(), r->hits.end(),
                                            [&](auto &hit) { return hit.key == r->editing.key; }))
                r->stopEditing();
            if (r->keyboard && r->keyIndex >= 0) {
                int cell = std::max(1, std::min({width / 11, height / 9, 50}));
                int x = width / 2 - 5 * cell, y = height / 2 - 2 * cell;
                rect(x - 6, y - 2 * cell - 6, 10 * cell + 12, 8 * cell + 12, "#241a45", 6, 1);
                auto caption = [&](int left, int top, int span, string value, string color, int size) {
                    Node key;
                    key.text = value;
                    key.w = span;
                    key.h = cell;
                    key.font = std::max(4, size);
                    key.css = {{"text-align", "center"}, {"color", color}};
                    label(key, left, top, 1);
                };
                caption(x, y - 2 * cell, 10 * cell, field(r->ui.get(), r->editing.input.c_str()) + "_",
                        "#ffffff", cell * 2 / 5);
                caption(x, y - cell, 10 * cell, "Start OK    B Close    X Delete    Y Shift    L Space",
                        "#f1eefb", cell / 3);
                auto keys = controllerAlphabet(r->upper);
                for (int i = 0; i < 50; ++i) {
                    int left = x + i % 10 * cell, top = y + i / 10 * cell;
                    rect(left, top, cell - 2, cell - 2, i == r->keyIndex ? "#f3c234" : "#f1eefb", 2, 1);
                    caption(left, top, cell - 2, keys.substr(i, 1), "#241a45", cell / 2);
                }
            }
        }
        if (r->asking || !r->reason.empty()) {
            r->hits.clear();
            r->regions.clear();
            if (!dialog) dialog = std::make_unique<PixelCanvas>();
            // Keep the warning readable at small handheld resolutions. Project
            // button bounds with the same transform used to composite the panel.
            float scale = std::min({1.3f, width / 480.f, height / 400.f});
            int w = std::lround(width / scale), h = std::lround(height / scale);
            if (dialog->resize(w, h)) {
                bool es = r->spanish;
                string title = r->pack.name, message = r->reason;
                std::vector<string> actions;
                if (r->asking) {
                    title = es ? "¿Permitir que este pack cambie el juego?" : "Let this pack change the game?";
                    message = es
                        ? "«" + r->pack.name + "» quiere cambiar la memoria del juego al tocarlo, por ejemplo para equipar un objeto.\n\nUn cambio erróneo puede bloquear el juego o estropear tu partida. Antes se crea un estado guardado: Cargar estado > Antes de cambios del pack te devuelve atrás.\n\nTu respuesta se recuerda para este pack y este juego."
                        : "“" + r->pack.name + "” wants to change the game's memory when you tap it, for example to equip an item.\n\nA bad change can crash the game or spoil your save. A save state is made first: Load state > Before pack changes takes you back.\n\nYour answer is kept for this pack and game.";
                    actions = {es ? "No permitir" : "Don't allow", es ? "Permitir" : "Allow"};
                }
                SDL_ClearSurface(dialog->surface, 0, 0, 0, .5f);
                std::vector<SDL_Rect> hits;
                dialog->alert(title, message, actions, r->focus, hits, 660);
                SDL_SetSurfaceBlendMode(dialog->surface, SDL_BLENDMODE_BLEND);
                SDL_BlitSurfaceScaled(dialog->surface, nullptr, screen, nullptr, SDL_SCALEMODE_LINEAR);
                for (int i = 0; i < int(hits.size()); ++i) {
                    auto box = hits[i];
                    Hit button;
                    button.rect = button.target = {box.x*width/w, box.y*height/h, box.w*width/w, box.h*height/h};
                    button.key = i ? "allow" : "deny";
                    r->hits.push_back(button);
                }
            }
        }
        return screen;
    }
};
} // namespace
std::unique_ptr<Canvas> canvas(const Pack &pack) {
    return std::make_unique<Renderer>(pack);
}
} // namespace packs
