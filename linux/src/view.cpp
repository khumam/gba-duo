#include "handheld.h"
#include "achievements.h"
#include <ctime>
#include "view.h"
#include "icons.h"
#include "settings_icons.h"
#include "spanish.h"
#include <cmath>
#include FT_STROKER_H
#include <algorithm>
#include <sstream>

namespace {
constexpr unsigned cream = 0xfdf6e1, ink = 0x241a45, soft = 0x4a3f6b, purple = 0x5b4b95,
    lavender = 0xf1eefb, yellow = 0xf3c234, muted = 0xb3abd3, mint = 0xa8e6b0, pink = 0xf25c8a;
constexpr unsigned pale = 0xffe9a3;
string pad(int n) {
    string value = std::to_string(n);
    return string(value.size() < 3 ? 3 - value.size() : 0, '0') + value;
}
}

string View::label(const string &value) const {
    if (!spanish) return value;
    auto found=spanishLabels.find(value);
    if(found!=spanishLabels.end())return found->second;
    for(const auto &entry : {std::pair{"Remove ","Quitar "}, {"Update ","Actualizar "},
                              {"Download ","Descargar "},{"Needs GBADuo v","Requiere GBADuo v"}})
        if(value.rfind(entry.first,0)==0)return entry.second+value.substr(SDL_strlen(entry.first));
    if (value.rfind("* ",0)==0) return "* "+label(value.substr(2));
    if (value.rfind("Default: ",0)==0) return "Por defecto: "+value.substr(9);
    if (value.rfind("Default (",0)==0) return "Por defecto "+value.substr(8);
    return value;
}

