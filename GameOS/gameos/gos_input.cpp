#include <SDL2/SDL.h>
#include <string.h> // memset
#include <assert.h>
#include "gos_input.h"

static input::MouseInfo g_mouse_info;
static input::KeyboardInfo g_keyboard_info;

namespace input {

MouseInfo::MouseInfo()
    : x_(0), y_(0), rel_x_(0), rel_y_(0),
     wheel_vert_(0), wheel_hor_(0)
{
    memset(button_state_, 0 ,sizeof(button_state_));
    memset(pressed_since_update_, 0 ,sizeof(pressed_since_update_));
}

KeyboardInfo::KeyboardInfo():
    key_pressed_(false),
    key_released_(false),
    first_pressed_(-1),
    last_down_scancode_(-1)
{
    memset(last_state_, 0, sizeof(last_state_));
    memset(pressed_since_update_, 0, sizeof(pressed_since_update_));
    memset(text_, 0, sizeof(text_));
    memset(pending_text_, 0, sizeof(pending_text_));
}

const MouseInfo* getMouseInfo() {
    return &g_mouse_info;
}

const KeyboardInfo* getKeyboardInfo() {
    return &g_keyboard_info;
}

void resetKeypress() {
    g_keyboard_info.key_pressed_ = g_keyboard_info.key_released_ = false;
}

////////////////////////////////////////////////////////////////////////////////
static int sdl2idx(int button) {
    switch(button) {
        case SDL_BUTTON_LEFT: return 0;
        case SDL_BUTTON_MIDDLE: return 1;
        case SDL_BUTTON_RIGHT: return 2;
        case SDL_BUTTON_X1: return 3;
        case SDL_BUTTON_X2: return 4;
        default: return -1;
    }
}

void handleMouseMotion(const SDL_Event* event) {
    assert(event);

    MouseInfo* mi = &g_mouse_info;
    mi->x_ = (float)event->motion.x;
    mi->y_ = (float)event->motion.y;
    // several motion events can arrive per frame, deltas are reset in beginUpdateMouseState()
    mi->rel_x_ += (float)event->motion.xrel;
    mi->rel_y_ += (float)event->motion.yrel;
}

void handleMouseButton(const SDL_Event* event) {
    assert(event);

    MouseInfo* mi = &g_mouse_info;
    int idx = sdl2idx(event->button.button);
    // button_state_ itself is updated once per frame in updateMouseState()
    if(idx != -1 && idx < MouseInfo::NUM_BUTTONS && event->type == SDL_MOUSEBUTTONDOWN) {
        mi->pressed_since_update_[idx] = true;
    }
}

void handleMouseWheel(const SDL_Event* event) {
    assert(event);
    
    MouseInfo* mi = &g_mouse_info;
    mi->wheel_vert_ += (float)event->wheel.y;
    mi->wheel_hor_ += (float)event->wheel.x;

    /* not in my SDL, apparenty >= SDL 2.0.4
    if(event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
        mi->wheel_vert_ *= -1;
        mi->wheel_hor_ *= -1;
    }
    */
}

void beginUpdateMouseState() {
    MouseInfo* mi = &g_mouse_info;
    mi->rel_x_ = mi->rel_y_ = 0.0f;
    mi->wheel_hor_ = mi->wheel_vert_ = 0.0f;
}

void updateMouseState() {
    MouseInfo* mi = &g_mouse_info;

    Uint32 button_state = SDL_GetMouseState(NULL, NULL);
    int buttons[] = {SDL_BUTTON_LEFT, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT, SDL_BUTTON_X1, SDL_BUTTON_X2 };

    for(unsigned int b=0; b < sizeof(buttons)/sizeof(buttons[0]); ++b) {

        int idx = sdl2idx(buttons[b]);
        if(idx == -1 || idx >= MouseInfo::NUM_BUTTONS)
            continue;

        KeyState prev_ks = mi->button_state_[idx];

        // a click that was released again before this update still counts as pressed for one frame
        const bool down = (button_state & SDL_BUTTON(buttons[b])) || mi->pressed_since_update_[idx];
        mi->pressed_since_update_[idx] = false;

        if(down) {
            mi->button_state_[idx] = 
                (prev_ks==KS_FREE||prev_ks==KS_RELEASED) ? KS_PRESSED : KS_HELD;
        } else {
            mi->button_state_[idx] = 
                (prev_ks==KS_HELD||prev_ks==KS_PRESSED) ? KS_RELEASED : KS_FREE;
        }
#if 0
        if(mi->button_state_[idx] == KS_PRESSED)
            printf("%d pressed\n", idx);
        if(mi->button_state_[idx] == KS_RELEASED)
            printf("%d released\n", idx);
#endif
    }
}

////////////////////////////////////////////////////////////////////////////////
// Keyboard
//

void handleKeyEvent(const SDL_Event* event) {
    KeyboardInfo* ki = &g_keyboard_info;
    if(event->key.state == SDL_PRESSED) {
        ki->key_pressed_ = true;
        const int sc = event->key.keysym.scancode;
        if(!event->key.repeat && sc >= 0 && sc < (int)sizeof(ki->pressed_since_update_))
            ki->pressed_since_update_[sc] = 1;
        ki->last_down_scancode_ = sc;
    } else {
        ki->key_released_ = true;
    }

    ki->pressed_keysym_ = event->key.keysym;
}

void handleTextEvent(const SDL_Event* event) {
    KeyboardInfo* ki = &g_keyboard_info;
    // the game's strings and fonts are 8 bit, only plain ASCII means the same in all of them
    const unsigned char c = (unsigned char)event->text.text[0];
    const int sc = ki->last_down_scancode_;
    if(c >= 0x20 && c < 0x7f && sc >= 0 && sc < (int)sizeof(ki->pending_text_))
        ki->pending_text_[sc] = c;
}

void updateKeyboardState() {
    KeyboardInfo* ki = &g_keyboard_info;

    int array_len;
    const Uint8* state = SDL_GetKeyboardState(&array_len);
    assert(array_len <= sizeof(ki->last_state_)/sizeof(ki->last_state_[0]));

    ki->first_pressed_ = -1;

    memcpy(ki->text_, ki->pending_text_, sizeof(ki->text_));
    memset(ki->pending_text_, 0, sizeof(ki->pending_text_));

    for(int i=0; i<array_len; ++i) {

        uint8_t ls = ki->last_state_[i];

        // a key tap that was released again before this update still counts as pressed for one frame
        const bool down = state[i] || ki->pressed_since_update_[i];
        ki->pressed_since_update_[i] = 0;

        if(down) {
           ls = (ls==KS_FREE||ls==KS_RELEASED) ? KS_PRESSED : KS_HELD;
        } else {
           ls = (ls==KS_HELD||ls==KS_PRESSED) ? KS_RELEASED : KS_FREE;
        }
        ki->last_state_[i] = ls;

#if 0
        if(ls == KS_PRESSED || ls==KS_RELEASED) {
            printf("key: %d %s\n", i, ls==KS_PRESSED ? "PRESSED" : "RELEASED");
        }
#endif

        if(ki->first_pressed_==-1 && ls==KS_PRESSED) {
            ki->first_pressed_ = i;
        }
    }
}

} // namespace
