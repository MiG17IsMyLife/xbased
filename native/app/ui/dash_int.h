/*
 * xbased front end — the dashboard's pieces (dash*.c): the input, the
 * screen stack, the lists every screen is made of.
 */
#ifndef NATIVE_APP_UI_DASH_INT_H
#define NATIVE_APP_UI_DASH_INT_H

#include "native/app/ui/config.h"
#include "native/app/ui/i18n.h"
#include "native/app/ui/library.h"
#include "native/app/ui/ui.h"
#include "native/core/chihiro_boot.h"

#include <stdbool.h>

typedef struct In {
    bool up, down, left, right, ok, back, x, y, lb, rb, start;
    bool lt, rt;            /* the triggers pulled (Z, C) */
    bool view;              /* the gamepad's View button (V) */
    bool find;              /* F3, Ctrl+F */
    float mx, my, wheel;    /* the mouse, in 720p units */
    bool click, moved, rclick;
    bool any;               /* something was pressed (screensaver, hints) */
    bool pad;               /* the last input came from a gamepad (the hints' glyphs) */
    SDL_Keycode key;        /* the key pressed (remapping), 0 none */
    SDL_Keymod mod;         /* the modifiers held with it */
    int pad_button;         /* the gamepad button pressed, -1 none */
    int mouse_button;       /* the mouse button pressed (SDL_BUTTON_*), 0 none (remapping) */
    int pad_axis;           /* an axis pushed past half: 1 + axis, negated for negative; 0 none */
    char text[512];         /* text typed during this frame */
    bool repeat;            /* up/down/left/right came from a held key or stick repeating */
    bool menu;              /* in a game: the menu's own shortcut (Guide, F1), which closes it (#404) */
} In;

enum Screen {
    SCR_MAIN, SCR_GAMES, SCR_GAME, SCR_GAME_SETTINGS, SCR_MODS, SCR_STATES, SCR_SETTINGS, SCR_CONTROLS,
    SCR_REMAP, SCR_MEMORY, SCR_MEMORY_TITLE, SCR_ONLINE, SCR_ABOUT, SCR_INGAME, SCR_INGAME_SLOTS, SCR_STICKS,
    SCR_TRIGGERS, SCR_BROWSE, SCR_FIND, SCR_COVER, SCR_CABINET_TUNING, SCR_CHIHIRO_LINK, SCR_COUNT
};

typedef struct Dash {
    In in;
    enum Screen stack[16];
    int sp;
    int sel[SCR_COUNT], scroll[SCR_COUNT];
    float anim;                 /* the current screen's age, s */
    Config global, game;        /* xbased.ini, the selected game's */
    LibGame *cur;               /* the game the game screens are about */
    char chihiro_cost_names[NC_CHIHIRO_COSTS][32];
    bool chihiro_costs_known;
    int tab;                    /* the settings' tab */
    int player;                 /* the controls' player (0-3) */
    bool editing_game;          /* lists edit the game's file over the global one */
    /* a question (yes/no), its callback; or one with choices (dash_choose) */
    const char *ask;
    void (*on_yes)(struct Dash *);
    const char *choices[3];
    int nchoices;                               /* 0: yes/no */
    void (*on_choice)(struct Dash *, int);      /* the choice, -1 backed out */
    char ask_buf[256];
    char toast[1024];
    double toast_until;
    /* a setting's warning (dash_toast_row): the row it is about, the
     * screen and tab it is on */
    struct { bool on; int top, sp, tab, sel; const char *key; } toast_row;
    char exe[1024];
    bool quit;
    /* remapping: the input being bound */
    int remap_target;
    double remap_since;
    /* text entry */
    char *edit_buf;
    size_t edit_cap;
    const char *edit_key;
    char edit_tmp[256];
    bool typing;                /* a text field takes the letters: they don't move or press */
} Dash;

extern Dash D;

/* screens */
void dash_push(enum Screen s);
void dash_pop(void);
enum Screen dash_top(void);
void dash_toast(const char *msg);
/* A setting's warning, as it is changed (key, its setting's): gone as soon
 * as its row is left, the tab or the screen changes or the setting is
 * changed again (#400: it stayed over the next rows and tabs until its
 * time ran out). */
void dash_toast_row(const char *msg, const char *key);
/* key's setting changed again: its warning, if showing, goes */
void dash_toast_row_done(const char *key);
/* whether a toast is showing (one about a row left goes here) */
bool dash_toast_on(void);
/* An hour and minute as the user reads clocks (Interface, 12-hour clock). */
const char *dash_hm(int hour, int minute);
void dash_ask(const char *question, void (*on_yes)(Dash *));
/* A question with 2 or 3 answers, the first one selected; the question is
 * copied. */
void dash_choose(const char *question, const char *const *choices, int n, void (*on_choice)(Dash *, int));
void dash_save_cfg(void);
/* the gamepad used last (its sticks shown), NULL when none */
SDL_Gamepad *dash_active_pad(void);

/* the lists: a panel of rows, the current screen's selection and scroll */
typedef struct List {
    float x, y, w, h, row_h;
    int count;      /* rows so far this frame */
    int *sel, *scroll;
    int visible;
    bool focused;
    int head[8], nhead;     /* the rows that are headings (list_heading): not selectable */
} List;
void list_begin(List *l, float x, float y, float w, float h, float row_h);
/* A row: its label and value; true when chosen (A, Enter, a click). delta:
 * left/right on it (-1, +1), may be NULL. */
