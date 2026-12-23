#include "shader.h"
#include "settings.h"
#include "slang_chain.h"
#include "presets_glsl.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <memory>
#include <algorithm>

namespace {
// SDL may already own the window's context. Never render over its GL state.
struct Restore {
    EGLDisplay display=eglGetCurrentDisplay();
    EGLContext context=eglGetCurrentContext();
    EGLSurface read=eglGetCurrentSurface(EGL_READ),draw=eglGetCurrentSurface(EGL_DRAW);
    EGLenum api=eglQueryAPI();
    ~Restore() {
        auto active=eglGetCurrentDisplay();
        if(active) eglMakeCurrent(active,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglBindAPI(api);
        if(display) eglMakeCurrent(display,draw,read,context);
    }
};

bool prepare(const string &root,const string &name,SlangChainPlan &plan,string &error) {
    std::vector<std::pair<string,string>> files;
    if(!slang_chain_texture_list(root,name,&files,&error)) return false;
    std::vector<SlangLut> luts;
    for(auto &[id,path]:files) {
        auto surface=read_cover(fs::path(root)/path);
        if(!surface) {error="Cannot read "+path;return false;}
        auto rgba=SDL_ConvertSurface(surface,SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(surface);
        if(!rgba) {error=SDL_GetError();return false;}
        SlangLut lut{id,rgba->w,rgba->h,{}};
        for(int y=0;y<rgba->h;++y) {
            auto row=static_cast<Uint8 *>(rgba->pixels)+y*rgba->pitch;
            lut.rgba.insert(lut.rgba.end(),row,row+4*rgba->w);
        }
        SDL_DestroySurface(rgba);
        luts.push_back(std::move(lut));
    }
    return slang_chain_prepare(root,name,std::move(luts),&plan,&error);
}
GLuint compile(GLenum type,const string &source) {
    GLuint shader=glCreateShader(type);
    const char *text=source.c_str();
    glShaderSource(shader,1,&text,nullptr);
    glCompileShader(shader);
    GLint valid;
    glGetShaderiv(shader,GL_COMPILE_STATUS,&valid);
    if(!valid) {
        char log[512]={};
        glGetShaderInfoLog(shader,sizeof log,nullptr,log);
        SDL_Log("GLSL: %s",log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
}

struct Effect {
    EGLDisplay display=EGL_NO_DISPLAY;
    EGLSurface surface=EGL_NO_SURFACE;
    EGLContext context=EGL_NO_CONTEXT;
    SlangChain *chain=nullptr;
    GLuint input=0,output=0,fbo=0,program=0;
    GLuint vao=0,tilt=0,ambient=0,blit=0,temp=0,scaled=0;
    int width=0,height=0,sw=0,sh=0,blur=0;
    bool sharp=false,correct=false;
    Uint64 start=SDL_GetTicks();
    static GLuint link(const string &frag) {
        GLuint vs=compile(GL_VERTEX_SHADER,common_vertex_glsl),fs=compile(GL_FRAGMENT_SHADER,frag);
        if(!vs || !fs) return 0;
        GLuint p=glCreateProgram();
        glAttachShader(p,vs);glAttachShader(p,fs);
        glDeleteShader(vs);glDeleteShader(fs);
        glBindAttribLocation(p,0,"position");
        glLinkProgram(p);
        GLint linked;
        glGetProgramiv(p,GL_LINK_STATUS,&linked);
        return linked?p:0;
    }
    unsigned frame=0;
    bool bind() {
        return context && eglBindAPI(EGL_OPENGL_ES_API) && eglMakeCurrent(display,surface,surface,context);
    }
    ~Effect() {
        Restore restore;
        if(context) {
            if(bind()) { if(chain) slang_chain_destroy(chain); }
            else if(chain) slang_chain_abandon(chain);
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            eglDestroyContext(display,context);
        }
        if(surface) eglDestroySurface(display,surface);
        // SDL can be using the same EGLDisplay.
    }
    bool init(const Options &opt,string &error) {
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if(!display || !eglInitialize(display,nullptr,nullptr) || !eglBindAPI(EGL_OPENGL_ES_API)) return false;
        const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                              EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
        EGLConfig config;
        EGLint n=0;
        if(!eglChooseConfig(display,attrs,&config,1,&n) || !n) return false;
        const EGLint size[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
        surface=eglCreatePbufferSurface(display,config,size);
        const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
        if(!surface || !bind()) return false;
        if(opt.preset[0]) {
            SlangChainPlan plan;
            if(!prepare(opt.library,opt.preset,plan,error)) return false;
            chain=slang_chain_instantiate(std::move(plan),&error);
            if(!chain) return false;
        }
        blur=opt.tilt;
        correct=opt.color!=0;
        sharp=!chain && !opt.integer && opt.shader!=1;
        {
            const char *sources[]={off_glsl,lcd_glsl,scanlines_glsl,scale2x_glsl};
            string frag=sources[chain?0:opt.shader];
            frag.insert(frag.find("float;")+6,string("\n")+color_correction_glsl+"\n");
            program=link(frag);
            if(!program) return false;
            glGenVertexArrays(1,&vao);
            glBindVertexArray(vao);
            glUseProgram(program);
            glUniform1f(glGetUniformLocation(program,"boundBrightness"),.9f);
            glUniform1f(glGetUniformLocation(program,"lineBrightness"),.5f);
            glUniform1f(glGetUniformLocation(program,"ccMode"),opt.color);
            // Read back top row first, so invert clip-space Y relative to Android.
            const float vertices[]={-1,-1,1,-1,-1,1,1,1};
            GLuint vbo;
            glGenBuffers(1,&vbo);
            glBindBuffer(GL_ARRAY_BUFFER,vbo);
            glBufferData(GL_ARRAY_BUFFER,sizeof vertices,vertices,GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
        }
        glGenTextures(1,&input);glGenTextures(1,&output);
        glGenTextures(1,&temp);glGenTextures(1,&scaled);
        for(auto texture:{input,output,temp,scaled}) {
            glBindTexture(GL_TEXTURE_2D,texture);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        glGenFramebuffers(1,&fbo);
        return true;
    }
};

Effect *effect_create(const Options &opt) {
    auto effect=std::make_unique<Effect>();
    Restore restore;
    string error;
    if(!effect->init(opt,error)) {
        SDL_Log("Using software filters. EGL / shader: %s",error.c_str());
        return nullptr;
    }
    return effect.release();
}
void effect_destroy(Effect *effect) {delete effect;}
bool verify_effect(const string &root,const string &name,string &error) {
    SlangChainPlan plan;
    return prepare(root,name,plan,error);
}
bool effect_draw(Effect *e,const Uint32 *pixels,int w,int h,Uint32 *result,int width,int height,const AmbientFrame *light) {
    Restore restore;
    if(!e->bind()) return false;
    glActiveTexture(GL_TEXTURE0);
    auto allocate=[](GLuint texture,int x,int y,const Uint32 *data=nullptr) {
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,x,y,0,GL_RGBA,GL_UNSIGNED_BYTE,data);
    };
    if(e->width!=width || e->height!=height) {
        allocate(e->output,width,height);
        allocate(e->temp,width,height);
        e->width=width;e->height=height;
    }
    allocate(e->input,w,h,pixels);
    bool grade=light && light->active;
    bool lit=grade && (light->needsDepth || light->values[AMB_BLOOM]>0);
    bool sharp=e->sharp && (width%w || height%h);
    int factor=std::max((width+w-1)/w,(height+h-1)/h);
    int x=w*factor,y=h*factor;
    if(x>8192 || y>8192 || x*y>16777216) sharp=false;
    if(sharp && (e->sw!=x || e->sh!=y)) {
        allocate(e->scaled,x,y);
        e->sw=x;e->sh=y;
    }
    if(!sharp) { x=width;y=height; }
    if(e->chain) slang_chain_render(e->chain,e->input,w,h,e->output,width,height,e->frame++);
    glBindFramebuffer(GL_FRAMEBUFFER,e->fbo);
    glBindVertexArray(e->vao);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_BLEND);
    GLuint current=e->chain?e->output:e->input;
    GLuint program=0;
    auto uniform=[&](const char *name){return glGetUniformLocation(program,name);};
    auto pass=[&](GLuint p,GLuint target,int a,int b,GLint mode=GL_NEAREST) {
        program=p;
        glUseProgram(p);
        glViewport(0,0,a,b);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
        glBindTexture(GL_TEXTURE_2D,current);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mode);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,mode);
        current=target;
    };
    auto next=[&](){return current==e->output?e->temp:e->output;};
    auto draw=[](){glDrawArrays(GL_TRIANGLE_STRIP,0,4);};
    if(!e->chain || grade || e->correct) {
        pass(e->program,sharp?e->scaled:next(),x,y);
        glUniform2f(uniform("outputSize"),x,y);
        glUniform2f(uniform("texSize"),w,h);
        glUniform1f(uniform("ccAmbient"),grade);
        if(grade) {
            const float *v=light->values;
            float look[]={v[AMB_SATURATION],v[AMB_CONTRAST],v[AMB_BRIGHTNESS],v[AMB_SUN_SLOPE],
                          v[AMB_TINT_R],v[AMB_TINT_G],v[AMB_TINT_B],v[AMB_VIGNETTE],
                          v[AMB_VIGNETTE_R],v[AMB_VIGNETTE_G],v[AMB_VIGNETTE_B],v[AMB_SUN_X]};
            glUniform4fv(uniform("ccLook"),3,look);
            glUniform4f(uniform("ccView"),0,0,x,y);
        }
        draw();
    } else glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,current,0);
    if(sharp) {
        if(!e->blit && !(e->blit=e->link(blit_glsl))) return false;
        pass(e->blit,next(),width,height);
        glUniform2f(uniform("srcSize"),x,y);
        glUniform2f(uniform("dstSize"),width,height);
        draw();
    }
    if(lit) {
        if(!e->ambient && !(e->ambient=e->link(ambient_glsl))) return false;
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,e->input);
        glActiveTexture(GL_TEXTURE0);
        pass(e->ambient,next(),width,height,GL_LINEAR);
        const float *v=light->values;
        float values[]={v[AMB_SHADOW],v[AMB_SHADOW_LENGTH],v[AMB_RIM],v[AMB_CREASE],
                        v[AMB_SHADOW_R],v[AMB_SHADOW_G],v[AMB_SHADOW_B],v[AMB_BLOOM],
                        v[AMB_RIM_R],v[AMB_RIM_G],v[AMB_RIM_B],v[AMB_HAZE],
                        v[AMB_CLOUDS],v[AMB_CLOUD_SIZE],v[AMB_CLOUD_SPEED],v[AMB_SUN_X]};
        glUniform4fv(uniform("look"),4,values);
        glUniform1i(uniform("depthTex"),1);
        glUniform1f(uniform("useDepth"),light->depth);
        glUniform1f(uniform("gameLuma"),e->chain!=nullptr);
        glUniform2f(uniform("world"),light->x,light->y);
        glUniform2f(uniform("pixel"),1.f/w,1.f/h);
        glUniform1f(uniform("time"),((SDL_GetTicks()-e->start)%3600000)/1000.f);
        draw();
    }
    if(e->blur) {
        if(!e->tilt && !(e->tilt=e->link(tilt_glsl))) return false;
        for(int axis=0;axis<2;++axis) {
            pass(e->tilt,next(),width,height,GL_LINEAR);
            glUniform2f(uniform("axis"),axis?0:1.f/width,axis?1.f/height:0);
            glUniform1f(uniform("maxRadius"),(e->blur==1?5:12)*height/960.f);
            glUniform1f(uniform("focus"),e->blur==1?.45f:.35f);
            draw();
        }
    }
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,result);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    return glGetError()==GL_NO_ERROR;
}
