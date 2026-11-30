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
#include "native/core/chihiro_boot.h"

#include <SDL3/SDL.h>
#include <stdint.h>

enum {
    IM_A, IM_B, IM_X, IM_Y, IM_BLACK, IM_WHITE, IM_LT, IM_RT, IM_START, IM_BACK, IM_LS, IM_RS,
    IM_DUP, IM_DDOWN, IM_DLEFT, IM_DRIGHT,
    IM_LUP, IM_LDOWN, IM_LLEFT, IM_LRIGHT, IM_RUP, IM_RDOWN, IM_RLEFT, IM_RRIGHT,
    IM_INPUTS
};
/* (IM_HK_TURBO_TOGGLE: fast forward on until pressed again, #404) */
enum { IM_HK_MENU, IM_HK_SAVE, IM_HK_LOAD, IM_HK_TURBO, IM_HK_TURBO_TOGGLE, IM_HK_PAUSE, IM_HK_SHOT, IM_HK_FULL, IM_HOTKEYS };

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
    bool rumble;
    bool dc_pause;          /* a player's controller gone mid-game: the menu (pad.dcpause, #400) */
    /* the mouse (#255): the stick it moves (mouse.stick: 0 none, 1 left, 2
     * right) and how fast (mouse.sens, 1 = 100%), the game's over the global */
    int mouse_stick;
    float mouse_sens;
    /* a Chihiro cabinet's gears 1-6 (chihiro.bind.gear1-6), none by default */
    SDL_Keycode gear_key[6];
    int gear_pad[6];
} ImMap;
void im_resolve(ImMap *m, const Config *global, const Config *game);

enum {
    IM_CAB_LEFT, IM_CAB_RIGHT, IM_CAB_ACCEL, IM_CAB_BRAKE,
    IM_CAB_SHIFT_UP, IM_CAB_SHIFT_DOWN, IM_CAB_START, IM_CAB_VIEW, IM_CAB_INTRUDE,
    IM_CAB_COIN, IM_CAB_CARD, IM_CAB_TEST, IM_CAB_SERVICE,
    IM_CAB_GUN_FIRE, IM_CAB_GUN_RELOAD, IM_CAB_GUN_BUTTON,
    IM_CAB_GUN_P2_START, IM_CAB_GUN_P2_FIRE, IM_CAB_GUN_P2_RELOAD, IM_CAB_GUN_P2_BUTTON, IM_CAB_GUN_P2_PEDAL,
    IM_CAB_GUN_SHOT_SELECTOR, IM_CAB_GUN_P2_SHOT_SELECTOR,
    IM_CAB_INPUTS
};
typedef struct ImCabinetControl {
    enum UiStr label;
    const char *binding;
    int slot;                      /* slot in the controller-to-cabinet adapter */
    SDL_Keycode key;               /* optional cabinet-specific default */
    const char *wheel_button;
    int wheel_default;             /* 1-based; 0 unassigned */
    int player;                    /* 0 for player 1, 1 for player 2 */
} ImCabinetControl;
extern const ImCabinetControl im_cabinet_controls[IM_CAB_INPUTS];

/* Which cabinet a Chihiro game runs in (nc_chihiro_cabinet), from its
 * settings key ("CH-SGBZ-...") or its boot.id game ID ("SGBZ"). */
typedef enum {
    IM_CAB_MAXIMUM_TUNE = NC_CHIHIRO_MAXIMUM_TUNE,
    IM_CAB_OUTRUN = NC_CHIHIRO_OUTRUN,
    IM_CAB_CRAZY_TAXI = NC_CHIHIRO_CRAZY_TAXI,
    IM_CAB_HOTD3 = NC_CHIHIRO_HOTD3,
    IM_CAB_VCOP3 = NC_CHIHIRO_VCOP3,
    IM_CAB_GHOST_SQUAD = NC_CHIHIRO_GHOST_SQUAD,
    IM_CAB_OLLIE_KING = NC_CHIHIRO_OLLIE_KING,
    IM_CAB_GBOS = NC_CHIHIRO_GBOS,
} ImCabinet;
ImCabinet im_cabinet_of(const char *key_or_game_id);
/* False for a control the cabinet doesn't have (OutRun 2 and Crazy Taxi:
 * no card reader, no intrude button). */
bool im_cabinet_has(ImCabinet cabinet, int input);
bool im_cabinet_has_guns(ImCabinet cabinet);
bool im_cabinet_has_wheel(ImCabinet cabinet);
/* The control's name on that cabinet (Crazy Taxi: D, R and JUMP; Ollie
 * King: the deck and its LEFT/RIGHT buttons; Gundam: its levers). */
