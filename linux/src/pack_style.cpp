#include "pack_style.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
namespace packs::css {
string trim(string s) {
    size_t a = s.find_first_not_of(" \r\t\n");
    return a == string::npos ? "" : s.substr(a, s.find_last_not_of(" \r\t\n") - a + 1);
}
string unquote(string v) {
    v = trim(v);
    if (v.size() > 1 && (v[0] == '"' || v[0] == '\'') && v.back() == v[0]) return v.substr(1, v.size() - 2);
    return v;
}
// Split only outside function arguments and quoted strings.
std::vector<string> split(const string &s, char sep) {
    std::vector<string> out;
    size_t start = 0;
    int depth = 0;
    char quote = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        char c = s[i];
        if (i == s.size() || (!quote && !depth && (c == sep || (sep == ' ' && SDL_isspace(c))))) {
            auto value = trim(s.substr(start, i - start));
            if (!value.empty()) out.push_back(value);
            start = i + 1;
        } else if (quote) {
            if (c == quote && s[i - 1] != '\\') quote = 0;
        } else if (c == '"' || c == '\'')
            quote = c;
        else if (c == '(')
            ++depth;
        else if (c == ')' && depth)
            --depth;
    }
    return out;
}
float scalar(const string &s, float fallback) {
    char *end;
    float n = std::strtof(s.c_str(), &end);
    return end == s.c_str() || !std::isfinite(n) ? fallback : std::clamp(n, -8000.f, 8000.f);
}
namespace {
struct Math {
    const Units &u;
    const char *p;
    float percent;
    bool valid = true;
    void space() {
        while (SDL_isspace(*p))
            ++p;
    }
    bool eat(char c) {
        space();
        if (*p != c) return false;
        ++p;
        return true;
    }
    float atom(int depth) {
        space();
        if (depth > 24) {
            valid = false;
            return 0;
        }
        if (SDL_isalpha(*p) || *p == '(') {
            const char *start = p;
            while (SDL_isalpha(*p))
                ++p;
            string fn(start, p);
            if (!eat('(')) {
                valid = false;
                return 0;
            }
            float v = expr(depth + 1);
            if (fn == "clamp") {
                if (!eat(',')) valid = false;
                auto ideal = expr(depth + 1);
                if (!eat(',')) valid = false;
                v = std::max(v, std::min(ideal, expr(depth + 1)));
            } else if (fn == "min" || fn == "max") {
                while (valid && eat(',')) {
                    auto b = expr(depth + 1);
                    v = fn == "min" ? std::min(v, b) : std::max(v, b);
                }
            } else if (fn != "" && fn != "calc")
                valid = false;
            if (!eat(')')) valid = false;
            return v;
        }
        char *end;
        float v = std::strtof(p, &end);
        if (end == p || !std::isfinite(v)) {
            valid = false;
            return 0;
        }
        p = end;
        if (*p == '%') {
            ++p;
            return v * percent / 100;
        }
        const char *start = p;
        while (SDL_isalpha(*p))
            ++p;
        string unit(start, p);
        if (unit == "em") return v * u.em;
        if (unit == "rem") return v * u.rem;
        if (unit == "vw") return v * u.w / 100;
        if (unit == "vh") return v * u.h / 100;
        if (unit == "vmin") return v * std::min(u.w, u.h) / 100;
        if (unit == "vmax") return v * std::max(u.w, u.h) / 100;
        if (unit != "" && unit != "px") valid = false;
        return v;
    }
    float term(int d) {
        float a = atom(d);
        while (valid) {
            if (eat('*'))
                a *= atom(d);
            else if (eat('/')) {
                float b = atom(d);
                if (!b)
                    valid = false;
                else
                    a /= b;
            } else
                break;
        }
        return a;
    }
    float expr(int d) {
        float a = term(d);
        while (valid) {
            if (eat('+'))
                a += term(d);
            else if (eat('-'))
                a -= term(d);
            else
                break;
        }
        return a;
    }
};
} // namespace
float Units::resolve(const string &s, float percent, float fallback) const {
    if (s.empty() || s.size() > 4096) return fallback;
    Math m{*this, s.c_str(), percent};
    auto n = m.expr(0);
    return m.valid && !*m.p && std::isfinite(n) ? std::clamp(n, -32768.f, 32768.f) : fallback;
}
Color color(string v, Color fallback) {
    static const std::map<string, Color> names = {
        {"black", 0xFF000000},      {"white", 0xFFFFFFFF},     {"red", 0xFFFF0000},
        {"green", 0xFF008000},      {"lime", 0xFF00FF00},      {"blue", 0xFF0000FF},
        {"yellow", 0xFFFFFF00},     {"cyan", 0xFF00FFFF},      {"aqua", 0xFF00FFFF},
        {"magenta", 0xFFFF00FF},    {"fuchsia", 0xFFFF00FF},   {"gray", 0xFF808080},
        {"grey", 0xFF808080},       {"silver", 0xFFC0C0C0},    {"maroon", 0xFF800000},
        {"olive", 0xFF808000},      {"navy", 0xFF000080},      {"purple", 0xFF800080},
        {"teal", 0xFF008080},       {"orange", 0xFFFFA500},    {"pink", 0xFFFFC0CB},
        {"brown", 0xFFA52A2A},      {"gold", 0xFFFFD700},      {"indigo", 0xFF4B0082},
        {"violet", 0xFFEE82EE},     {"crimson", 0xFFDC143C},   {"coral", 0xFFFF7F50},
        {"salmon", 0xFFFA8072},     {"tomato", 0xFFFF6347},    {"khaki", 0xFFF0E68C},
        {"darkgray", 0xFFA9A9A9},   {"darkgrey", 0xFFA9A9A9},  {"lightgray", 0xFFD3D3D3},
        {"lightgrey", 0xFFD3D3D3},  {"dimgray", 0xFF696969},   {"dimgrey", 0xFF696969},
        {"darkred", 0xFF8B0000},    {"darkgreen", 0xFF006400}, {"darkblue", 0xFF00008B},
        {"skyblue", 0xFF87CEEB},    {"steelblue", 0xFF4682B4}, {"royalblue", 0xFF4169E1},
        {"limegreen", 0xFF32CD32},  {"seagreen", 0xFF2E8B57},  {"forestgreen", 0xFF228B22},
        {"orangered", 0xFFFF4500},  {"hotpink", 0xFFFF69B4},   {"deeppink", 0xFFFF1493},
        {"turquoise", 0xFF40E0D0},  {"tan", 0xFFD2B48C},       {"beige", 0xFFF5F5DC},
        {"ivory", 0xFFFFFFF0},      {"lavender", 0xFFE6E6FA},  {"plum", 0xFFDDA0DD},
        {"orchid", 0xFFDA70D6},     {"chocolate", 0xFFD2691E}, {"firebrick", 0xFFB22222},
        {"slategray", 0xFF708090},  {"slategrey", 0xFF708090}, {"midnightblue", 0xFF191970},
        {"transparent", 0x00000000}};
    if (v.empty()) return fallback;
    for (char &c : v)
        c = SDL_tolower((unsigned char)c);
    if (v[0] == '#') {
        if (v.size() == 4 || v.size() == 5) {
            string expanded = "#";
            for (size_t i = 1; i < v.size(); i++)
                expanded += string(2, v[i]);
            v = expanded;
        }
        if ((v.size() != 7 && v.size() != 9) || v.find_first_not_of("0123456789abcdef", 1) != string::npos)
            return fallback;
        auto c = Uint32(strtoul(v.c_str() + 1, nullptr, 16));
        return v.size() == 9 ? (c >> 8) | (c << 24) : 0xff000000 | c;
    }
    auto it = names.find(v);
    if (it != names.end()) return it->second;
    if ((v.rfind("rgb", 0) != 0 && v.rfind("hsl", 0) != 0) || v.back() != ')') return fallback;
    auto start = v.find('(');
    if (start == string::npos) return fallback;
    auto args = v.substr(start + 1, v.size() - start - 2);
    for (auto &c : args)
        if (c == ',' || c == '/') c = ' ';
    auto a = split(args);
    if (a.size() != 3 && a.size() != 4) return fallback;
    auto unit = [&](int i, float max) { return scalar(a[i]) / (a[i].back() == '%' ? 100.f : max); };
    auto byte = [](float n) { return Uint32(std::round(std::clamp(n, 0.f, 1.f) * 255)); };
    Color c = a.size() == 4 ? byte(unit(3, 1)) : 255;
    if (v[0] == 'r')
        for (int i = 0; i < 3; ++i)
            c = c * 256 + byte(unit(i, 255));
    else {
        float h = scalar(a[0]), s = unit(1, 1), l = unit(2, 1);
        for (int offset : {0, 8, 4}) {
            float k = std::fmod(offset + h / 30 + 276, 12.f);
            c = c * 256 + byte(l - s * std::min(l, 1 - l) * std::clamp(std::min(k - 3, 9 - k), -1.f, 1.f));
        }
    }
    return c;
}
bool nth(string expr, int i) {
    expr.erase(std::remove(expr.begin(), expr.end(), ' '), expr.end());
    if (expr == "even") return !(i % 2);
    if (expr == "odd") return i % 2;
    size_t n = expr.find('n');
    if (n == string::npos) return i == scalar(expr);
    int a = n == 0 || expr.substr(0, n) == "+" ? 1 : expr.substr(0, n) == "-" ? -1 : int(scalar(expr));
    int b = int(scalar(expr.substr(n + 1)));
    return a ? (i - b) % a == 0 && (i - b) / a >= 0 : i == b;
}
static float feature(string s, const Units &u) {
    s = trim(s);
    if (s == "width") return u.w;
    if (s == "height") return u.h;
    if (s == "aspect-ratio") return u.w / u.h;
    if (s.find('%') != string::npos) return -1;
    return u.resolve(s, 0, -1);
}
static bool condition(string s, const Units &u) {
    if (s == "all" || s == "screen") return true;
    if (s.size() < 3 || s.front() != '(' || s.back() != ')') return false;
    s = trim(s.substr(1, s.size() - 2));
    auto colon = s.find(':');
    if (colon != string::npos) {
        auto key = trim(s.substr(0, colon)), value = trim(s.substr(colon + 1));
        if (key == "orientation") return value == (u.w > u.h ? "landscape" : "portrait");
        bool min = key.rfind("min-", 0) == 0, max = key.rfind("max-", 0) == 0;
        auto a = feature(key.substr(min || max ? 4 : 0), u), b = feature(value, u);
        return a >= 0 && b >= 0 && (min ? a >= b : max ? a <= b : a == b);
    }
    size_t op = s.find_first_of("<>=");
    if (op == string::npos) return false;
    auto a = feature(s.substr(0, op), u);
    while (op != string::npos) {
        char sign = s[op++];
        bool equal = s[op] == '=' || sign == '=';
        if (s[op] == '=') ++op;
        auto next = s.find_first_of("<>=", op);
        float b = feature(s.substr(op, next - op), u);
        if (a < 0 || b < 0 || !(equal && a == b) && !(sign == '>' && a > b) && !(sign == '<' && a < b))
            return false;
        a = b;
        op = next;
    }
    return true;
}
bool media(const string &query, const Units &u) {
    for (auto &list : split(query, ',')) {
        bool match = true, neg = false;
        for (auto &s : split(list)) {
            if (s == "not")
                neg = true;
            else if (s != "only" && s != "and")
                match &= condition(s, u);
        }
        if (match != neg) return true;
    }
    return false;
}
string assetUrl(const string &v) {
    auto a = v.find("url(");
    if (a == string::npos) return {};
    auto b = v.find(')', a + 4);
    if (b == string::npos) return {};
    return unquote(v.substr(a + 4, b - a - 4));
}
Declarations declarations(const string &body) {
    Declarations out;
    for (auto &entry : split(body, ';')) {
        auto colon = entry.find(':');
        if (colon == string::npos) continue;
        auto key = trim(entry.substr(0, colon)), v = trim(entry.substr(colon + 1));
        if (auto i = v.find("!important"); i != string::npos) v = trim(v.substr(0, i));
        if (!key.empty() && !v.empty() && v.size() <= 4096) out.emplace_back(key, v);
    }
    return out;
}
void Sheet::parse(const string &css, const Units &u, const fs::path &base, int depth) {
    if (depth > 12) throw std::runtime_error("CSS nesting too deep");
    string clean;
    for (size_t i = 0; i < css.size();) {
        if (css.compare(i, 2, "/*"))
            clean += css[i++];
        else {
            i = css.find("*/", i + 2);
            if (i == string::npos) break;
            i += 2;
        }
    }
    for (size_t pos = 0; pos < clean.size();) {
        auto a = clean.find('{', pos);
        if (a == string::npos) break;
        string head = trim(clean.substr(pos, a - pos));
        int level = 1;
        pos = a + 1;
        while (pos < clean.size() && level) {
            char c = clean[pos++];
            level += (c == '{') - (c == '}');
        }
        if (level) break;
        auto body = clean.substr(a + 1, pos - a - 2);
        if (head.rfind("@media", 0) == 0) {
            if (media(head.substr(6), u)) parse(body, u, base, depth + 1);
            continue;
        }
        auto props = std::make_shared<Declarations>(declarations(body));
        for (auto &[key, v] : *props) {
            auto file = assetUrl(v);
            if (!file.empty() && !base.empty() && file.rfind("asset:", 0) != 0) {
                auto path = (base / file).lexically_normal();
                v.replace(v.find(file, v.find("url(") + 4), file.size(), path.string());
            }
        }
        if (head == "@font-face") {
            Style face;
            for (auto &[k, v] : *props)
                face[k] = v;
            string family = unquote(face["font-family"]);
            auto file = assetUrl(face["src"]);
            if (!file.empty() && !family.empty() && fonts.size() < 128)
                fonts.push_back({family, file,
                                 face["font-weight"] == "bold" ? 700 : int(scalar(face["font-weight"], 400)),
                                 face["font-style"] == "italic" || face["font-style"] == "oblique"});
            continue;
        }
        if (head.empty() || head[0] == '@') continue;
        for (auto &sel : split(head, ',')) {
            if (rules.size() >= 2048) throw std::runtime_error("Too many CSS rules");
            string spaced;
            int nesting = 0, score = 0;
            for (char c : sel) {
                nesting += (c == '(') - (c == ')');
                if (c == '>')
                    spaced += " > ";
                else if (!nesting || c != ' ')
                    spaced += c;
                if (c == '#') score += 10000;
                if (c == '.' || c == ':') score += 100;
            }
            auto parts = split(spaced);
            if (parts.empty() || parts.size() > 64 || sel.size() > 1024) continue;
            for (auto &p : parts)
                if (SDL_isalpha(p[0])) ++score;
            rules.push_back({std::move(parts), props, score});
        }
    }
}

