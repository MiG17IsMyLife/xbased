/*
 * Chihiro cabinet controls (cabinet_input.h): merges the controller and
 * the wheel, then sets the JVS I/O board's switches and analog channels
 * the way the game's cabinet wires them.
 *
 * Maximum Tune:
 *   system switches   0x80 TEST
 *   player 1 byte 0   0x80 START, 0x40 SERVICE
 *   player 1 byte 1   gear lever bits (k_gate), 0x02 VIEW, 0x01 PERSPECTIVE
 *   analog 0, 1, 2    steering, gas, brake
 *   coin slot 0       counts coins
 *
 * OutRun 2 and Special Tours (its test menu's INPUT TEST, TestMode.xbe at
 * 0x000154d0, and outrun2.xbe at 0x0005bf50 with a 837-13551 I/O board):
 *   system switches   0x80 TEST
 *   player 1 byte 0   0x80 START, 0x40 SERVICE, 0x10 VIEW CHANGE
 *   player 2 byte 0   0x20 shift UP, 0x10 shift DOWN (a lever that springs
 *                     back to N, so each is held only while pushed)
 *   analog 0, 1, 2    steering, gas, brake; the game uses the top 8 bits
 *                     and learns the pedals' range by itself
 *   coin slot 0       counts coins
 *
 * Crazy Taxi High Roller (its test menu's INPUT TEST, ctx_ac_t.xbe at
 * 0x00019140, and ctx_ac[r].xbe at 0x0008965d; the wheel is sprung):
 *   system switches   0x80 TEST
 *   player 1 byte 0   0x80 START, 0x40 SERVICE, 0x20 DRIVE GEAR,
 *                     0x10 REVERSE GEAR (a T-handle that stays where it
 *                     is put: shift up puts it in D, shift down in R),
 *                     0x03 JUMP (the button on the lever: either bit)
 *   analog 0, 1, 2    steering, gas, brake; the game uses the top 8 bits
 *                     and its I/O RANGE SETTING learns the range
 *   coin slot 0       counts coins
 *
 * Ollie King (its test menu's INPUT TEST, OllieKing.xbe at 0x0006e770, and
 * its input object's update at 0x0001ecf0; the cabinet is a skateboard
 * deck that swings left and right and tips forward and back):
 *   system switches   0x80 TEST
 *   player 1 byte 0   0x80 START, 0x40 SERVICE, 0x20 BOARD FRONT,
 *                     0x10 BOARD REAR, 0x02 LEFT, 0x01 RIGHT (the two
 *                     select buttons)
 *   analog 1          BOARD SWING, higher is left; the game uses the top
 *                     8 bits and its BOARD CALIBRATION learns centre, left
 *                     and right (default 0x8000, 0x9000, 0x7000)
 *   coin slot 0       counts coins
 *
 * Gundam Battle Operating Simulator (its test menu's INPUT TEST,
 * gs_gtest.xbe at 0x00015100; the cabinet has a lever for each hand and
 * a pedal):
 *   system switches   0x80 TEST
 *   player 1 byte 0   0x80 START, 0x40 SERVICE, then the left lever:
 *                     0x20 UP, 0x10 DOWN, 0x08 LEFT, 0x04 RIGHT,
 *                     0x02 TRIGGER, 0x01 BUTTON
 *   player 1 byte 1   0x80 CARD IN: a card in the drawer (hw210.h)
 *   player 2 byte 0   the right lever, the same bits
 *   analog 1          PEDAL; the game uses the top 8 bits and its test
 *                     menu sets PEDAL MIN and MAX
 *   coin slot 0       counts coins
 */
#include "native/dev/chihiro/cabinet_input.h"
#include "native/dev/chihiro/board.h"
#include "native/core/chihiro_boot.h"

#include "board_int.h"
#include "hw210.h"

#include <pthread.h>
#include <string.h>
#include <time.h>

/* The gear lever's four switches for each gear (0 neutral, 1-6):
 * 0x80 up, 0x40 down, 0x20 left, 0x10 right. */
static const uint8_t k_gate[7] = {0x00, 0xA0, 0x60, 0x80, 0x40, 0x90, 0x50};

/* Written by the UI thread, read by the USB thread. */
static pthread_mutex_t g_input_lock = PTHREAD_MUTEX_INITIALIZER;
static NcChihiroInput g_pad_in = {.steering = 0x8000}, g_wheel_in;
static NcChihiroAim g_aim[2];
static bool g_wheel;                /* the wheel's axes replace the pad's */

static int64_t g_test_at_ns;        /* host time TEST was last seen held */

static NcChihiroCabinet g_cabinet;  /* whose wiring the switches follow */
static bool g_reverse;              /* Crazy Taxi's lever is in R (else D) */

void chihiro_input_init(const char *game_id)
{
    g_cabinet = nc_chihiro_cabinet(game_id);
    g_reverse = false;
}

