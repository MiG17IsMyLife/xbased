/*
 * xbased front end — controller mapping (input_map.h).
 */
#include "native/app/ui/input_map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_name[IM_INPUTS] = {"a", "b", "x", "y", "black", "white", "lt", "rt", "start", "back",
                                              "ls", "rs", "up", "down", "left", "right", "lup", "ldown", "lleft",
                                              "lright", "rup", "rdown", "rleft", "rright"};
static const char *const k_label[IM_INPUTS] = {
    "A", "B", "X", "Y", "Black", "White", "Left trigger", "Right trigger", "Start", "Back", "Left stick (click)",
    "Right stick (click)", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Left stick up", "Left stick down",
    "Left stick left", "Left stick right", "Right stick up", "Right stick down", "Right stick left",
    "Right stick right"};
/* the keyboard's defaults (player 1) */
static const SDL_Keycode k_kb_def[IM_INPUTS] = {
    SDLK_SPACE, SDLK_LSHIFT, SDLK_Q, SDLK_E, SDLK_C, SDLK_Z, SDLK_1, SDLK_3, SDLK_RETURN, SDLK_BACKSPACE, SDLK_F, SDLK_H,
    SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT, SDLK_W, SDLK_S, SDLK_A, SDLK_D, SDLK_I, SDLK_K, SDLK_J, SDLK_L};
