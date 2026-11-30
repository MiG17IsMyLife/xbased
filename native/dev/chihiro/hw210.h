/*
 * Chihiro IC card reader: the Tamura (SAXA) HW210. Gundam B.O.S. has one
 * on SC UART1. Ghost Squad has one reader per player on UART1 and UART0.
 *
 * A card is 2 KB of memory, read and written in 8-byte blocks; here it is
 * a 2048-byte file (ic_cards.c picks which). The drawer has a sensor the
 * game reads and a solenoid that holds the card. The card can be:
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

#include "native/core/chihiro_boot.h"

#define NC_HW210_CARD_BYTES 2048
enum { CHIHIRO_HW210_P2, CHIHIRO_HW210_P1, CHIHIRO_HW210_UARTS };

/* Turns the reader on or off for the game being started, and sets how a
 * card that was written is saved: path is the card's file, or "" for a
 * new card, whose file the callback picks and writes into path. */
void chihiro_hw210_init(NcChihiroCabinet cabinet, bool (*save_card)(char *path, size_t cap, const uint8_t *data));
bool chihiro_hw210_on(unsigned channel);

/* The serial line: rx takes a byte from the game; tx gives the next byte
 * of the answer, false when there is none. */
void chihiro_hw210_rx(unsigned channel, uint8_t byte);
bool chihiro_hw210_tx(unsigned channel, uint8_t *byte);

/* The drawer's sensor (a card is in) and solenoid (the game holds it). */
bool chihiro_hw210_card_in(unsigned channel);
void chihiro_hw210_outputs(uint8_t bank);

/* Called every millisecond: a pushed card the game didn't lock springs
 * back out. */
void chihiro_hw210_tick(void);

/* The card button. With the drawer empty, pushes in the card in path ("" a
 * blank card); a pushed card that isn't locked yet is taken back. Returns
 * what happened, for the log. */
const char *chihiro_hw210_button(unsigned channel, const char *path);

#endif