static int64_t host_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

void nc_chihiro_board_input(const NcChihiroInput *in)
{
    if (!nc_chihiro_board_active()) {
        return;
    }
    pthread_mutex_lock(&g_input_lock);
    g_pad_in = *in;
    pthread_mutex_unlock(&g_input_lock);
}

void nc_chihiro_board_wheel(bool axes, const NcChihiroInput *in)
{
    if (!nc_chihiro_board_active()) {
        return;
    }
    pthread_mutex_lock(&g_input_lock);
    g_wheel = axes;
    g_wheel_in = *in;
    pthread_mutex_unlock(&g_input_lock);
}

static uint8_t g_gear_key;

void nc_chihiro_board_gear_key(uint8_t gear)
{
    __atomic_store_n(&g_gear_key, gear <= 6 ? gear : 0, __ATOMIC_RELEASE);
}

void nc_chihiro_board_aim(unsigned player, const NcChihiroAim *aim)
{
    if (player >= sizeof(g_aim) / sizeof(*g_aim)) {
        return;
    }
    pthread_mutex_lock(&g_input_lock);
    g_aim[player] = *aim;
    pthread_mutex_unlock(&g_input_lock);
}

bool nc_chihiro_board_test_pressed(void)
{
    const int64_t at = __atomic_load_n(&g_test_at_ns, __ATOMIC_ACQUIRE);
    return nc_chihiro_board_active() && at && host_ns() - at < 3000000000LL;
}

/* The pad and wheel merged: the wheel's axes when it has them, its
 * H shifter when it has one, and any button either presses. */
static NcChihiroInput merged_input(void)
{
    pthread_mutex_lock(&g_input_lock);
    NcChihiroInput in = g_pad_in;
    const NcChihiroInput *w = &g_wheel_in;
    if (g_wheel) {
        in.steering = w->steering;
        in.gas = w->gas;
        in.brake = w->brake;
    }
    if (w->h_shifter) {
        in.h_shifter = true;
        in.gear = w->gear;
    }
    in.test |= w->test;
    in.service |= w->service;
    in.coin |= w->coin;
    in.start |= w->start;
    in.view |= w->view;
    in.perspective |= w->perspective;
    in.shift_up |= w->shift_up;
    in.shift_down |= w->shift_down;
    in.card |= w->card;
    pthread_mutex_unlock(&g_input_lock);
    return in;
}

/* A pedal's travel (0-0xFFFF) as the JVS analog value Maximum Tune wants.
 * The game reads full pedal at 320 of the channel's 1023 steps (10-bit
 * value in the top bits), so 95% travel already gives full pedal. */
static uint16_t wmmt_pedal(uint16_t travel)
{
    const uint32_t saturate = UINT16_MAX * 95u / 100u;
    return MIN(travel, saturate) * (320u << 6) / saturate;
}

/* A Gundam lever's switches: a stick pushed more than halfway (right and
 * forward positive), the trigger and the button on top. */
static uint8_t gbos_lever(int16_t x, int16_t y, bool trigger, bool button)
{
    return (y > 0x4000 ? 0x20 : 0) | (y < -0x4000 ? 0x10 : 0) | (x < -0x4000 ? 0x08 : 0) | (x > 0x4000 ? 0x04 : 0) |
           (trigger ? 0x02 : 0) | (button ? 0x01 : 0);
}

