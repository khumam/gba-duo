#include "view.h"
#include "icons.h"
#include "settings_icons.h"
#include <algorithm>
#include <cmath>
#include <sstream>

void View::packPage(const Shelf &s, Settings &menu) {
    using packs::Browser;
    auto &b = menu.browser;
    b.hits.clear();
    menu.viewportW = width;
    menu.viewportH = height;
    constexpr unsigned ink = 0x241a45, cream = 0xfdf6e1, soft = 0x4a3f6b, lavender = 0xf1eefb,
                       yellow = 0xf3c234, muted = 0xb3abd3, mint = 0xa8e6b0, pink = 0xf25c8a, coral = 0xff8071;
    int bottom = height - 34, n = b.rows.size();
    bool loading = menu.task.valid() && menu.operation == "packCatalog";
    rect(0, 0, width, height, ink);
    for (int x = 0; x < width; x += 24)
        rect(x - 1, 0, 2, height, 0x2a204b);
    for (int y = 0; y < height; y += 24)
        rect(0, y - 1, width, 2, 0x2a204b);
    box(28, 14, 84, 44, lavender);
    text(70, 36, label("Back"), 13, ink, 1);
    text(133, 36, b.mode == Browser::Installed ? label("Installed packs") : label("Companion packs"), 26, yellow, 1,
         width - 160, false);
    auto wrap = [&](const string &message, int size, int font, int span) {
        std::vector<string> lines;
        std::istringstream paragraphs(message);
        string p;
        while (std::getline(paragraphs, p)) {
            std::istringstream words(p);
            string line, word;
            while (words >> word) {
                string candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && trackedWidth(candidate,size,font,font==1 && size!=13?.04f:0) > span) {
                    lines.push_back(line);
                    line = word;
                } else
                    line = candidate;
            }
            lines.push_back(line);
        }
        return lines;
    };
    SDL_Rect clip{0, 64, width, bottom - 64};
    SDL_SetSurfaceClipRect(surface, &clip);
    if (b.carousel()) {
        b.request(menu.prefs.dir);
        auto now=SDL_GetTicks();
        if(!loading) b.spinStart=0;
        else if(!b.spinStart) b.spinStart=now;
        auto elapsed=now-b.spinStart;
        float angle=loading ? (elapsed%900)*6.2831853f/900 : 0;
        unsigned dot=b.offline || b.failed ? coral : mint;
        if(loading) {
            browserMoving=true;
            float alpha=.625f+.375f*std::cos((elapsed%1200)*3.14159265f/600);
            dot=0;
            for(int shift:{0,8,16})
                dot|=unsigned(((ink>>shift)&255)*(1-alpha)+((yellow>>shift)&255)*alpha)<<shift;
        }
        rect(28,91,10,10,dot);
        string count = n == 0 ? label("No packs for this game") : std::to_string(n) + (n == 1 ? " pack" : " packs");
        string status=label(b.status);
        if(spanish && !b.failed && !b.offline) {
            auto mins=b.ageMinutes;
            status=mins<1?"actualizado ahora mismo":string("actualizado hace ")+
                (mins<60?std::to_string(mins)+" min":mins<1440?std::to_string(mins/60)+" h":std::to_string(mins/1440)+" d");
        }
        text(48, 96, loading ? label("Loading…") : count + " · " + status, 11, muted, 0, width - 195, false,.06f);
        bool showNone = n || !b.active.empty();
        if (showNone) box(width - 132, 78, 44, 36, b.active.empty() ? yellow : cream);
        box(width - 78, 78, 44, 36, cream);
        // Sample the 24dp puzzle mask and reload path at the strip's 20dp icon size.
        float cs=std::cos(angle), sn=std::sin(angle);
        for(int j=-11;j<=10;++j) for(int i=-11;i<=10;++i) {
            float x=i+.5f,y=j+.5f;
            auto paint=[&](int center,float alpha,unsigned fill) {
                if(alpha<=0) return;
                alpha=std::min(alpha,1.f);
                unsigned rgb=0;
                for(int k:{0,8,16}) rgb|=unsigned(((ink>>k)&255)*alpha+((fill>>k)&255)*(1-alpha)+.5f)<<k;
                rect(center+i,96+j,1,1,rgb);
            };
            if(showNone) {
                int u=int(12+x*1.2f), v=int(12+y*1.2f);
                float mask=u>=0 && u<24 && v>=0 && v<24 ? actionIcons[v][24+u]/255.f : 0.f;
                float end=std::clamp((x+y)/2,-7.5f,7.5f);
                paint(width-110,std::max(mask,1.33f-std::hypot(x-end,y-end)),b.active.empty()?yellow:cream);
            }
            float u=x*cs+y*sn,v=y*cs-x*sn;
            float d=std::abs(std::hypot(u,v)-7.5f);
            if(v<0 && u>-v) d=std::hypot(u-7.5f,v);
            float t=std::clamp((u+v)/2,0.f,2.1f);
            d=std::min({d,std::hypot(u-5.4f-t,v+5.4f-t),
                        std::hypot(u-7.5f,v-std::clamp(v,-7.5f,-3.33f)),
                        std::hypot(u-std::clamp(u,3.33f,7.5f),v+3.33f)});
            paint(width-56,1.33f-d,cream);
        }
        for (int i = 0; i < n + int(!b.detail); ++i) {
            bool focus = i == b.index;
            int shift = std::max(0, 28 + b.index * 268 + 250 - (width - 34));
            int x = 28 + i * 268 + int(b.drag) - shift - (focus ? 2 : 0), y = 124 - (focus ? 2 : 0);
            if (x >= width || x + 250 <= 0) continue;
            b.hits.push_back({{x, y, 250, 136}, i});
            unsigned color = focus ? yellow : lavender;
            if (i == n) {
                color = focus ? yellow : muted;
                // Android follows a single dashed path around the inset stroke.
                if (focus) rect(x+2,y+2,246,132,0x402f46);
                for (int k=0;k<247;++k) {
                    if (k%16<8) rect(x+2+k,y,1,3,color);
                    if ((380+k)%16<8) rect(x+247-k,y+133,1,3,color);
                }
                for (int k=0;k<133;++k) {
                    if ((247+k)%16<8) rect(x+247,y+2+k,3,1,color);
                    if ((627+k)%16<8) rect(x,y+133-k,3,1,color);
                }
                rect(x + 112, y + 55, 26, 4, color);
                rect(x + 123, y + 44, 4, 26, color);
                text(x + 124, y + 91, label("Add pack"), 11, color, 1,0,true,.1f);
                continue;
            }
            auto &item = b.rows[i];
            box(x, y, 250, 136, color);
            SDL_Rect dest{x + 8, y + 8, 234, 120};
            rect(dest.x, dest.y, dest.w, dest.h, ink);
            auto it = b.images.find(item.id);
            if (it != b.images.end()) {
                auto img = it->second.get();
                int w = std::min(img->w, img->h * dest.w / dest.h),
                    h = std::min(img->h, std::max(1, img->w * dest.h / dest.w));
                SDL_Rect src{(img->w - w) / 2, 0, w, h};
                SDL_BlitSurfaceScaled(img, &src, surface, &dest, SDL_SCALEMODE_LINEAR);
            } else {
                auto lines = wrap(item.title, 13, 1, 210);
                int line = y + 68 - (int(lines.size()) - 1) * 9;
                for (auto &t : lines) {
                    if (line >= y + 17 && line < y + 114) text(x + 125, line, t, 13, muted, 1, 210,true);
                    line += 18;
                }
            }
            if (item.id == b.active) {
                box(x + 16, y + 16, 78, 25, yellow, 2);
                text(x + 55, y + 28, label("In use"), 11, ink, 1);
            }
            if ((focus && menu.task.valid() && !loading) ||
                (b.download.background.valid() && b.download.item.id == item.id)) {
                rect(x + 8, y + 46, 234, 38, ink);
                text(x + 122, y + 65, label("Downloading…"), 13, yellow, 1);
            }
        }
        auto r = b.current();
        clip = {28, 276, width - 56, bottom - 286};
        SDL_SetSurfaceClipRect(surface, &clip);
        auto titles = wrap(r ? r->title : label("Import from file"), 20, 1, clip.w);
        if(b.scrollTarget!=b.scroll) {
            b.scrollOrigin=b.shownScroll;
            b.scrollTarget=b.scroll;
            b.scrollStart=now;
        }
        float remaining=b.tracking?0.f:std::max(0.f,1.f-(now-b.scrollStart)/220.f);
        b.shownScroll=b.scroll+std::lround((b.scrollOrigin-b.scroll)*remaining*remaining*remaining);
        browserMoving|=b.shownScroll!=b.scroll;
        int y = clip.y - b.shownScroll;
        for (int i = 0; i < std::min(2, int(titles.size())); ++i) {
            text(28, y + 13, titles[i], 20, yellow, 1, clip.w, false,.04f);
            y += 27;
        }
        y += 8;
        auto lines = wrap(r   ? r->description
                          : n ? label("Pick a pack .zip")
                              : label("No packs for this game yet. Import one."),
                          15, 4, clip.w);
        for (auto &line : lines) {
            text(28, y + 11, line, 15, cream, 2, clip.w, false);
            y += 23;
        }
        if (r) {
            y += 7;
            string facts = (r->author.empty() ? "" : r->author + "  |  ") + string("v") + r->version;
            if (r->update) facts += "  (v" + r->local + label(" installed)");
            text(28, y + 10, facts, 11, muted, 0, clip.w, false,.06f);
            auto advance = [&](const string &s) { return trackedWidth(s,11,0,.06f); };
            float x = 28 + advance(facts);
            auto badge = [&](string name) {
                if (x + advance("  |  " + name) > width - 34) {
                    y += 18;
                    x = 28;
                }
                if (x > 28) {
                    text(x, y + 10, "  |  ", 11, muted, 0, 0, false,.06f);
                    x += advance("  |  ");
                }
                text(x, y + 10, name, 11, yellow, 0, 0, false,.06f);
                x += advance(name);
            };
            if (r->id == b.active) badge(label("In use"));
            if (r->downloadable()) {
                auto name = label(r->update ? "  Update" : "  Download");
                badge(name);
                int arrow = std::lround(x - advance(name)) + 4;
                rect(arrow, y + 6, 1, 8, yellow);
                for (int j = 0; j < 3; ++j)
                    rect(arrow - j, y + (r->update ? 6 + j : 13 - j), 1 + 2 * j, 1, yellow);
            }
            if (r->blocked) badge(label("Needs newer app"));
            if (r->related) badge(label("Other region"));
            if (r->writes) badge(label("Can modify the game"));
            y += 26;
        }
        b.maxScroll = std::max(0, y + b.shownScroll - clip.y - clip.h);
    } else {
        std::vector<std::vector<string>> descriptions;
        std::vector<int> positions;
        int top = 98;
        bool noMatch = b.mode == Browser::Matches && (n == 0 || !b.rows.front().exact);
        bool retry = b.failed && b.mode != Browser::Installed;
        bool extra = noMatch || b.mode == Browser::Installed || retry;
        if (b.mode == Browser::All || noMatch) top += 36;
        if (noMatch && n) top += 30;
        for (auto &item : b.rows) {
            positions.push_back(top);
            descriptions.push_back(wrap(item.description, 13, 4, width - 183));
            top += 98 + 17 * std::max(0, int(descriptions.back().size()) - 1);
        }
        positions.push_back(top);
        int end = b.index == n ? top + 60 : positions[b.index + 1];
        int offset = std::min(positions[b.index] - 72, std::max(0, end - bottom));
        int y = 98 - offset;
        auto note = [&](string msg, unsigned color) {
            text(28, y + 10, msg, 15, color, 4, width - 56, false);
            y += 36;
        };
        if (retry)
            note(loading ? label("Loading packs…") : label("Could not reach the pack list. Check the connection."), coral);
        else if (noMatch) {
            note((spanish?"Aún no hay packs para ":"No packs for ") + s.current().title + (spanish?".":" yet."), coral);
            if (n) note(label("Other versions of this game:"), muted);
        } else if (b.mode == Browser::All)
            note(label("All packs. Pick one that fits your game."), muted);
        for (int i = 0; i < n; ++i) {
            y = positions[i] - offset;
            int h = positions[i + 1] - positions[i] - 12;
            if (y + h < 64 || y >= bottom) continue;
            auto &r = b.rows[i];
            bool focus = i == b.index;
            int x = focus ? 26 : 28, t = y - (focus ? 2 : 0);
            b.hits.push_back({{x, t, width - 62, h}, i});
            box(x, t, width - 62, h, focus ? yellow : lavender);
            box(x + 16, t + h / 2 - 24, 48, 48, pink);
            for (int j = 0; j < 26; ++j)
                for (int k = 0; k < 26; ++k) {
                    unsigned a = settingsIcons[j][26 + k], rgb = 0;
                    if (!a) continue;
                    for (int shift : {0, 8, 16})
                        rgb |= ((((ink >> shift) & 255) * a + ((pink >> shift) & 255) * (255 - a)) / 255)
                               << shift;
                    rect(x + 27 + k, t + h / 2 - 13 + j, 1, 1, rgb);
                }
            string meta = "v" + r.version;
            if (!r.author.empty()) meta += " · " + r.author;
            if (r.writes) meta += label(" · can modify the game");
            if (r.blocked)
                meta += label(" · needs GBADuo v") + r.minimum;
            else if (r.update)
                meta += label(" · update available");
            else if (!r.local.empty())
                meta += label(" · installed");
            text(x + 80, t + 25, r.title, 16, ink, 1, width - 183, false,.04f);
            text(x + 80, t + 45, meta, 13, soft, 4, width - 183, false);
            int line = t + 62;
            for (auto &part : descriptions[i]) {
                text(x + 80, line, part, 13, soft, 4, width - 183, false);
                line += 17;
            }
            for (int j = 0; j < 8; ++j)
                rect(x + width - 91 + j, t + h / 2 - 3 + j / 2, 1, 8 - 2 * (j / 2), ink);
        }
        y = top - offset;
        if (extra && !loading) {
            string action = retry                          ? label("Try again")
                            : b.mode == Browser::Installed ? label("Import from file")
                                                           : label("Browse all packs");
            int span = measure(action, 15, 1) + 40;
            b.hits.push_back({{28, y, span, 48}, n});
            rect(28, y, span, 48, b.index == n ? pink : ink);
            rect(31, y + 3, span - 6, 42, yellow);
            text(28 + span / 2, y + 24, action, 15, ink, 1);
        }
    }
    SDL_SetSurfaceClipRect(surface, nullptr);
    rect(0, bottom, width, 34, 0x120c26);
    int x = 28, line = height - 17;
    float pen = x;
    auto hint = [&](string key, string action) {
        auto title=label(action);
        if (pen + trackedWidth(key+" "+title,11,0,.06f) > width - 72) return;
        text(pen,line,key,11,yellow,0,0,false,.06f);
        pen += trackedWidth(key+" ",11,0,.06f);
        text(pen,line,title,11,muted,0,0,false,.06f);
        pen += trackedWidth(title+"     ",11,0,.06f);
    };
    auto arrows = [&](bool horizontal) {
        for (int j = 0; j < 6; ++j) {
            if (horizontal) {
                rect(x + j, line - j / 2, 1, 1 + 2 * (j / 2), yellow);
                rect(x + 23 - j, line - j / 2, 1, 1 + 2 * (j / 2), yellow);
            } else {
                rect(x + 3 - j / 2, line - 2 + j, 1 + 2 * (j / 2), 1, yellow);
                rect(x + 22 - j / 2, line + 3 - j, 1 + 2 * (j / 2), 1, yellow);
            }
        }
        pen = x + 30;
    };
    arrows(b.carousel());
    hint("", "Choose");
    if (b.carousel()) {
        x = 149;
        arrows(false);
        hint("", "Read");
        hint("A", "Apply");
        hint("Y", "No pack");
        hint("X", "Reload");
    } else {
        pen = 150;
        hint("A", b.mode == Browser::Installed ? "Apply" : "Download");
        pen = 270;
        hint("B", "Back");
        if (b.mode == Browser::Installed) hint(">", "Details");
        if (b.mode == Browser::Installed) hint("R3", "Remove");
    }
    text(width - 59, line, "V1.0.7", 12, yellow, 1,0,true,.08f);
}
