#include "handheld.h"
#include "pack.h"
#include "ambient.h"
#include "layers.h"
#include "quick.h"
#include "hotkeys.h"
#include "stretch.h"
#include "audio_control.h"
#include "achievements.h"
#include "frontend.h"
#include "options.h"
#include <mgba/core/log.h>
#include <mgba/core/serialize.h>
#include <mgba/core/rewind.h>
#include <mgba/core/cheats.h>
#include <mgba-util/vfs.h>
#include <fcntl.h>
#include <mgba/core/blip_buf.h>
#include <mgba/core/core.h>
#include <mgba/internal/gba/input.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { AUDIO_FRAMES = 4096 };

static void map_pad(struct Hotkeys *keys, const struct Options *opt, SDL_Gamepad *pad, const SDL_Event *event) {
    if (!pad) return;
    SDL_JoystickID id = SDL_GetGamepadID(pad);
    if ((event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
        event->gbutton.which == id) {
        hotkey_event(keys, opt, event->gbutton.button, event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event->gaxis.which == id) {
        int axis = event->gaxis.axis;
        if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
            hotkey_event(keys, opt, axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? LEFT_TRIGGER : RIGHT_TRIGGER,
                         event->gaxis.value > 16000);
    }
}

static unsigned read_keys(const struct Options *opt, Uint64 buttons) {
    static const struct {
        SDL_Scancode key;
        SDL_GamepadButton button;
    } bindings[GBA_KEY_MAX] = {
        [GBA_KEY_A] = { SDL_SCANCODE_X, SDL_GAMEPAD_BUTTON_SOUTH },
        [GBA_KEY_B] = { SDL_SCANCODE_Z, SDL_GAMEPAD_BUTTON_EAST },
        [GBA_KEY_L] = { SDL_SCANCODE_A, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER },
        [GBA_KEY_R] = { SDL_SCANCODE_S, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER },
        [GBA_KEY_START] = { SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_START },
        [GBA_KEY_SELECT] = { SDL_SCANCODE_BACKSPACE, SDL_GAMEPAD_BUTTON_BACK },
        [GBA_KEY_UP] = { SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP },
        [GBA_KEY_DOWN] = { SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN },
        [GBA_KEY_LEFT] = { SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT },
        [GBA_KEY_RIGHT] = { SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT },
    };
    const bool *keys = SDL_GetKeyboardState(NULL);
    unsigned mask = 0;
    for (int i = 0; i < GBA_KEY_MAX; ++i) {
        int button = opt->buttons[i] < 0 ? (int)bindings[i].button : opt->buttons[i];
        if (keys[bindings[i].key] || (buttons & key_mask(button)))
            mask |= 1u << i;
    }
    return mask;
}

static bool attach_save(struct mCore *core, const char *dir) {
    uint32_t crc = 0;
    core->checksum(core, &crc, mCHECKSUM_CRC32);
    char *path = NULL;
    if (SDL_asprintf(&path, "%s/%08x.sav", dir, crc) < 0) return false;
    bool ok = mCoreLoadSaveFile(core, path, false);
    fprintf(stderr, "%s: %s\n", ok ? "Save" : "Cannot open save", path);
    SDL_free(path);
    return ok;
}

static SDL_AudioStream *open_audio(struct AudioControl *control) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return NULL;
    SDL_AudioSpec device = {0};
    int minimum = 0;
    SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, &minimum);
    *control = audio_control(device.freq, minimum);
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, control->rate};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (stream && !SDL_ResumeAudioStreamDevice(stream)) {
        SDL_DestroyAudioStream(stream);
        return NULL;
    }
    return stream;
}

static bool prime(SDL_AudioStream *stream, int frames) {
    static const short silence[4096] = {0};
    while (frames > 0) {
        int count = SDL_min(frames, 2048);
        if (!SDL_PutAudioStreamData(stream, silence, count * 4)) return false;
        frames -= count;
    }
    return true;
}

static void produce(struct mCore *core, struct AudioControl *control, double rate) {
    if (control->producing == rate) return;
    for (int i = 0; i < 2; i++)
        blip_set_rates(core->getAudioChannel(core, i), core->frequency(core), rate);
    control->producing = rate;
}

