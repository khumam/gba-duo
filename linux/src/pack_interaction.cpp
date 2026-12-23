#include "pack_runtime.h"
#include <algorithm>
#include <cmath>
using namespace packs;

void Zoom::move(float target, float cx, float cy, float dx, float dy) {
    if (!std::isfinite(target)) return;
    float next = std::clamp(target, min, max);
    x = std::clamp(cx - (cx - x) * next / scale + dx, std::min(0.f, w * (1 - next)), 0.f);
    y = std::clamp(cy - (cy - y) * next / scale + dy, std::min(0.f, h * (1 - next)), 0.f);
    scale = next;
}
void PackRuntime::setZoom(const string &key) {
    json_object_object_add(ui.get(), key.c_str(),
                           json_object_new_double(std::floor(zooms[key].scale * 100) / 100.));
    dirty = true;
}
void PackRuntime::stopEditing() {
    if (keyboard)
        if (auto window = SDL_GetWindowFromID(keyboard)) SDL_StopTextInput(window);
    keyboard = 0;
    keyIndex = -1;
    upper = false;
    editing = {};
    dirty = true;
}
void PackRuntime::activateHit(int i, SDL_Window *window) {
    stopEditing();
    if (i < 0 || i >= int(hits.size())) return;
    if (!asking && !hits[i].input.empty()) {
        editing = hits[i];
        keyboard = SDL_GetWindowID(window);
        SDL_SetTextInputArea(window, &editing.rect, 0);
        SDL_StartTextInput(window);
    } else
        click(i);
}
void PackRuntime::hold() {
    if (pressed && !dragging && !dropping && payload && SDL_GetTicks() - downAt >= 500) {
        dropping = true;
        dirty = true;
    }
}
void PackRuntime::cancelPointer() {
    held.clear();
    pan.clear();
    over.clear();
    scroller.clear();
    payload.reset();
    pressed = pinching = dropping = dragging = false;
    dirty = true;
}
void pack_blur(PackRuntime *r) {
    if (r) {
        r->cancelPointer();
        r->stopEditing();
    }
}

