/*
 * Chihiro IC card reader: the Tamura (SAXA) HW210 of Gundam Battle
 * Operating Simulator's card drawer, on the SC's second serial port (where
 * the other cabinets have their drive board).
 *
 * A card is 2 KB of memory, read and written in 8-byte blocks; here it is
 * a 2048-byte file (ic_cards.c picks which). The drawer has a sensor the
 * game reads (JVS player 1 byte 1, 0x80) and a solenoid that holds the
 * card (JVS output bank 0, 0x40). The card can be:
 *   nowhere   no card
 *   pushed    pushed into the drawer by the player; springs back out if
 *             the game doesn't lock it within a second
 *   locked    held by the solenoid; the game reads and writes it, and
 *             ejects it by releasing the solenoid
 *
 * Protocol (read off gs_gtest.xbe 0x0001a6c0 and 0x0001a5f0, and
 * Tovarichtch's xemu chihiro-cardreader-hw210.c): a frame is
 *   00 cmd  length (2, big-endian)  data[length]  XOR of all before
 * and the answer is the same with 10 cmd; its data start with two status
 * bytes (00 00 good). The commands that carry data:
 *   0x20  is there a card: status 80 00 when there isn't
 *   0x21  card ID; 0x22 card type; 0x33 capacity
 *   0x34  read: data[2..3] first block, data[4..5] block count
 *   0x35  write: the same, then the blocks
 * The others (0x10, 0x11, 0x14 to 0x16, 0x24 to 0x27, 0x30) are answered
 * with a good status.
 */
#ifndef NATIVE_DEV_CHIHIRO_HW210_H
#define NATIVE_DEV_CHIHIRO_HW210_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NC_HW210_CARD_BYTES 2048

/* Turns the reader on or off for the game being started, and sets how a
 * card that was written is saved: path is the card's file, or "" for a
 * new card, whose file the callback picks and writes into path. */
void chihiro_hw210_init(bool on, bool (*save_card)(char *path, size_t cap, const uint8_t *data));
bool chihiro_hw210_on(void);

/* The serial line: rx takes a byte from the game; tx gives the next byte
 * of the answer, false when there is none. */
void chihiro_hw210_rx(uint8_t byte);
bool chihiro_hw210_tx(uint8_t *byte);

/* The drawer's sensor (a card is in) and solenoid (the game holds it). */
bool chihiro_hw210_card_in(void);
void chihiro_hw210_lock(bool on);

/* Called every millisecond: a pushed card the game didn't lock springs
 * back out. */
void chihiro_hw210_tick(void);

/* The card button. With the drawer empty, pushes in the card in path ("" a
 * blank card); a pushed card that isn't locked yet is taken back. Returns
 * what happened, for the log. */
const char *chihiro_hw210_button(const char *path);

#endif