void View::cart(float cx, float cy, float h, const Game &g, bool selected, float scale) {
    // CartridgeView uses a 3dp centered outline and an additional 4dp selection ring.
    float bodyW = h*.78f, leftEdge = cx-bodyW/2, topEdge = cy-h/2;
    float step = bodyW*.09f;
    int w = std::lround(bodyW);
    bool gba = g.platform == "GBA";
    unsigned shell = gba ? purple : g.platform == "GBC" ? yellow : 0xe4e1ea;
    unsigned shine = gba ? 0x897db3 : g.platform == "GBC" ? 0xf6d36d : 0xf0eef5;
    unsigned groove = gba ? 0x41366b : g.platform == "GBC" ? 0xae8b25 : 0xa4a1a8;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(surface,&clip);
    auto over=[](unsigned under,unsigned color,float alpha) {
        if (alpha >= 1) return color | 0xff000000;
        if (alpha <= 0) return under;
        unsigned rgb=0xff000000;
        for(int k:{0,8,16})
            rgb |= unsigned(((color>>k)&255)*alpha+((under>>k)&255)*(1-alpha)+.5f)<<k;
        return rgb;
    };
    auto band=[](float x,float a,float b) { return std::min(x-a,b-x)+.5f; };
    // Keep the fractional bounds through the last pixel, including scaled neighbours.
    for(int py=std::max(clip.y,int(topEdge)-6); py<clip.y+clip.h && py<topEdge+h+6; ++py) {
        auto row=static_cast<Uint32 *>(surface->pixels)+py*(surface->pitch/4);
        float v=py+.5f-topEdge;
        for(int px=std::max(clip.x,int(leftEdge)-6); px<clip.x+clip.w && px<leftEdge+bodyW+6; ++px) {
            float u=px+.5f-leftEdge;
            float d=std::min({u,v,bodyW-u,h-v});
            if(gba) d=std::min({d,std::max(u-2*step,v-step),std::max(u-step,v-2*step)});
            else d=std::min(d,(bodyW-u+v-1.6f*step)*.707107f);
            if(d < -6) continue;
            if(selected) row[px]=over(row[px],yellow,d+6);
            row[px]=over(row[px],ink,d+.5f+1.5f*scale);
            if(d<=1.5f*scale-.5f) continue;
            float start=bodyW*.62f-v*.55f;
            auto color=over(shell,shine,band(u,start,start+bodyW*.09f));
            if(u>bodyW*.25f && u<bodyW*.78f) {
                for(int k=0;k<3;++k) {
                    float ridge=h*(.045f+.03f*k);
                    color=over(color,groove,band(v,ridge,ridge+2*scale));
                }
            }
            row[px]=over(row[px],color,d+.5f-1.5f*scale);
        }
    }
    float labelW=bodyW*.86f, labelH=h*.76f, labelTop=topEdge+h*.17f;
    int lw=std::lround(labelW)+2, lh=std::lround(labelH)+2;
    int left=std::lround(cx-labelW/2)-1, top=std::lround(labelTop)-1;
    // Match CartridgeView.drawPackSticker, including the rotated ink shadow.
    auto sticker=[&](int right,int top) {
        if(!g.hasPack) return;
        int size=std::max(24,w/5),half=std::lround(size*.9),high=std::lround(size*.38);
        int mx=right-std::lround(size*.15),my=top-std::lround(size*.05);
        auto target=surface;
        surface=SDL_CreateSurface(2*half+6,2*high+6,SDL_PIXELFORMAT_ARGB8888);
        if(!surface) {surface=target;return;}
        rect(4,4,2*half+2,2*high+2,ink);
        box(2,2,2*half+2,2*high+2,pink,2);
        text(half+3,high+3,"PACK",std::lround(size*.34),ink);
        for(int dy=-size;dy<=size;++dy) for(int dx=-size-4;dx<=size+4;++dx) {
            int u=half+3+std::lround(.984808*dx+.173648*dy);
            int v=high+3+std::lround(.984808*dy-.173648*dx);
            if(u<0 || v<0 || u>=surface->w || v>=surface->h) continue;
            auto pixel=static_cast<Uint32 *>(surface->pixels)[v*(surface->pitch/4)+u];
            if(pixel) SDL_WriteSurfacePixel(target,mx+dx,my+dy,pixel>>16,pixel>>8,pixel,255);
        }
        SDL_DestroySurface(surface);
        surface=target;
    };
    if (!g.cover.empty()) {
        if (auto image=read_cover(g.cover)) {
            float scale=std::min(float(lw-4)/image->w,float(lh-4)/image->h);
            int iw=std::max(1,int(image->w*scale)), ih=std::max(1,int(image->h*scale));
            SDL_Rect dest{int(std::lround(cx-iw*.5f)),top+(lh-ih)/2,iw,ih};
            box(dest.x-2,dest.y-2,iw+4,ih+4,lavender,2);
            SDL_BlitSurfaceScaled(image,nullptr,surface,&dest,SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(image);
            rect(dest.x,dest.y+ih-14,34,14,ink);
            text(dest.x+17,dest.y+ih-7,g.platform,8,cream);
            sticker(dest.x+iw,dest.y);
            return;
        }
    }
    unsigned hash = 0;
    // Kotlin String.hashCode works on UTF-16 code units.
    const char *ptr = g.title.c_str();
    while (*ptr) {
        Uint32 c = SDL_StepUTF8(&ptr, nullptr);
        if (c > 0xffff) {
            c -= 0x10000;
            hash = hash*31 + 0xd800 + (c>>10);
            c = 0xdc00 + (c&1023);
        }
        hash = hash*31 + c;
    }
    constexpr unsigned accents[] = {yellow, 0xf2707a, pink, mint, 0x7b6bb5};
    float labelLeft=cx-labelW/2, divider=labelTop+labelH*.14f;
    unsigned accent=accents[(hash & 0x7fffffff) % 5];
    for(int py=std::max(clip.y,int(labelTop)-1);py<clip.y+clip.h && py<labelTop+labelH+1;++py) {
        auto row=static_cast<Uint32 *>(surface->pixels)+py*(surface->pitch/4);
        for(int px=std::max(clip.x,int(labelLeft)-1);px<clip.x+clip.w && px<labelLeft+labelW+1;++px) {
            float d=std::min(band(px+.5f,labelLeft,labelLeft+labelW),
                             band(py+.5f,labelTop,labelTop+labelH));
            auto fill=py+.5f<divider ? accent : lavender;
            unsigned color=over(fill,ink,band(py+.5f,divider-scale,divider+scale));
            row[px]=over(over(row[px],ink,d+scale),color,d-scale);
        }
    }
    string system = gba ? "Game Boy Advance" : g.platform == "GBC" ? "Game Boy Color" : "Game Boy";
    float bandSize=std::clamp(labelH/scale*.07f,6.f,11.f);
    float titleSize=std::clamp(labelH/scale*.105f,8.f,15.f);
    int layoutWidth=int(labelW/scale);
    // Large list cartridges reach the font size cap and use whole pixel metrics.
    bool fixedBand=bandSize==11 && scale==1;
    text(fixedBand ? left+6 : labelLeft+5*scale,std::lround(labelTop+labelH*.07f)+int(scale<1 || fixedBand),
         system,int(bandSize),ink,0,layoutWidth,false,0,fixedBand?0:bandSize,scale);
    int layoutSize=int(titleSize);
    int code = std::clamp(int(labelH*.1f), 7, 11);
    std::istringstream words(g.title);
    std::vector<string> lines;
    string word;
    while (words >> word) {
        if (lines.empty() || measure(lines.back()+" "+word, layoutSize, 1) > layoutWidth-12) lines.push_back(word);
        else lines.back() += " " + word;
    }
    if (lines.size() > 4) { lines.resize(4); lines.back() += "..."; }
    bool fixedTitle=titleSize==15 && scale==1;
    float dy=std::round(titleSize*1.26f)*scale;
    float center=labelTop+labelH*.57f-(g.code.empty()?0:code*.7f);
    for (int i=0;i<int(lines.size());++i) {
        int indent=std::max(0,(layoutWidth-12-measure(lines[i],layoutSize,1))/2);
        int cy=std::lround(center+(2*i+1-int(lines.size()))*dy/2)+int(scale==1 && !fixedTitle);
        text(labelLeft+(6+indent)*scale,cy,lines[i],layoutSize,ink,1,layoutWidth-5,false,0,fixedTitle?0:titleSize,scale);
    }
    text(cx, top+lh-code+1, g.code, code, soft, 2, lw-8);
    sticker(left+lw,top);
}

void View::outline(int x,int y,const string &value,int size,int font,float radius) {
    // Stroke the outline once, as in OutlineText, instead of stacking shifted glyphs.
    FT_Stroker stroker = nullptr;
    if (!FT_Stroker_New(ft, &stroker)) {
        FT_Stroker_Set(stroker, std::lround(radius*64), FT_STROKER_LINECAP_BUTT,
                       FT_STROKER_LINEJOIN_MITER_FIXED, 4*65536);
        auto f=face[font];
        FT_Set_Pixel_Sizes(f,0,size);
        int baseline=y+((f->size->metrics.ascender+f->size->metrics.descender)>>7);
        int pen=x;
        const char *next=value.c_str();
        while (*next) {
            auto c=SDL_StepUTF8(&next,nullptr);
            if (FT_Load_Char(f,c,font==2?FT_LOAD_NO_HINTING:FT_LOAD_DEFAULT)) continue;
            FT_Glyph glyph=nullptr;
            if (!FT_Get_Glyph(f->glyph,&glyph)) {
                if (!FT_Glyph_Stroke(&glyph,stroker,true) &&
                    !FT_Glyph_To_Bitmap(&glyph,FT_RENDER_MODE_NORMAL,nullptr,true)) {
                    auto bitmap=reinterpret_cast<FT_BitmapGlyph>(glyph);
                    const auto &mask=bitmap->bitmap;
                    for(unsigned j=0;j<mask.rows;++j) for(unsigned i=0;i<mask.width;++i) {
                        unsigned a=mask.buffer[j*mask.pitch+i];
                        if(!a) continue;
                        int px=pen+bitmap->left+int(i),py=baseline-bitmap->top+int(j);
                        if(px<0 || px>=width || py<0 || py>=height) continue;
                        auto &v=static_cast<Uint32 *>(surface->pixels)[py*(surface->pitch/4)+px];
                        unsigned rgb=0xff000000;
                        for(int k:{0,8,16})
                            rgb|=(((ink>>k&255)*a+(v>>k&255)*(255-a))/255)<<k;
                        v=rgb;
                    }
                }
                FT_Done_Glyph(glyph);
            }
            pen+=std::lround(f->glyph->advance.x/64.f);
        }
        FT_Stroker_Done(stroker);
    }
}

// Coordinates follow activity_library.xml and LibraryActivity.styleViews at mdpi.
void View::header(const Shelf &s) {
    bool compact = width < 700;
    int size = compact ? 22 : 30, gutter = compact ? 16 : 28;
    int x = gutter+1;
    outline(x,36,"GBADUO",size,1,.8f);
    x+=text(x,36,"GBA",size,purple,1,0,false);
    x+=text(x,36,"DUO",size,yellow,1,0,false);
    int right = width-gutter;
    auto control = [&](string label, int w, int fontSize, int gap) {
        right -= w;
        target(right,14,w,44,label=="Settings"?Action::Folder:
            label=="Shelf" || label=="List"?Action::View:Action::FilterNext);
        box(right, 14, w, 44, cream);
        text(right+w/2, 36, this->label(label), fontSize, ink, 1, w-8);
        right -= gap;
    };
    control("Settings", 123, 13, compact ? 8 : 12);
    control(s.split ? "Shelf" : "List", compact ? 65 : s.split ? 92 : 78, compact ? 12 : 13, compact ? 8 : 12);
    string filter = Shelf::filters[s.filter];
    int fs = compact ? 12 : 13;
    control(filter, std::max(compact ? 56 : 71, measure(filter,fs,1)+(compact ? 16 : 40)), fs, compact ? 10 : 16);
    std::vector<std::pair<string,int>> cells{{"Games", int(s.games.size())}};
    if (width >= 1000) {
        for (string platform : {"GBA", "GB", "GBC"}) {
            int n = std::count_if(s.games.begin(), s.games.end(), [&](auto &g){return g.platform == platform;});
            if (n) cells.emplace_back(platform, n);
        }
    }
    int left = std::max(x+4, right-114-86*(int(cells.size())-1));
    rect(left, 14, right-left, 44, ink);
    float pen = left+15;
    for (auto &cell : cells) {
        string name = label(cell.first), value = pad(cell.second);
        text(pen,36,name,12,muted,0,0,false,.06f);
        pen += trackedWidth(name+" ",12,0,.06f);
        text(pen,36,value,12,lavender,0,0,false,.06f);
        pen += trackedWidth(value+"   ",12,0,.06f);
    }
}

void View::footer(const Shelf &s) {
    bool compact = width < 700;
    int x = compact ? 16 : 28, y = height-17;
    rect(0, height-34, width, 34, ink);
    int end = width-x;
    if (!s.visible.empty()) {
        string pos = pad(s.cursor+1)+" / "+pad(s.visible.size());
        int start=end-int(std::ceil(trackedWidth(pos,12,1,.08f)));
        text(start,y,pos,12,yellow,1,0,false,.08f);
        end=start-8;
    }
    float cursor = x;
    auto hint = [&](string key, string label) {
        x = int(std::round(cursor));
        if (x+measure(key,11,0)+24 > end) return;
        if (key.empty()) {
            for (int i=0; i<6; ++i) {
                rect(x+2+i, y-i/2, 1, 1+2*(i/2), yellow);
                rect(x+26-i, y-i/2, 1, 1+2*(i/2), yellow);
            }
            cursor += 30;
        } else {
            text(cursor,y,key,11,yellow,0,0,false,.06f);
            cursor += trackedWidth(key,11,0,.06f);
        }
        cursor += trackedWidth(" ",11,0,.06f);
        auto title = this->label(label);
        text(cursor,y,title,11,muted,0,end-int(cursor),false,.06f);
        cursor += trackedWidth(title+"   ",11,0,.06f);
    };
    if (s.visible.empty()) hint("A","Add ROM folder");
    else {
        hint("", "Browse"); hint("A", "Play"); hint("Y", "Pack");
        if (!compact) hint("X","Game settings");
        hint("L2 R2","Filter");
        if (!compact) {
            hint("R3","Favorite"); hint("Select","View"); hint("L R","Jump 5");
        }
    }
    if (!compact || s.visible.empty()) hint("Start","Settings");
}

void View::actions(int left, int top, int span, bool split, bool favorite) {
    bool compact = split && width < 700;
    int gap = compact ? 8 : split ? 10 : 12;
    int h = compact ? 42 : split ? 40 : 44;
    if (compact) {
        left += (span-192)/2;
        span = 192;
    }
    int remaining=span-3*gap;
    int x=left;
    for (int i=0; i<4; ++i) {
        int w=remaining/(4-i);
        remaining-=w;
        unsigned fill = i == 0 ? yellow : i == 3 && favorite ? pink : cream;
        constexpr Action controls[]={Action::Play,Action::Pack,Action::Use,Action::Favorite};
        target(x,top,w,h,controls[i]);
        box(x, top, w, h, fill);
        for (int j=0; j<24; ++j) {
            for (int k=0; k<24; ++k) {
                unsigned a = actionIcons[j][i*24+k];
                if (!a) continue;
                unsigned rgb = 0;
                for (int shift : {0,8,16})
                    rgb |= ((((ink>>shift)&255)*a + ((fill>>shift)&255)*(255-a))/255) << shift;
                rect(x+w/2-12+k, top+h/2-12+j, 1, 1, rgb);
            }
        }
        x+=w+gap;
    }
}

void View::list(const Shelf &s) {
    bool compact = width < 700;
    int span = (width-84)*(compact ? 14 : 1)/(compact ? 34 : 3);
    int cx = 28+span/2, left = 28+span+24;
    int bottom = height-48, top = bottom-(compact ? 42 : 40);
    int cartBottom = top-10-(compact ? 19 : 23)-6;
    auto &game = s.current();
    cart(cx, (72+cartBottom)*.5f, std::min((span-26)/.78f,float(cartBottom-72-12)), game, true);
    int size = compact ? 14 : 17;
    while (size > 11 && measure(game.title,size,2)>span) --size;
    text(cx,top-22,game.title,size,ink,2,span);
    text(cx,top-22,game.title,size,purple,2,span);
    actions(28,top,span,true,s.favorites.count(game.fileName()));

    int w = width-left-32, h = bottom-4-72;
    box(left,72,w,h,cream);
    int rows = (h-6)/44;
    if (s.cursor < firstRow || s.cursor >= firstRow+rows)
        firstRow = s.cursor-rows/2;
    firstRow = std::clamp(firstRow,0,std::max(0,int(s.visible.size())-rows));
    SDL_Rect clip{left+3,75,w-6,h-6};
    SDL_SetSurfaceClipRect(surface,&clip);
    for (int i=firstRow; i<int(s.visible.size()) && i<=firstRow+rows; ++i) {
        auto &row = s.games[s.visible[i]];
        int y = 97 + (i-firstRow)*44;
        target(left+3,y-22,w-6,std::min(44,75+h-6-(y-22)),Action::Play,i);
        if (i==s.cursor) rect(left+3,y-22,w-6,44,pale);
        int tag = row.platform=="GB" ? 35 : 44;
        text(left+17,y+1,row.title,15,ink,2,w-44-tag,false);
        rect(left+w-17-tag,y-11,tag,21,ink);
        text(left+w-18-tag/2,y,row.platform,11,yellow,0,0,true,.06f);
    }
    SDL_SetSurfaceClipRect(surface,nullptr);
}

void View::carousel(const Shelf &s) {
    bool compact = width < 700;
    int mid = width/2, bottom = height-(compact ? 158 : 110);
    int cy = (58+bottom)/2+9;
    int h = std::min(169,bottom-58-38);
    for (int i=0; i<11; ++i) {
        rect(mid-6+i/2+2,69+i,11-2*(i/2),1,ink);
        rect(mid-6+i/2,67+i,11-2*(i/2),1,pink);
    }
    // Same (0.25,1,0.5,1) timing curve and 220ms step as CartridgeCarousel.
    float t = std::min(1.f, float(SDL_GetTicks()-started)/duration);
    float u = t;
    for (int i=0; i<4; ++i) u -= (.75f*u+.25f*u*u*u-t)/(.75f+.75f*u*u);
    if(!dragging) position = s.cursor + (startCursor-s.cursor)*(1-u)*(1-u)*(1-u);
    for (int d=-width/316-2; d<=width/316+2; ++d) {
        int index = int(std::round(position))+d;
        if (index<0 || index>=int(s.visible.size())) continue;
        float distance = index-position;
        float near = std::min(std::abs(distance),1.f);
        float center = mid + distance*158-std::clamp(distance,-1.f,1.f)*12.64f;
        int cx = std::lround(center);
        int size = std::lround(h*(1-.24f*near));
        if (cx < -80 || cx > width+80) continue;
        // Preserve the paper under the translucent neighbouring cartridges.
        SDL_Rect area{cx-78,cy-size/2-7,156,size+14};
        target(area.x,area.y,area.w,area.h,Action::Play,index);
        float fade = std::min(.4f, std::abs(distance)*.2f);
        auto paper = fade ? SDL_CreateSurface(area.w,area.h,SDL_PIXELFORMAT_ARGB8888) : nullptr;
        if (paper) {
            SDL_Rect local{std::max(0,-area.x),std::max(0,-area.y),area.w,area.h};
            SDL_Rect src{std::max(0,area.x),std::max(0,area.y),area.w-local.x,area.h-local.y};
            SDL_BlitSurface(surface,&src,paper,&local);
        }
        cart(center,cy+.5f,h*(1-.24f*near),s.games[s.visible[index]],index==s.cursor,1-.24f*near);
        if (paper) {
            SDL_SetSurfaceAlphaMod(paper,std::lround(255*fade));
            SDL_SetSurfaceBlendMode(paper,SDL_BLENDMODE_BLEND);
            SDL_BlitSurface(paper,nullptr,surface,&area);
            SDL_DestroySurface(paper);
        }
    }
    auto &g = s.current();
    int available = compact ? width-32 : width-376;
    int size = compact ? 18 : 22;
    while (size>13 && measure(g.title,size,2)>available) --size;
    int titleY=bottom+(compact ? 13 : 16);
    int titleWidth=measure(g.title,size,2);
    // A zero-width Android Paint stroke still draws a one-pixel hairline.
    if (titleWidth<=available)
        outline(compact ? mid-titleWidth/2 : 32,titleY,g.title,size,2,.5f);
    text(compact ? mid : 32,titleY,g.title,size,purple,2,available,compact);
    int y = bottom+(compact ? 43 : 51);
    string name = fs::path(g.path).filename().string();
    int tagWidth = g.code.empty() ? 58 : 124;
    int packWidth = g.packUpdate ? 112 : g.hasPack ? 58 : 0;
    if(packWidth) tagWidth+=8+packWidth;
    int fileWidth = std::min({measure(name,12,3),compact ? 320 : 300,available-tagWidth-14});
    int x = compact ? mid-(tagWidth+14+fileWidth)/2 : 32;
    rect(x,y-13,58,26,ink);
    text(x+29,y-1,g.platform,12,yellow,0,0,true,.1f);
    if (!g.code.empty()) {
        box(x+66,y-13,58,26,pale,2);
        text(x+95,y,g.code,12,ink,2,55);
    }
    if(packWidth) {
        box(x+tagWidth-packWidth,y-13,packWidth,26,pink,2);
        text(x+tagWidth-packWidth/2,y,g.packUpdate?"Pack update":"Pack",12,ink);
    }
    text(x+tagWidth+14,y,name,12,soft,3,fileWidth,false);
    actions(compact ? mid-146 : width-320,height-(compact ? 90 : 100),292,false,s.favorites.count(g.fileName()));
}

void View::draw(const Shelf &s, const Picker &p) {
    int mid = width/2;
    rect(0, 0, width, height, cream);
    // Android's 1dp grid is antialiased over the two pixels bordering each line.
    for (int x=0; x<=width; x+=24) rect(x-1,0,2,height,0xf8efd5);
    for (int y=0; y<=height; y+=24) {
        rect(0,y-1,width,2,0xf8efd5);
        for (int x=0; x<=width; x+=24) rect(x-1,y-1,2,2,0xf4e9cb);
    }
    header(s);
    footer(s);
    if (p.open) {
        browserMoving=false;
    targets.clear();
        target(33,85,width-66,46,Action::Left);
        target(0,height-34,mid-130,34,Action::Play);
        target(mid-130,height-34,120,34,Action::Left);
        target(mid-10,height-34,170,34,Action::Use);
        target(mid+160,height-34,mid-160,34,Action::Back);
        int rows = (height-196)/42;
        rect(0,height-34,width,34,ink);
        box(30, 82, width-60, 58+rows*42, cream);
        rect(33, 85, width-66, 46, ink);
        text(mid, 108, p.path.string(), 17, yellow, 2, width-86);
        if (p.folders.empty()) text(mid, 285, "No subfolders", 18, soft, 2);
        int start = std::max(0, p.cursor - rows+1);
        for (int i = start; i < int(p.folders.size()) && i < start+rows; ++i) {
            int y = 155 + (i-start)*42;
            target(33,y-20,width-66,40,Action::Play,i);
            if (i == p.cursor) rect(33, y-20, width-66, 40, yellow);
            text(50, y, ">  " + p.folders[i], 18, ink, 2, width-100, false);
        }
        text(mid, height-17, "A Open     Left Parent     X Use this folder     B Cancel", 14, yellow);
        return;
    }
    if (s.visible.empty()) {
        int y = height/2+12;
        box(mid-280,y-95,560,190,lavender);
        rect(mid-270,y-85,540,170,purple);
        rect(mid-267,y-82,534,164,lavender);
        box(mid-113,y-112,226,34,yellow);
        text(mid,y-95,s.folder.empty() ? "Insert cartridge" : "No cartridges",14,ink,1);
        text(mid,y-39,"Pick the folder on your device that holds your",14,ink,4);
        text(mid,y-13,".gba, .gbc and .gb games. GBADuo only reads it.",14,ink,4);
        target(mid-127,y+17,254,48,Action::Play);
        box(mid-127,y+17,254,48,yellow);
        text(mid,y+41,"Add ROM folder",15,ink,1);
    } else if (s.split) list(s);
    else carousel(s);
    if (!s.message.empty()) {
        box(mid-270, 269, 540, 60, 0xffe9a3);
        text(mid, 299, label(s.message), 17, ink, 2, 512);
    }
}

// SettingsActivity and GameSettingsActivity share PixelPage's night grid and card geometry.
void View::settingsPage(const Shelf &s, Settings &menu) {
    constexpr unsigned shade=0x120c26;
    const auto &page=menu.page;
    if(page=="pack"){menu.viewportW=width;menu.viewportH=height;}
    if(page=="pack" && menu.browser.mode!=packs::Browser::Closed) packPage(s,menu);
    else if(page=="pack") draw(s,{});
    else {
    const bool game=page.empty()?!menu.id.empty():page=="cover" || page=="cheats";
    rect(0,0,width,height,ink);
    for (int x=0;x<=width;x+=24) rect(x-1,0,2,height,0x2a204b);
    for (int y=0;y<=height;y+=24) rect(0,y-1,width,2,0x2a204b);
    target(28,14,84,44,Action::Back);
    box(28,14,84,44,lavender);
    text(70,36,label("Back"),13,ink,1);
    text(133,36,label(menu.title),26,yellow,1,width-160,false);

    if (page == "achievements") {
        const auto &set = menu.achievements;
        const auto &g = s.current();
        int bottom = height - 34;
        SDL_Rect clip{0, 64, width, bottom - 64};
        SDL_SetSurfaceClipRect(surface, &clip);
        int y = 114;
        auto noticeLines = wrap(set.detail, 13, 4, width - 60, 5);
        if (!set.warning.empty()) y += 42 + 19 * noticeLines.size();
        std::vector<int> starts, heights, wordWidths;
        for (size_t i = 0; i < set.items.size(); ++i) {
            auto &a = set.items[i];
            if (!i)
                y += 45;
            else if (a.enabled != set.items[i - 1].enabled)
                y += 33;
            starts.push_back(y);
            auto score = a.score(spanish);
            int side = measure(score.substr(0, score.find(" · ")), 13, 1);
            if (!a.enabled) side = std::max(side, measure(a.progress, 12, 0));
            wordWidths.push_back(std::max(48, width - 158 - std::min(130, side)));
            int h = std::max(64, 46 + 18 * int(wrap(a.value, 13, 4, wordWidths.back(), 6).size()));
            heights.push_back(h);
            y += h + 12;
        }
        if (!starts.empty()) {
            int i = std::clamp(menu.cursor, 0, int(starts.size()) - 1);
            menu.scroll =
                std::max(0, std::clamp(menu.scroll, starts[i] + heights[i] + 12 - bottom, starts[i] - 76));
            if (!i) menu.scroll = 0;
        }
        int base = 78 - menu.scroll;
        std::vector<std::pair<string, string>> cells{{g.platform, g.title}};
        if (!set.items.empty()) {
            cells.emplace_back(spanish ? "Desbloqueados" : "Unlocked",
                               std::to_string(set.unlocked) + "/" + std::to_string(set.items.size()));
            cells.emplace_back(spanish ? "Puntos" : "Points",
                               std::to_string(set.earned) + "/" + std::to_string(set.points));
        }
        auto hudWidth=[&](const string &value){return trackedWidth(value,13,0,.06f);};
        float fixed=28+hudWidth("    ")*(cells.size()-1);
        for (auto &[k,v]:cells) fixed+=hudWidth(k+" ")+(k==g.platform?0:hudWidth(v));
        int titleWidth=std::min(int(std::ceil(hudWidth(g.title))),std::max(32,width-56-int(std::ceil(fixed))));
        int hud=std::min(width-56,int(std::round(fixed+titleWidth)));
        rect(28,base,hud,36,0x3d2f6e);
        rect(30,base+2,hud-4,32,shade);
        float pen=42;
        for (auto &[k,v]:cells) {
            text(pen,base+18,k,13,muted,0,0,false,.06f);
            pen+=hudWidth(k+" ");
            text(pen,base+18,v,13,yellow,0,k==g.platform?titleWidth:0,false,.06f);
            pen+=(k==g.platform?std::min(float(titleWidth),hudWidth(v)):hudWidth(v))+hudWidth("    ");
        }
        if (!set.warning.empty()) {
            text(28, base + 62, set.warning, 12, muted, 0, width - 60, false);
            int line = base + 84;
            for (auto &t : noticeLines) {
                text(28, line, t, 13, muted, 4, width - 60, false);
                line += 19;
            }
        }
        for (int i = 0; i < int(set.items.size()); ++i) {
            auto &a = set.items[i];
            int top = starts[i] - menu.scroll, h = heights[i];
            if (top + h < 64 || top - 39 >= bottom) continue;
            if (!i || a.enabled != set.items[i - 1].enabled)
                text(28, top - 19,
                     a.enabled ? (spanish ? "Desbloqueados" : "Unlocked")
                               : (spanish ? "Bloqueados" : "Locked"),
                     11, muted, 0, width - 60, false,.1f);
            int mid = top + h / 2;
            box(28, top, width - 62, h, i == menu.cursor ? yellow : lavender);
            box(42, mid - 20, 40, 40, a.enabled ? mint : 0xe4e1ea);
            if (a.enabled) {
                for (int j = 0; j < 10; ++j)
                    rect(57 + j / 2, mid - 2 + j, 2, 1, ink);
                for (int j = 0; j < 14; ++j)
                    rect(61 + j / 3, mid + 7 - j, 2, 1, ink);
            }
            text(96, top + 23, a.name, 15, ink, 2, wordWidths[i], false);
            int line = top + 44;
            for (auto &t : wrap(a.value, 13, 4, wordWidths[i], 6)) {
                text(96, line, t, 13, soft, 4, width - 195, false);
                line += 18;
            }
            bool progress = !a.enabled && !a.progress.empty();
            auto score = a.score(spanish);
            score = score.substr(0, score.find(" · "));
            int side =
                std::min(130, std::max(measure(score, 13, 1), progress ? measure(a.progress, 12, 0) : 0));
            text(width - 50 - side, mid - (progress ? 8 : 0), score, 13, ink, 1, side, false);
            if (progress) text(width - 50 - side, mid + 9, a.progress, 12, soft, 0, side, false);
            target(28, std::max(64, top), width - 62, std::min(bottom, top + h) - std::max(64, top),
                   Action::Play, i);
        }
        SDL_SetSurfaceClipRect(surface, nullptr);
        rect(0, bottom, width, 34, shade);
        for (int i = 0; i < 6; ++i) {
            rect(33 - i / 2, height - 19 + i, 1 + 2 * (i / 2), 1, yellow);
            rect(52 - i / 2, height - 14 - i, 1 + 2 * (i / 2), 1, yellow);
        }
        string scroll=spanish ? "Desplazar" : "Scroll";
        pen=65;
        text(pen,height-17,scroll,11,muted,0,0,false,.06f);
        pen+=trackedWidth(scroll+"     ",11,0,.06f);
        text(pen,height-17,"B",11,yellow,0,0,false,.06f);
        pen+=trackedWidth("B ",11,0,.06f);
        text(pen,height-17,label("Back"),11,muted,0,0,false,.06f);
        text(width-59,height-17,"V1.0.7",12,yellow,1,0,true,.08f);
        return;
    }
    if(page=="touchLayout") {
        menu.viewportW=width; menu.viewportH=height;
        rect(28,14,84,44,pink);
        rect(31,17,78,38,lavender);
        text(70,36,label("Back"),13,ink,1);
        box(width-217,14,92,44,lavender);
        box(width-114,14,86,44,yellow);
        text(width-171,36,label("Reset"),13,ink,1);
        text(width-71,36,label("Save"),13,ink,1);
        text(16,80,label("Drag to move buttons."),13,muted,4,0,false);
        int span=width*(height-108)/height;
        rect((width-span)/2,96,span,height-108,soft);
        draw_touch(*this,menu.layout,width,height,0,menu.selected,(height-108.f)/height,96);
        if(menu.selected>=0) text(width/2,height-34,label("L/R Choose    D-pad Move    X Reset    A Save    B Back"),11,yellow,0,width-16);
        return;
    }
    SDL_Rect clip{0,64,width,height-98};
    SDL_SetSurfaceClipRect(surface,&clip);
    std::vector<int> positions;
    auto wrap=[&](const string &message) {
        std::istringstream words(label(message));
        std::vector<string> lines;
        string line,word;
        while(words>>word) {
            if(!line.empty() && measure(line+" "+word,13,4)>width-62) {
                lines.push_back(line);
                line.clear();
            }
            if(!line.empty()) line+=" ";
            line+=word;
        }
        if(!line.empty()) lines.push_back(line);
        return lines;
    };
    auto lines=wrap(menu.intro);
    int extra=24*std::max(0,int(lines.size())-(page=="mirror"?2:1));
    int y=78+(game?36:0);
    for (auto &card:menu.cards) {
        if (!card.group.empty()) y+=positions.empty()?15:39;
        positions.push_back(page.empty()?y+16:card.top+extra);
        y+=92;
    }
    int focus=positions[menu.cursor];
    int bottom=height-34;
    int end=focus+(menu.cards[menu.cursor].icon<0?60:88);
    if(end-menu.scroll>bottom) menu.scroll=end-bottom;
    if (focus-menu.scroll<78) menu.scroll=std::max(0,focus-125);
    if (!menu.cursor) menu.scroll=0;
    if (game) {
        auto &g=s.current();
        int span=std::min(width-62,measure(g.title,13,0)+75);
        rect(28,78-menu.scroll,span,36,0x3d2f6e);
        rect(30,80-menu.scroll,span-4,32,shade);
        text(42,96-menu.scroll,g.platform,13,muted,0,38,false,.06f);
        text(81,96-menu.scroll,g.title,13,yellow,0,span-60,false,.06f);
    }
    auto note=[&](int top,string value,int size=13,int font=4) {
        text(28,top-menu.scroll,label(value),size,muted,font,width-62,false,font==0?.1f:0);
    };
    auto hud=[&](int top,string name,string value,int span=0) {
        auto tracked=[&](const string &s) {return trackedWidth(s,13,0,.06f);};
        int w=std::lround(tracked(label(name)));
        if(!span) span=std::min(width-62,int(std::ceil(tracked(label(value))+tracked(label(name)+" ")))+28);
        top-=menu.scroll;
        rect(28,top,span,36,0x3d2f6e);
        rect(30,top+2,span-4,32,shade);
        text(42,top+18,label(name),13,muted,0,w+2,false,.06f);
        text(42+tracked(label(name)+" "),top+18,label(value),13,yellow,0,span-30-w,false,.06f);
    };
    int lineY=page=="shader"?132:88;
    for(auto &line:lines) { note(lineY,line); lineY+=24; }
    if(page=="artwork") hud(114+extra,"Artwork folder",menu.status);
    if(page=="mirror") {
        hud(138+extra,"Folder",menu.status);
        int pos=278+extra+(menu.cards.size()>1?62:0);
        note(pos,"What's stored",11,0);
        int paragraphIndex=0;
        for(auto paragraph:{"One folder per game (platform and ROM checksum) with game.sav, states/ and pack.json. Games always run from the device's copy, which is copied here after each save, on pause and on quit. Companion packs and the ROM list are not copied. Choose an empty folder, or one that already has GBADuo saves.",
                            "To bring in a save from another emulator, put it in this folder (or in a gba / gbc / gb folder inside it), named like the ROM, for example Pokemon Emerald.sav. It is used the next time you play that game, but only if the game has no GBADuo save yet. The file itself is not changed.",
                            "If a save changed in both places, the newer one is kept and the other is saved next to it as game.sav.conflict-<time>. Nothing is lost."}) {
            int row=0;
            for(auto &line:wrap(paragraph)) {
                pos+=24;
                note(pos+(paragraphIndex==0?-1-row/2:paragraphIndex==1?-row:0),line);
                ++row;
            }
            pos+=paragraphIndex++==0?20:2;
        }
    }
    if(page=="steam") note(118+extra,"API key",11,0);
    if(page=="art") {
        note(226+extra,"Scrape",11,0);
        note(373+extra,menu.replace?"Replaces existing covers, except those you removed.":"Skips games that already have a cover, and games whose cover you removed.");
    }
    if(page=="cover") note(132,menu.status);
    if(page=="cheats") note(menu.cards[1].key=="cheatList"?320:228,"Cheat changes apply the next time you start this game.");
    if(page=="shader") {
        hud(78,"In use",menu.status,width-62);
        int x=80+measure(label("In use")+label(menu.status),13,0)+int(.78f*(label("In use").size()+label(menu.status).size()));
        text(x+1,96-menu.scroll,label("From"),13,muted,0,0,false,.06f);
        auto active=menu.prefs.get(menu.id.empty()?"shader":menu.id+".shader");
        if(active.empty() || active=="0" || active=="off") active=menu.prefs.get("shader");
        text(x+51,96-menu.scroll,active.size()>41?active.substr(41):label("Built-in"),13,yellow,0,width-x-100,false,.06f);
        note(170+extra,"Built-in",11,0);
    }
    if(page=="ra") {
        if(menu.status.empty()) {
            note(118+extra,"Username",11,0);
            note(198+extra,"Password",11,0);
        } else hud(114+extra,"Player",menu.status);
        int pos=positions.back()+92;
        for(auto paragraph:{"Turning Hardcore on disables cheats immediately and clears their enabled status for all games. Restrictions on saving and loading states, rewind, fast-forward and packs that can change games apply from the next game you start.",
              ra_hardcore(true)?"Hardcore unlocks are enabled for games started in Hardcore mode.":
              "Unlocks still count as softcore for now: RetroAchievements has to approve GBADuo before hardcore points are recorded.",
              "GBADuo keeps the login token RetroAchievements gives it, never your password. It goes online only while you're logged in, to identify each game you start and send your unlocks."}) {
            int row=0;
            for(auto &line:wrap(paragraph)) {note(pos+std::lround(row*23.5f),line);++row;}
            pos+=std::lround(row*23.5f)+4;
        }
    }
    if(page=="about") {
        hud(78,"GBADuo","V1.0.7",273);
        text(199,96-menu.scroll,"Build",13,muted,0,0,false,.06f);
        text(254,96-menu.scroll,"024",13,yellow,0,0,false,.06f);
        int t=140-menu.scroll;
        box(28,t,width-62,117,lavender);
        box(38,t+10,width-82,97,purple,0);
        rect(41,t+13,width-88,91,lavender);
        box(52,t-18,106,34,yellow);
        text(103,t-2,"GBADuo",14,ink,1,0,true,.08f);
        text(58,t+42,label("Play GBA, GBC and GB games with a companion screen on a dual-screen handheld."),15,ink,4,width-120,false);
        text(58,t+75,label("Fan-made, not affiliated with Nintendo. Use your own legally dumped ROMs."),13,ink,4,width-120,false);
        int credits=positions.back()+84;
        note(credits,"Built with",11,0);
        for(auto &line:wrap("mGBA (MPL 2.0) emulates the games. Lua 5.4 (MIT) runs companion pack scripts. rcheevos (MIT) runs RetroAchievements. Fonts: Silkscreen and IBM Plex Mono (SIL Open Font License 1.1). Linux uses SDL3, FreeType, libpng, libjpeg, libcurl, json-c and zlib.")) {
            credits+=23;
            note(credits,line);
        }
    }
    for (int i=0;i<int(menu.cards.size());++i) {
        const auto &card=menu.cards[i];
        int top=positions[i]-menu.scroll;
        if (!card.group.empty()) text(28,top-23,label(card.group),11,muted,0,width-60,false,.1f);
        if (top+76<64 || top>=bottom) continue;
        bool focused=i==menu.cursor;
        if(card.icon<0) {
            bool field=card.key=="editKey" || card.key=="username" || card.key=="password";
            auto value=label(card.title);
            int span=field?width-62:std::min(width-62,measure(value,15,1)+40);
            if(!card.disabled)target(28,std::max(top,64),span,std::min(top+48,bottom)-std::max(top,64),Action::Play,i);
            int buttonHeight=field?47:48;
            rect(28,top,span,buttonHeight,focused?pink:ink);
            rect(31,top+3,span-6,buttonHeight-6,card.tile);
            text(28+span/2,top+23,value,15,ink,1,span-12);
            continue;
        }
        int x=focused?26:28;
        if (focused) top-=2;
        if(!card.disabled)target(x,std::max(top,64),width-62,std::min(top+76,bottom)-std::max(top,64),Action::Play,i);
        box(x,top,width-62,76,focused?yellow:card.disabled && page.empty()?0xa8a3bc:lavender);
        box(x+16,top+14,48,48,card.tile);
        for(int j=0;j<26;++j) for(int k=0;k<26;++k) {
            unsigned a=settingsIcons[j][card.icon*26+k];
            if (!a) continue;
            unsigned rgb=0;
            for(int shift:{0,8,16})
                rgb|=((((ink>>shift)&255)*a+((card.tile>>shift)&255)*(255-a))/255)<<shift;
            rect(x+27+k,top+25+j,1,1,rgb);
        }
        text(x+80,top+28,label(card.title),16,ink,1,width-183,false,.04f);
        text(x+80,top+48,label(card.summary),13,soft,4,width-183,false);
        for(int j=0;j<8;++j) rect(x+width-91+j,top+35+j/2,1,8-2*(j/2),ink);
    }
    SDL_SetSurfaceClipRect(surface,nullptr);
    rect(0,bottom,width,34,shade);
    int line=height-17;
    auto hintWidth=[&](const string &s) { return trackedWidth(s,11,0,.06f); };
    float hint=28;
    if(page!="about") {
        for(int i=0;i<6;++i) {
            rect(33-i/2,line-2+i,1+2*(i/2),1,yellow);
            rect(52-i/2,line+3-i,1+2*(i/2),1,yellow);
        }
        text(65,line,label("Choose"),11,muted,0,0,false,.06f);
        hint=65+hintWidth(label("Choose")+"     ");
    }
    auto action=[&](string key,string name) {
        text(hint,line,key,11,yellow,0,0,false,.06f);
        text(hint+hintWidth(key+" "),line,label(name),11,muted,0,0,false,.06f);
        hint+=hintWidth(key+" "+label(name)+"     ");
    };
    action("A",page=="ra"?"Select":page=="mapping" || page=="hotkeys"?"Change":page=="shader" || page=="cover" || (game && page.empty())?"Pick":"Open");
    if(page=="hotkeys") action("Y","Clear");
    action("B","Back");
    text(width-59,line,"V1.0.7",12,yellow,1,0,true,.08f);

    }
    if (!menu.items.empty() || !menu.editing.empty()) {
        SDL_Surface *dim=SDL_CreateSurface(1,1,SDL_PIXELFORMAT_ARGB8888);
        if (dim) {
            SDL_FillSurfaceRect(dim,nullptr,menu.confirming()?0x80000000:0x4d000000);
            SDL_SetSurfaceBlendMode(dim,SDL_BLENDMODE_BLEND);
            SDL_BlitSurfaceScaled(dim,nullptr,surface,nullptr,SDL_SCALEMODE_NEAREST);
            SDL_DestroySurface(dim);
        }
    }
    if (!menu.items.empty()) {
        int left=width/2-190;
        if(page=="grids" && !menu.pending.empty()) {
            left=width/2-90;
            if(auto img=read_cover(menu.pending)) {
                float scale=std::min(180.f/img->w,(height-110.f)/img->h);
                int w=std::max(1,int(scale*img->w)),h=std::max(1,int(scale*img->h));
                SDL_Rect dest{left-110-w/2,height/2-h/2,w,h};
                box(dest.x-4,dest.y-4,w+8,h+8,lavender);
                SDL_BlitSurfaceScaled(img,nullptr,surface,&dest,SDL_SCALEMODE_LINEAR);
                SDL_DestroySurface(img);
            }
        }
        targets.clear();
        target(0,0,width,height,Action::Back);
        std::vector<string> labels;
        for (auto &item : menu.items) labels.push_back(label(item));
        auto &hits=menu.dialogHits;
        auto bounds=menu.dialogBounds=menu.confirming()
            ? alert(label(menu.dialog),label(menu.dialogMessage),labels,menu.choice,hits)
            : picker(left,label(menu.dialog),labels,menu.choice,hits);
        target(bounds.x,bounds.y,bounds.w,bounds.h,Action::None);
        for(int i=0;i<int(hits.size());++i) {
            auto r=hits[i];
            if(r.h>0) target(r.x,r.y,r.w,r.h,Action::Play,i);
        }
    }
    if(!menu.editing.empty()) {
        targets.clear();
        int cy=menu.keyboardIndex>=0?height/2-100:height/2;
        int span=std::min(width-56,660), left=(width-span)/2;
        rect(left,cy-63,span,126,0x7b6bb5);
        rect(left+3,cy-60,span-6,120,ink);
        auto title=menu.editing=="editKey"?"API key":menu.editing=="username"?"Username":
                   menu.editing=="password"?"Password":"Search";
        text(left+16,cy-39,label(title),15,yellow,1,span-32,false,.08f);
        box(left+16,cy-20,span-32,44,0xfffcf5);
        bool hidden=menu.editing=="editKey" || menu.editing=="password";
        auto value=hidden ? string(SDL_utf8strlen(menu.draft.c_str()),'*') : menu.draft;
        value+="_";
        SDL_Rect field{left+28,cy-16,span-56,36};
        SDL_SetSurfaceClipRect(surface,&field);
        text(field.x+std::min(0,field.w-measure(value,15,4)),cy+2,value,15,ink,4,0,false);
        SDL_SetSurfaceClipRect(surface,nullptr);
        text(left+16,cy+42,spanish ? "Start OK    B Cancelar    X Borrar    Y Mayús    L Espacio"
                                   : "D-pad Keys    Start OK    B Cancel    X Delete    Y Shift    L Space",
             11,muted,0,span-32,false,.06f);
        if(menu.keyboardIndex>=0) {
            auto chars=menu.alphabet();
            for(int i=0;i<50;++i) {
                int x=width/2-245+49*(i%10),y=cy+66+i/10*39;
                box(x,y,48,39,i==menu.keyboardIndex?yellow:lavender,2);
                text(x+24,y+19,chars.substr(i,1),17,ink,2);
            }
        }
    }
    if (!menu.notice.empty()) {
        box(15,height-86,width-30,46,pale);
        text(width/2,height-63,label(menu.notice),14,ink,2,width-50);
    }
}

bool View::pointer(SDL_Renderer *renderer,const SDL_Event &event,Shelf &s,Picker &picker,Settings &menu,Action &out) {
    if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_FINGER_CANCELED ||
       event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        if(dragging) previous=-1;
        tracking=dragging=false;
    }
    if(!picker.open && menu.open && (menu.page=="pack" || menu.page=="touchLayout")) return false;
    if(event.type==SDL_EVENT_MOUSE_WHEEL) {
        if(event.wheel.y)out=event.wheel.y>0?Action::Up:Action::Down;
        return true;
    }
    bool motion=event.type==SDL_EVENT_FINGER_MOTION || event.type==SDL_EVENT_MOUSE_MOTION;
    bool finger=event.type==SDL_EVENT_FINGER_DOWN || event.type==SDL_EVENT_FINGER_UP || event.type==SDL_EVENT_FINGER_MOTION;
    if(motion && (!tracking || (!finger && event.motion.which==SDL_TOUCH_MOUSEID)))return false;
    if(!finger && !motion && event.type!=SDL_EVENT_MOUSE_BUTTON_DOWN && event.type!=SDL_EVENT_MOUSE_BUTTON_UP)return false;
    if(!finger && !motion && (event.button.which==SDL_TOUCH_MOUSEID || event.button.button!=SDL_BUTTON_LEFT))return false;
    SDL_Event e=event;
    if(!SDL_ConvertEventToRenderCoordinates(renderer,&e))return false;
    SDL_Point p{int(finger?e.tfinger.x:motion?e.motion.x:e.button.x),int(finger?e.tfinger.y:motion?e.motion.y:e.button.y)};
    auto id=finger?e.tfinger.fingerID:0;
    if(e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if(tracking && id!=fingerId)return false;
        anchor=position;
        velocity=0;
        sampleTime=SDL_GetTicks();
        origin=p;
        fingerId=id;
        tracking=true;
        return true;
    }
    if(!tracking || fingerId!=id)return false;
    int dx=p.x-origin.x,dy=p.y-origin.y;
    if(!menu.open && !picker.open && !s.split && !s.visible.empty() &&
       (dragging || (motion && std::abs(dx)>10 && std::abs(dx)>std::abs(dy)))) {
        auto now=SDL_GetTicks();
        auto elapsed=now-sampleTime;
        float last=float(s.visible.size()-1);
        float next=std::clamp(anchor-dx/158.f,0.f,last);
        if(elapsed>100)velocity=0;
        if(next!=position) {
            float speed=(next-position)/std::max(8.f,float(elapsed));
            velocity=.4f*velocity+.6f*std::clamp(speed,-.024f,.024f);
            sampleTime=now;
        }
        position=next;
        dragging=motion;
        tracking=motion;
        if(!motion) {
            s.cursor=int(std::round(std::clamp(position+velocity*170.f,0.f,last)));
            previous=s.cursor;
            startCursor=position;
            started=now;
            duration=220+Uint64(80*std::abs(position-s.cursor));
        }
        return true;
    }
    if(motion)return false;
    tracking=false;
    if(std::abs(dx)>10 || std::abs(dy)>10) {
        if(!menu.open && !picker.open && !s.split && std::abs(dx)>std::abs(dy))
            out=dx>0?Action::Left:Action::Right;
        else if(std::abs(dy)>std::abs(dx))out=dy>0?Action::Up:Action::Down;
        return true;
    }
    for(auto it=targets.rbegin();it!=targets.rend();++it) {
        if(!SDL_PointInRect(&p,&it->rect))continue;
        if(!SDL_PointInRect(&origin,&it->rect))return true;
        int i=it->index;
        out=it->action;
        if(i<0)return true;
        if(picker.open)picker.cursor=i;
        else if(menu.open) {
            if(menu.items.empty())menu.cursor=i;
            else menu.choice=i;
        } else if(s.cursor!=i) {
            s.cursor=i;
            out=Action::None;
        }
        break;
    }
    return true;
}

