#include "handheld.h"
#include "shader.h"
#include "ambient.h"
#include "pixels.h"
#include "achievements.h"
#include "options.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <vector>

SDL_FRect screen_fit(int width, int height, int w, int h, int aspect, bool integer) {
    float ratio = aspect==1 ? 4.f/3 : aspect==2 ? 16.f/9 : aspect==3 ? float(width)/height : float(w)/h;
    int x = std::min(width,int(std::round(height*ratio)));
    int y = std::min(height,int(std::round(width/ratio)));
    if (integer) {
        x = std::max(1,x/w)*w;
        y = std::max(1,y/h)*h;
    }
    return {float((width-x)/2),float((height-y)/2),float(x),float(y)};
}

struct PlayerLabel {
    SDL_Texture *texture=nullptr;
    string value;
    int span=0, limit=0;
    Uint64 start=0;
    ~PlayerLabel() { if(texture) SDL_DestroyTexture(texture); }

    void draw(SDL_Renderer *renderer,const char *text,int width,int height,bool note) {
        if(!text || !*text) { value.clear(); return; }
        if(value!=text || width!=span || height!=limit || !texture) {
            PixelCanvas canvas;
            if(!canvas.face[2])return;
            int size=note?14:12, pad=note?12:6, line=size+4;
            auto lines=canvas.wrap(text,size,2,std::max(32,width-2*pad-36),std::max(1,(height-52)/line));
            int w=0;
            for(auto &row:lines)w=std::max(w,canvas.measure(row,size,2));
            w+=2*pad;
            int h=int(lines.size())*line+(note?16:4);
            if(!canvas.resize(w+(note?4:0),h+(note?4:0)))return;
            SDL_FillSurfaceRect(canvas.surface,nullptr,note?0u:0x5a241a45u);
            if(note) {
                canvas.rect(4,4,w,h,0x241a45);
                canvas.rect(0,0,w,h,0xf3c234);
                canvas.rect(3,3,w-6,h-6,0x241a45);
            }
            int y=(note?8:2)+line/2;
            for(auto &row:lines) {
                canvas.text(pad,y,row,size,0xfdf6e1,2,0,false);
                y+=line;
            }
            if(texture)SDL_DestroyTexture(texture);
            texture=SDL_CreateTextureFromSurface(renderer,canvas.surface);
            if(!texture)return;
            SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
            value=text;span=width;limit=height;start=SDL_GetTicks();
        }
        if(note)SDL_SetTextureAlphaMod(texture,Uint8(std::min<Uint64>(150,SDL_GetTicks()-start)*255/150));
        SDL_FRect dst{16,16,float(texture->w),float(texture->h)};
        SDL_RenderTexture(renderer,texture,nullptr,&dst);
    }
};

struct Picture {
    PlayerLabel meter,note;
    SDL_Texture *controls = nullptr;
    unsigned held = 0;
    SDL_Renderer *renderer;
    SDL_Texture *texture = nullptr;
#ifdef GBADUO_SLANG
    Effect *effect=nullptr;
    SDL_Texture *processed=nullptr;
    std::vector<Uint32> filtered;
#endif
    AmbientFrame light{};
    Options opt;
    int w,h;
    std::vector<Uint32> frame, output, scratch, lut;
    Uint64 last = SDL_GetTicks();
    clock_t cpu = clock();
    int frames = 0;
    char overlay[64] = {};
};

static Uint32 rgb(int r,int g,int b) { return r | g<<8 | b<<16; }

// Android color_correction.glsl, tabulated once for the native 15-bit palette.
static Uint32 correct(int mode, int r, int g, int b) {
    if (mode==2) return rgb((26*r+4*g+2*b)/32,(24*g+8*b)/32,(6*r+4*g+22*b)/32);
    auto linear=[](int v){return std::pow(v/255.,2.7)*.99;};
    auto encode=[](double v){return int(std::round(255*std::pow(std::min(v,1.),.4625)));};
    double x=linear(r), y=linear(g), z=linear(b);
    return rgb(encode(.84*x+.18*y),encode(.09*x+.67*y+.26*z),encode(.15*x+.10*y+.73*z));
}