static bool drain_audio(struct mCore *core, SDL_AudioStream *stream, struct Stretch *stretch,
                        struct AudioControl *control, int speed) {
    short samples[AUDIO_FRAMES * 2];
    blip_t *left = core->getAudioChannel(core, 0);
    blip_t *right = core->getAudioChannel(core, 1);
    int count = SDL_min(blip_samples_avail(left), blip_samples_avail(right));
    count = SDL_min(count, AUDIO_FRAMES);
    blip_read_samples(left, samples, count, 1);
    blip_read_samples(right, samples + 1, count, 1);
    if (!stream) return true;
    if (speed != stretch->speed) {
        SDL_ClearAudioStream(stream);
        produce(core, control, control->rate);
        if (speed == 1 && !prime(stream, control->target)) return false;
    }
    if (!speed) {
        stretch->speed = 0;
        return true;
    }
    count = stretch_pcm(stretch, samples, count, speed);
    if (!count) return true;
    int queued = SDL_GetAudioStreamQueued(stream) / 4;
    if (speed == 1 && queued <= 0) {
        audio_stall(control, SDL_GetTicks());
        if (!prime(stream, control->target / 2)) return false;
        queued = control->target / 2;
    }
    if (speed == 1) produce(core, control, audio_rate(control, queued + count));
    if (queued + count > control->capacity) return true;
    return SDL_PutAudioStreamData(stream, samples, count * 4);
}

void handle_pad(struct Frontend *app, const SDL_Event *event) {
    if (event->type == SDL_EVENT_JOYSTICK_ADDED) handheld_map(event->jdevice.which);
    if (event->type == SDL_EVENT_GAMEPAD_ADDED && !app->pad) app->pad = SDL_OpenGamepad(event->gdevice.which);
    if (event->type == SDL_EVENT_GAMEPAD_REMOVED && app->pad &&
        event->gdevice.which == SDL_GetGamepadID(app->pad)) {
        SDL_CloseGamepad(app->pad);
        app->pad = NULL;
    }
}

static bool slot_exists(const char *dir, Uint32 crc, int slot) {
    char *path=NULL;
    if(SDL_asprintf(&path,slot==1?"%s/%08x.quick":"%s/%08x.slot%d",dir,crc,slot)<0)return false;
    SDL_PathInfo info;
    bool found=SDL_GetPathInfo(path,&info) && info.type==SDL_PATHTYPE_FILE;
    SDL_free(path);
    return found;
}

static bool transfer_state(struct mCore *core, const char *dir, Uint32 crc, const char *slot, bool save) {
    char *path = NULL, *temp = NULL;
    if (SDL_asprintf(&path, "%s/%08x.%s",dir,crc,slot)<0) return false;
    if (save && SDL_asprintf(&temp,"%s.tmp",path)<0) { SDL_free(path); return false; }
    struct VFile *vf = VFileOpen(save ? temp : path, save ? O_RDWR|O_CREAT|O_TRUNC : O_RDONLY);
    int flags = SAVESTATE_SAVEDATA | SAVESTATE_RTC;
    bool ok = !save && !vf && strcmp(slot,"auto")==0;
    if (vf) {
        ok = save ? mCoreSaveStateNamed(core,vf,flags) : mCoreLoadStateNamed(core,vf,flags);
        ok = vf->close(vf) && ok;
        if (save && ok) ok = rename(temp,path) == 0;
    }
    SDL_free(path);
    SDL_free(temp);
    return ok;
}

// Only claim an additional display when the user has enabled the companion.
struct Backup {struct mCore *core;const char *dir;Uint32 crc;bool available;};
static bool before_write(void *data) {
    struct Backup *ctx=data;
    if(ctx->available)return true;
    ctx->available=transfer_state(ctx->core,ctx->dir,ctx->crc,"before-pack",true);
    return ctx->available;
}