bool chihiro_input_poll(NcJvs *j)
{
    const NcChihiroInput merged = merged_input();
    const NcChihiroInput *in = &merged;

    /* Remember the last time TEST was held (nc_chihiro_board_test_pressed). */
    if (in->test) {
        __atomic_store_n(&g_test_at_ns, host_ns(), __ATOMIC_RELEASE);
    }

    static bool coin_before;
    if (in->coin && !coin_before) {
        j->coin_count[0]++;
    }
    coin_before = in->coin;
    j->system_switches = in->test ? 0x80 : 0x00;
    j->player_switches[0][0] = (in->start ? 0x80 : 0) | (in->service ? 0x40 : 0);
    if (nc_chihiro_cabinet_has_guns(g_cabinet)) {
        pthread_mutex_lock(&g_input_lock);
        const bool gun_card = g_aim[0].card;
        j->player_switches[1][0] = g_aim[1].start ? 0x80 : 0;
        for (unsigned p = 0; p < 2; p++) {
            const NcChihiroAim *aim = &g_aim[p];
            j->analog[2 * p] = aim->onscreen ? aim->x : 0;
            j->analog[2 * p + 1] = aim->onscreen ? aim->y : 0;
            j->player_switches[p][0] |= (aim->trigger ? 0x02 : 0) | (aim->onscreen ? 0 : 0x01);
            j->player_switches[p][1] = aim->auxiliary ? 0x80 : 0;
            /* Virtua Cop 3's pedal and Ghost Squad's shot selector. */
            if (g_cabinet != NC_CHIHIRO_HOTD3 && aim->secondary) {
                j->player_switches[p][1] |= 0x40;
            }
        }
        pthread_mutex_unlock(&g_input_lock);
        if (g_cabinet == NC_CHIHIRO_GHOST_SQUAD) {
            if (chihiro_hw210_card_in(CHIHIRO_HW210_P1)) {
                j->player_switches[0][1] |= 0x20;
            }
            if (chihiro_hw210_card_in(CHIHIRO_HW210_P2)) {
                j->player_switches[1][1] |= 0x20;
            }
            static bool gun_card_before;
            const bool card_pressed = gun_card && !gun_card_before;
            gun_card_before = gun_card;
            return card_pressed;
        }
        return false;
    }
    static bool card_before;
    const bool card_pressed = in->card && !card_before;
    card_before = in->card;
    if (g_cabinet == NC_CHIHIRO_OLLIE_KING) {
        /* The nose or tail goes down on shift up/down, or with the stick
         * pushed more than halfway forward or back. */
        const bool front = in->shift_up || in->pitch > 0x4000;
        const bool rear = in->shift_down || in->pitch < -0x4000;
        j->player_switches[0][0] |= (front ? 0x20 : 0) | (rear ? 0x10 : 0) | (in->view ? 0x02 : 0) |
                                    (in->perspective ? 0x01 : 0);
        j->player_switches[0][1] = 0;
        /* Full swing lands on the game's default calibration (centre
         * 0x8000, LEFT 0x9000, RIGHT 0x7000). Channel 0 is unused. */
        j->analog[0] = 0x8000;
        j->analog[1] = (uint16_t)(0x8000 - ((int)in->steering - 0x8000) / 8);
        return false;
    }
    if (g_cabinet == NC_CHIHIRO_GBOS) {
        /* Two levers, each a 4-way stick with a trigger and a button. */
        const int16_t lx = (int16_t)(in->steering - 0x8000);
        j->player_switches[0][0] |= gbos_lever(lx, in->pitch, in->brake > 0x8000, in->shift_down);
        j->player_switches[1][0] = gbos_lever(in->right_x, in->right_y, in->gas > 0x8000, in->shift_up);
        j->player_switches[0][1] = chihiro_hw210_card_in(CHIHIRO_HW210_P1) ? 0x80 : 0;
        j->player_switches[1][1] = 0;
        j->analog[0] = 0;
        j->analog[1] = in->view ? 0xFFFF : 0;
        return card_pressed;
    }

    /* Sequential shifting: each press of shift up/down moves one gear.
     * The buttons' previous state finds the moment they go down. */
    static int gear;
    static bool up_before, down_before;
    if (!in->h_shifter && in->shift_up && !up_before && gear < 6) {
        gear++;
    }
    if (!in->h_shifter && in->shift_down && !down_before && gear > 0) {
        gear--;
    }
    up_before = in->shift_up;
    down_before = in->shift_down;
    const uint8_t gear_key = __atomic_load_n(&g_gear_key, __ATOMIC_ACQUIRE);
    if (!in->h_shifter && gear_key) {
        gear = gear_key;
    }

    j->analog[0] = in->steering;
    uint16_t held;
    if (nc_chihiro_drive && nc_chihiro_drive->holding && nc_chihiro_drive->holding(&held)) {
        j->analog[0] = held;
    }
    const bool full_pedal = g_cabinet != NC_CHIHIRO_MAXIMUM_TUNE;
    j->analog[1] = full_pedal ? in->gas : wmmt_pedal(in->gas);
    j->analog[2] = full_pedal ? in->brake : wmmt_pedal(in->brake);
    /* The drive board reports the wheel's position back to the game,
     * 10 bits: 0 left .. 0x3FF right. */
    if (nc_chihiro_drive && nc_chihiro_drive->wheel) {
        nc_chihiro_drive->wheel(in->steering >> 6);
    }
    if (g_cabinet == NC_CHIHIRO_OUTRUN) {
        j->player_switches[0][0] |= in->view ? 0x10 : 0;
        j->player_switches[0][1] = 0;
        j->player_switches[1][0] = (in->shift_up ? 0x20 : 0) | (in->shift_down ? 0x10 : 0);
    } else if (g_cabinet == NC_CHIHIRO_CRAZY_TAXI) {
        if (in->shift_up != in->shift_down) {
            g_reverse = in->shift_down;
        }
        j->player_switches[0][0] |= (g_reverse ? 0x10 : 0x20) | (in->view ? 0x03 : 0);
        j->player_switches[0][1] = 0;
    } else {
        const uint8_t gate = k_gate[in->h_shifter ? (in->gear <= 6 ? in->gear : 0) : gear];
        j->player_switches[0][1] = gate | (in->view ? 0x02 : 0) | (in->perspective ? 0x01 : 0);
    }
    return card_pressed;
}