Picture *picture_create(SDL_Renderer *renderer,int w,int h,const Options *o) {
    auto p = new Picture{};
    p->renderer=renderer;
    p->opt=*o;
    p->w=w;
    p->h=h;
    int scale = o->shader ? 2 : 1;
    p->texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_XBGR8888,SDL_TEXTUREACCESS_STREAMING,w*scale,h*scale);
    if (!p->texture || !SDL_SetTextureScaleMode(p->texture,SDL_SCALEMODE_NEAREST) ||
        !SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED)) {
        picture_destroy(p);
        return nullptr;
    }
#ifdef GBADUO_SLANG
    p->effect=effect_create(*o);
#endif
    p->frame.resize(w*h);
    if (o->shader) p->output.resize(4*w*h);
    if (o->tilt) p->scratch.resize(w*h);
    if (o->color) {
        auto expand=[](int v){return (v&31)*255/31;};
        for(int i=0;i<32768;++i) p->lut.push_back(correct(o->color,expand(i),expand(i>>5),expand(i>>10)));
    }
    return p;
}

bool picture_effects(Picture *p) {
#ifdef GBADUO_SLANG
    return p->effect!=nullptr;
#else
    return false;
#endif
}
void picture_light(Picture *p,const AmbientFrame *light) { p->light=*light; }

static void blur(Picture &p) {
    for(int axis=0;axis<2;++axis) {
        for(int y=0;y<p.h;++y) {
            float focus=p.opt.tilt==1?.45f:.35f;
            float u=std::clamp((std::abs((2.f*y+1)/p.h-1)-focus)/(1-focus),0.f,1.f);
            float radius=(p.opt.tilt==1?5:12)*p.h/960.f*u*u*(3-2*u);
            if (radius==0) {
                std::copy_n(p.frame.data()+y*p.w,p.w,p.scratch.data()+y*p.w);
                continue;
            }
            for(int x=0;x<p.w;++x) {
                int r=0,g=0,b=0;
                constexpr int weights[]={8,25,54,86,100,86,54,25,8};
                for(int i=-4;i<=4;++i) {
                    int d=std::round(i*radius/4);
                    int pos=axis?std::clamp(y+d,0,p.h-1)*p.w+x:y*p.w+std::clamp(x+d,0,p.w-1);
                    auto c=p.frame[pos];
                    r+=(c&255)*weights[i+4];
                    g+=((c>>8)&255)*weights[i+4];
                    b+=((c>>16)&255)*weights[i+4];
                }
                p.scratch[y*p.w+x]=rgb(r/446,g/446,b/446);
            }
        }
        p.frame.swap(p.scratch);
    }
}

static void filter(Picture &p) {
    auto &f=p.frame;
    int w=p.w,h=p.h;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        int i=y*w+x, j=y*4*w+2*x;
        auto c=f[i];
        auto a=c,b=c,d=c,e=c;
        if (p.opt.shader==3) {
            auto l=x?f[i-1]:c, r=x<w-1?f[i+1]:c, t=y?f[i-w]:c, u=y<h-1?f[i+w]:c;
            if(l!=r && t!=u) {
                if(l==t) a=l;
                if(r==t) b=r;
                if(l==u) d=l;
                if(r==u) e=r;
            }
        } else if (p.opt.shader==2) a=b=(c&0xfefefe)>>1;
        else a=b=d=rgb((c&255)*9/10,((c>>8)&255)*9/10,((c>>16)&255)*9/10);
        p.output[j]=a; p.output[j+1]=b;
        p.output[j+2*w]=d; p.output[j+2*w+1]=e;
    }
}