static SDL_Window *second_screen(struct Frontend *app,bool dynamic) {
    if (handheld_active()) return NULL;
    if(!app->companion && !dynamic) return NULL;
    int count=0;
    SDL_DisplayID *displays=SDL_GetDisplays(&count);
    SDL_Window *window=NULL;
    for(int i=0;i<count && !window;++i) {
        if(displays[i]==SDL_GetDisplayForWindow(app->window)) continue;
        SDL_Rect bounds;
        if(!SDL_GetDisplayBounds(displays[i],&bounds)) continue;
        window=SDL_CreateWindow("GBADuo Companion",bounds.w,bounds.h,SDL_WINDOW_BORDERLESS|SDL_WINDOW_HIDDEN|SDL_WINDOW_NOT_FOCUSABLE);
        if(!window) continue;
        SDL_SetWindowPosition(window,bounds.x,bounds.y);
        SDL_ShowWindow(window);
        SDL_Surface *screen=SDL_GetWindowSurface(window);
        if(screen && app->companion) {
            SDL_FRect box=screen_fit(screen->w,screen->h,720,540,0,false);
            SDL_Rect dest={(int)box.x,(int)box.y,(int)box.w,(int)box.h};
            SDL_FillSurfaceRect(screen,NULL,0);
            SDL_BlitSurfaceScaled(app->companion,NULL,screen,&dest,SDL_SCALEMODE_LINEAR);
            SDL_UpdateWindowSurface(window);
        }
    }
    SDL_free(displays);
    return window;
}

static uint8_t read_byte(void *ptr,uint32_t address) {
    struct mCore *core=ptr;
    return core->rawRead8(core,address,-1);
}

static enum Result play(struct mCore *core, struct Frontend *app, Uint32 crc,const char *rom,struct SaveMirror *mirror) {
    struct Options opt = load_options(app->save_dir,crc);
    int limit = app->limit;
    unsigned w, h;
    core->desiredVideoDimensions(core, &w, &h);
    color_t *pixels = calloc((size_t) w * h, sizeof(color_t));
    if (!pixels) return 1;
    core->setVideoBuffer(core, pixels, w);
    core->reset(core);
    if (opt.auto_load && !transfer_state(core,app->save_dir,crc,"auto",false))
        SDL_Log("Could not restore auto state");
    if (opt.cheats) {
        char *path = NULL;
        if (SDL_asprintf(&path,"%s/%08x.cht",app->save_dir,crc)>=0) {
            struct VFile *vf = VFileOpen(path,O_RDONLY);
            if (vf) {
                struct mCheatDevice *device = core->cheatDevice(core);
                if (!device || !mCheatParseFile(device,vf)) SDL_Log("Cannot read cheats");
                vf->close(vf);
            }
            SDL_free(path);
        }
    }

    core->setAudioBufferSize(core, AUDIO_FRAMES);

    enum Result result = FAILED;
    SDL_Renderer *renderer = app->renderer;
    struct Picture *picture = picture_create(renderer,w,h,&opt);
    SDL_AudioStream *audio = NULL;
    struct mCoreRewindContext rewind={0};
    struct Contacts contacts={0};
    unsigned touch=0;
    struct Hotkeys keys={0};
    int slot=opt.slot,ff_speed=2,rewind_speed=1;
    struct Stretch stretch={0};
    stretch_init(&stretch);
    struct QuickMenu *menu=NULL;
    bool away=false,background=false,unfocused=false,restore_secondary=false;
    bool holding_pause=false,was_rewinding=false;
    bool turbo=false;
    const bool es=opt.spanish;
    char message[4096]={0};
    Uint64 until=0;
    struct Achievements *ra=ra_start(app->save_dir,crc,rom,core->platform(core)==mPLATFORM_GBA,core,read_byte);
    struct PackRuntime *pack=pack_start(app->save_dir,core,crc);
    struct Backup backup={core,app->save_dir,crc,false};
    char *backup_path=NULL;
    if(!opt.hardcore && SDL_asprintf(&backup_path,"%s/%08x.before-pack",app->save_dir,crc)>=0) {
        SDL_PathInfo info;
        backup.available=SDL_GetPathInfo(backup_path,&info) && info.type==SDL_PATHTYPE_FILE && info.size>0;
        SDL_free(backup_path);
    }
    pack_backup(pack,before_write,&backup);
    if(*pack_error(pack)) {
        SDL_snprintf(message,sizeof message,"Pack: %s",pack_error(pack));
        until=SDL_GetTicks()+4500;
    }
    SDL_Window *secondary=opt.companion==2?NULL:second_screen(app,pack && !opt.companion);
    struct Picture *wide_picture=NULL;
    int wide_w=0,wide_h=0;
    bool default_toggle=pack && opt.actions[8]<0;
    for(int i=0;i<10;++i) if(opt.buttons[i]==SDL_GAMEPAD_BUTTON_NORTH) default_toggle=false;
    for(int i=0;i<8;++i) if(opt.actions[i]==SDL_GAMEPAD_BUTTON_NORTH) default_toggle=false;
    if(opt.modifier==SDL_GAMEPAD_BUTTON_NORTH) default_toggle=false;
    SDL_Texture *overlay=NULL;
    bool visible=false;
    bool advanced = false;
    Uint64 last_frame=0;
    if (!picture) goto done;
    struct AudioControl control=audio_control(0,0);
    audio = open_audio(&control);
    control.producing=0;
    produce(core,&control,control.rate);
    if (!audio) fprintf(stderr, "Audio disabled: %s\n", SDL_GetError());