bool View::present(SDL_Renderer *renderer, const Shelf &s, const Picker &picker, Settings *menu) {
    targets.clear();
    if (menu) {
        spanish=menu->prefs.spanish();
    }
    if (!face[4]) return SDL_SetError("Missing fonts beside the executable");
    int w, h;
    if (!SDL_GetRenderOutputSize(renderer, &w, &h) || h <= 0) return false;
    int logicalHeight = std::clamp(h,480,540);
    int target = std::clamp(w * logicalHeight / h, 600, 1440);
    if((clockVisible || (menu && menu->open && menu->page=="pack")) && w>0 && w<h){
        target=600;
        logicalHeight=std::min(1440,h*target/w);
    }
    if (target != width || logicalHeight != height) {
        height = logicalHeight;
        SDL_DestroySurface(surface);
        width = target;
        surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
    }
    if (!surface) return false;
    if (picker.open || s.split || s.visible.empty() || s.filter != previousFilter) previous = -1;
    if (s.cursor != previous) {
        dragging=false;
        duration=220;
        startCursor = previous >= 0 && std::abs(previous-s.cursor) <= width/316 ? position : s.cursor;
        started = SDL_GetTicks();
    }
    previous = picker.open || s.split ? -1 : s.cursor;
    previousFilter = s.filter;
    if(clockVisible && menu){previous=-1;clockPage(s,menu->prefs);}
    else if (menu && menu->open && !picker.open) {
        previous=-1;
        settingsPage(s,*menu);
    } else draw(s, picker);
    SDL_Texture *frame = SDL_CreateTextureFromSurface(renderer, surface);
    if (!frame) return false;
    bool ok = SDL_SetRenderLogicalPresentation(renderer, width, height, SDL_LOGICAL_PRESENTATION_LETTERBOX)
        && SDL_RenderClear(renderer) && SDL_RenderTexture(renderer, frame, nullptr, nullptr);
    ok=ok && frontend_present(renderer);
    SDL_DestroyTexture(frame);
    return ok;
}

