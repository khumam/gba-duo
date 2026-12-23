#include "ra_ui.h"
#include <png.h>
#include <algorithm>
#include <cmath>

static string scoreText(int value, bool spanish) {
    return std::to_string(value) +
           (spanish ? (value == 1 ? " pto." : " ptos.") : (value == 1 ? " pt" : " pts"));
}
string Achievement::score(bool spanish) const {
    return scoreText(points, spanish) + (!enabled && !progress.empty() ? " · " + progress : "");
}
void AchievementSet::add(Achievement a) {
    points += a.points;
    if (a.enabled) {
        ++unlocked;
        earned += a.points;
    }
    items.push_back(std::move(a));
}
string AchievementSet::summary(bool spanish) const {
    string of = spanish ? " de " : " of ";
    return std::to_string(unlocked) + of + std::to_string(items.size()) +
           (spanish ? " desbloqueados · " : " unlocked · ") + std::to_string(earned) + of +
           std::to_string(points) + (spanish ? " puntos" : " points");
}

void Badge::decode(const string &bytes) {
    png_image info{};
    info.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&info, bytes.data(), bytes.size())) return;
    if (info.width <= 1024 && info.height <= 1024) {
        info.format = PNG_FORMAT_RGBA;
        auto result = SDL_CreateSurface(info.width, info.height, SDL_PIXELFORMAT_RGBA32);
        if (result && png_image_finish_read(&info, nullptr, result->pixels, result->pitch, nullptr)) {
            SDL_DestroySurface(image);
            image = result;
        } else
            SDL_DestroySurface(result);
    }
    png_image_free(&info);
}

namespace {
constexpr unsigned ink = 0x241a45, yellow = 0xf3c234, soft = 0xb3abd3;
SDL_Texture *panel(SDL_Renderer *renderer, const RaPopup &p, int screen, bool spanish) {
    PixelCanvas c;
    if (!c.face[4]) return nullptr;
    string score = p.points ? scoreText(p.points, spanish) : "";
    int side = p.points ? c.measure(score, 11, 1) + 16 : 0;
    int left = p.badge ? 80 : 12;
    int edges = left + 16 + (side ? side + 14 : 0);
    int limit = std::clamp(screen - 32 - edges, 100, 420);
    auto title = c.wrap(p.title, 15, 2, limit, 2);
    auto detail = c.wrap(p.detail, 12, 3, limit, 3);
    // Android uses 0.1 em tracking for the popup heading at 11 dp.
    int headingWidth = c.measure(p.label, 11, 1) + int(SDL_utf8strlen(p.label.c_str()));
    int column = std::max(headingWidth, 320 - edges);
    for (auto &line : title)
        column = std::max(column, c.measure(line, 15, 2));
    for (auto &line : detail)
        column = std::max(column, c.measure(line, 12, 3));
    column = std::min(limit, column);
    int w = edges + column, lines = 16 + 20 * title.size() + 16 * detail.size();
    int h = 20 + std::max(p.badge ? 56 : 0, lines + 6);
    if (!c.resize(w, h)) return nullptr;
    c.rect(0, 0, w, h, yellow);
    c.rect(3, 3, w - 6, h - 6, ink);
    int mid = h / 2;
    if (p.badge) {
        c.rect(12, mid - 28, 56, 56, soft);
        c.rect(14, mid - 26, 52, 52, 0x3d2f6e);
        if (auto img = p.badge->image) {
            float ratio = 52.f / std::max(img->w, img->h);
            int iw = std::max(1, int(img->w * ratio)), ih = std::max(1, int(img->h * ratio));
            SDL_Rect r{40 - iw / 2, mid - ih / 2, iw, ih};
            SDL_BlitSurfaceScaled(img, nullptr, c.surface, &r, SDL_SCALEMODE_LINEAR);
        }
    }
    int y = mid - lines / 2 - 2;
    if (headingWidth <= column) {
        int x = left + 1;
        const char *end = p.label.c_str();
        while (*end) {
            auto begin = end;
            SDL_StepUTF8(&end, nullptr);
            x += c.text(x, y + 7, string(begin, end), 11, yellow, 1, 0, false) + 1;
        }
    } else {
        c.text(left, y + 7, p.label, 11, yellow, 1, column, false);
    }
    y += 18;
    for (auto &line : title) {
        c.text(left, y + 9, line, 15, 0xf1eefb, 2, column, false);
        y += 21;
    }
    for (auto &line : detail) {
        c.text(left, y + 9, line, 12, soft, 3, column, false);
        y += 16;
    }
    if (side) {
        c.rect(w - 28 - side, mid - 11, side, 21, yellow);
        c.text(w - 28 - side / 2, mid + 1, score, 11, ink, 1);
    }
    return SDL_CreateTextureFromSurface(renderer, c.surface);
}
} // namespace

void PopupQueue::draw(SDL_Renderer *renderer, Uint64 now) {
    int w, h;
    if (pending.empty() || !SDL_GetRenderOutputSize(renderer, &w, &h)) return;
    if (!started) started = now;
    Uint64 elapsed = now - started;
    if (elapsed >= pending.front().duration + 220) {
        pending.pop_front();
        SDL_DestroyTexture(texture);
        texture = nullptr;
        if (pending.empty()) {
            started = 0;
            return;
        }
        started = now;
        elapsed = 0;
    }
    auto &p = pending.front();
    bool loaded = p.badge && p.badge->image;
    if (!texture || screen != w || hasImage != loaded) {
        SDL_DestroyTexture(texture);
        texture = panel(renderer, p, w, spanish);
        screen = w;
        hasImage = loaded;
        if (!texture) return;
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    }
    float t = std::min(1.f, elapsed / 220.f);
    // Invert x for Android's cubic Bezier (0.25, 1, 0.5, 1).
    float u = t;
    for (int i = 0; i < 4; ++i)
        u -= (.75f * u + .25f * u * u * u - t) / (.75f + .75f * u * u);
    float ease = 1.f - (1.f - u) * (1.f - u) * (1.f - u);
    float alpha = elapsed > p.duration ? 1.f - (elapsed - p.duration) / 220.f : ease;
    SDL_SetTextureAlphaMod(texture, Uint8(255 * alpha));
    float scale = std::min(1.f, (w - 16.f) / texture->w);
    SDL_FRect dst{w - 16.f - texture->w * scale, 16.f - 24.f * (1 - ease), texture->w * scale,
                  texture->h * scale};
    SDL_RenderTexture(renderer, texture, nullptr, &dst);
}