/* the gamepad's: 1 + button, 1000 + axis * 2 + negative */
#define B(x) (1 + (x))
#define AX(a, neg) (1000 + (a) * 2 + (neg))
static const int k_pad_def[IM_INPUTS] = {
    B(SDL_GAMEPAD_BUTTON_SOUTH), B(SDL_GAMEPAD_BUTTON_EAST), B(SDL_GAMEPAD_BUTTON_WEST), B(SDL_GAMEPAD_BUTTON_NORTH),
    B(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), B(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), AX(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0),
    AX(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0), B(SDL_GAMEPAD_BUTTON_START), B(SDL_GAMEPAD_BUTTON_BACK),
    B(SDL_GAMEPAD_BUTTON_LEFT_STICK), B(SDL_GAMEPAD_BUTTON_RIGHT_STICK), B(SDL_GAMEPAD_BUTTON_DPAD_UP),
    B(SDL_GAMEPAD_BUTTON_DPAD_DOWN), B(SDL_GAMEPAD_BUTTON_DPAD_LEFT), B(SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
    AX(SDL_GAMEPAD_AXIS_LEFTY, 1), AX(SDL_GAMEPAD_AXIS_LEFTY, 0), AX(SDL_GAMEPAD_AXIS_LEFTX, 1),
    AX(SDL_GAMEPAD_AXIS_LEFTX, 0), AX(SDL_GAMEPAD_AXIS_RIGHTY, 1), AX(SDL_GAMEPAD_AXIS_RIGHTY, 0),
    AX(SDL_GAMEPAD_AXIS_RIGHTX, 1), AX(SDL_GAMEPAD_AXIS_RIGHTX, 0)};
static const char *const k_hk_name[IM_HOTKEYS] = {"menu", "save", "load", "turbo", "turbotoggle", "pause", "shot", "full"};
static const SDL_Keycode k_hk_def[IM_HOTKEYS] = {SDLK_F1, SDLK_F5, SDLK_F8, SDLK_TAB, SDLK_F3, SDLK_F2, SDLK_F12, SDLK_F11};
static const enum UiStr k_hk_label[IM_HOTKEYS] = {S_HK_MENU, S_HK_SAVE, S_HK_LOAD, S_HK_TURBO, S_HK_TURBO_TOGGLE,
                                                  S_HK_PAUSE, S_HK_SHOT, S_HK_FULL};

const char *im_input_label(int i)
{
    /* the face buttons and Start/Back as the controller prints them; the rest in the interface's language */
    static char buf[96];
    static const enum UiStr k_dir[4] = {S_DIR_UP, S_DIR_DOWN, S_DIR_LEFT, S_DIR_RIGHT};
    switch (i) {
    case IM_BLACK: return T(S_IN_BLACK);
    case IM_WHITE: return T(S_IN_WHITE);
    case IM_LT: return T(S_IN_LT);
    case IM_RT: return T(S_IN_RT);
    case IM_LS: return T(S_IN_LS);
    case IM_RS: return T(S_IN_RS);
    default: break;
    }
    if (i >= IM_DUP && i <= IM_DRIGHT) {
        snprintf(buf, sizeof(buf), "%s %s", T(S_IN_DPAD), T(k_dir[i - IM_DUP]));
        return buf;
    }
    if (i >= IM_LUP && i <= IM_LRIGHT) {
        snprintf(buf, sizeof(buf), "%s %s", T(S_IN_LSTICK), T(k_dir[i - IM_LUP]));
        return buf;
    }
    if (i >= IM_RUP && i <= IM_RRIGHT) {
        snprintf(buf, sizeof(buf), "%s %s", T(S_IN_RSTICK), T(k_dir[i - IM_RUP]));
        return buf;
    }
    return k_label[i];
}

enum UiStr im_hotkey_label(int h)
{
    return k_hk_label[h];
}

static const char *const k_mouse_name[6] = {NULL, "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse X1",
                                             "Mouse X2"};

static const char *key_name(SDL_Keycode k)
{
    if (k & IM_KEY_MOUSE) {
        const unsigned b = k & 7u;
        return b >= 1 && b <= 5 ? k_mouse_name[b] : "Mouse";
    }
    return SDL_GetKeyName(k);
}

static SDL_Keycode key_from_name(const char *n)
{
    for (unsigned b = 1; b <= 5; b++) {
        if (!SDL_strcasecmp(n, k_mouse_name[b])) {
            return IM_KEY_MOUSE | b;
        }
    }
    return SDL_GetKeyFromName(n);
}

static void map_key(int player, int input, char *out, size_t n)
{
    snprintf(out, n, "map.p%d.%s", player + 1, k_name[input]);
}

/* "<key name>|<pad element>" overrides both assignments. */
static void parse_value(const char *v, SDL_Keycode *key, int *pad)
{
    if (!v) {
        return;
    }
    char kb[64];
    const char *bar = strchr(v, '|');
    snprintf(kb, sizeof(kb), "%.*s", bar ? (int)(bar - v) : (int)strlen(v), v);
    *key = kb[0] ? key_from_name(kb) : SDLK_UNKNOWN;
    const char *p = bar ? bar + 1 : "";
    if (p[0] == 'b') {
        *pad = 1 + atoi(p + 1);
    } else if (p[0] == 'a') {
        const int a = atoi(p + 1);
        *pad = 1000 + a * 2 + (strchr(p, '-') != NULL);
    } else {
        *pad = 0;
    }
}

static void parse(const Config *c, int player, int input, SDL_Keycode *key, int *pad)
{
    char k[48];
    map_key(player, input, k, sizeof(k));
    *key = player == 0 ? k_kb_def[input] : SDLK_UNKNOWN;
    *pad = k_pad_def[input];
    parse_value(cfg_get(c, k), key, pad);
}

static void store_value(Config *c, const char *name, SDL_Keycode key, int pad)
{
    char v[96], pe[16] = "";
    if (pad >= 1000) {
        snprintf(pe, sizeof(pe), "a%d%c", (pad - 1000) / 2, (pad & 1) ? '-' : '+');
    } else if (pad > 0) {
        snprintf(pe, sizeof(pe), "b%d", pad - 1);
    }
    snprintf(v, sizeof(v), "%s|%s", key ? key_name(key) : "", pe);
    cfg_set(c, name, v);
}

static void store(Config *c, int player, int input, SDL_Keycode key, int pad)
{
    char k[48];
    map_key(player, input, k, sizeof(k));
    store_value(c, k, key, pad);
}

/* a pad's input as its face says it: A, LB, RT, Left stick X+, D-pad up */
static void pad_name(int pad, char *out, size_t n)
{
    static const char *const buttons[] = {"A", "B", "X", "Y", "Back", "Guide", "Start", "LS", "RS", "LB", "RB",
                                          "D-pad up", "D-pad down", "D-pad left", "D-pad right"};
    static const char *const axes[] = {"Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "LT", "RT"};
    if (!pad) {
        snprintf(out, n, "-");
    } else if (pad >= 1000) {
        const int a = (pad - 1000) / 2;
        const char *nm = a < 6 ? axes[a] : SDL_GetGamepadStringForAxis((SDL_GamepadAxis)a);
        snprintf(out, n, "%s%s", nm ? nm : "axis", a >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? "" : (pad & 1) ? "-" : "+");
    } else {
        const int b = pad - 1;
        const char *nm = b < 15 ? buttons[b] : SDL_GetGamepadStringForButton((SDL_GamepadButton)b);
        snprintf(out, n, "%s", nm ? nm : "?");
    }
}

static void binding_name(SDL_Keycode key, int pad, char *out, size_t n)
{
    char pn[48];
    pad_name(pad, pn, sizeof(pn));
    snprintf(out, n, "%s  /  %s", key ? key_name(key) : "-", pn);
}

void im_binding_name(const Config *c, int player, int input, char *out, size_t n)
{
    SDL_Keycode key;
    int pad;
    parse(c, player, input, &key, &pad);
    binding_name(key, pad, out, n);
}

void im_bind_key(Config *c, int player, int input, SDL_Keycode key)
{
    SDL_Keycode k;
    int p;
    parse(c, player, input, &k, &p);
    store(c, player, input, key, p);
}

void im_bind_button(Config *c, int player, int input, int button)
{
    SDL_Keycode k;
    int p;
    parse(c, player, input, &k, &p);
    store(c, player, input, k, 1 + button);
}

void im_bind_axis(Config *c, int player, int input, int sa)
{
    SDL_Keycode k;
    int p;
    parse(c, player, input, &k, &p);
    const int a = (sa < 0 ? -sa : sa) - 1;
    store(c, player, input, k, 1000 + a * 2 + (sa < 0));
}

void im_unbind(Config *c, int player, int input)
{
    store(c, player, input, SDLK_UNKNOWN, 0);
}

void im_clear_map(Config *c, int player)
{
    for (int i = 0; i < IM_INPUTS; i++) {
        char k[48];
        map_key(player, i, k, sizeof(k));
        cfg_unset(c, k);
    }
}

void im_copy_map(Config *to, const Config *from, int player)
{
    for (int i = 0; i < IM_INPUTS; i++) {
        SDL_Keycode k;
        int p;
        parse(from, player, i, &k, &p);
        store(to, player, i, k, p);
    }
}

/* KittenTools WMMT3/3DX/3DX+ controller layout and R3 wheel assignments.
 * Operator keyboard defaults use the xbased cabinet keys. */
const ImCabinetControl im_cabinet_controls[IM_CAB_INPUTS] = {
    [IM_CAB_LEFT]       = {S_CH_STEER_LEFT,   "chihiro.bind.steer.left", IM_LLEFT},
    [IM_CAB_RIGHT]      = {S_CH_STEER_RIGHT,  "chihiro.bind.steer.right", IM_LRIGHT},
    [IM_CAB_ACCEL]      = {S_CH_ACCEL,        "chihiro.bind.accel", IM_RT},
    [IM_CAB_BRAKE]      = {S_CH_BRAKE,        "chihiro.bind.brake", IM_LT},
    [IM_CAB_SHIFT_UP]   = {S_CH_SHIFT_UP,     "chihiro.bind.shift.up", IM_BLACK, 0, "chihiro.wheel.up", 14},
    [IM_CAB_SHIFT_DOWN] = {S_CH_SHIFT_DOWN,   "chihiro.bind.shift.down", IM_WHITE, 0, "chihiro.wheel.down", 13},
    [IM_CAB_START]      = {S_CH_START,        "chihiro.bind.start", IM_START, 0, "chihiro.wheel.start", 0},
    [IM_CAB_VIEW]       = {S_CH_VIEW,         "chihiro.bind.view", IM_B, 0, "chihiro.wheel.view", 23},
    [IM_CAB_INTRUDE]    = {S_CH_INTRUDE,      "chihiro.bind.intrude", IM_X, SDLK_F10, "chihiro.wheel.intrude", 36},
    [IM_CAB_COIN]       = {S_CH_COIN,         "chihiro.bind.coin", IM_Y, SDLK_F9, "chihiro.wheel.coin", 22},
    [IM_CAB_CARD]       = {S_CH_CARD,         "chihiro.bind.card", IM_A, SDLK_F4, "chihiro.wheel.card", 35},
    [IM_CAB_TEST]       = {S_CH_TEST,         "chihiro.bind.test", IM_LS, SDLK_F6, "chihiro.wheel.test", 25},
    [IM_CAB_SERVICE]    = {S_CH_SERVICE,      "chihiro.bind.service", IM_RS, SDLK_F7, "chihiro.wheel.service", 38},
    [IM_CAB_GUN_FIRE]   = {S_CH_GUN_FIRE,     "chihiro.bind.gun.fire", IM_RT, IM_KEY_MOUSE | SDL_BUTTON_LEFT},
    [IM_CAB_GUN_RELOAD] = {S_CH_GUN_RELOAD,   "chihiro.bind.gun.reload", IM_LT, IM_KEY_MOUSE | SDL_BUTTON_RIGHT},
    [IM_CAB_GUN_BUTTON] = {S_CH_GUN_BUTTON,   "chihiro.bind.gun.button", IM_A, IM_KEY_MOUSE | SDL_BUTTON_MIDDLE},
    [IM_CAB_GUN_P2_START]  = {S_CH_START,      "chihiro.bind.gun.p2.start", IM_START, .player = 1},
    [IM_CAB_GUN_P2_FIRE]   = {S_CH_GUN_FIRE,   "chihiro.bind.gun.p2.fire", IM_RT, .player = 1},
    [IM_CAB_GUN_P2_RELOAD] = {S_CH_GUN_RELOAD, "chihiro.bind.gun.p2.reload", IM_LT, .player = 1},
    [IM_CAB_GUN_P2_BUTTON] = {S_CH_GUN_BUTTON, "chihiro.bind.gun.p2.button", IM_A, .player = 1},
    [IM_CAB_GUN_P2_PEDAL]  = {S_CH_PEDAL,      "chihiro.bind.gun.p2.pedal", IM_B, .player = 1},
    [IM_CAB_GUN_SHOT_SELECTOR] = {S_CH_GUN_SHOT_SELECTOR, "chihiro.bind.gun.shot_selector", IM_B},
    [IM_CAB_GUN_P2_SHOT_SELECTOR] = {S_CH_GUN_SHOT_SELECTOR, "chihiro.bind.gun.p2.shot_selector", IM_B, .player = 1},
};

ImCabinet im_cabinet_of(const char *key)
{
    if (key && !strncmp(key, "CH-", 3)) {
        key += 3;
    }
    return (ImCabinet)nc_chihiro_cabinet(key);
}

bool im_cabinet_has_guns(ImCabinet cabinet)
{
    return nc_chihiro_cabinet_has_guns((NcChihiroCabinet)cabinet);
}

bool im_cabinet_has_wheel(ImCabinet cabinet)
{
    return !im_cabinet_has_guns(cabinet) && cabinet != IM_CAB_OLLIE_KING && cabinet != IM_CAB_GBOS;
}

/* OutRun 2 has a two-way shift lever and VIEW CHANGE. Crazy Taxi has a
 * D/R lever and JUMP. Ollie King has a deck and LEFT/RIGHT buttons.
 * Gundam has two levers, a pedal and a card reader. */
bool im_cabinet_has(ImCabinet cabinet, int input)
{
    if (input >= IM_CAB_GUN_FIRE) {
        switch (input) {
        case IM_CAB_GUN_P2_PEDAL: return cabinet == IM_CAB_VCOP3;
        case IM_CAB_GUN_SHOT_SELECTOR:
        case IM_CAB_GUN_P2_SHOT_SELECTOR: return cabinet == IM_CAB_GHOST_SQUAD;
        default: return im_cabinet_has_guns(cabinet);
        }
    }
    if (cabinet == IM_CAB_OLLIE_KING) {
        return input != IM_CAB_ACCEL && input != IM_CAB_BRAKE && input != IM_CAB_CARD;
    }
    if (cabinet == IM_CAB_GBOS) {
        return input != IM_CAB_INTRUDE;
    }
    if (!im_cabinet_has_wheel(cabinet)) {
        return input == IM_CAB_START || input == IM_CAB_COIN || input == IM_CAB_TEST || input == IM_CAB_SERVICE ||
               (cabinet == IM_CAB_VCOP3 && input == IM_CAB_VIEW) ||
               (cabinet == IM_CAB_GHOST_SQUAD && input == IM_CAB_CARD);
    }
    return cabinet == IM_CAB_MAXIMUM_TUNE || (input != IM_CAB_INTRUDE && input != IM_CAB_CARD);
}

enum UiStr im_cabinet_label(ImCabinet cabinet, int input)
{
    if (cabinet == IM_CAB_VCOP3) {
        if (input == IM_CAB_VIEW) {
            return S_CH_PEDAL;
        }
        if (input == IM_CAB_GUN_BUTTON || input == IM_CAB_GUN_P2_BUTTON) {
            return S_CH_GUN_CHANGE;
        }
    }
    if (cabinet == IM_CAB_GHOST_SQUAD && (input == IM_CAB_GUN_BUTTON || input == IM_CAB_GUN_P2_BUTTON)) {
        return S_CH_GUN_ACTION;
    }
    if (cabinet == IM_CAB_CRAZY_TAXI) {
        switch (input) {
        case IM_CAB_SHIFT_UP: return S_CH_DRIVE_GEAR;
        case IM_CAB_SHIFT_DOWN: return S_CH_REVERSE_GEAR;
        case IM_CAB_VIEW: return S_CH_JUMP;
        default: break;
        }
    }
    if (cabinet == IM_CAB_OLLIE_KING) {
        switch (input) {
        case IM_CAB_LEFT: return S_CH_BOARD_LEFT;
        case IM_CAB_RIGHT: return S_CH_BOARD_RIGHT;
        case IM_CAB_SHIFT_UP: return S_CH_BOARD_FRONT;
        case IM_CAB_SHIFT_DOWN: return S_CH_BOARD_REAR;
        case IM_CAB_VIEW: return S_CH_LEFT_BUTTON;
        case IM_CAB_INTRUDE: return S_CH_RIGHT_BUTTON;
        default: break;
        }
    }
    if (cabinet == IM_CAB_GBOS) {
        switch (input) {
        case IM_CAB_LEFT: return S_CH_LEVER_LEFT;
        case IM_CAB_RIGHT: return S_CH_LEVER_RIGHT;
        case IM_CAB_BRAKE: return S_CH_LEFT_TRIGGER;
        case IM_CAB_ACCEL: return S_CH_RIGHT_TRIGGER;
        case IM_CAB_SHIFT_DOWN: return S_CH_LEFT_LEVER_BUTTON;
        case IM_CAB_SHIFT_UP: return S_CH_RIGHT_LEVER_BUTTON;
        case IM_CAB_VIEW: return S_CH_PEDAL;
        default: break;
        }
    }
    return im_cabinet_controls[input].label;
}

int im_cabinet_wheel_default(ImCabinet cabinet, int input)
{
    /* OutRun 2 and Crazy Taxi have no intrude button; START goes on it. */
    if (cabinet != IM_CAB_MAXIMUM_TUNE && input == IM_CAB_START) {
        return im_cabinet_controls[IM_CAB_INTRUDE].wheel_default;
    }
    return im_cabinet_has(cabinet, input) ? im_cabinet_controls[input].wheel_default : 0;
}

bool im_cabinet_has_gears(ImCabinet cabinet)
{
    return cabinet == IM_CAB_MAXIMUM_TUNE;
}

const ImCabinetAxis im_cabinet_axes[IM_CAB_WHEEL_AXES] = {
    [IM_CAB_WHEEL_STEER] = {S_CH_STEER, "chihiro.wheel.steer", 0},
    [IM_CAB_WHEEL_ACCEL] = {S_CH_ACCEL, "chihiro.wheel.gas", 2, "chihiro.wheel.gas.invert", S_CH_ACCEL_INVERT},
    [IM_CAB_WHEEL_BRAKE] = {S_CH_BRAKE, "chihiro.wheel.brake", 5, "chihiro.wheel.brake.invert", S_CH_BRAKE_INVERT},
};

SDL_JoystickID im_cabinet_find_wheel(const char *name)
{
    if (name && !strcmp(name, "off")) {
        return 0;
    }
    const bool automatic = !name || !strcmp(name, "auto");
    SDL_JoystickID wheel = 0;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int pass = 0; ids && !wheel && pass < (automatic ? 3 : 2); pass++) {
        for (int i = 0; i < count && !wheel; i++) {
            const char *device = SDL_GetJoystickNameForID(ids[i]);
            if (!device) {
                continue;
            }
            bool match;
            if (automatic) {
                match = pass == 0 ? strstr(device, "R3") != NULL
                      : pass == 1 ? SDL_GetJoystickTypeForID(ids[i]) == SDL_JOYSTICK_TYPE_WHEEL
                                  : strstr(device, "Wheel") != NULL;
            } else {
                match = pass == 0 ? !strcmp(device, name) : strstr(device, name) != NULL;
            }
            if (match) {
                wheel = ids[i];
            }
        }
    }
    SDL_free(ids);
    return wheel;
}

SDL_Joystick *im_cabinet_open_wheel(const char *name)
{
    const SDL_JoystickID id = im_cabinet_find_wheel(name);
    return id ? SDL_OpenJoystick(id) : NULL;
}

ImPedalDirection im_cabinet_pedal_direction(const char *value)
{
    if (value && !strcmp(value, "0")) {
        return IM_PEDAL_NORMAL;
    }
    return value && !strcmp(value, "1") ? IM_PEDAL_REVERSE : IM_PEDAL_AUTO;
}

uint16_t im_cabinet_pedal_value(int value, int rest, ImPedalDirection direction)
{
    if (direction == IM_PEDAL_NORMAL) {
        return (uint16_t)(value - INT16_MIN);
    }
    if (direction == IM_PEDAL_REVERSE) {
        return (uint16_t)(INT16_MAX - value);
    }
    /* In automatic mode the hardware position at startup is the released end. */
    const int full = rest < 0 ? INT16_MAX : INT16_MIN;
    const double travel = (double)(value - rest) / (full - rest);
    return (uint16_t)(travel <= 0 ? 0 : travel >= 1 ? UINT16_MAX : travel * UINT16_MAX);
}

static void gear_binding_key(int input, char *out, size_t n)
{
    snprintf(out, n, "chihiro.bind.gear%d", input - IM_CAB_GEAR(0));
}

static int cabinet_slot(ImCabinet cabinet, int input)
{
    return cabinet == IM_CAB_GHOST_SQUAD && input == IM_CAB_CARD ? IM_X : im_cabinet_controls[input].slot;
}

static void cabinet_binding(const Config *global, const Config *game, ImCabinet cabinet, int input, SDL_Keycode *key,
                            int *pad)
{
    if (IM_CAB_IS_GEAR(input)) {
        char name[32];
        gear_binding_key(input, name, sizeof(name));
        *key = SDLK_UNKNOWN;
        *pad = 0;
        parse_value(cfg_get(game, name), key, pad);
        return;
    }
    const ImCabinetControl *control = &im_cabinet_controls[input];
    const int slot = cabinet_slot(cabinet, input);
    const Config *legacy = cfg_bool(game, "map.custom", false) ? game : global;
    if (cabinet == IM_CAB_VCOP3 || cabinet == IM_CAB_GHOST_SQUAD || (input >= IM_CAB_GUN_FIRE && control->player == 0)) {
        *key = control->player == 0 ? k_kb_def[slot] : SDLK_UNKNOWN;
        *pad = k_pad_def[slot];
        if (control->key) {
            *key = control->key;
        }
    } else if (input == IM_CAB_CARD) {
        *key = control->key;
        *pad = 0;                  /* the Xbox A slot previously had no cabinet function */
    } else {
        parse(legacy, control->player, slot, key, pad);
        char name[48];
        map_key(control->player, slot, name, sizeof(name));
        if (control->key && !cfg_get(legacy, name)) {
            *key = control->key;
        }
    }
    parse_value(cfg_get(game, control->binding), key, pad);
}

void im_cabinet_binding_name(const Config *global, const Config *game, ImCabinet cabinet, int input, char *out, size_t n)
{
    SDL_Keycode key;
    int pad;
    cabinet_binding(global, game, cabinet, input, &key, &pad);
    binding_name(key, pad, out, n);
}

void im_cabinet_bind(Config *game, const Config *global, ImCabinet cabinet, int input, SDL_Keycode key, int button,
                     int signed_axis)
{
    SDL_Keycode current_key;
    int current_pad;
    cabinet_binding(global, game, cabinet, input, &current_key, &current_pad);
    if (key) {
        current_key = key;
    } else if (button >= 0) {
        current_pad = B(button);
    } else if (signed_axis) {
        current_pad = AX(abs(signed_axis) - 1, signed_axis < 0);
    } else {
        current_key = SDLK_UNKNOWN;
        current_pad = 0;
    }
    if (IM_CAB_IS_GEAR(input)) {
        char name[32];
        gear_binding_key(input, name, sizeof(name));
        if (current_key || current_pad) {
            store_value(game, name, current_key, current_pad);
        } else {
            cfg_unset(game, name);
        }
        return;
    }
    store_value(game, im_cabinet_controls[input].binding, current_key, current_pad);
}

/* ------------------------------------------------------------ shared by a cabinet */

bool im_cabinet_shared_key(const char *key)
{
    static const char *const exact[] = {"chihiro.wheel", "chihiro.shifter", "chihiro.ffb", "chihiro.steer.invert",
                                        "deadzone", "stick.antidz", "stick.range", "stick.linvert",
                                        "trigger.deadzone", "trigger.full"};
    static const char *const prefix[] = {"chihiro.bind.", "chihiro.wheel.", "chihiro.ffb."};
    for (size_t i = 0; i < SDL_arraysize(exact); i++) {
        if (!strcmp(key, exact[i])) {
            return true;
        }
    }
    for (size_t i = 0; i < SDL_arraysize(prefix); i++) {
        if (!strncmp(key, prefix[i], strlen(prefix[i]))) {
            return true;
        }
    }
    return false;
}

void im_cabinet_path(ImCabinet cabinet, char *out, size_t n)
{
    static const char *const names[] = {
        [IM_CAB_MAXIMUM_TUNE] = "MAXIMUM_TUNE", [IM_CAB_OUTRUN] = "OUTRUN", [IM_CAB_CRAZY_TAXI] = "CRAZY_TAXI",
        [IM_CAB_HOTD3] = "HOTD3", [IM_CAB_VCOP3] = "VCOP3", [IM_CAB_GHOST_SQUAD] = "GHOST_SQUAD",
        [IM_CAB_OLLIE_KING] = "OLLIE_KING", [IM_CAB_GBOS] = "GBOS",
    };
    const char *name = (unsigned)cabinet < SDL_arraysize(names) && names[cabinet] ? names[cabinet] : "OTHER";
    snprintf(out, n, "%sgames/CH-CAB-%s.ini", cfg_data_dir(), name);
}

bool im_cabinet_own_controls(const Config *game)
{
    const char *v = cfg_get(game, "chihiro.controls");
    return v && !strcmp(v, "game");
}

void im_cabinet_overlay(Config *game, ImCabinet cabinet)
{
    char path[1100];
    im_cabinet_path(cabinet, path, sizeof(path));
    static Config shared;
    cfg_load(&shared, path);
    for (int i = 0; i < shared.n; i++) {
        if (im_cabinet_shared_key(shared.key[i]) && !cfg_get(game, shared.key[i])) {
            cfg_set(game, shared.key[i], shared.flag[i] ? "1" : shared.val[i]);
        }
    }
}

typedef struct {
    char path[64][1100];
    int n;
} GameFiles;

static SDL_EnumerationResult SDLCALL game_file(void *userdata, const char *dir, const char *name)
{
    GameFiles *f = userdata;
    const size_t n = strlen(name);
    if (f->n < (int)SDL_arraysize(f->path) && n > 4 && !strncmp(name, "CH-", 3) &&
        !SDL_strcasecmp(name + n - 4, ".ini") && nc_chihiro_game_title(name + 3)) {
        snprintf(f->path[f->n++], sizeof(f->path[0]), "%s%s", dir, name);
    }
    return SDL_ENUM_CONTINUE;
}

void im_cabinet_migrate(void)
{
    char games[1100];
    snprintf(games, sizeof(games), "%sgames", cfg_data_dir());
    static GameFiles files;
    files.n = 0;
    SDL_EnumerateDirectory(games, game_file, &files);
    static Config game;
    for (int cab = IM_CAB_MAXIMUM_TUNE; cab <= IM_CAB_GBOS; cab++) {
        char shared_path[1100];
        im_cabinet_path((ImCabinet)cab, shared_path, sizeof(shared_path));
        if (SDL_GetPathInfo(shared_path, NULL)) {
            continue;                   /* this cabinet's are shared already */
        }
        /* its games with controls of their own, the one set last first */
        int newest = -1;
        SDL_Time newest_at = 0;
        bool has[64] = {false};
        for (int i = 0; i < files.n; i++) {
            const char *base = strrchr(files.path[i], '/');
            const char *base2 = strrchr(files.path[i], '\\');
            base = base2 > base ? base2 : base;
            if (im_cabinet_of(base ? base + 1 : files.path[i]) != (ImCabinet)cab) {
                continue;
            }
            cfg_load(&game, files.path[i]);
            if (im_cabinet_own_controls(&game)) {
                continue;
            }
            for (int k = 0; k < game.n && !has[i]; k++) {
                has[i] = im_cabinet_shared_key(game.key[k]);
            }
            SDL_PathInfo info;
            if (has[i] && SDL_GetPathInfo(files.path[i], &info) && (newest < 0 || info.modify_time > newest_at)) {
                newest = i;
                newest_at = info.modify_time;
            }
        }
        if (newest < 0) {
            continue;
        }
        char backup[1200];
        snprintf(backup, sizeof(backup), "%s/backup-controls", games);
        SDL_CreateDirectory(backup);
        static Config shared;
        memset(&shared, 0, sizeof(shared));
        snprintf(shared.path, sizeof(shared.path), "%s", shared_path);
        cfg_load(&game, files.path[newest]);
        for (int k = 0; k < game.n; k++) {
            if (im_cabinet_shared_key(game.key[k])) {
                cfg_set(&shared, game.key[k], game.flag[k] ? "1" : game.val[k]);
            }
        }
        if (!cfg_save(&shared)) {
            continue;                   /* the games keep theirs */
        }
        for (int i = 0; i < files.n; i++) {
            if (!has[i]) {
                continue;
            }
            const char *name = strrchr(files.path[i], '/');
            const char *name2 = strrchr(files.path[i], '\\');
            name = name2 > name ? name2 : name;
            char copy[1400];
            snprintf(copy, sizeof(copy), "%s/%s", backup, name ? name + 1 : files.path[i]);
            if (!SDL_GetPathInfo(copy, NULL) && !SDL_CopyFile(files.path[i], copy)) {
                continue;               /* no copy, no change */
            }
            cfg_load(&game, files.path[i]);
            for (int k = game.n - 1; k >= 0; k--) {
                char key[sizeof(game.key[0])];
                snprintf(key, sizeof(key), "%s", game.key[k]);
                if (im_cabinet_shared_key(key)) {
                    cfg_unset(&game, key);
                }
            }
            if (game.n) {
                cfg_save(&game);
            } else {
                remove(files.path[i]);
            }
        }
    }
}

void im_cabinet_reset(Config *game)
{
    for (int i = 0; i < IM_CAB_INPUTS; i++) {
        cfg_unset(game, im_cabinet_controls[i].binding);
    }
    for (int gear = 1; gear <= 6; gear++) {
        char name[32];
        gear_binding_key(IM_CAB_GEAR(gear), name, sizeof(name));
        cfg_unset(game, name);
    }
}

void im_resolve_cabinet(ImMap *m, const Config *global, const Config *game, ImCabinet cabinet)
{
    im_resolve(m, global, game);
    const bool guns = im_cabinet_has_guns(cabinet);
    const int count = guns ? IM_CAB_INPUTS : IM_CAB_GUN_FIRE;
    for (int i = 0; i < count; i++) {
        if (guns && !im_cabinet_has(cabinet, i)) {
            continue;
        }
        const ImCabinetControl *control = &im_cabinet_controls[i];
        const int p = control->player, slot = cabinet_slot(cabinet, i);
        cabinet_binding(global, game, cabinet, i, &m->key[p][slot], &m->pad[p][slot]);
    }
    for (int gear = 1; gear <= 6; gear++) {
        cabinet_binding(global, game, cabinet, IM_CAB_GEAR(gear), &m->gear_key[gear - 1], &m->gear_pad[gear - 1]);
    }
    /* Steering is a single horizontal axis; Ollie King's stick also tips
     * the deck forward and back, Gundam's moves a lever four ways. */
    if (!guns && cabinet != IM_CAB_OLLIE_KING && cabinet != IM_CAB_GBOS) {
        for (int slot = IM_LUP; slot <= IM_LDOWN; slot++) {
            m->key[0][slot] = SDLK_UNKNOWN;
            m->pad[0][slot] = 0;
        }
    }
    const Config *invert = cfg_get(game, "chihiro.steer.invert") ? game : global;
    if (guns) {
        m->mouse_stick = 0;     /* the gun uses the cursor's absolute position */
    } else {
        m->linvert = cfg_bool(invert, "chihiro.steer.invert", (m->linvert & 1) != 0) ? 1 : 0;
    }
}

static int device_of(const Config *c, int player)
{
    char k[16];
    snprintf(k, sizeof(k), "pad.p%d", player + 1);
    const char *v = cfg_get(c, k);
    if (!v || !strcmp(v, "auto")) {
        return 0;
    }
    if (!strcmp(v, "none")) {
        return -2;
    }
    if (!strcmp(v, "keyboard")) {
        return -1;
    }
    return !strncmp(v, "pad", 3) ? atoi(v + 3) : 0;
}

void im_device_name(const Config *c, int player, char *out, size_t n)
{
    const int d = device_of(c, player);
    if (d == -2) {
        snprintf(out, n, "%s", T(S_NONE));
    } else if (d == -1) {
        snprintf(out, n, "%s", T(S_KEYBOARD));
    } else if (d == 0) {
        snprintf(out, n, "%s", T(S_AUTO));
    } else {
        int cnt = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&cnt);
        const char *nm = ids && d <= cnt ? SDL_GetGamepadNameForID(ids[d - 1]) : NULL;
        snprintf(out, n, "%d: %s", d, nm ? nm : "-");
        SDL_free(ids);
    }
}

