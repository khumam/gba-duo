#include "touch.h"
#include "pixels.h"
#include <algorithm>
#include <cmath>
#include <sstream>

// Same geometry and key bits as controls/TouchControls.kt, in viewport coordinates.
namespace {
struct Button { float x,y,a,b; unsigned bits; const char *label; };
struct Pad {
    float r;
    Button buttons[8];
    Pad(const Layout &layout,float w,float h):
        r(std::clamp(h*.075f,26.f,40.f)),
        buttons{{20+r*2.3f,h-20-r*2.3f,r*2.3f,r*2.3f,240,""},
            {w-20-r,h-20-r*3.05f,r,r,1,"A"},{w-20-3.4f*r,h-20-r*1.55f,r,r,2,"B"},
            {20+.7f*r,32+2.1f*r,.6f*r,.6f*r,TOUCH_MENU,"="},
            {20+1.7f*r,20+.75f*r,1.7f*r,.75f*r,512,"L"},
            {w-20-1.7f*r,20+.75f*r,1.7f*r,.75f*r,256,"R"},
            {w/2-1.3f*r,h-12-.425f*r,1.1f*r,.425f*r,4,"SELECT"},
            {w/2+1.3f*r,h-12-.425f*r,1.1f*r,.425f*r,8,"START"}} {
        for(int i=0;i<8;++i) {
            auto &b=buttons[i];
            auto p=layout.pos[i];
            if(p.x>0 && p.y>0) {
                b.x=std::clamp(w*p.x,b.a,std::max(b.a,w-b.a));
                b.y=std::clamp(h*p.y,b.b,std::max(b.b,h-b.b));
            }
        }
    }
};
}
Layout decode_layout(const std::string &value) {
    std::istringstream in(value);
    Layout layout{};
    for(auto &p:layout.pos) {
        float x,y;
        if(!(in>>x>>y)) break;
        if(x>0 && y>0 && x<=1 && y<=1) p={x,y};
    }
    return layout;
}
std::string encode_layout(const Layout &layout) {
    std::ostringstream out;
    for(auto p:layout.pos) out<<p.x<<" "<<p.y<<" ";
    return out.str();
}
void move_button(Layout &layout,int i,float w,float h,float dx,float dy) {
    auto b=Pad(layout,w,h).buttons[i];
    layout.pos[i]={std::clamp(b.x+dx,b.a,w-b.a)/w,std::clamp(b.y+dy,b.b,h-b.b)/h};
}
int touched_button(const Layout &layout,float w,float h,float x,float y) {
    Pad pad(layout,w,h);
    for(int i=7;i>=0;--i) {
        auto &b=pad.buttons[i];
        if(std::abs(x-b.x)<=b.a && std::abs(y-b.y)<=b.b) return i;
    }
    return -1;
}
unsigned touch_hit(const Layout *layout,float w,float h,float x,float y) {
    Pad pad(*layout,w,h);
    auto d=pad.buttons[0];
    float dx=x-d.x,dy=y-d.y,dist=std::hypot(dx,dy);
    if(dist<=d.a*1.3f && dist>=d.a*.18f) {
        return (std::abs(dx)>.414214f*std::abs(dy)?(dx>0?16:32):0) |
               (std::abs(dy)>.414214f*std::abs(dx)?(dy>0?128:64):0);
    }
    unsigned bits=0;
    for(int i=1;i<=3;++i) {
        auto b=pad.buttons[i];
        if(std::hypot(x-b.x,y-b.y)<=b.a*1.25f) bits|=b.bits;
    }
    if(bits) return bits;
    for(int i=4;i<8;++i) {
        auto b=pad.buttons[i];
        if(std::abs(x-b.x)<=b.a+.3f*pad.r && std::abs(y-b.y)<=b.b+.3f*pad.r) return b.bits;
    }
    return 0;
}
unsigned touch_input(Contacts *c,const Layout *layout,SDL_Renderer *renderer,SDL_Event *e) {
    int w,h;
    SDL_GetRenderOutputSize(renderer,&w,&h);
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) *c={};
    if(e->type==SDL_EVENT_FINGER_DOWN || e->type==SDL_EVENT_FINGER_UP ||
       e->type==SDL_EVENT_FINGER_CANCELED || e->type==SDL_EVENT_FINGER_MOTION) {
        auto &f=e->tfinger;
        int slot=-1;
        for(int i=1;i<=10;++i) {
            if(c->ids[i]==f.fingerID) {slot=i;break;}
            if(!c->bits[i]) slot=i;
        }
        if(slot>0) {
            c->ids[slot]=f.fingerID;
            c->bits[slot]=e->type==SDL_EVENT_FINGER_UP || e->type==SDL_EVENT_FINGER_CANCELED?0:
                touch_hit(layout,w,h,w*f.x,h*f.y);
        }
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_UP) c->bits[0]=0;
    else if((e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.which!=SDL_TOUCH_MOUSEID) ||
            (e->type==SDL_EVENT_MOUSE_MOTION && e->motion.which!=SDL_TOUCH_MOUSEID && e->motion.state&SDL_BUTTON_LMASK)) {
        SDL_ConvertEventToRenderCoordinates(renderer,e);
        c->bits[0]=e->type==SDL_EVENT_MOUSE_BUTTON_DOWN?touch_hit(layout,w,h,e->button.x,e->button.y):
            touch_hit(layout,w,h,e->motion.x,e->motion.y);
    }
    unsigned result=0;
    for(auto bits:c->bits) result|=bits;
    return result;
}
// Draw in output pixels so the editor preview gets one antialiased stroke at its actual scale.
void draw_touch(PixelCanvas &canvas,const Layout &layout,float w,float h,unsigned mask,int selected,
                float scale,float top) {
    Pad pad(layout,w,h);
    auto dst=canvas.surface;
    auto blend=[](Uint32 &pixel,unsigned color,unsigned alpha) {
        if(!alpha) return;
        unsigned back=(pixel>>24)*(255-alpha)/255, out=alpha+back;
        unsigned rgb=out<<24;
        for(int shift:{0,8,16})
            rgb|=(((color>>shift&255)*alpha+(pixel>>shift&255)*back)/out)<<shift;
        pixel=rgb;
    };
    for(int i=0;i<8;++i) {
        auto b=pad.buttons[i];
        float x=(w-w*scale)/2+b.x*scale,y=top+b.y*scale;
        float a=b.a*scale,half=b.b*scale;
        auto shape=[&](float cx,float cy,float rx,float ry,float radius,bool active,bool outline=true) {
            float edge=scale+1;
            for(int j=std::max(0,int(cy-ry-edge));j<dst->h && j<cy+ry+edge;++j) {
                auto row=reinterpret_cast<Uint32 *>(static_cast<char *>(dst->pixels)+j*dst->pitch);
                float dy=std::abs(j+.5f-cy)-ry+radius;
                for(int k=std::max(0,int(cx-rx-edge));k<dst->w && k<cx+rx+edge;++k) {
                    float dx=std::abs(k+.5f-cx)-rx+radius;
                    float d=std::min(0.f,std::max(dx,dy))+
                        std::sqrt(std::max(0.f,dx)*std::max(0.f,dx)+std::max(0.f,dy)*std::max(0.f,dy))-radius;
                    blend(row[k],active?0xf3c234:0x241a45,(active?170:110)*std::clamp(.5f-d,0.f,1.f));
                    if(outline) blend(row[k],0xf1eefb,150*std::clamp(.5f+scale-std::abs(d),0.f,1.f));
                }
            }
        };
        if(!i) {
            float arm=a*.36f,r=arm*.35f,len=(a-arm)/2,offset=(a+arm)/2;
            shape(x,y,a,arm,r,selected==i);
            shape(x,y,arm,a,r,selected==i);
            if(mask&32) shape(x-offset,y,len,arm,r,true,false);
            if(mask&16) shape(x+offset,y,len,arm,r,true,false);
            if(mask&64) shape(x,y-offset,arm,len,r,true,false);
            if(mask&128) shape(x,y+offset,arm,len,r,true,false);
            continue;
        }
        shape(x,y,a,half,half,selected==i || (mask&b.bits));
        int size=std::lround(half*(i<=3?.9f:i<=5?1.2f:.84f));
        if(i==3) {
            for(int n=-1;n<=1;++n)
                canvas.rect(std::lround(x-size*.3f),std::lround(y+n*size*.2f),size*.6f,2,0xf1eefb);
        } else if(canvas.face[1]) canvas.text(std::round(x)-(i<=2?1:0),std::lround(y)+(i<=2),b.label,size,0xf1eefb,1);
    }
}