    const Uint64 period = SDL_NS_PER_SECOND * (Uint64) core->frameCycles(core) / core->frequency(core);
    Uint64 deadline = SDL_GetTicksNS();
    Uint64 back_since = 0;
    bool running = true;

    Uint64 audio_retry = SDL_GetTicks() + 3000;
    while (running) {
        handheld_pump();
        if(launcher_pending())break;
        bool consumed_menu=false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            handle_pad(app, &event);
            if (handheld_active() && event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED &&
                !event.adevice.recording && audio) {
                SDL_DestroyAudioStream(audio);
                audio=NULL;
                audio_retry=SDL_GetTicks()+500;
            }
            if (event.type == SDL_EVENT_GAMEPAD_REMOVED && !app->pad) {
                keys = (struct Hotkeys){0};
                turbo = false;
            }
            if (event.type == SDL_EVENT_DISPLAY_ADDED || event.type == SDL_EVENT_DISPLAY_REMOVED ||
                (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED &&
                 event.window.windowID == SDL_GetWindowID(app->window))) {
                bool hidden = away ? (secondary && !restore_secondary)
                                   : secondary && (SDL_GetWindowFlags(secondary) & SDL_WINDOW_HIDDEN);
                pack_blur(pack);
                if (secondary) SDL_DestroyWindow(secondary);
                secondary = opt.companion == 2 ? NULL : second_screen(app, pack && !opt.companion);
                if (secondary) {
                    if (away) restore_secondary = !hidden;
                    if (hidden || away) SDL_HideWindow(secondary);
                    visible = false;
                }
                continue;
            }
            if(secondary && event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
               event.window.windowID==SDL_GetWindowID(secondary)) {
                pack_blur(pack);
                SDL_DestroyWindow(secondary);
                secondary=NULL;
                continue;
            }
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                result = CLOSED;
                goto done;
            }
            if(event.type==SDL_EVENT_DID_ENTER_FOREGROUND) background=false;
            if(event.type==SDL_EVENT_WILL_ENTER_BACKGROUND || event.type==SDL_EVENT_DID_ENTER_BACKGROUND)
                background=true;
            bool game_window=(event.type==SDL_EVENT_WINDOW_FOCUS_GAINED || event.type==SDL_EVENT_WINDOW_FOCUS_LOST) &&
                (event.window.windowID==SDL_GetWindowID(app->window) ||
                 (secondary && event.window.windowID==SDL_GetWindowID(secondary)));
            if(game_window && event.type==SDL_EVENT_WINDOW_FOCUS_GAINED)
                unfocused=false;
            if(game_window && event.type==SDL_EVENT_WINDOW_FOCUS_LOST)
                unfocused=true;
            if(background || unfocused) {
                if(!away) {
                    away=true;
                    keys=(struct Hotkeys){0};
                    turbo=false;
                    restore_secondary=secondary && !(SDL_GetWindowFlags(secondary)&SDL_WINDOW_HIDDEN);
                    if(restore_secondary) SDL_HideWindow(secondary);
                    last_frame=0;
                    touch=0;
                    contacts=(struct Contacts){0};
                    pack_blur(pack);
                    if(audio) {
                        SDL_ClearAudioStream(audio);
                        if(handheld_active()) SDL_PauseAudioStreamDevice(audio);
                    }
                    stretch.speed=0;
                    if(advanced && opt.auto_save && !transfer_state(core,app->save_dir,crc,"auto",true))
                        SDL_Log("Background auto save failed");
                    if(advanced) mirror_request(mirror);
                }
                continue;
            }
            if(away) {
                away=false;
                if(audio && handheld_active()) SDL_ResumeAudioStreamDevice(audio);
                if(secondary && restore_secondary) SDL_ShowWindow(secondary);
                deadline=SDL_GetTicksNS();
            }
            if (handheld_active() && event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                event.gbutton.button==SDL_GAMEPAD_BUTTON_GUIDE && !pack_asking(pack)) {
                if (visible) {
                    pack_blur(pack);
                    visible=false;
                    keys=(struct Hotkeys){0};
                    continue;
                }
                event=(SDL_Event){.key={.type=SDL_EVENT_KEY_DOWN,.key=SDLK_F1}};
            }
            if(!menu && !pack_asking(pack)) map_pad(&keys,&opt,app->pad,&event);
            // Consent remains modal on the primary display.
            if(pack_asking(pack)) {
                pack_input(pack,app->window,&event,true);
                continue;
            }
            if(event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key==SDLK_F1 && !visible) {
                keys=(struct Hotkeys){0};
                turbo=false;
                if(menu) {quick_close(menu);menu=NULL;}
                else {ra_snapshot(ra);menu=quick_open(app->save_dir,crc,&opt,pack || app->companion,ff_speed,rewind_speed);}
                continue;
            }
            if(menu) {
                consumed_menu=true;
                keys=(struct Hotkeys){0};
                turbo=false;
                int selected=0;
                enum QuickAction action=quick_input(menu,renderer,&event,&selected);
                if(action==Q_NONE)continue;
                quick_close(menu);
                menu=NULL;
                if(action==Q_QUIT){running=false;break;}
                if(action==Q_COMPANION) {
                    if(secondary && !opt.companion)SDL_ShowWindow(secondary);
                    else visible=true;
                }
                if(action==Q_FAST)ff_speed=ff_speed==4?2:ff_speed+1;
                if(action==Q_REWIND)rewind_speed=rewind_speed%4+1;
                if(action==Q_SHADER || action==Q_TILT || action==Q_SCALE) {
                    if(quick_picture(app->save_dir,crc,action,&opt)) {
                        if(wide_picture)picture_destroy(wide_picture);
                        wide_picture=NULL;
                        wide_w=wide_h=0;
                        picture_destroy(picture);
                        picture=picture_create(renderer,w,h,&opt);
                        if(!picture)goto done;
                    } else action=Q_ERROR;
                }
                if(action==Q_ERROR) {
                    SDL_strlcpy(message,es?"Error de menú":"Menu operation failed",sizeof message);
                    until=SDL_GetTicks()+2000;
                }
                if((action==Q_SAVE || action==Q_LOAD) && !opt.hardcore) {
                    bool save=action==Q_SAVE;
                    char file[16]="quick";
                    if(selected==11)SDL_strlcpy(file,"before-pack",sizeof file);
                    else if(selected==10)SDL_strlcpy(file,"auto",sizeof file);
                    else if(selected!=1)SDL_snprintf(file,sizeof file,"slot%d",selected);
                    bool ok=transfer_state(core,app->save_dir,crc,file,save);
                    if(ok && save)mirror_request(mirror);
                    if(ok && !save) {
                        ra_time_jumped(ra);
                        was_rewinding=false;
                        if(rewind.currentState)mCoreRewindContextDeinit(&rewind);
                        // The live pack resumes with the restored memory on its next frame.
                        if(selected==11) backup.available=true;
                    }
                    SDL_snprintf(message,sizeof message,"%s",es ?
                        (ok?(save?"Estado guardado":"Estado cargado"):"Error de estado") :
                        (ok?(save?"State saved":"State loaded"):"State operation failed"));
                    until=SDL_GetTicks()+2000;
                }
                continue;
            }
            if(pack && ((!opt.companion && secondary && !(SDL_GetWindowFlags(secondary)&SDL_WINDOW_HIDDEN)) || visible) &&
               pack_input(pack,visible?app->window:secondary,&event,visible)) continue;
            if(visible && ((event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE) ||
               (event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button==SDL_GAMEPAD_BUTTON_EAST))) {
                pack_blur(pack);
                visible=false;
                continue;
            }
            if(pack && ((event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key==SDLK_TAB) ||
               (!(keys.held & key_mask(opt.modifier)) && default_toggle && event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button==SDL_GAMEPAD_BUTTON_NORTH))) {
                pack_blur(pack);
                if(secondary) {
                    if(SDL_GetWindowFlags(secondary)&SDL_WINDOW_HIDDEN) SDL_ShowWindow(secondary);
                    else SDL_HideWindow(secondary);
                } else visible=!visible;
                continue;
            }
            if(opt.touch && !visible) {
                unsigned next=touch_input(&contacts,&opt.layout,renderer,&event);
                if((next & TOUCH_MENU) && !(touch & TOUCH_MENU)) {
                    {ra_snapshot(ra);menu=quick_open(app->save_dir,crc,&opt,pack || app->companion,ff_speed,rewind_speed);}
                    next=0;
                    contacts = (struct Contacts){0};
                }
                touch = next;
            }
            if ((event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_ESCAPE) ||
                (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                 event.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE)) {
                menu = quick_confirm_exit(app->save_dir);
                keys = (struct Hotkeys){0};
            }
        }
        if (!running) break;
        if (away) {
            ra_idle(ra);
            SDL_Delay(20);
            continue;
        }
        if (handheld_active() && !audio && SDL_GetTicks()>=audio_retry) {
            audio=open_audio(&control);
            audio_retry=SDL_GetTicks()+3000;
            if(audio) {
                stretch.speed=0;
                control.producing=0;
                produce(core,&control,control.rate);
            }
        }
        unsigned active = keys.actions;
        unsigned edge = consumed_menu ? 0 : keys.edges;
        keys.edges = 0;
        // Reserve Start+Back only when neither is acting as a modifier.
        const Uint64 both = key_mask(SDL_GAMEPAD_BUTTON_START) | key_mask(SDL_GAMEPAD_BUTTON_BACK);
        if (!menu && !visible && !pack_asking(pack) && (keys.held & ~keys.swallowed & both) == both) {
            if (!back_since) back_since = SDL_GetTicks();
            if (SDL_GetTicks() - back_since >= 1000) edge |= 8;
        } else
            back_since = 0;
        if (!menu && !pack_asking(pack) && (edge & 8)) {
            menu = quick_confirm_exit(app->save_dir);
            edge = 0;
        }
        if (!visible && !pack_asking(pack) && (edge & 128)) {
            if (menu) {
                quick_close(menu);
                menu = NULL;
            } else {
                ra_snapshot(ra);
                menu = quick_open(app->save_dir, crc, &opt, pack || app->companion, ff_speed, rewind_speed);
            }
        }
        if (!menu && !pack_asking(pack) && (edge & 256) && (pack || app->companion)) {
            pack_blur(pack);
            if (secondary) {
                if (SDL_GetWindowFlags(secondary) & SDL_WINDOW_HIDDEN)
                    SDL_ShowWindow(secondary);
                else
                    SDL_HideWindow(secondary);
            } else
                visible = !visible;
        }
        // Ask rcheevos once per pause. While blocked, keep advancing real frames.
        bool wants_pause=menu || pack_asking(pack) || visible;
        if(menu || pack_asking(pack)) {
            keys=(struct Hotkeys){0};
            turbo=false;
        }
        holding_pause=ra_pause_now(ra,wants_pause,holding_pause);
        if(wants_pause && !holding_pause) {
            active=0;
            edge=0;
            touch=0;
        }
        if(menu && holding_pause) {
            touch=0;
            contacts=(struct Contacts){0};
            if(audio && stretch.speed)SDL_ClearAudioStream(audio);
            stretch.speed=0;
            ra_idle(ra);
            if(!picture_draw(picture,pixels,0,NULL,NULL,false) || !quick_draw(menu,renderer))goto done;
            SDL_Delay(handheld_active()?32:16);
            deadline=SDL_GetTicksNS();
            continue;
        }
        if(holding_pause) {
            if(audio && stretch.speed)SDL_ClearAudioStream(audio);
            stretch.speed=0;
            int width,height;
            SDL_GetRenderOutputSize(renderer,&width,&height);
            ra_idle(ra);
            SDL_Surface *frame=pack?pack_surface(pack,width,height):app->companion;
            if(!frame) {if(pack_asking(pack)) goto done;visible=false;continue;}
            if(!overlay || overlay->w!=frame->w || overlay->h!=frame->h) {
                if(overlay) SDL_DestroyTexture(overlay);
                overlay=SDL_CreateTextureFromSurface(renderer,frame);
            } else if(pack) SDL_UpdateTexture(overlay,NULL,frame->pixels,frame->pitch);
            SDL_FRect dst=screen_fit(width,height,frame->w,frame->h,0,false);
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            SDL_RenderClear(renderer);
            SDL_RenderTexture(renderer,overlay,NULL,&dst);
            if (!frontend_present(renderer)) goto done;
            SDL_Delay(handheld_active()?32:16);
            deadline=SDL_GetTicksNS();
            continue;
        }
        if(edge&(32|64)) {
            slot=(slot+(edge&32?0:7))%9+1;
            const char *format=slot_exists(app->save_dir,crc,slot)?
                (es?"Ranura %d":"Slot %d"):(es?"Ranura %d (vacía)":"Slot %d (empty)");
            SDL_snprintf(message,sizeof message,format,slot);
            until=SDL_GetTicks()+1200;
        }
        if(edge&3) {
            char file[16]="quick";
            if(slot!=1) SDL_snprintf(file,sizeof file,"slot%d",slot);
            bool ok=transfer_state(core,app->save_dir,crc,file,edge&1);
            const char *format;
            if(edge&1)format=ok?(es?"Guardado en la ranura %d":"Saved to slot %d"):
                (es?"No se pudo guardar en la ranura %d":"Couldn't save to slot %d");
            else if(ok)format=es?"Ranura %d cargada":"Loaded slot %d";
            else if(!slot_exists(app->save_dir,crc,slot))format=es?"La ranura %d está vacía":"Slot %d is empty";
            else format=es?"No se pudo cargar la ranura %d":"Couldn't load slot %d";
            SDL_snprintf(message,sizeof message,format,slot);
            until=SDL_GetTicks()+1500;
            if(ok && (edge&1))mirror_request(mirror);
            if(ok && !(edge&1)) {
                ra_time_jumped(ra);
                was_rewinding=false;
                if(rewind.currentState)mCoreRewindContextDeinit(&rewind);
            }
        }
        if(opt.actions[4]>=0 && app->pad && !rewind.currentState) mCoreRewindContextInit(&rewind,handheld_active()?300:900,false);
        if(edge&4) turbo=!turbo;
        bool rewinding=!consumed_menu && (active&16)!=0;
        bool fast=!rewinding && (opt.toggle?turbo:(active&4)!=0);
        if(was_rewinding && !rewinding)ra_time_jumped(ra);
        was_rewinding=rewinding;
        if(rewinding)ra_idle(ra);
        if(rewinding && rewind.size<=1) {
            if(audio && stretch.speed)SDL_ClearAudioStream(audio);
            stretch.speed=0;
            if(!picture_draw(picture,pixels,touch,es?"Inicio del rebobinado":"Start of rewind",ra,true)) goto done;
            SDL_Delay(handheld_active()?32:16);
            deadline=SDL_GetTicksNS();
            continue;
        }
        if(rewinding) {
            for(int step=0;step<rewind_speed && rewind.size>1;++step)
                if(!mCoreRewindRestore(&rewind,core))break;
        } else if(rewind.currentState) mCoreRewindAppend(&rewind,core);
        core->setKeys(core, read_keys(&opt,game_buttons(&keys,&opt))|(touch&1023)|(!rewinding && pack_confirm(pack)?1u:0u));
        core->runFrame(core);
        if(!rewinding)pack_frame(pack,w,h);
        if(pack && !opt.companion && secondary && !(SDL_GetWindowFlags(secondary)&SDL_WINDOW_HIDDEN)) {
            SDL_Surface *screen=SDL_GetWindowSurface(secondary);
            SDL_Surface *frame=screen?pack_surface(pack,screen->w,screen->h):NULL;
            if(frame) {
                SDL_BlitSurface(frame,NULL,screen,NULL);
                SDL_UpdateWindowSurface(secondary);
            }
        }
        if(!rewinding)ra_frame(ra);
        Uint64 tick=SDL_GetTicks();
        if(last_frame && tick-last_frame<250)app->played_ms+=tick-last_frame;
        last_frame=tick;
        advanced = true;
        int new_w=w,new_h=h,out_w=0,out_h=0;
        SDL_GetRenderOutputSize(renderer,&out_w,&out_h);
        struct AmbientFrame light={0};
        const Uint32 *frame=pack_picture(pack,pixels,&new_w,&new_h,out_w,out_h,
                                         picture_effects(picture)?&light:NULL);
        light.depth=gbaduo_layers_on() && gbaduo_layers_frames()>0;
        if(light.depth) gbaduo_layers_world(&light.x,&light.y);
        gbaduo_layers_set(core,light.needsDepth);
        struct Picture *active_picture=picture;
        if(new_w!=(int)w || new_h!=(int)h) {
            if(new_w!=wide_w || new_h!=wide_h) {
                if(wide_picture) picture_destroy(wide_picture);
                wide_picture=picture_create(renderer,new_w,new_h,&opt);
                wide_w=new_w;wide_h=new_h;
            }
            if(wide_picture) active_picture=wide_picture;
            else frame=pixels;
        }
        picture_light(active_picture,&light);
        if (!drain_audio(core,audio,&stretch,&control,rewinding?0:fast?ff_speed:1) || !picture_draw(active_picture,frame,touch,
                (active&16)?(es?"Rebobinado":"Rewind"):SDL_GetTicks()<until?message:NULL,ra,true)) goto done;
        mirror_frame(mirror);
        if(SDL_GetTicks()>=until && mirror_conflict(mirror)) {
            SDL_strlcpy(message,es?"Conflicto de guardado. Copia en la carpeta de partidas.":"Save conflict: backup in save folder.",sizeof message);
            until=SDL_GetTicks()+4000;
        }
        if(SDL_GetTicks()>=until && mirror_warning(mirror)) {
            SDL_strlcpy(message,es?"Carpeta de partidas no disponible. Se usa la copia local.":"Save folder offline. Using local saves.",sizeof message);
            until=SDL_GetTicks()+4000;
        }
        if (limit && --limit == 0) break;
        deadline += fast ? period/ff_speed : period;
        Uint64 now = SDL_GetTicksNS();
        if (deadline > now) SDL_DelayPrecise(deadline - now);
        else if (now - deadline > period * 3) deadline = now;
    }
    result = FINISHED;
