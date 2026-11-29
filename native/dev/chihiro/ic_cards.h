/*
 * Chihiro IC card files: which card the player pushes into Gundam Battle
 * Operating Simulator's IC card drawer (hw210.h).
 *
 * These are not Maximum Tune's magnetic cards (cards.h) and are kept apart
 * from them: each card is one 2048-byte file (an empty file is a new card)
 * in the game's own card folder (storage.h), named card001.bin, ... There
 * is no unsorted or transfer folder.
 *
 * The player picks a card by file name; an empty name means "the most
 * recently changed card". The game's "chihiro.card" setting holds the
 * choice, as for the magnetic cards.
 */
#ifndef NATIVE_DEV_CHIHIRO_IC_CARDS_H
#define NATIVE_DEV_CHIHIRO_IC_CARDS_H

#include "native/dev/chihiro/cards.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Chooses the card to push in next. NULL, "" or an invalid name select the
 * most recent card. */
void nc_chihiro_ic_card_select(const char *name);

/* Chooses the card from a "chihiro.card" setting: "" (most recent),
 * "file:<name>", or a number 1-999 (card<NNN>.bin). */
void nc_chihiro_ic_card_load_setting(const char *value);

/* The chosen card's file name ("" for the most recent). */
void nc_chihiro_ic_card_selected(char name[NC_CHIHIRO_CARD_NAME_CAP]);

/* Replaces name with the next (direction > 0) or previous (direction < 0)
 * card file in name order, or the most recent one (direction 0); "" when
 * there is none. For the UI's card picker. */
void nc_chihiro_ic_card_step(char name[NC_CHIHIRO_CARD_NAME_CAP], int direction);

#ifdef __cplusplus
}
#endif

#endif