SDL_Surface *View::companion(const Game &game,bool blank) {
    if(!face[4]) return nullptr;
    SDL_DestroySurface(surface);
    width=720; height=540;
    surface=SDL_CreateSurface(width,height,SDL_PIXELFORMAT_ARGB8888);
    if(!surface) return nullptr;
    rect(0,0,width,height,blank?0:ink);
    cart(360,blank?270:237,blank?170:262,game,false);
    if(blank) SDL_SetSurfaceColorMod(surface,80,80,80);
    else {
        text(360,56,"GBADuo",23,yellow,1);
        text(360,410,game.title,21,lavender,1,width-48);
        text(360,450,game.platform+"  "+game.code,16,muted,2);
    }
    auto result=surface;
    surface=nullptr;
    width=height=0;
    return result;
}

void View::clockPage(const Shelf &s,const Preferences &prefs) {
    constexpr unsigned shade=0x120c26;
    rect(0,0,width,height,ink);
    for(int x=0;x<width;x+=24)rect(x-1,0,2,height,0x2a204b);
    for(int y=0;y<height;y+=24)rect(0,y-1,width,2,0x2a204b);

    auto now=std::time(nullptr);
    std::tm local{};
    localtime_r(&now,&local);
    char time[32],date[128],duration[64];
    std::strftime(time,sizeof time,"%H:%M",&local);
    std::strftime(date,sizeof date,"%A %e %B",&local);
    for(auto &c:date)if(c)c=SDL_toupper(static_cast<unsigned char>(c));else break;
    int x=width/2,y=height/2-161;
    auto outlined=[&](int left,int baseline,const string &value,int size,int font,unsigned color){
        for(int i=-2;i<=2;++i)for(int j=-2;j<=4;++j)
            if(i==-2 || i==2 || j==-2 || j==4)text(left+i,baseline+j,value,size,shade,font);
        text(left,baseline,value,size,color,font);
    };
    int half=measure("GBA",30,1)/2;
    outlined(x-half,y+16,"GBA",30,1,0xb3a3eb);
    outlined(x+half,y+16,"DUO",30,1,yellow);
    outlined(x,y+88,time,64,2,yellow);
    text(x,y+140,date,15,muted,4);
    unsigned minutes=SDL_strtoull(prefs.get("playtimeMs").c_str(),nullptr,10)/60000;
    if(minutes<60)SDL_snprintf(duration,sizeof duration,"%um",minutes);
    else if(minutes>=6000)SDL_snprintf(duration,sizeof duration,"%uh",minutes/60);
    else SDL_snprintf(duration,sizeof duration,"%uh %02um",minutes/60,minutes%60);
    int pct=-1;
    auto power=SDL_GetPowerInfo(nullptr,&pct);
    string battery=pct<0?"—":std::to_string(pct)+"%";
    if(pct>=0 && (power==SDL_POWERSTATE_CHARGING || power==SDL_POWERSTATE_CHARGED))battery+=" +";
    auto tile=[&](int i,string name,string value){
        int w=(width-68)/2,left=28+(i%2)*(w+12),top=y+174+(i/2)*80;
        box(left,top,w,68,lavender);
        text(left+14,top+19,name,12,soft,4,w-28,false);
        text(left+14,top+44,value.empty()?"—":value,20,ink,2,w-28,false);
    };
    tile(0,spanish?"JUEGOS":"GAMES",std::to_string(s.games.size()));
    tile(1,spanish?"TIEMPO DE JUEGO":"PLAYTIME",duration);
    tile(2,spanish?"ÚLTIMO JUEGO":"LAST PLAYED",prefs.get("lastPlayedTitle"));
    tile(3,spanish?"BATERÍA":"BATTERY",battery);
}
