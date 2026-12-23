#include "pixels.h"
#include <algorithm>
#include <cmath>
PixelCanvas::PixelCanvas() {
    if (FT_Init_FreeType(&ft)) return;
    const char *files[] = {"silkscreen.ttf", "silkscreen_bold.ttf", "plex_mono_semibold.ttf", "plex_mono.ttf",
                           "plex_mono_medium.ttf", "Roboto-Regular.ttf", "Roboto-Bold.ttf"};
    for (int i = 0; i < 7; ++i) {
        auto file = fs::path(SDL_GetBasePath()) / "fonts" / files[i];
        if (FT_New_Face(ft, file.c_str(), 0, &face[i])) return;
    }
}

PixelCanvas::~PixelCanvas() {
    for (auto f : face)
        if (f) FT_Done_Face(f);
    if (ft) FT_Done_FreeType(ft);
    SDL_DestroySurface(surface);
}

void PixelCanvas::rect(int x, int y, int w, int h, unsigned color) {
    SDL_Rect bounds{x, y, w, h};
    SDL_FillSurfaceRect(surface, &bounds, 0xff000000 | color);
}

void PixelCanvas::box(int x, int y, int w, int h, unsigned color, int border) {
    rect(x, y, w, h, 0x241a45);
    rect(x + border, y + border, w - 2 * border, h - 2 * border, color);
}

// Roboto's layout uses whole-pixel advances derived from unhinted outlines.
// Use the same advances for measurement, ellipsis and painting.
static int advancePx(FT_Face face, int font) {
    return font>=5 ? int(std::round(face->glyph->linearHoriAdvance / 65536.f))
                   : int(face->glyph->advance.x >> 6);
}

int PixelCanvas::measure(const string &value, int size, int font) {
    auto f = face[font];
    FT_Set_Pixel_Sizes(f, 0, size);
    int length = 0;
    const char *p = value.c_str();
    while (*p) {
        if (!FT_Load_Char(f, SDL_StepUTF8(&p, nullptr), FT_LOAD_DEFAULT)) length += advancePx(f,font);
    }
    return length;
}

// Draw only on input or resize. Rasterize at the library's logical resolution.
float PixelCanvas::trackedWidth(const string &value, int size, int font, float emSpacing) {
    return measure(value, size, font) + size * emSpacing * SDL_utf8strlen(value.c_str());
}