namespace {
bool edit(PackRuntime &r, const SDL_Event &e) {
    if (!r.keyboard) return false;
    auto key = r.editing.input.c_str();
    string value = field(r.ui.get(), key);
    if (e.type == SDL_EVENT_TEXT_INPUT && e.text.windowID == r.keyboard) {
        const char *s = e.text.text;
        auto len = SDL_utf8strlen(value.c_str());
        while (s && *s && len < size_t(r.editing.limit) && value.size() < 16384) {
            const char *start = s;
            auto c = SDL_StepUTF8(&s, nullptr);
            if (c >= 32 && c != 127) {
                value.append(start, s - start);
                ++len;
            }
        }
    } else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        int b = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? e.gbutton.button : -1;
        auto k = b < 0 ? e.key.key : 0;
        if (b >= SDL_GAMEPAD_BUTTON_DPAD_UP && b <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            int delta = b == SDL_GAMEPAD_BUTTON_DPAD_UP     ? -10
                        : b == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 10
                        : b == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? -1
                                                            : 1;
            r.keyIndex = r.keyIndex < 0 ? 0 : (r.keyIndex + delta + 50) % 50;
            r.dirty = true;
            return true;
        }
        if (b == SDL_GAMEPAD_BUTTON_NORTH) {
            r.upper = !r.upper;
            r.dirty = true;
            return true;
        }
        if ((b == SDL_GAMEPAD_BUTTON_SOUTH && r.keyIndex >= 0) || b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) {
            char input[] = {
                b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? ' ' : controllerAlphabet(r.upper).at(r.keyIndex), 0};
            SDL_Event text{};
            text.type = SDL_EVENT_TEXT_INPUT;
            text.text.windowID = r.keyboard;
            text.text.text = input;
            return edit(r, text);
        }
        if (k == SDLK_ESCAPE || b == SDL_GAMEPAD_BUTTON_EAST) {
            r.stopEditing();
            return true;
        }
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER || b == SDL_GAMEPAD_BUTTON_START ||
            b == SDL_GAMEPAD_BUTTON_SOUTH) {
            auto submit = r.editing.submit;
            r.stopEditing();
            if (submit) {
                auto text = own(json_object_new_string(value.c_str()));
                auto action = submit(text.get());
                r.perform(action.get(), true);
                r.tick();
            }
            return true;
        }
        if (k != SDLK_BACKSPACE && b != SDL_GAMEPAD_BUTTON_WEST) return k != SDLK_TAB;
        if (!value.empty()) {
            size_t end = value.size() - 1;
            while (end && (value[end] & 0xc0) == 0x80)
                --end;
            value.resize(end);
        }
    } else
        return false;
    json_object_object_add(r.ui.get(), key, json_object_new_string(value.c_str()));
    r.tick();
    return true;
}
int hit(const PackRuntime &r, SDL_Point p) {
    for (int i = int(r.hits.size()) - 1; i >= 0; --i)
        if (SDL_PointInRect(&p, &r.hits[i].target)) return i;
    return -1;
}
void pointer(PackRuntime &r, SDL_Window *window, SDL_FingerID finger, SDL_Point p, bool down, bool up,
             bool cancel) {
    if (cancel) {
        r.cancelPointer();
        return;
    }
    if (down && !r.pressed) {
        if (r.asking && !r.promptShown) return;
        r.cancelPointer();
        r.stopEditing();
        r.pressed = true;
        r.finger = finger;
        r.downAt = SDL_GetTicks();
        r.current = r.origin = p;
        r.startScroll = r.scroll;
        r.focus = -1;
        int i = hit(r, p);
        if (i >= 0) r.held = r.hits[i].key;
        if (!r.asking)
            for (auto &area : r.regions)
                if (SDL_PointInRect(&p, &area.rect)) {
                    if (!area.zoom.empty()) r.pan = area.zoom;
                    if (area.payload) {
                        r.payload = area.payload;
                        r.held = area.key;
                    }
                    if (area.overflow) {
                        r.scroller = area.key;
                        r.startScroll = r.offsets[area.key];
                    }
                }
        return;
    }
    if (!r.pressed) return;
    if (finger != r.finger && down && !r.pan.empty() && !r.pinching) {
        r.pinching = r.dragging = true;
        r.other = finger;
        r.second = p;
        r.payload.reset();
        return;
    }
    if (finger != r.finger && (!r.pinching || r.other != finger)) return;
    r.hold();
    auto old = r.current, other = r.second;
    if (finger == r.finger)
        r.current = p;
    else
        r.second = p;
    int dy = p.y - r.origin.y;
    if (std::abs(dy) > 8 || std::abs(p.x - r.origin.x) > 8) r.dragging = true;
    if (r.dropping) {
        r.over.clear();
        std::function<Json(Obj)> drop;
        for (auto &area : r.regions)
            if (area.drop && SDL_PointInRect(&p, &area.rect)) {
                r.over = area.key;
                drop = area.drop;
            }
        if (up && drop) {
            auto action = drop(r.payload.get());
            r.cancelPointer();
            r.perform(action.get(), true);
            r.tick();
            return;
        }
    } else if (r.dragging && !r.asking) {
        r.held.clear();
        const float units=1.f/r.canvasScale;
        dy=int(std::round(dy*units));
        if (!r.pan.empty() && (r.pinching || r.zooms[r.pan].scale > r.zooms[r.pan].min)) {
            auto &z = r.zooms[r.pan];
            if (r.pinching) {
                float dist = std::max(1.f, std::hypot(float(old.x - other.x), float(old.y - other.y)));
                float next = std::hypot(float(r.current.x - r.second.x), float(r.current.y - r.second.y));
                for (auto &area : r.regions)
                    if (area.zoom == r.pan) {
                        auto cx = (old.x + other.x) * .5f, cy = (old.y + other.y) * .5f;
                        z.move(z.scale * next / dist, (cx - area.rect.x)*units, (cy - area.rect.y)*units,
                               ((r.current.x + r.second.x) * .5f - cx)*units,
                               ((r.current.y + r.second.y) * .5f - cy)*units);
                    }
            } else
                z.move(z.scale, 0, 0, (p.x - old.x)*units, (p.y - old.y)*units);
            if (up) {
                r.setZoom(r.pan);
                r.tick();
            }
        } else if (!r.scroller.empty()) {
            for (auto &area : r.regions)
                if (area.key == r.scroller)
                    r.offsets[area.key] = std::clamp(r.startScroll - dy, 0, area.overflow);
        } else
            r.scroll = std::clamp(r.startScroll - dy, 0, r.maxScroll);
    } else if (up && !r.dragging) {
        int i = hit(r, p);
        if (i >= 0 && r.hits[i].key == r.held && SDL_PointInRect(&r.origin, &r.hits[i].rect))
            r.activateHit(i, window);
    }
    if (up) r.cancelPointer();
}
// Prefer a control in the same row/column, then the nearest diagonal.
int neighbour(const PackRuntime &r, int dx, int dy) {
    if (r.focus < 0 || r.focus >= int(r.hits.size())) return 0;
    auto a = r.hits[r.focus].rect;
    float best = 1e30f;
    int found = r.focus;
    for (int i = 0; i < int(r.hits.size()); ++i) {
        auto b = r.hits[i].rect;
        float x = (b.x - a.x) + (b.w - a.w) * .5f, y = (b.y - a.y) + (b.h - a.h) * .5f;
        float along = dx * x + dy * y, side = std::abs(dy * x - dx * y);
        if (along <= 0 || b.w <= 0 || b.h <= 0) continue;
        float score = along + side * 3;
        if (score < best) {
            best = score;
            found = i;
        }
    }
    return found;
}
} // namespace
bool pack_input(PackRuntime *r, SDL_Window *window, SDL_Event *event, bool overlay) {
    if (!r || !window || !r->last) return false;
    try {
        auto &e = *event;
        auto id = SDL_GetWindowID(window);
        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && e.window.windowID == id) {
            pack_blur(r);
            return false;
        }
        if (edit(*r, e)) return true;
        if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.windowID == id) {
            if (r->asking) return true;
            int w, h;
            SDL_GetWindowSize(window, &w, &h);
            SDL_Point p{int(e.wheel.mouse_x * r->last->w / std::max(w, 1)),
                        int(e.wheel.mouse_y * r->last->h / std::max(h, 1))};
            int delta = int(e.wheel.y * 40);
            for (auto i = r->regions.rbegin(); i != r->regions.rend(); ++i)
                if (SDL_PointInRect(&p, &i->rect)) {
                    if (!i->zoom.empty()) {
                        auto &z = r->zooms[i->zoom];
                        z.move(z.scale * (delta > 0 ? 1.5f : 1 / 1.5f), (p.x - i->rect.x)/r->canvasScale, (p.y - i->rect.y)/r->canvasScale);
                        r->setZoom(i->zoom);
                        r->tick();
                        return true;
                    }
                    if (i->overflow) {
                        auto &v = r->offsets[i->key];
                        v = std::clamp(v - delta, 0, i->overflow);
                        r->dirty = true;
                        return true;
                    }
                }
            r->scroll = std::clamp(r->scroll - delta, 0, r->maxScroll);
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                   e.type == SDL_EVENT_MOUSE_MOTION) {
            bool move = e.type == SDL_EVENT_MOUSE_MOTION;
            if (move ? !r->pressed || e.motion.windowID != id || e.motion.which == SDL_TOUCH_MOUSEID
                     : e.button.windowID != id || e.button.which == SDL_TOUCH_MOUSEID ||
                           e.button.button != SDL_BUTTON_LEFT)
                return false;
            int w, h;
            SDL_GetWindowSize(window, &w, &h);
            SDL_Point p{int((move ? e.motion.x : e.button.x) * r->last->w / std::max(w, 1)),
                        int((move ? e.motion.y : e.button.y) * r->last->h / std::max(h, 1))};
            pointer(*r, window, 0, p, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN,
                    e.type == SDL_EVENT_MOUSE_BUTTON_UP, false);
        } else if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_UP ||
                   e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_CANCELED) {
            if (e.tfinger.windowID != id) return false;
            SDL_Point p{int(e.tfinger.x * r->last->w), int(e.tfinger.y * r->last->h)};
            pointer(*r, window, e.tfinger.fingerID, p, e.type == SDL_EVENT_FINGER_DOWN,
                    e.type == SDL_EVENT_FINGER_UP, e.type == SDL_EVENT_FINGER_CANCELED);
        } else if (overlay && (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_KEY_DOWN)) {
            if (r->asking && !r->promptShown) return true;
            int b = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? e.gbutton.button : -1;
            auto k = b < 0 ? e.key.key : 0;
            if (b == SDL_GAMEPAD_BUTTON_EAST || k == SDLK_ESCAPE) {
                if (r->asking)
                    r->answer(false);
                else if (!r->history["page"].empty()) {
                    r->perform(own(json_object_new_string("back")).get(), true);
                    r->tick();
                } else
                    return false;
            } else if (b == SDL_GAMEPAD_BUTTON_SOUTH || k == SDLK_RETURN)
                r->activateHit(std::max(r->focus, 0), window);
            else {
                int dx = (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT || k == SDLK_RIGHT) -
                         (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT || k == SDLK_LEFT);
                int dy = (b == SDL_GAMEPAD_BUTTON_DPAD_DOWN || k == SDLK_DOWN) -
                         (b == SDL_GAMEPAD_BUTTON_DPAD_UP || k == SDLK_UP);
                if (!dx && !dy) return false;
                if (!r->hits.empty()) {
                    r->focus = neighbour(*r, dx, dy);
                    auto &item = r->hits[r->focus];
                    int y = 0, h = r->last->h, *offset = &r->scroll, limit = r->maxScroll;
                    for (auto &area : r->regions)
                        if (item.scroll == area.key) {
                            y = area.rect.y;
                            h = area.rect.h;
                            offset = &r->offsets[area.key];
                            limit = area.overflow;
                        }
                    auto box = item.rect;
                    int amount=box.y<y?box.y-y:std::max(0,box.y+box.h-y-h);
                    int distance=int(std::ceil(std::abs(amount)/r->canvasScale));
                    *offset=std::clamp(*offset+(amount<0?-distance:distance),0,limit);
                } else
                    r->scroll = std::clamp(r->scroll + dy * 40, 0, r->maxScroll);
            }
        } else
            return false;
        r->dirty = true;
        return true;
    } catch (const std::exception &e) {
        r->reason = e.what();
        return true;
    }
}