enum UiStr im_cabinet_label(ImCabinet cabinet, int input);
/* The control's default wheel button, 1-based, 0 none. */
int im_cabinet_wheel_default(ImCabinet cabinet, int input);
/* True if the cabinet has an H-pattern gear lever (Maximum Tune). */
bool im_cabinet_has_gears(ImCabinet cabinet);

/* The controls the games of one cabinet share (games/CH-CAB-<cabinet>.ini):
 * the assignments, the wheel and its buttons, the shifter, force feedback,
 * the gamepad's response. A game with chihiro.controls=game keeps its own.
 * The settings read: the global ones, the cabinet's, the game's. */
bool im_cabinet_shared_key(const char *key);
void im_cabinet_path(ImCabinet cabinet, char *out, size_t n);
/* True if the game (its settings) keeps its own controls. */
bool im_cabinet_own_controls(const Config *game);
/* The cabinet's shared controls added to game, under the game's own. */
void im_cabinet_overlay(Config *game, ImCabinet cabinet);
/* Once per cabinet with no shared file yet: the controls of the game set
 * most lately become the cabinet's and leave every game's file (copies of
 * those files go to games/backup-controls first). */
void im_cabinet_migrate(void);

enum { IM_CAB_WHEEL_STEER, IM_CAB_WHEEL_ACCEL, IM_CAB_WHEEL_BRAKE, IM_CAB_WHEEL_AXES };
enum { IM_CAB_WHEEL_MAX_AXES = 32, IM_CAB_WHEEL_MAX_BUTTONS = 128 };
typedef struct ImCabinetAxis {
    enum UiStr label;
    const char *option;
    int default_axis;
    const char *invert_option;
    enum UiStr invert_label;
} ImCabinetAxis;
extern const ImCabinetAxis im_cabinet_axes[IM_CAB_WHEEL_AXES];
/* The wheel (or shifter) chihiro.wheel names: its name, part of it, "auto"
 * (NULL) or "off"; 0 when none is plugged in. */
SDL_JoystickID im_cabinet_find_wheel(const char *name);
SDL_Joystick *im_cabinet_open_wheel(const char *name);

typedef enum ImPedalDirection { IM_PEDAL_AUTO, IM_PEDAL_NORMAL, IM_PEDAL_REVERSE } ImPedalDirection;
ImPedalDirection im_cabinet_pedal_direction(const char *value);
uint16_t im_cabinet_pedal_value(int value, int rest, ImPedalDirection direction);

/* The H shifter's gears on keys or pad inputs: IM_CAB_GEAR(1..6) in an
 * input's place below. */
#define IM_CAB_GEAR(gear) (2000 + (gear))
#define IM_CAB_IS_GEAR(input) ((input) > 2000 && (input) <= 2006)

void im_cabinet_binding_name(const Config *global, const Config *game, ImCabinet cabinet, int input, char *out, size_t n);
/* A keyboard key, a gamepad button or signed axis changes its own assignment.
 * With SDLK_UNKNOWN, -1 and 0 respectively, both assignments are cleared. */
void im_cabinet_bind(Config *game, const Config *global, ImCabinet cabinet, int input, SDL_Keycode key, int button,
                     int signed_axis);
void im_cabinet_reset(Config *game);
void im_resolve_cabinet(ImMap *m, const Config *global, const Config *game, ImCabinet cabinet);
/* The gear whose key or pad input is held (keys: NULL for none), 0 none. */
int im_cabinet_gear_held(const ImMap *m, const bool *keys, SDL_Gamepad *pad);
/* A stick's position (x, y: -1..1, up positive) as the title gets it,
 * -1..1 on each axis: the dead zone, the shape and the range applied. */
void im_stick(float x, float y, float deadzone, float antidz, float range, bool round, float *ox, float *oy);
/* A trigger's travel (0..1) as the title gets it, 0..1: nothing up to the
 * dead zone, full from full on, in proportion between. */
float im_trigger(float a, float deadzone, float full);
/* Player p's state from its keyboard keys (keys: SDL_GetKeyboardState) and gamepad. */
void im_read(const ImMap *m, int p, const bool *keys, SDL_Gamepad *pad, ImPad *out);

/* The mouse held by the game's window (win_main.c): its moves (pixels,
 * raw), and its buttons (SDL_BUTTON_MASK) as they are now; held false lets
 * them go (the stick back to the centre, the buttons up). im_read gives
 * them to the player it's called with mouse true for: the moves since its
 * last read as a speed, the stick pushed in proportion. */
void im_mouse_move(float dx, float dy);
void im_mouse_buttons(uint32_t mask, bool held);
void im_read_mouse(const ImMap *m, int p, const bool *keys, SDL_Gamepad *pad, bool mouse, ImPad *out);

#endif