int PixelCanvas::text(float origin, int y, string value, int size, unsigned color, int font, int maxWidth,
                      bool center, float emSpacing, float designSize, float scale) {
    auto f = face[font];
    if (designSize>0) FT_Set_Char_Size(f,0,std::lround(designSize*64),72,72);
    else FT_Set_Pixel_Sizes(f, 0, size);
    struct Glyph { Uint32 code; float width; };
    std::vector<Glyph> glyphs;
    const float tracking=size*emSpacing;
    float length = 0;
    const char *p = value.c_str();
    while (*p) {
        Uint32 c = SDL_StepUTF8(&p, nullptr);
        if (FT_Load_Char(f, c, FT_LOAD_DEFAULT)) continue;
        float advance = advancePx(f,font)+tracking;
        if (maxWidth && length + advance > maxWidth) {
            bool single = FT_Get_Char_Index(f, 0x2026) != 0;
            Uint32 dot = single ? 0x2026 : '.';
            int count = single ? 1 : 3;
            FT_Load_Char(f, dot, FT_LOAD_DEFAULT);
            float ellipsis = count * (advancePx(f,font) + tracking);
            while (!glyphs.empty() && length + ellipsis > maxWidth) {
                length -= glyphs.back().width;
                glyphs.pop_back();
            }
            if (ellipsis <= maxWidth) {
                glyphs.insert(glyphs.end(), count, Glyph{dot,ellipsis/count});
                length += ellipsis;
            }
            break;
        }
        length += advance;
        glyphs.push_back({c,advance});
    }
    // CartridgeView wraps at its layout size. Only transform the glyphs
    // after measuring, so neighbours preserve the focused label's line breaks.
    if (scale!=1) {
        FT_Matrix matrix{int(scale*65536),0,0,int(scale*65536)};
        FT_Set_Transform(f,&matrix,nullptr);
    }
    float pen=origin + tracking*.5f;
    if (center) pen -= int(length*scale) / 2;
    y += std::lround(((f->size->metrics.ascender + f->size->metrics.descender) >> 7)*scale);
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(surface, &clip);
    int flags=font>=5 ? FT_LOAD_NO_HINTING : designSize>0 && font==1 ? FT_LOAD_TARGET_LIGHT : FT_LOAD_DEFAULT;
    for (auto glyph : glyphs) {
        if (FT_Load_Char(f, glyph.code, FT_LOAD_RENDER | flags)) continue;
        auto g = f->glyph;
        int x=int(std::round(pen));
        for (int j = 0; j < int(g->bitmap.rows); ++j) {
            int py = y - g->bitmap_top + j;
            if (py < clip.y || py >= clip.y + clip.h) continue;
            auto row = reinterpret_cast<Uint32 *>(static_cast<char *>(surface->pixels) + py * surface->pitch);
            for (int i = 0; i < int(g->bitmap.width); ++i) {
                int px = x + g->bitmap_left + i;
                if (px < clip.x || px >= clip.x + clip.w) continue;
                unsigned a = g->bitmap.buffer[j * g->bitmap.pitch + i];
                if (!a) continue;
                // Skia increases coverage of light strokes on a dark panel.
                if (designSize>0 || (font>=2 && size<=15) || font>=5) {
                    unsigned correction=a*(255-a)/510;
                    bool light=(font==2 || font>=5) && (color&255)>160 && ((color>>16)&255)>160;
                    a=light && size<20 ? a+correction : a-correction;
                }
                // Keep the player meter translucent even inside a glyph's bounds.
                unsigned behind=(row[px]>>24)*(255-a)/255;
                unsigned rgb=(a+behind)<<24;
                for (int k : {0, 8, 16})
                    rgb |= ((((color >> k) & 255) * a + ((row[px] >> k) & 255) * behind) / (a+behind)) << k;
                row[px] = rgb;
            }
        }
        pen += glyph.width*scale;
    }
    if (scale!=1) FT_Set_Transform(f,nullptr,nullptr);
    return int(std::ceil(length*scale));
}

bool PixelCanvas::resize(int width, int height) {
    if (!face[4]) return false;
    if (surface && surface->w == width && surface->h == height) return true;
    SDL_DestroySurface(surface);
    surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
    return surface != nullptr;
}

