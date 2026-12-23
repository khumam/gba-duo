#include "pack_effects.h"
namespace packs::css {
Color blend(Color a, Color b, float t) {
    Uint32 out = 0;
    t = std::clamp(t, 0.f, 1.f);
    for (int i = 0; i < 32; i += 8)
        out |= Uint32(((a >> i) & 255) * (1 - t) + ((b >> i) & 255) * t + .5f) << i;
    return out;
}
float position(const string &s) {
    if (s == "left" || s == "top") return 0;
    if (s == "right" || s == "bottom") return 1;
    return s.empty() || s == "center" ? .5f : scalar(s) / 100;
}
Transform transform(const string &v, Units u, float scale, float w, float h) {
    Transform t;
    for (auto &token : split(v)) {
        auto open = token.find('(');
        if (open == string::npos || token.back() != ')') continue;
        auto fn = token.substr(0, open), args = token.substr(open + 1, token.size() - open - 2);
        auto values = split(args, args.find(',') == string::npos ? ' ' : ',');
        if (values.empty()) continue;
        if (fn == "rotate") {
            t.degrees += scalar(args) * (args.find("rad") != string::npos    ? 57.29578f
                                         : args.find("turn") != string::npos ? 360.f
                                                                             : 1.f);
        } else if (fn == "scale" || fn == "scaleX" || fn == "scaleY") {
            if (fn != "scaleY") t.sx *= scalar(values.front(), 1);
            if (fn != "scaleX") t.sy *= scalar(values.back(), 1);
        } else if (fn == "translate" || fn == "translateX" || fn == "translateY") {
            if (fn != "translateY") t.x += u.resolve(values.front(), w / scale) * scale;
            if (fn == "translateY" || values.size() > 1) t.y += u.resolve(values.back(), h / scale) * scale;
        }
    }
    t.sx = std::clamp(t.sx, -100.f, 100.f);
    t.sy = std::clamp(t.sy, -100.f, 100.f);
    return t;
}
Matrix Matrix::local(Transform t, float cx, float cy) const {
    float rad = t.degrees * .01745329252f, cs = std::cos(rad), sn = std::sin(rad);
    Matrix m{cs * t.sx, sn * t.sx, -sn * t.sy, cs * t.sy};
    auto o = m.point(cx, cy);
    m.x = cx - o.x + t.x;
    m.y = cy - o.y + t.y;
    return then(m);
}
SDL_Rect Matrix::bounds(int left, int top, int w, int h) const {
    auto p = point(left, top);
    float l = p.x, r = p.x, t = p.y, bottom = p.y;
    for (auto q : {point(left + w, top), point(left, top + h), point(left + w, top + h)}) {
        l = std::min(l, q.x);
        r = std::max(r, q.x);
        t = std::min(t, q.y);
        bottom = std::max(bottom, q.y);
    }
    auto bound = [](float x) { return int(std::round(std::clamp(x, -10000000.f, 10000000.f))); };
    return {bound(l), bound(t), bound(r) - bound(l), bound(bottom) - bound(t)};
}
static float ease(string fn, float progress) {
    if (fn == "linear") return progress;
    float x1 = .25f, y1 = .1f, x2 = .25f, y2 = 1;
    if (fn == "ease-in") {
        x1 = .42f;
        y1 = 0;
        x2 = 1;
    } else if (fn == "ease-out") {
        x1 = y1 = 0;
        x2 = .58f;
    } else if (fn == "ease-in-out") {
        x1 = .42f;
        y1 = 0;
        x2 = .58f;
    } else if (fn.rfind("cubic-bezier(", 0) == 0) {
        auto p = split(fn.substr(13), ',');
        if (p.size() == 4) {
            x1 = scalar(p[0]);
            y1 = scalar(p[1]);
            x2 = scalar(p[2]);
            y2 = scalar(p[3]);
        }
    }
    auto curve = [](float a, float b, float t) {
        float u = 1 - t;
        return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
    };
    float l = 0, r = 1;
    for (int i = 0; i < 12; ++i) {
        float m = (l + r) * .5f;
        if (curve(x1, x2, m) < progress)
            l = m;
        else
            r = m;
    }
    return std::clamp(curve(y1, y2, (l + r) * .5f), 0.f, 1.f);
}
static string interpolate(string key, string a, string b, float t, const Units &u) {
    auto lerp = [&](float x, float y) { return std::to_string(x + (y - x) * t); };
    if (key == "color" || key == "background-color") {
        char hex[12];
        Color c = blend(color(a), color(b), t);
        SDL_snprintf(hex, sizeof hex, "#%08x", Uint32(c << 8) | (c >> 24));
        return hex;
    }
    if (key == "transform") {
        auto m = transform(a, u, 1, u.w, u.h), n = transform(b, u, 1, u.w, u.h);
        return "translate(" + lerp(m.x, n.x) + "px," + lerp(m.y, n.y) + "px) rotate(" +
               lerp(m.degrees, n.degrees) + "deg) scale(" + lerp(m.sx, n.sx) + "," + lerp(m.sy, n.sy) + ")";
    }
    float percent = key == "opacity" ? 1 : key == "width" ? u.w : u.h;
    return lerp(u.resolve(a, percent), u.resolve(b, percent));
}
bool Motion::apply(Style &style, const Units &u, Uint64 now) {
    bool moving = false;
    for (auto &v : split(style.at("transition"), ',')) {
        float duration = -1, delay = 0;
        string fn = "ease", property = "all";
        for (auto &tok : split(v)) {
            if (tok.back() == 's' && (SDL_isdigit(tok.front()) || tok.front() == '.')) {
                float ms = scalar(tok) * (tok.find("ms") != string::npos ? 1 : 1000);
                if (duration < 0)
                    duration = ms;
                else
                    delay = ms;
            } else if (tok == "linear" || tok.rfind("ease", 0) == 0 || tok.rfind("cubic-bezier(", 0) == 0)
                fn = tok;
            else
                property = tok;
        }
        if (duration <= 0) continue;
        for (string k : {"color", "background-color", "opacity", "transform", "width", "height"}) {
            if (k != property && property != "all") continue;
            if (!style.count(k) && (k == "width" || k == "height")) continue;
            string next = style.count(k)     ? style[k]
                          : k == "opacity"   ? "1"
                          : k == "color"     ? "white"
                          : k == "transform" ? "none"
                                             : "transparent";
            if (!target.count(k)) {
                shown[k] = target[k] = next;
                continue;
            }
            if (target[k] != next) {
                from[k] = shown[k];
                target[k] = next;
                start[k] = now;
            }
            if (!start.count(k)) continue;
            float p = (float(now - start[k]) - delay) / duration;
            if (p >= 1) {
                start.erase(k);
                shown[k] = next;
                continue;
            }
            moving = true;
            style[k] = shown[k] = interpolate(k, from[k], next, ease(fn, std::max(0.f, p)), u);
        }
    }
    return moving;
}
Gradient::Gradient(const string &v, int w, int h) {
    if (v.rfind("linear-gradient(", 0) != 0 || v.back() != ')') return;
    auto parts = split(v.substr(16, v.size() - 17), ',');
    if (parts.size() < 2) return;
    float degrees = 180;
    auto dir = parts[0];
    if (dir.rfind("to ", 0) == 0 || dir.find("deg") != string::npos) {
        degrees = dir == "to right"    ? 90
                  : dir == "to left"   ? 270
                  : dir == "to top"    ? 0
                  : dir == "to bottom" ? 180
                                       : scalar(dir);
        parts.erase(parts.begin());
    }
    dx = std::sin(degrees * .01745329252f);
    dy = -std::cos(degrees * .01745329252f);
    float extent = std::max(.001f, std::abs(dx * w) + std::abs(dy * h));
    dx /= extent;
    dy /= extent;
    if (parts.size() < 2 || parts.size() > 64) return;
    for (size_t i = 0; i < parts.size(); ++i) {
        auto p = split(parts[i]);
        if (p.empty()) continue;
        float offset = p.size() > 1 ? scalar(p.back()) / (p.back().back() == '%' ? 100.f : extent)
                                    : float(i) / (parts.size() - 1);
        stops.emplace_back(offset, color(p.front()));
    }
}
Color Gradient::sample(int x, int y) const {
    if (stops.empty()) return 0;
    float p = .5f + dx * x + dy * y;
    auto last = stops.front();
    if (p <= last.first) return last.second;
    for (size_t i = 1; i < stops.size(); ++i) {
        auto next = stops[i];
        if (p <= next.first)
            return blend(last.second, next.second, (p - last.first) / (next.first - last.first));
        last = next;
    }
    return last.second;
}
} // namespace packs::css
