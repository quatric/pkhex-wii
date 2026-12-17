#ifndef PK_H
#define PK_H
/* One Pokemon, in whichever format the game stores it. The layouts, shuffling and checksums follow PKHeX
 * (https://github.com/kwsch/PKHeX, GPL-3.0): CK3 (Colosseum), XK3 (XD), PK3 (Pokemon Box Ruby & Sapphire),
 * BK4 (Battle Revolution) and RK4 (My Pokemon Ranch). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { PKF_CK3, PKF_XK3, PKF_PK3, PKF_BK4, PKF_RK4 } pkfmt_t;
#define PK_MAX 320

/* d holds the Pokemon decoded (unshuffled and decrypted) so the field offsets are fixed; pk_encode undoes that. */
typedef struct {
    pkfmt_t fmt;
    int size;
    uint8_t d[PK_MAX];
} mon_t;

typedef enum {
    F_SPECIES,
    F_HELD,
    F_EXP,
    F_LEVEL,
    F_PID,
    F_TID,
    F_SID,
    F_FRIEND,
    F_EGG,
    F_ABILITY,
    F_MOVE,
    F_PP = F_MOVE + 4,
    F_PPUP = F_PP + 4,
    F_IV = F_PPUP + 4,
    F_EV = F_IV + 6,
    F_COUNT = F_EV + 6
} pkfield_t; /* F_MOVE+i, F_PP+i, F_PPUP+i; F_IV+i, F_EV+i in the order HP Atk Def SpA SpD Spe */

int pk_slot_size(pkfmt_t f, bool party);
bool pk_decode(mon_t *m, pkfmt_t f, const uint8_t *raw, int size); /* false: size is wrong for the format */
void pk_encode(const mon_t *m, uint8_t *raw);                      /* writes m->size bytes */
bool pk_present(pkfmt_t f, const uint8_t *raw);
void pk_clear(mon_t *m, pkfmt_t f, int size);

int64_t pk_get(const mon_t *m, pkfield_t f);
void pk_set(mon_t *m, pkfield_t f, int64_t v); /* clamps to what the format can hold */
int64_t pk_max(const mon_t *m, pkfield_t f);

bool pk_has_stats(const mon_t *m);  /* party-style data that stores calculated stats */
void pk_recalc(mon_t *m);           /* level, IVs, EVs -> stored stats (and full HP) */
int pk_stat(const mon_t *m, int i); /* stat i (HP Atk Def SpA SpD Spe) as calculated, from the personal table */

int pk_nature(const mon_t *m);
int pk_gender(const mon_t *m); /* 0 male, 1 female, 2 genderless */
bool pk_shiny(const mon_t *m);
uint32_t pk_exp_for(int growth, int level);
int pk_level_for(int growth, uint32_t exp);
int pk_growth(const mon_t *m);
int pk_ability_id(const mon_t *m); /* the ability the Pokemon has, from the personal table or the stored id */

/* Text: ASCII in and out; characters the editor can't show come back as '?'. pk_text_ok is false when the field
 * holds something the editor would damage by rewriting (Japanese text, control codes). */
typedef enum { T_NICK, T_OT } pktext_t;
int pk_max_text(const mon_t *m, pktext_t which);
void pk_get_text(const mon_t *m, pktext_t which, char *out, size_t n);
bool pk_text_ok(const mon_t *m, pktext_t which);
void pk_set_text(mon_t *m, pktext_t which, const char *s);
bool pk_nicknamed(const mon_t *m);
void pk_reset_nick(mon_t *m);

bool pk_shadow(
    const mon_t *m); /* a Colosseum / XD Shadow Pokemon: its PID, IVs and species are tied to the game's shadow data */

/* Pokemon files as PKHeX writes them: the decoded data (.ck3 .xk3 .pk3 .bk4 .rk4). pk_to_plain returns the length. */
const char *pk_ext(pkfmt_t f);
int pk_to_plain(const mon_t *m, uint8_t *out);
bool pk_from_plain(mon_t *m, pkfmt_t f, const uint8_t *b, size_t n, bool party); /* checks size and species */

/* Byte-order helpers shared by the save code */
static inline uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}
static inline uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}
static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline void wbe16(uint8_t *p, uint32_t v)
{
    p[0] = v >> 8;
    p[1] = v;
}
static inline void wbe32(uint8_t *p, uint32_t v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}
static inline void wle16(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
}
static inline void wle32(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}
#endif