bool list_row(List *l, const char *label, const char *value, int *delta);
/* a greyed row whose value can't be changed; help shown when selected */
void list_row_fixed(List *l, const char *label, const char *value, const char *help);
/* a section's title over the rows after it, a row the selection steps over */
void list_heading(List *l, const char *title);
bool list_row_icon(List *l, UiTex *icon, const char *label, const char *sub, const char *value, int *delta);
void list_end(List *l);
bool list_selected(const List *l);   /* the last row is the selected one */

/* The selected row's help under the list (#336): the option rows give
 * their own (opt_*), a screen's other rows dash_help; when: in a game's
 * menu, when the setting takes effect (said under it). dash_help_draw
 * draws it once the list is done, then forgets it; dash_list_h: the
 * height of a list from y in rows of row_h that ends above it. */
enum { HELP_NOW, HELP_NEXT_START, HELP_ON_RESUME };
void dash_help(const char *text, int when);
void dash_help_draw(void);
bool dash_chihiro_firmware(char *dir, size_t capacity);
float dash_help_top(void);
float dash_list_h(float y, float row_h);

/* settings rows over D.global or (editing a game) D.game */
void opt_choice(List *l, enum UiStr label, const char *key, const char *const *vals, const char *const *names, int n,
                const char *def);
/* opt_choice with a label of its own (not a translated string), no help */
void opt_choice_named(List *l, const char *label, const char *key, const char *const *vals, const char *const *names,
                      int n, const char *def);
void opt_bool(List *l, enum UiStr label, const char *key, bool def, bool flag_style);
void opt_int(List *l, enum UiStr label, const char *key, int lo, int hi, int step, int def, const char *unit);
void opt_videoflag(List *l, enum UiStr label, unsigned bit);

/* drawing helpers */
void draw_header(const char *title, const char *sub);
/* the hints' row: A, B, X, Y (NULL: left out); its end's x */
float draw_hints(const char *a, const char *b, const char *x, const char *y);
/* one more hint at px (which: as draw_button_glyph's); its end's x */
float draw_hint_at(float px, int which, const char *text);
/* 0 A, 1 B, 2 X, 3 Y, 4 the triggers (LT RT), 5 View */
void draw_button_glyph(float x, float y, int which, float size);
float ease(float t);

/* the screens */
void scr_settings(void);
void scr_controls(void);
/* A Chihiro game's controls screen left: its cabinet's file saved, its own back. */
void dash_cabinet_edit_end(void);
void dash_wheel_capture_close(void);
void scr_cabinet_tuning(void);
/* A Chihiro game's link play (only those whose link xbased runs). */
void scr_chihiro_link(void);
bool dash_chihiro_link_supported(const char *key);
/* "Off" or "Cabinet 2", for the game's menu. */
void dash_chihiro_link_state(char *out, size_t n);
void scr_remap(void);
void scr_sticks(void);
void scr_triggers(void);
void scr_memory(void);
void scr_memory_title(void);
void scr_online(void);
void scr_game_settings(void);
void scr_mods(void);
void scr_states(void);
/* The Games screen's search, filters, order and view (dash_find.c):
 * dash_find_list fills out with the games they let through, in order;
 * dash_find_group is a game's group in that order (the triggers jump
 * between groups), dash_find_group_name its name; dash_find_desc the
 * search and filters in a few words ("" for none). */
int dash_find_list(LibGame **out, int max);
int dash_find_group(const LibGame *g);
const char *dash_find_group_name(const LibGame *g);
const char *dash_find_desc(void);
int dash_find_view(void);   /* 0 large covers, 1 small covers, 2 icons and names */
void dash_find_next_view(void);
/* The search screen pushed; typing: the keyboard up at once */
void dash_find_open(bool typing);
void dash_find_clear(void);    /* no search, no filters */
void scr_find(void);
/* The on-screen keyboard (dash_find.c) at (x, y), keys of ks, typing into
 * buf (cap) by the input given; true when Done is pressed. dash_text_type
 * and dash_text_rub_out: a text field's typing and backspace. */
bool dash_osk(float x, float y, float ks, const In *in, char *buf, size_t cap);
void dash_text_type(char *buf, size_t cap, const char *s);
void dash_text_rub_out(char *buf);
/* The cover picker (dash_cover.c): box art to choose for g, by its name or
 * a search, or a picture file of the user's (dash_cover_from_file, dash.c's
 * file dialog, once the picker is closed). */
void dash_cover_open(LibGame *g);
void scr_cover(void);
void dash_cover_from_file(void);
/* The file browser (dash_browse.c), the dashboard's own for the gamepad,
 * the keyboard and the mouse: dash_browse_games adds folders and game
 * files to the library; dash_browse_file has one file chosen (exts:
 * "png;jpg", NULL any) and hands it to cb as a file dialog would. */
void dash_browse_games(void);
void dash_browse_file(const char *title, const char *exts, SDL_DialogFileCallback cb, void *ud);
void scr_browse(void);
/* a game file started without adding it to the library: one chosen, or
 * dropped on the window; dash_take_folder starts it from the UI's thread */
void dash_play_file_later(const char *path);
void dash_pick_play_file(void);
void dash_take_folder(void);

/* the game's files */
void game_cfg_path(const LibGame *g, char *out, size_t n);
void states_dir(const LibGame *g, char *out, size_t n);
void launch_game(LibGame *g, const char *extra);
/* The Xbox dashboard on the hard disk's C: drive (xboxdash.xbe), run with
 * the tray empty; a notice when it isn't there */
bool dash_xbox_dashboard_installed(void);
void dash_open_xbox_dashboard(void);
/* SEGABOOT alone (win_main's "none segaboot"): a Chihiro with no game, for
 * its system menu. Needs the media board's flash in the Chihiro folder. */
bool dash_segaboot_installed(void);
void dash_open_segaboot(void);

#endif