done:
    gbaduo_layers_set(core,false);
    quick_close(menu);
    pack_stop(pack);
    if(wide_picture) picture_destroy(wide_picture);
    if(secondary) SDL_DestroyWindow(secondary);
    if(overlay) SDL_DestroyTexture(overlay);
    ra_stop(ra);
    if(rewind.currentState) mCoreRewindContextDeinit(&rewind);
    if(slot!=opt.slot) save_slot(app->save_dir,crc,slot);
    if (result == FAILED) fprintf(stderr, "SDL: %s\n", SDL_GetError());
    if (audio) SDL_DestroyAudioStream(audio);
    if (picture) picture_destroy(picture);
    if (result != FAILED && advanced && opt.auto_save && !transfer_state(core,app->save_dir,crc,"auto",true)) {
        SDL_Log("Could not save auto state");
        result = FAILED;
    }
    SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    free(pixels);
    return result;
}

enum Result run_cartridge(struct Frontend *app, const char *rom, const char *source) {
    enum Result result = FAILED;
    app->played_ms=0;
    struct mCore *core = mCoreFind(rom);
    if (!core || !core->init(core)) {
        fprintf(stderr, "Cannot open or identify ROM: %s\n", rom);
        return FAILED;
    }
    // mGBA's fallback logger writes every BIOS and DMA trace to stdout.
    // The launcher redirects stdout to the SD card for the entire session.
    struct mStandardLogger logger = {.logToStdout=true};
    bool filter_logs = handheld_active() && !mLogGetContext();
    if (filter_logs) {
        mStandardLoggerInit(&logger);
        logger.d.filter->defaultLevels = mLOG_FATAL | mLOG_ERROR;
        mLogSetDefaultLogger(&logger.d);
    }
    mCoreInitConfig(core, NULL);
    mCoreConfigSetIntValue(&core->config, "sgb.borders", 0);
    core->reloadConfigOption(core, "sgb.borders", NULL);
    Uint32 crc = 0;
    struct SaveMirror *mirror=NULL;
    if (!mCoreLoadFile(core, rom)) fprintf(stderr, "Cannot load ROM: %s\n", rom);
    else {
        core->checksum(core,&crc,mCHECKSUM_CRC32);
        mirror=mirror_start(app->save_dir,crc,source);
        if (attach_save(core, app->save_dir)) result = play(core, app,crc,rom,mirror);
    }
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
    mirror_finish(mirror);
    if (filter_logs) {
        mLogSetDefaultLogger(NULL);
        mStandardLoggerDeinit(&logger);
    }
    return result;
}