void im_cycle_device(Config *c, int player, int delta)
{
    int cnt = 0;
    SDL_free(SDL_GetGamepads(&cnt));
    /* auto, keyboard, pad1..padN, none */
    const int slots = cnt + 3;
    const int d = device_of(c, player);
    int pos = d == 0 ? 0 : d == -1 ? 1 : d == -2 ? slots - 1 : 1 + d;
    pos = (pos + delta + slots) % slots;
    char k[16], v[16];
    snprintf(k, sizeof(k), "pad.p%d", player + 1);
    if (pos == 0) {
        snprintf(v, sizeof(v), "auto");
    } else if (pos == 1) {
        snprintf(v, sizeof(v), "keyboard");
    } else if (pos == slots - 1) {
        snprintf(v, sizeof(v), "none");
    } else {
        snprintf(v, sizeof(v), "pad%d", pos - 1);
    }
    cfg_set(c, k, v);
}

void im_hotkey_name(const Config *c, int h, char *out, size_t n)
{
    char k[24];
    snprintf(k, sizeof(k), "hk.%s", k_hk_name[h]);
    const char *v = cfg_get(c, k);
    snprintf(out, n, "%s", v && *v ? v : SDL_GetKeyName(k_hk_def[h]));
}

void im_set_hotkey(Config *c, int h, SDL_Keycode key, SDL_Keymod mod)
{
    char k[24], v[96];
    snprintf(k, sizeof(k), "hk.%s", k_hk_name[h]);
    snprintf(v, sizeof(v), "%s%s%s%s", (mod & SDL_KMOD_CTRL) ? "Ctrl+" : "", (mod & SDL_KMOD_ALT) ? "Alt+" : "",
             (mod & SDL_KMOD_SHIFT) ? "Shift+" : "", SDL_GetKeyName(key));
    cfg_set(c, k, v);
}

