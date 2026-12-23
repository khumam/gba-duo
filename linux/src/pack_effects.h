#pragma once
#include "pack_style.h"
#include <algorithm>
#include <cmath>
namespace packs::css {
struct Transform {
    float x = 0, y = 0, sx = 1, sy = 1, degrees = 0;
};
Transform transform(const string &value, Units units, float scale, float w, float h);
float position(const string &s);
struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
    SDL_FPoint point(float u, float v) const { return {a * u + c * v + x, b * u + d * v + y}; }
    Matrix then(Matrix m) const {
        auto t = point(m.x, m.y);
        return {a * m.a + c * m.b, b * m.a + d * m.b, a * m.c + c * m.d, b * m.c + d * m.d, t.x, t.y};
    }
    Matrix inverse() const {
        float det = a * d - b * c;
        return {d / det, -b / det, -c / det, a / det, (c * y - d * x) / det, (b * x - a * y) / det};
    }
    Matrix local(Transform t, float cx, float cy) const;
    SDL_Rect bounds(int left, int top, int w, int h) const;
};
struct Motion {
    Style target, from, shown;
    std::map<string, Uint64> start;
    Uint64 seen = 0;
    bool apply(Style &style, const Units &units, Uint64 now);
};
struct Gradient {
    std::vector<std::pair<float, Color>> stops;
    float dx = 0, dy = 1;
    Gradient(const string &value, int w, int h);
    Color sample(int x, int y) const;
};
Color blend(Color a, Color b, float t);
} // namespace packs::css