bool picture_draw(Picture *p,const Uint32 *pixels,unsigned touch,const char *message,Achievements *ra,bool present) {
    int w,h;
    if(!SDL_GetRenderOutputSize(p->renderer,&w,&h) || w<=0 || h<=0) return true;
    auto box=screen_fit(w,h,p->w,p->h,p->opt.aspect,p->opt.integer);
    auto texture=p->texture;
    int pitch=p->w*(p->opt.shader?8:4);
#ifdef GBADUO_SLANG
    if(p->effect && (p->light.active || p->opt.shader || p->opt.tilt || p->opt.color || p->opt.preset[0] ||
       (!p->opt.integer && (int(box.w)%p->w || int(box.h)%p->h))) && box.w>=1 && box.h>=1 && box.w*box.h<=4096*2160) {
        int width=int(box.w),height=int(box.h);
        if(!p->processed || p->processed->w!=width || p->processed->h!=height) {
            if(p->processed) SDL_DestroyTexture(p->processed);
            p->processed=SDL_CreateTexture(p->renderer,SDL_PIXELFORMAT_XBGR8888,SDL_TEXTUREACCESS_STREAMING,width,height);
            p->filtered.resize(width*height);
        }
        if(p->processed && effect_draw(p->effect,pixels,p->w,p->h,p->filtered.data(),width,height,&p->light)) {
            pixels=p->filtered.data();
            pitch=width*4;
            texture=p->processed;
        } else {
            effect_destroy(p->effect);
            p->effect=nullptr;
        }
    }
#endif
    if (texture==p->texture && (p->opt.color || p->opt.tilt || p->opt.shader)) {
        for(int i=0;i<p->w*p->h;++i) {
            auto c=pixels[i];
            p->frame[i]=p->opt.color?p->lut[((c>>3)&31)|((c>>6)&992)|((c>>9)&31744)]:c;
        }
        if(p->opt.tilt) blur(*p);
        if(p->opt.shader) filter(*p);
        pixels=p->opt.shader?p->output.data():p->frame.data();
    }
    SDL_SetRenderDrawColor(p->renderer,0,0,0,255);
    if(!SDL_UpdateTexture(texture,nullptr,pixels,pitch) ||
       !SDL_RenderClear(p->renderer) || !SDL_RenderTexture(p->renderer,texture,nullptr,&box)) return false;
    if(p->opt.perf) {
        ++p->frames;
        auto now=SDL_GetTicks();
        if(now-p->last>=1000) {
            double dt=(now-p->last)/1000.;
            auto cpu=clock();
            double usage=100.*(cpu-p->cpu)/CLOCKS_PER_SEC/dt/std::max(1,SDL_GetNumLogicalCPUCores());
            SDL_snprintf(p->overlay,sizeof p->overlay,p->opt.perf==1?"FPS %.0f":"FPS %.0f  CPU %.0f%%",p->frames/dt,std::clamp(usage,0.,100.));
            p->frames=0; p->cpu=cpu; p->last=now;
        }
        p->meter.draw(p->renderer,p->overlay,w,h,false);
    }
    if(p->opt.touch) {
        if(!p->controls || p->held!=touch || p->controls->w!=w || p->controls->h!=h) {
            PixelCanvas canvas;
            if(canvas.resize(w,h)) {
                SDL_FillSurfaceRect(canvas.surface,nullptr,0);
                draw_touch(canvas,p->opt.layout,w,h,touch,-1);
                if(p->controls) SDL_DestroyTexture(p->controls);
                p->controls=SDL_CreateTextureFromSurface(p->renderer,canvas.surface);
                p->held=touch;
            }
        }
        if(p->controls) SDL_RenderTexture(p->renderer,p->controls,nullptr,nullptr);
    }
    p->note.draw(p->renderer,message,w,h,true);
    ra_draw(ra,p->renderer);
    return !present || frontend_present(p->renderer);
}

void picture_destroy(Picture *p) {
#ifdef GBADUO_SLANG
    effect_destroy(p->effect);
    if(p->processed) SDL_DestroyTexture(p->processed);
#endif
    if (p->texture) SDL_DestroyTexture(p->texture);
    if (p->controls) SDL_DestroyTexture(p->controls);
    delete p;
}
