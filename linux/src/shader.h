#pragma once
#include "options.h"
#ifdef GBADUO_SLANG
#include <string>
#include "ambient.h"
struct Effect;
Effect *effect_create(const Options &options);
void effect_destroy(Effect *);
bool effect_draw(Effect *,const Uint32 *,int,int,Uint32 *,int,int,const AmbientFrame *light=nullptr);
bool verify_effect(const std::string &root,const std::string &name,std::string &error);
#endif
