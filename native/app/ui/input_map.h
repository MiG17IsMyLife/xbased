/*
 * xbased front end — controller mapping (input_map.c): which key and which
 * gamepad button or axis drive each of the Duke's inputs, per player, as
 * the settings files keep it ("map.p1.a=Space|b0"), the devices players get
 * ("pad.p2=auto|keyboard|none|pad2"), and the keyboard shortcuts.
 */
#ifndef NATIVE_APP_UI_INPUT_MAP_H
#define NATIVE_APP_UI_INPUT_MAP_H

#include "native/app/ui/config.h"
#include "native/app/ui/i18n.h"

#include <SDL3/SDL.h>
#include <stdint.h>

enum {
    IM_A, IM_B, IM_X, IM_Y, IM_BLACK, IM_WHITE, IM_LT, IM_RT, IM_START, IM_BACK, IM_LS, IM_RS,
    IM_DUP, IM_DDOWN, IM_DLEFT, IM_DRIGHT,
    IM_LUP, IM_LDOWN, IM_LLEFT, IM_LRIGHT, IM_RUP, IM_RDOWN, IM_RLEFT, IM_RRIGHT,
    /* held: the face buttons pressed at press.amount (the Duke's are
     * pressure sensitive: MGS2 aims on a light press of X and fires on a
     * full one, #420) */
    IM_PRESS,
    IM_INPUTS
};
/* (IM_HK_TURBO_TOGGLE: fast forward on until pressed again, #404; IM_HK_FPS:
 * the frame rate's counter on or off, #468) */
enum { IM_HK_MENU, IM_HK_SAVE, IM_HK_LOAD, IM_HK_TURBO, IM_HK_TURBO_TOGGLE, IM_HK_PAUSE, IM_HK_SHOT, IM_HK_FULL,
       IM_HK_FPS, IM_HOTKEYS };

/* The Duke's state, as the core's NcPadState (usb.h) holds it. */
typedef struct ImPad {
    uint16_t buttons;       /* d-pad 1 2 4 8, Start 0x10, Back 0x20, LS 0x40, RS 0x80 */
    uint8_t analog[8];      /* A B X Y black white LT RT */
    int16_t lx, ly, rx, ry;
} ImPad;

const char *im_input_label(int i);
enum UiStr im_hotkey_label(int h);

/* dashboard: names and edits */
void im_binding_name(const Config *c, int player, int input, char *out, size_t n);
/* The same apart: the key's name ("-" none) and the controller's element's
 * ("-" none); and the element itself (0 none, 1 + button, 1000 + axis * 2 +
 * negative), the Duke's picture's (dash_pad.c, #455) */
void im_binding_parts(const Config *c, int player, int input, char *key, size_t kn, char *pad, size_t pn);
int im_binding_pad(const Config *c, int player, int input);
void im_bind_key(Config *c, int player, int input, SDL_Keycode k);
void im_bind_button(Config *c, int player, int input, int button);
void im_bind_axis(Config *c, int player, int input, int signed_axis);   /* (axis + 1) * sign */
void im_unbind(Config *c, int player, int input);
void im_clear_map(Config *c, int player);
void im_copy_map(Config *to, const Config *from, int player);
void im_device_name(const Config *c, int player, char *out, size_t n);
void im_cycle_device(Config *c, int player, int delta);
void im_hotkey_name(const Config *c, int h, char *out, size_t n);
/* A shortcut's key with the modifiers held (SDL_KMOD_*: Ctrl, Alt and
 * Shift kept), as "Ctrl+Alt+Shift+F5"; a modifier alone isn't one. */
void im_set_hotkey(Config *c, int h, SDL_Keycode k, SDL_Keymod mod);
/* A shortcut's key taken off ("none", #468): the shortcut has none, the key
 * goes to the game alone. The menu's can't be: false. */
bool im_clear_hotkey(Config *c, int h);

/* A shortcut's controller combination: none, the Guide button alone (a tap),
 * Guide with another button, the touchpad, Share (buttons the Xbox
 * controller hasn't: no game can mean them), or Back with another button
 * for controllers without a Guide button (the game sees Back pressed, not
 * the button with it) (hkpad.<shortcut>). */