std::vector<string> PixelCanvas::wrap(const string &value, int size, int font, int maxWidth, int maxLines) {
    std::vector<string> lines;
    string line;
    const char *p = value.c_str();
    while (*p) {
        const char *start = p;
        auto cp = SDL_StepUTF8(&p, nullptr);
        if (cp == '\n') {
            lines.push_back(line);
            line.clear();
        } else {
            line.append(start, p - start);
            if (measure(line, size, font) > maxWidth) {
                auto split = line.rfind(' ');
                bool word = split != string::npos && split > 0;
                if (!word) split = line.size() - (p - start);
                if (!split) continue;
                lines.push_back(line.substr(0, split));
                line.erase(0, split + (word ? 1 : 0));
            }
        }
        if (int(lines.size()) == maxLines) {
            if (*p || !line.empty()) lines.back() += "...";
            return lines;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// PixelMenuDialog measures all rows before limiting the ScrollView. Keep hit
// boxes in item order even when the first or last row is partially clipped.
SDL_Rect PixelCanvas::picker(int x, const string &title, const std::vector<string> &labels,
                            int selected, std::vector<SDL_Rect> &hits) {
    auto heading = wrap(title, 15, 1, 310, 3);
    int top = 24 + 20 * int(heading.size());
    int limit = std::max(52, surface->h * 8 / 10 - 75);
    std::vector<std::vector<string>> lines;
    int total = 0, offset = 0;
    hits.clear();
    for (auto &label : labels) {
        lines.push_back(wrap(label, 15, 2, 315, 5));
        int h = 26 + 20 * int(lines.back().size());
        hits.push_back({x + 16, total + 6, 343, h});
        total += 6 + h;
        if (int(hits.size()) == selected + 1) offset = std::max(0, total - limit);
    }
    int visible = std::min(total, limit), h = top + visible + 21;
    int y = (surface->h - h) / 2;
    rect(x, y, 380, h, 0x7b6bb5);
    rect(x+3, y+3, 374, h-6, 0x241a45);
    int baseline = y + 24;
    for (auto &s : heading) {
        text(x+16, baseline, s, 15, 0xf3c234, 1, 343, false, .08f);
        baseline += 20;
    }
    SDL_Rect clip{x+16,y+top,343,visible}, previous;
    SDL_GetSurfaceClipRect(surface, &previous);
    SDL_SetSurfaceClipRect(surface, &clip);
    for (int i=0; i<int(hits.size()); ++i) {
        SDL_Rect r = hits[i];
        r.y += clip.y - offset;
        if (!SDL_GetRectIntersection(&r, &clip, &hits[i])) { hits[i]={}; continue; }
        bool active = i == selected;
        rect(r.x, r.y, r.w, r.h, active ? 0xf25c8a : 0x5b4b95);
        rect(r.x+2, r.y+2, r.w-4, r.h-4, active ? 0xf3c234 : 0x3d2f6e);
        int cy = r.y+24;
        unsigned color = active ? 0x241a45 : 0xf1eefb;
        for(auto &s : lines[i]) {
            if (&s == &lines[i].front() && s.rfind("* ",0)==0) {
                // Plex Mono lacks the Android fallback check mark.
                for (int j=0;j<4;++j) rect(r.x+14+j,cy+j,2,2,color);
                for (int j=0;j<8;++j) rect(r.x+17+j,cy+3-j,2,2,color);
                text(r.x+32, cy, s.substr(2), 15, color, 2, 297, false);
            } else text(r.x+14, cy, s, 15, color, 2, 315, false);
            cy += 20;
        }
    }
    SDL_SetSurfaceClipRect(surface, &previous);
    return {x,y,380,h};
}

// Android Material AlertDialog, with the negative action first in controller order.
SDL_Rect PixelCanvas::alert(const string &title, const string &message, const std::vector<string> &actions,
                           int focus, std::vector<SDL_Rect> &hits, int maxWidth) {
    const int regular=face[5]?5:3, bold=face[6]?6:2;
    int width=std::max(100,maxWidth ? std::min(maxWidth,surface->w-32) : surface->w);
    int x=(surface->w-width)/2;
    auto heading=wrap(title,20,bold,width-48,3);
    int extra=26*std::max(0,int(heading.size())-1);
    auto body=wrap(message,16,regular,width-42,std::max(1,(surface->h-145-extra)/21));
    int h=137+extra+int(body.size())*21, y=(surface->h-h)/2;
    rect(x,y,width,h,0x424242);
    int line=y+33;
    for(auto &s:heading) {
        text(x+24,line,s,20,0xffffff,bold,width-48,false);
        line+=26;
    }
    line=y+66+extra;
    for(auto &s:body) {
        text(x+24,line,s,16,0xffffff,regular,width-42,false,-.001f);
        line+=21;
    }
    int right=x+width-12;
    hits.resize(actions.size());
    for(int i=int(actions.size())-1;i>=0;--i) {
        string label=actions[i];
        for(char &ch:label) if(ch>='a' && ch<='z') ch-=32;
        int w=std::clamp(int(trackedWidth(label,14,regular,.07f))+23,64,std::max(64,right-x-12-84*i));
        hits[i]={right-w,y+h-52,w,48};
        if(focus==i) rect(right-w,y+h-48,w,40,0x59516e);
        text(right-w/2,y+h-28,label,14,focus==i?0xffffff:0x6c4ab6,regular,w-12,true,.07f);
        right-=w+4;
    }
    return {x,y,width,h};
}
