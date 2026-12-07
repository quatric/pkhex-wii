#ifndef SAVE_H
#define SAVE_H
/* The saves of the Pokemon games a Wii can play: Colosseum, XD, Pokemon Box Ruby & Sapphire (GameCube, as .gci or
 * raw), Battle Revolution and My Pokemon Ranch (Wii). Layouts, crypto and checksums follow PKHeX (GPL-3.0). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pk.h"

typedef enum { G_NONE, G_COLO, G_XD, G_BOX, G_BR, G_RANCH } pkgame_t;

typedef struct {
    pkgame_t game;
    uint8_t hdr[0x40];     /* the .gci header, when the file had one */
    size_t hdrlen;
    uint8_t *cont;         /* the file body (BR: decrypted); Colo / XD slots other than the active one stay as read */
    size_t clen;
    uint8_t *work;         /* active slot, decrypted (Colo, XD, BR); the whole file (Ranch); unpacked boxes (Box) */
    size_t wlen;
    int slot;              /* Colo / XD: index of the slot in use; BR: save slot 0..3 */
    int part;              /* BR: which half of the file holds the newest save */
    bool jp;
    bool modified;
    /* XD */
    uint32_t sub[16], sublen[16];
    /* Box R/S: the 35 blocks in use, sorted */
    int nblk;
    struct { int off, id; bool extra; } blk[35];
    /* Ranch */
    int rcount, rbox;
} pksave_t;

typedef enum {
    TR_OT, TR_TID, TR_SID, TR_MONEY, TR_COUPONS, TR_HOURS, TR_MINUTES, TR_SECONDS, TR_COUNT
} trfield_t;

void sv_init(pksave_t *s);
void sv_free(pksave_t *s);
/* Reads a save (a .gci with its header, or the raw data). On failure err says why. */
bool sv_load(pksave_t *s, const uint8_t *buf, size_t len, char *err, size_t en);
const char *sv_game_name(const pksave_t *s);
pkfmt_t sv_fmt(const pksave_t *s);
/* checksums as they are now (before they're recalculated on save): ok = all valid; info says which */
bool sv_checksums_ok(const pksave_t *s, char *info, size_t n);
/* The save as a file, checksums fixed and crypto redone (malloc'd, *len bytes). Reloads it to check before returning;
 * NULL (and err) if that check fails. */
uint8_t *sv_export(pksave_t *s, size_t *len, char *err, size_t en);

/* storage. box -1 is the party. */
int sv_party_max(const pksave_t *s);
int sv_party_count(const pksave_t *s);
int sv_box_count(const pksave_t *s);
int sv_box_slots(const pksave_t *s, int box);
void sv_box_name(const pksave_t *s, int box, char *out, size_t n);
bool sv_set_box_name(pksave_t *s, int box, const char *name);   /* false: this game can't rename */
int sv_box_name_max(const pksave_t *s);
size_t sv_slot_off(const pksave_t *s, int box, int slot, int *size);   /* where a slot is in work (box -1: the party) */
bool sv_get(const pksave_t *s, int box, int slot, mon_t *m);    /* false: empty (m is a blank of the right format) */
bool sv_can_put(const pksave_t *s, int box, int slot);          /* slot may be written (not past the end of the party / Ranch) */
void sv_put(pksave_t *s, int box, int slot, const mon_t *m);
void sv_remove(pksave_t *s, int box, int slot);                 /* empties it; the party closes up */
bool sv_can_add(const pksave_t *s);                             /* false on Ranch: it keeps its own count of Pokemon */

/* trainer */
bool sv_has(const pksave_t *s, trfield_t f);
int64_t sv_tr_get(const pksave_t *s, trfield_t f);
int64_t sv_tr_max(const pksave_t *s, trfield_t f);
void sv_tr_set(pksave_t *s, trfield_t f, int64_t v);
void sv_ot_get(const pksave_t *s, char *out, size_t n);
bool sv_ot_set(pksave_t *s, const char *name);
int sv_ot_max(const pksave_t *s);

/* Battle Revolution has four save slots in one file */
int sv_slot_count(const pksave_t *s);
void sv_slot_name(const pksave_t *s, int slot, char *out, size_t n);
void sv_select_slot(pksave_t *s, int slot);

/* bags (Colosseum, XD): pouches of {item, count} slots */
int sv_pouch_count(const pksave_t *s);
const char *sv_pouch_name(const pksave_t *s, int p);
int sv_pouch_size(const pksave_t *s, int p);
int sv_pouch_maxcount(const pksave_t *s, int p);
void sv_pouch_get(const pksave_t *s, int p, int i, int *item, int *count);
void sv_pouch_set(pksave_t *s, int p, int i, int item, int count);
const uint16_t *sv_pouch_allowed(const pksave_t *s, int p, int *n);
const char *sv_item_name(const pksave_t *s, int id);

#endif