// Expand shorthands in declaration order, after var() substitution.
void set(Style &s, const string &key, const string &v) {
    if (v.empty()) return;
    s[key] = v;
    if (key.rfind("--", 0) == 0) return;
    auto a = split(v);
    if (a.empty()) return;
    const char *sides[] = {"top", "right", "bottom", "left"};
    const char *corners[] = {"top-left", "top-right", "bottom-right", "bottom-left"};
    if (key == "margin" || key == "padding" || key == "inset" || key == "border-radius" ||
        key == "border-width" || key == "border-color" || key == "border-style") {
        for (int i = 0; i < 4; ++i) {
            auto val = a[i < int(a.size()) ? i : i == 3 && a.size() > 1 ? 1 : 0];
            if (key == "inset")
                s[sides[i]] = val;
            else if (key == "border-radius")
                s[string("border-") + corners[i] + "-radius"] = val;
            else if (key.rfind("border-", 0) == 0)
                s[string("border-") + sides[i] + key.substr(6)] = val;
            else
                s[key + "-" + sides[i]] = val;
        }
    } else if (key == "border" || key == "border-left" || key == "border-right" || key == "border-top" ||
               key == "border-bottom") {
        string width = "3px", style = "none", ink = "currentcolor";
        for (auto &part : a) {
            if (part == "solid" || part == "none" || part == "dashed" || part == "dotted" || part == "hidden")
                style = part;
            else if (part == "thin" || part == "medium" || part == "thick" || SDL_isdigit(part[0]) ||
                     part.rfind("calc(", 0) == 0)
                width = part;
            else
                ink = part;
        }
        for (auto side : sides) {
            auto k = string("border-") + side;
            if (key == "border" || key == k) {
                s[k + "-width"] = width;
                s[k + "-style"] = style;
                s[k + "-color"] = ink;
            }
        }
    } else if (key == "gap") {
        s["row-gap"] = a.front();
        s["column-gap"] = a.back();
    } else if (key == "place-items" || key == "place-self") {
        s["align" + key.substr(5)] = a.front();
        s["justify" + key.substr(5)] = a.back();
    } else if (key == "flex-flow") {
        for (auto &part : a)
            s[part.find("wrap") != string::npos ? "flex-wrap" : "flex-direction"] = part;
    } else if (key == "flex") {
        // As in Android Properties.flex, the second token may be a length
        // rather than a shrink factor. A lone length is the basis.
        bool none = v == "none";
        string basis = none || v == "auto" ? "auto" : "0%";
        size_t factors = 0;
        if (!none && v != "auto") {
            for (auto &token : a) {
                char *end = nullptr;
                float value = std::strtof(token.c_str(), &end);
                if (end != token.c_str() && !*end && factors < 2) {
                    if (!std::isfinite(value) || value < 0) return;
                    ++factors;
                } else {
                    if (&token != &a.back()) return;
                    basis = token;
                }
            }
        }
        s["flex-grow"] = none ? "0" : factors ? a[0] : "1";
        s["flex-shrink"] = none ? "0" : factors > 1 ? a[1] : "1";
        s["flex-basis"] = basis;
    } else if (key == "background") {
        s.erase("background-image");
        for (auto &part : a) {
            if (part.rfind("url(", 0) == 0 || part.rfind("linear-gradient(", 0) == 0)
                s["background-image"] = part;
            else if (part == "no-repeat" || part == "repeat")
                s["background-repeat"] = part;
            else if (part == "contain" || part == "cover")
                s["background-size"] = part;
            else if (part == "center" || part == "left" || part == "right")
                s["background-position"] = part;
            else if (part != "/")
                s["background-color"] = part;
        }
    }
}
} // namespace packs::css