enum { IM_HKP_NONE, IM_HKP_GUIDE, IM_HKP_TOUCHPAD, IM_HKP_SHARE, IM_HKP_WITH,
       IM_HKP_BACK_WITH = IM_HKP_WITH + 64 };   /* IM_HKP_WITH / IM_HKP_BACK_WITH + SDL button */
int im_hkpad_count(void);                   /* the choices, for the settings' row */
const char *im_hkpad_value(int i);          /* "none", "guide", "guide+a", ... */
const char *im_hkpad_label(int i);          /* "Guide + A" */
const char *im_hkpad_default(int h);

/* The mouse's buttons, bound in a key's place ("Mouse Left"): this flag
 * and SDL's button (SDL_BUTTON_LEFT..X2); no key's code has it. */
#define IM_KEY_MOUSE 0x10000000u

/* The face buttons' layout (pad.face, global): "nintendo" swaps A and B,
 * and X and Y (A on the right, B at the bottom, as Nintendo prints them),
 * everywhere a controller's buttons are read: the menus, the games, the
 * buttons assigned and the shortcuts (#337). im_face turns a button SDL
 * reports by position into the one it stands for, and back. */
void im_set_face(const Config *global);
int im_face(int button);

/* the game: the mapping resolved (the game's file over the global one) */
typedef struct ImMap {
    SDL_Keycode key[4][IM_INPUTS];
    int pad[4][IM_INPUTS];      /* 0 none; 1 + button; 1000 + axis * 2 + (negative) */
    int device[4];              /* -2 none, -1 keyboard only, 0 auto, k: the k-th gamepad */
    SDL_Keycode hotkey[IM_HOTKEYS];
    uint8_t hk_mod[IM_HOTKEYS];     /* 1 Ctrl, 2 Alt, 4 Shift: held with the key */
    int hk_pad[IM_HOTKEYS];         /* IM_HKP_* */
    float deadzone;
    float stick_antidz;         /* stick.antidz: the least a stick out of its dead zone gives, 0..1 */
    float stick_range;          /* stick.range: the output's scale, 1 = the stick's own */
    bool stick_round;           /* stick.shape=round: the stick's circle kept, not the Duke's square */
    uint8_t linvert, rinvert;   /* stick.linvert, stick.rinvert: the axes turned over, 1 X, 2 Y */
    float trigger_dz;           /* trigger.deadzone: travel ignored at the start, 0..1 */
    float trigger_full;         /* trigger.full: the travel that is already a full press */
    float press_amount;         /* press.amount: the face buttons' pressure while IM_PRESS is held, 0..1 */
    bool rumble;
    bool dc_pause;          /* a player's controller gone mid-game: the menu (pad.dcpause, #400) */
    /* the mouse (#255): the stick it moves (mouse.stick: 0 none, 1 left, 2
     * right) and how fast (mouse.sens, 1 = 100%), the game's over the global */
    int mouse_stick;
    float mouse_sens;
} ImMap;
void im_resolve(ImMap *m, const Config *global, const Config *game);
/* A stick's position (x, y: -1..1, up positive) as the title gets it,
 * -1..1 on each axis: the dead zone, the shape and the range applied. */
void im_stick(float x, float y, float deadzone, float antidz, float range, bool round, float *ox, float *oy);
/* A trigger's travel (0..1) as the title gets it, 0..1: nothing up to the
 * dead zone, full from full on, in proportion between. */
float im_trigger(float a, float deadzone, float full);

/* The mouse held by the game's window (win_main.c): its moves (pixels,
 * raw), and its buttons (SDL_BUTTON_MASK) as they are now; held false lets
 * them go (the stick back to the centre, the buttons up). im_read_mouse gives
 * them to the player it's called with mouse true for: the moves since its
 * last read as a speed, the stick pushed in proportion. */
void im_mouse_move(float dx, float dy);
void im_mouse_buttons(uint32_t mask, bool held);
void im_read_mouse(const ImMap *m, int p, const bool *keys, SDL_Gamepad *pad, bool mouse, ImPad *out);

#endif