/* "Ctrl+Alt+Shift+F5": the key, and the modifiers (1 Ctrl, 2 Alt, 4 Shift) */
static SDL_Keycode hotkey_parse(const char *v, uint8_t *mod)
{
    static const struct { const char *p; uint8_t bit; } k_mods[] = {{"Ctrl+", 1}, {"Alt+", 2}, {"Shift+", 4}};
    *mod = 0;
    for (bool more = true; more;) {
        more = false;
        for (unsigned i = 0; i < 3; i++) {
            const size_t n = strlen(k_mods[i].p);
            if (!SDL_strncasecmp(v, k_mods[i].p, n) && v[n]) {
                *mod |= k_mods[i].bit;
                v += n;
                more = true;
            }
        }
    }
    return SDL_GetKeyFromName(v);
}

/* the controller's choices for a shortcut */
static const struct { const char *v, *label; int code; } k_hkp[] = {
    {"none", NULL, IM_HKP_NONE},
    {"guide", "Guide", IM_HKP_GUIDE},
    {"touchpad", "Touchpad", IM_HKP_TOUCHPAD},
    {"share", "Share", IM_HKP_SHARE},
    {"guide+a", "Guide + A", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_SOUTH},
    {"guide+b", "Guide + B", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_EAST},
    {"guide+x", "Guide + X", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_WEST},
    {"guide+y", "Guide + Y", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_NORTH},
    {"guide+lb", "Guide + LB", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"guide+rb", "Guide + RB", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"guide+back", "Guide + Back", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_BACK},
    {"guide+start", "Guide + Start", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_START},
    {"guide+ls", "Guide + LS", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"guide+rs", "Guide + RS", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"guide+up", "Guide + D-pad up", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"guide+down", "Guide + D-pad down", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"guide+left", "Guide + D-pad left", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"guide+right", "Guide + D-pad right", IM_HKP_WITH + SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"back+a", "Back + A", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_SOUTH},
    {"back+b", "Back + B", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_EAST},
    {"back+x", "Back + X", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_WEST},
    {"back+y", "Back + Y", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_NORTH},
    {"back+lb", "Back + LB", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"back+rb", "Back + RB", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"back+ls", "Back + LS", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"back+rs", "Back + RS", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"back+up", "Back + D-pad up", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"back+down", "Back + D-pad down", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"back+left", "Back + D-pad left", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"back+right", "Back + D-pad right", IM_HKP_BACK_WITH + SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
};
/* the menu keeps the Guide button's tap (it always opened it), a
 * screenshot the Share button's; the rest none until set */
static const char *const k_hkp_def[IM_HOTKEYS] = {"guide", "none", "none", "none", "none", "none", "share", "none"};

int im_hkpad_count(void)
{
    return (int)(sizeof(k_hkp) / sizeof(k_hkp[0]));
}

const char *im_hkpad_value(int i)
{
    return k_hkp[i].v;
}

const char *im_hkpad_label(int i)
{
    return k_hkp[i].label ? k_hkp[i].label : T(S_NONE);
}

const char *im_hkpad_default(int h)
{
    return k_hkp_def[h];
}

static int hkpad_code(const char *v)
{
    for (int i = 0; v && i < im_hkpad_count(); i++) {
        if (!SDL_strcasecmp(v, k_hkp[i].v)) {
            return k_hkp[i].code;
        }
    }
    return IM_HKP_NONE;
}

/* a stick's inverted axes (stick.linvert, stick.rinvert: off, y, x, xy),
 * the game's over the global one: 1 X, 2 Y */
static uint8_t invert_bits(const Config *game, const Config *global, const char *key)
{
    const char *v = game && cfg_get(game, key) ? cfg_get(game, key) : cfg_get(global, key);
    if (!v) {
        return 0;
    }
    return (strchr(v, 'x') ? 1 : 0) | (strchr(v, 'y') ? 2 : 0);
}

void im_resolve(ImMap *m, const Config *global, const Config *game)
{
    memset(m, 0, sizeof(*m));
    const bool custom = game && cfg_bool(game, "map.custom", false);
    for (int p = 0; p < 4; p++) {
        m->device[p] = device_of(global, p);
        for (int i = 0; i < IM_INPUTS; i++) {
            parse(custom ? game : global, p, i, &m->key[p][i], &m->pad[p][i]);
        }
    }
    for (int h = 0; h < IM_HOTKEYS; h++) {
        char k[24];
        snprintf(k, sizeof(k), "hk.%s", k_hk_name[h]);
        const char *v = cfg_get(global, k);
        m->hk_mod[h] = 0;
        m->hotkey[h] = v && *v ? hotkey_parse(v, &m->hk_mod[h]) : k_hk_def[h];
        snprintf(k, sizeof(k), "hkpad.%s", k_hk_name[h]);
        const char *pv = cfg_get(global, k);
        m->hk_pad[h] = hkpad_code(pv ? pv : k_hkp_def[h]);
    }
    const Config *dz = game && cfg_get(game, "deadzone") ? game : global;
    m->deadzone = cfg_int(dz, "deadzone", 10) / 100.0f;
    const Config *ad = game && cfg_get(game, "stick.antidz") ? game : global;
    m->stick_antidz = cfg_int(ad, "stick.antidz", 0) / 100.0f;
    const Config *sr = game && cfg_get(game, "stick.range") ? game : global;
    m->stick_range = cfg_int(sr, "stick.range", 100) / 100.0f;
    const Config *ss = game && cfg_get(game, "stick.shape") ? game : global;
    const char *shape = cfg_get(ss, "stick.shape");
    m->stick_round = shape && !strcmp(shape, "round");
    m->linvert = invert_bits(game, global, "stick.linvert");
    m->rinvert = invert_bits(game, global, "stick.rinvert");
    const Config *td = game && cfg_get(game, "trigger.deadzone") ? game : global;
    m->trigger_dz = cfg_int(td, "trigger.deadzone", 10) / 100.0f;
    const Config *tf = game && cfg_get(game, "trigger.full") ? game : global;
    m->trigger_full = cfg_int(tf, "trigger.full", 100) / 100.0f;
    m->rumble = cfg_bool(global, "rumble", true);
    m->dc_pause = cfg_bool(global, "pad.dcpause", true);
    im_set_face(global);
    const Config *ms = game && cfg_get(game, "mouse.stick") ? game : global;
    const char *stick = cfg_get(ms, "mouse.stick");
    m->mouse_stick = !stick ? 0 : !strcmp(stick, "left") ? 1 : !strcmp(stick, "right") ? 2 : 0;
    const Config *mv = game && cfg_get(game, "mouse.sens") ? game : global;
    m->mouse_sens = cfg_int(mv, "mouse.sens", 100) / 100.0f;
}

static bool g_face_swap;

void im_set_face(const Config *global)
{
    const char *v = cfg_get(global, "pad.face");
    g_face_swap = v && !strcmp(v, "nintendo");
}

int im_face(int b)
{
    if (!g_face_swap) {
        return b;
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return SDL_GAMEPAD_BUTTON_EAST;
    case SDL_GAMEPAD_BUTTON_EAST: return SDL_GAMEPAD_BUTTON_SOUTH;
    case SDL_GAMEPAD_BUTTON_WEST: return SDL_GAMEPAD_BUTTON_NORTH;
    case SDL_GAMEPAD_BUTTON_NORTH: return SDL_GAMEPAD_BUTTON_WEST;
    default: return b;
    }
}

static float pad_value(SDL_Gamepad *g, int pad)
{
    if (!g || !pad) {
        return 0;
    }
    if (pad < 1000) {
        return SDL_GetGamepadButton(g, (SDL_GamepadButton)im_face(pad - 1)) ? 1.0f : 0.0f;
    }
    const float v = SDL_GetGamepadAxis(g, (SDL_GamepadAxis)((pad - 1000) / 2)) / 32767.0f;
    return (pad & 1) ? (v < 0 ? -v : 0) : (v > 0 ? v : 0);
}

/* An original Xbox pad (the Duke, the Controller S) on Linux's xpad driver
 * reports black and white as BTN_C and BTN_Z, which SDL's gamepad mapping
 * leaves out; SDL numbers the joystick's buttons in evdev code order (A 0,
 * B 1, C 2, X 3, Y 4, Z 5), so they are its raw buttons 2 and 5. Read as
 * well as the mapped ones, on those pads only (#286). */
static bool duke_bw(SDL_Gamepad *g, bool black)
{
#if defined(__linux__) && !defined(__ANDROID__)
    if (!g || SDL_GetGamepadVendor(g) != 0x045e) {
        return false;
    }
    const Uint16 pr = SDL_GetGamepadProduct(g);
    if (pr != 0x0202 && pr != 0x0285 && pr != 0x0287 && pr != 0x0289) {
        return false;
    }
    SDL_Joystick *j = SDL_GetGamepadJoystick(g);
    return j && SDL_GetNumJoystickButtons(j) >= 6 && SDL_GetJoystickButton(j, black ? 2 : 5);
#else
    (void)g;
    (void)black;
    return false;
#endif
}

/* A stick as the Duke gave it. Today's sticks move in a circle: pushed fully
 * diagonal they read about 0.7 on each axis, where the Duke's read nearly
 * full on both, and its games were tuned to that (Tony Hawk's Pro Skater
 * 2x's tricks, a direction and a button, took a diagonal for a straight
 * one, or none). So the dead zone is a circle around the centre, not a band
 * along each axis (that cut diagonals further), and the circle is stretched
 * onto the square: full deflection is full on both axes at any angle (round:
 * kept a circle). The range scales the result, for a stick that doesn't
 * reach its edge (above 100%) or games too quick to it (below). Keys
 * already give the square's corners and stay as they are. */
void im_stick(float x, float y, float dz, float antidz, float range, bool round, float *ox, float *oy)
{
    const float r = sqrtf(x * x + y * y);
    *ox = *oy = 0;
    if (r <= dz || r <= 0) {
        return;
    }
    float len = (r - dz) / (1 - dz);
    len = len > 1 ? 1 : len;
    /* the anti dead zone: past its own dead zone the stick starts at antidz,
     * not at 0, so a game's dead zone of that size is crossed at once (many
     * Xbox games ignore the first quarter or more of the travel themselves,
     * made for the Duke's loose sticks) */
    len = (antidz + len * (1 - antidz)) * range;
    const float ux = x / r, uy = y / r;
    const float m = round ? 1 : fabsf(ux) > fabsf(uy) ? fabsf(ux) : fabsf(uy);
    const float sx = ux / m * len, sy = uy / m * len;
    *ox = sx > 1 ? 1 : sx < -1 ? -1 : sx;
    *oy = sy > 1 ? 1 : sy < -1 ? -1 : sy;
}

/* A worn trigger that stops short of its end still reaches 255 (full), and
 * the travel past the dead zone is spread over the whole range, not cut off
 * (the old fixed 10% jumped from 0 to 26). Keys give 1, a full press. */
float im_trigger(float a, float dz, float full)
{
    if (a <= dz) {
        return 0;
    }
    if (full <= dz || a >= full) {
        return 1;
    }
    return (a - dz) / (full - dz);
}

static void stick(const ImMap *m, float xpos, float xneg, float ypos, float yneg, uint8_t inv, int16_t *ox,
                  int16_t *oy)
{
    float x, y;
    im_stick(xpos - xneg, ypos - yneg, m->deadzone, m->stick_antidz, m->stick_range, m->stick_round, &x, &y);
    *ox = (int16_t)((inv & 1 ? -x : x) * 32767);
    *oy = (int16_t)((inv & 2 ? -y : y) * 32767);
}

/* The mouse (im_mouse_move, im_mouse_buttons): the moves since the last
 * read, and the buttons down; the window's thread only. */
static struct {
    float dx, dy;                   /* moved since the last read */
    float sx, sy;                   /* the speed, smoothed (pixels a second) */
    uint32_t buttons;
    bool held;
    uint64_t last_ns;
} g_mouse;

void im_mouse_move(float dx, float dy)
{
    if (g_mouse.held) {
        g_mouse.dx += dx;
        g_mouse.dy += dy;
    }
}

void im_mouse_buttons(uint32_t mask, bool held)
{
    g_mouse.held = held;
    g_mouse.buttons = held ? mask : 0;
    if (!held) {
        g_mouse.dx = g_mouse.dy = g_mouse.sx = g_mouse.sy = 0;
    }
}

/* The mouse as a stick (#255). A stick tells a game where it is, a mouse
 * how far it moved: the moves since the last read over the time since are
 * its speed, smoothed over ~30 ms (reads come at the window's pace, the
 * moves in bursts), and the stick is pushed in proportion, full at 2000
 * pixels a second at 100% (a brisk turn), back at the centre as it stops.
 * The anti dead zone and the range then apply as to a stick: games turn
 * the stick with dead zones and curves of their own, which the anti dead
 * zone crosses. */
#define MOUSE_FULL_PPS 2000.0f
#define MOUSE_TAU_S 0.03f

static bool mouse_stick(const ImMap *m, float *ox, float *oy)
{
    const uint64_t now = SDL_GetTicksNS();
    float dt = g_mouse.last_ns ? (float)((now - g_mouse.last_ns) / 1e9) : 0.016f;
    g_mouse.last_ns = now;
    dt = dt < 0.001f ? 0.001f : dt > 0.1f ? 0.1f : dt;
    const float k = 1.0f - expf(-dt / MOUSE_TAU_S);
    g_mouse.sx += (g_mouse.dx / dt - g_mouse.sx) * k;
    g_mouse.sy += (g_mouse.dy / dt - g_mouse.sy) * k;
    g_mouse.dx = g_mouse.dy = 0;
    const float full = MOUSE_FULL_PPS / (m->mouse_sens > 0.05f ? m->mouse_sens : 0.05f);
    float x = g_mouse.sx / full, y = -g_mouse.sy / full;   /* the screen's down, the stick's up */
    const float r = sqrtf(x * x + y * y);
    if (r < 0.01f) {
        return false;
    }
    if (r > 1) {
        x /= r;
        y /= r;
    }
    im_stick(x, y, 0, m->stick_antidz, m->stick_range, m->stick_round, ox, oy);
    return true;
}

int im_cabinet_gear_held(const ImMap *m, const bool *keys, SDL_Gamepad *pad)
{
    for (int gear = 1; gear <= 6; gear++) {
        const SDL_Keycode k = m->gear_key[gear - 1];
        bool held = false;
        if (k & IM_KEY_MOUSE) {
            held = keys && (g_mouse.buttons & SDL_BUTTON_MASK(k & 7u));
        } else if (keys && k) {
            held = keys[SDL_GetScancodeFromKey(k, NULL)];
        }
        if (held || pad_value(pad, m->gear_pad[gear - 1]) >= 0.5f) {
            return gear;
        }
    }
    return 0;
}

void im_read(const ImMap *m, int p, const bool *keys, SDL_Gamepad *pad, ImPad *out)
{
    im_read_mouse(m, p, keys, pad, false, out);
}

void im_read_mouse(const ImMap *m, int p, const bool *keys, SDL_Gamepad *pad, bool mouse, ImPad *out)
{
    float v[IM_INPUTS];
    for (int i = 0; i < IM_INPUTS; i++) {
        const SDL_Keycode k = m->key[p][i];
        float kv = 0;
        if (k & IM_KEY_MOUSE) {
            kv = mouse && (g_mouse.buttons & SDL_BUTTON_MASK(k & 7u)) ? 1.0f : 0.0f;
        } else if (keys && k) {
            const SDL_Scancode sc = SDL_GetScancodeFromKey(k, NULL);
            kv = keys[sc] ? 1.0f : 0.0f;
        }
        float pv = pad_value(pad, m->pad[p][i]);
        if ((i == IM_BLACK || i == IM_WHITE) && pv < 1 && duke_bw(pad, i == IM_BLACK)) {
            pv = 1;
        }
        v[i] = kv > pv ? kv : pv;
    }
    memset(out, 0, sizeof(*out));
    static const int k_bits[] = {IM_DUP, IM_DDOWN, IM_DLEFT, IM_DRIGHT, IM_START, IM_BACK, IM_LS, IM_RS};
    for (int b = 0; b < 8; b++) {
        if (v[k_bits[b]] > 0.5f) {
            out->buttons |= (uint16_t)(1u << b);
        }
    }
    for (int i = 0; i < 8; i++) {
        float a = v[IM_A + i];
        if (IM_A + i == IM_LT || IM_A + i == IM_RT) {
            a = im_trigger(a, m->trigger_dz, m->trigger_full);
            out->analog[i] = (uint8_t)(a >= 1 ? 255 : a * 255);
            continue;
        }
        out->analog[i] = (uint8_t)(a >= 1 ? 255 : a <= 0.1f ? 0 : a * 255);
    }
    stick(m, v[IM_LRIGHT], v[IM_LLEFT], v[IM_LUP], v[IM_LDOWN], m->linvert, &out->lx, &out->ly);
    stick(m, v[IM_RRIGHT], v[IM_RLEFT], v[IM_RUP], v[IM_RDOWN], m->rinvert, &out->rx, &out->ry);
    float mx, my;
    if (mouse && m->mouse_stick && mouse_stick(m, &mx, &my)) {
        /* the mouse moving: its stick, the axes turned over as the stick's */
        const uint8_t inv = m->mouse_stick == 1 ? m->linvert : m->rinvert;
        int16_t *sx = m->mouse_stick == 1 ? &out->lx : &out->rx, *sy = m->mouse_stick == 1 ? &out->ly : &out->ry;
        *sx = (int16_t)((inv & 1 ? -mx : mx) * 32767);
        *sy = (int16_t)((inv & 2 ? -my : my) * 32767);
    }
}
