#include "shader.h"
#include <fstream>
#include <filesystem>
#include <vector>
#include <stdexcept>
namespace fs=std::filesystem;
int main() {
    Options options{};
    auto dir=fs::temp_directory_path()/("gbaduo-shaders-"+std::to_string(SDL_GetPerformanceCounter()));
    fs::create_directories(dir);
    std::ofstream(dir/"test.slangp")<<"shaders = 1\nshader0 = test.slang\n";
    std::ofstream(dir/"test.slang")<<R"(#version 450
#pragma stage vertex
layout(location = 0) in vec4 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 0) out vec2 v;
void main(){gl_Position=Position; v=TexCoord;}
#pragma stage fragment
layout(location = 0) in vec2 v;
layout(location = 0) out vec4 FragColor;
layout(set=0,binding=2) uniform sampler2D Source;
void main(){FragColor=texture(Source,v);}
)";
    std::vector<Uint32> source(16*16,0xff0000ff),dest(48*48);
    for(int i=0;i<128;++i) source[i]=0xffff0000;
    for(int i=0;i<=4;++i) {
        if(i==4) {
            SDL_strlcpy(options.preset,"test.slangp",sizeof options.preset);
            SDL_strlcpy(options.library,dir.c_str(),sizeof options.library);
        } else options.shader=i;
        auto effect=effect_create(options);
        if(!effect && !i) {fs::remove_all(dir);return 77;}
        if(!effect || !effect_draw(effect,source.data(),16,16,dest.data(),48,48))
            throw std::runtime_error("Failed shader "+std::to_string(i));
        if(!(dest[52]&0xff0000) || !(dest[46*48+4]&255)) throw std::runtime_error("Orientation");
        AmbientFrame light{};
        light.active=light.depth=light.needsDepth=true;
        for(int j=0;j<6;j++) light.values[j]=1;
        light.values[AMB_BRIGHTNESS]=.5f;
        light.values[AMB_SHADOW]=.5f;
        light.values[AMB_SHADOW_LENGTH]=3;
        light.values[AMB_CLOUD_SIZE]=64;
        if(!effect_draw(effect,source.data(),16,16,dest.data(),47,47,&light)
           || (dest[50]&0xff0000)==0 || (dest[50]&0xff0000)>0x900000)
            throw std::runtime_error("Ambient fractional pass "+std::to_string(i));
        if(i==0) {
            // With the sun overhead only the red row directly below the
            // foreground should be shaded. Check both orientation and alpha.
            auto layered=source;
            for(int j=128;j<256;++j)layered[j]&=0x00ffffffu;
            if(!effect_draw(effect,layered.data(),16,16,dest.data(),48,48,&light)
               || (dest[25*48+12]&255)+20 >= (dest[42*48+12]&255))
                throw std::runtime_error("Depth shadow");
            if(!effect_draw(effect,source.data(),16,16,dest.data(),47,47))
                throw std::runtime_error("Ambient disabled");
            auto edge=dest[23*47+20];
            if((edge&255)<110 || ((edge>>16)&255)<110)
                throw std::runtime_error("Half-covered texel");
        }
        effect_destroy(effect);
        options.tilt=2;
    }
    fs::remove_all(dir);
}
