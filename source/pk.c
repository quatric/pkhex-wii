/* One Pokemon in any of the Wii-playable formats: see pk.h. Offsets, shuffling and checksums follow PKHeX (GPL-3.0). */
#include "pk.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "data.h"

/* block order for PID % 24 (or (PID >> 13 & 31) % 24 on Gen 4): plain block i is stored at position P[sv][i]... as in
 * PKHeX's BlockPosition table: plain[i] = stored[P[sv][i]] */
static const uint8_t P[24][4] = {
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1}, {1, 0, 2, 3}, {1, 0, 3, 2},
    {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1}, {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2},
    {2, 3, 0, 1}, {3, 2, 0, 1}, {1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

static void unshuffle(uint8_t *data, int bsz, unsigned sv)
{
    uint8_t t[128];
    memcpy(t, data, 4 * bsz);
    for (int i = 0; i < 4; i++)
        memcpy(data + i * bsz, t + P[sv][i] * bsz, bsz);
}
static void shuffle(uint8_t *data, int bsz, unsigned sv)
{
    uint8_t t[128];
    memcpy(t, data, 4 * bsz);
    for (int i = 0; i < 4; i++)
        memcpy(data + P[sv][i] * bsz, t + i * bsz, bsz);
}
static void crypt4(uint8_t *d, int n, uint32_t seed) /* Gen 4 / 5 stream cipher over little-endian u16s */
{
    for (int i = 0; i < n; i += 2) {
        seed = 0x41C64E6Du * seed + 0x6073u;
        uint16_t x = seed >> 16;
        d[i] ^= x & 0xFF;
        d[i + 1] ^= x >> 8;
    }
}
static void crypt3(uint8_t *d, int n, uint32_t key)
{
    for (int i = 0; i < n; i += 4) {
        d[i] ^= key;
        d[i + 1] ^= key >> 8;
        d[i + 2] ^= key >> 16;
        d[i + 3] ^= key >> 24;
    }
}
static uint16_t sum16(const uint8_t *d, int n, bool big)
{
    uint32_t s = 0;
    for (int i = 0; i < n; i += 2)
        s += big ? be16(d + i) : le16(d + i);
    return (uint16_t)s;
}

int pk_slot_size(pkfmt_t f, bool party)
{
    switch (f) {
    case PKF_CK3:
        return 312;
    case PKF_XK3:
        return 196;
    case PKF_PK3:
        return 80;
    case PKF_BK4:
        return party ? 220 : 136;
    default:
        return 164;
    }
}

bool pk_decode(mon_t *m, pkfmt_t f, const uint8_t *raw, int size)
{
    if (size != pk_slot_size(f, false) && size != pk_slot_size(f, true)) return false;
    memset(m, 0, sizeof *m);
    m->fmt = f;
    m->size = size;
    memcpy(m->d, raw, size);
    uint8_t *d = m->d;
    if (f == PKF_PK3) {
        uint32_t pid = le32(d), oid = le32(d + 4);
        crypt3(d + 32, 48, pid ^ oid);
        unshuffle(d + 32, 12, pid % 24);
    } else if (f == PKF_BK4) {
        unshuffle(d + 8, 32, ((be32(d) >> 13) & 31) % 24); /* no encryption at rest on Battle Revolution */
    } else if (f == PKF_RK4) {
        crypt4(d + 8, 128, le16(d + 6));
        unshuffle(d + 8, 32, ((le32(d) >> 13) & 31) % 24);
    }
    return true;
}

void pk_encode(const mon_t *m, uint8_t *raw)
{
    uint8_t d[PK_MAX];
    memcpy(d, m->d, m->size);
    switch (m->fmt) {
    case PKF_PK3: {
        wle16(d + 0x1C, sum16(d + 32, 48, false));
        uint32_t pid = le32(d), oid = le32(d + 4);
        shuffle(d + 32, 12, pid % 24);
        crypt3(d + 32, 48, pid ^ oid);
        break;
    }
    case PKF_BK4:
        wbe16(d + 6, sum16(d + 8, 128, true));
        shuffle(d + 8, 32, ((be32(d) >> 13) & 31) % 24);
        break;
    case PKF_RK4:
        wle16(d + 6, sum16(d + 8, 128, false));
        shuffle(d + 8, 32, ((le32(d) >> 13) & 31) % 24);
        crypt4(d + 8, 128, le16(d + 6));
        break;
    default:
        break;
    }
    memcpy(raw, d, m->size);
}

bool pk_present(pkfmt_t f, const uint8_t *raw)
{
    switch (f) {
    case PKF_CK3:
    case PKF_XK3:
        return be16(raw) != 0;
    case PKF_PK3:
        return (raw[0x13] & 0xFB) == 2;
    case PKF_BK4:
        return le32(raw) != 0 || le16(raw + 8) != 0;
    default:
        return (le32(raw) != 0 || le16(raw + 8) != 0) && be32(raw) != 0x28; /* 0x28: Ranch's end-of-data marker */
    }
}

void pk_clear(mon_t *m, pkfmt_t f, int size)
{
    memset(m, 0, sizeof *m);
    m->fmt = f;
    m->size = size;
}

/* ----------------------------------------------------------- fields */
static int gen3_national(int in)
{
    return in < 412 ? gen3_to_nat[in] : 0;
}
static int gen3_internal(int n)
{
    return n <= 386 ? nat_to_gen3[n] : 0;
}

static bool gen4(const mon_t *m)
{
    return m->fmt == PKF_BK4 || m->fmt == PKF_RK4;
}
static bool big(const mon_t *m)
{
    return m->fmt != PKF_PK3 && m->fmt != PKF_RK4;
}
static uint32_t r32(const mon_t *m, int o)
{
    return big(m) ? be32(m->d + o) : le32(m->d + o);
}
static void w32(mon_t *m, int o, uint32_t v)
{
    if (big(m))
        wbe32(m->d + o, v);
    else
        wle32(m->d + o, v);
}

static uint32_t iv32(const mon_t *m)
{
    return r32(m, gen4(m) ? 0x38 : 0x48);
}

/* IV bit positions (HP Atk Def SpA SpD Spe) in the packed word */
static const int IVSH_LE[6] = {0, 5, 10, 20, 25, 15}; /* PK3, RK4 */
static const int IVSH_BK[6] = {27, 22, 17, 7, 2, 12}; /* BK4 */
/* byte order of EVs on the formats that store them as bytes: HP Atk Def Spe SpA SpD */
static const int EVB[6] = {0, 1, 2, 4, 5, 3};

int pk_growth(const mon_t *m)
{
    int s = (int)pk_get(m, F_SPECIES);
    return gen4(m) ? personal4[s <= 493 ? s : 0][6] : personal3[s <= 386 ? s : 0][6];
}

static int stored_level_off(const mon_t *m)
{
    switch (m->fmt) {
    case PKF_CK3:
        return 0x60;
    case PKF_XK3:
        return 0x11;
    case PKF_BK4:
        return m->size > 136 ? 0x8C : -1;
    default:
        return -1;
    }
}

int64_t pk_get(const mon_t *m, pkfield_t f)
{
    const uint8_t *d = m->d;
    int i;
    switch (f) {
    case F_SPECIES:
        switch (m->fmt) {
        case PKF_CK3:
        case PKF_XK3:
            return gen3_national(be16(d));
        case PKF_PK3:
            return gen3_national(le16(d + 0x20));
        case PKF_BK4:
            return be16(d + 8);
        default:
            return le16(d + 8);
        }
    case F_HELD:
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0x88);
        case PKF_XK3:
            return be16(d + 2);
        case PKF_PK3:
            return le16(d + 0x22);
        case PKF_BK4:
            return be16(d + 0x0A);
        default:
            return le16(d + 0x0A);
        }
    case F_EXP:
        switch (m->fmt) {
        case PKF_CK3:
            return be32(d + 0x5C);
        case PKF_XK3:
            return be32(d + 0x20);
        case PKF_PK3:
            return le32(d + 0x24);
        case PKF_BK4:
            return be32(d + 0x10);
        default:
            return le32(d + 0x10);
        }
    case F_LEVEL: {
        int o = stored_level_off(m);
        if (o >= 0 && d[o] >= 1 && d[o] <= 100) return d[o];
        return pk_level_for(pk_growth(m), (uint32_t)pk_get(m, F_EXP));
    }
    case F_PID:
        switch (m->fmt) {
        case PKF_CK3:
            return be32(d + 4);
        case PKF_XK3:
            return be32(d + 0x28);
        case PKF_PK3:
        case PKF_RK4:
            return le32(d);
        default:
            return be32(d);
        }
    case F_TID:
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0x16);
        case PKF_XK3:
            return be16(d + 0x26);
        case PKF_PK3:
            return le16(d + 4);
        case PKF_BK4:
            return be16(d + 0x0E);
        default:
            return le16(d + 0x0C);
        }
    case F_SID:
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0x14);
        case PKF_XK3:
            return be16(d + 0x24);
        case PKF_PK3:
            return le16(d + 6);
        case PKF_BK4:
            return be16(d + 0x0C);
        default:
            return le16(d + 0x0E);
        }
    case F_FRIEND:
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0xB0) > 255 ? 255 : be16(d + 0xB0);
        case PKF_XK3:
            return be16(d + 6) > 255 ? 255 : be16(d + 6);
        case PKF_PK3:
            return d[0x29];
        default:
            return d[0x14];
        }
    case F_EGG:
        switch (m->fmt) {
        case PKF_CK3:
            return d[0xCB] == 1;
        case PKF_XK3:
            return (d[0x1D] >> 7) & 1;
        case PKF_PK3:
            return (iv32(m) >> 30) & 1;
        case PKF_BK4:
            return (iv32(m) >> 1) & 1;
        default:
            return (iv32(m) >> 30) & 1;
        }
    case F_ABILITY: /* Gen 3: the ability slot (0 or 1); Gen 4: the ability id */
        switch (m->fmt) {
        case PKF_CK3:
            return d[0xCC] == 1;
        case PKF_XK3:
            return (d[0x1D] >> 6) & 1;
        case PKF_PK3:
            return (iv32(m) >> 31) & 1;
        default:
            return d[0x15];
        }
    default:
        break;
    }
    if (f >= F_MOVE && f < F_PP) {
        i = f - F_MOVE;
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0x78 + 4 * i);
        case PKF_XK3:
            return be16(d + 0x80 + 4 * i);
        case PKF_PK3:
            return le16(d + 0x2C + 2 * i);
        case PKF_BK4:
            return be16(d + 0x28 + 2 * i);
        default:
            return le16(d + 0x28 + 2 * i);
        }
    }
    if (f >= F_PP && f < F_PPUP) {
        i = f - F_PP;
        switch (m->fmt) {
        case PKF_CK3:
            return d[0x7A + 4 * i];
        case PKF_XK3:
            return d[0x82 + 4 * i];
        case PKF_PK3:
            return d[0x34 + i];
        default:
            return d[0x30 + i];
        }
    }
    if (f >= F_PPUP && f < F_IV) {
        i = f - F_PPUP;
        switch (m->fmt) {
        case PKF_CK3:
            return d[0x7B + 4 * i];
        case PKF_XK3:
            return d[0x83 + 4 * i];
        case PKF_PK3:
            return (d[0x28] >> (2 * i)) & 3;
        default:
            return d[0x34 + i];
        }
    }
    if (f >= F_IV && f < F_EV) {
        i = f - F_IV;
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0xA4 + 2 * i) & 31;
        case PKF_XK3:
            return d[0xA8 + i] & 31;
        case PKF_BK4:
            return (iv32(m) >> IVSH_BK[i]) & 31;
        default:
            return (iv32(m) >> IVSH_LE[i]) & 31;
        }
    }
    if (f >= F_EV && f < F_COUNT) {
        i = f - F_EV;
        switch (m->fmt) {
        case PKF_CK3:
            return be16(d + 0x98 + 2 * i) > 255 ? 255 : be16(d + 0x98 + 2 * i);
        case PKF_XK3:
            return be16(d + 0x9C + 2 * i) > 255 ? 255 : be16(d + 0x9C + 2 * i);
        case PKF_PK3:
            return d[0x38 + EVB[i]];
        default:
            return d[0x18 + EVB[i]];
        }
    }
    return 0;
}

int64_t pk_max(const mon_t *m, pkfield_t f)
{
    switch (f) {
    case F_SPECIES:
        return gen4(m) ? 493 : 386;
    case F_HELD:
        return gen4(m) ? n_items4 - 1 : m->fmt == PKF_PK3 ? n_items3 - 1 : 0xFFFF;
    case F_EXP:
        return 1640000;
    case F_LEVEL:
        return 100;
    case F_PID:
        return 0xFFFFFFFFll;
    case F_TID:
    case F_SID:
        return 65535;
    case F_FRIEND:
    case F_ABILITY:
        return f == F_ABILITY && !gen4(m) ? 1 : 255;
    case F_EGG:
        return 1;
    default:
        break;
    }
    if (f >= F_MOVE && f < F_PP) return gen4(m) ? 467 : 354;
    if (f >= F_PP && f < F_PPUP) return 99;
    if (f >= F_PPUP && f < F_IV) return 3;
    if (f >= F_IV && f < F_EV) return 31;
    return 255;
}

static void set_iv32(mon_t *m, uint32_t v)
{
    w32(m, gen4(m) ? 0x38 : 0x48, v);
}

void pk_set(mon_t *m, pkfield_t f, int64_t v)
{
    uint8_t *d = m->d;
    int64_t mx = pk_max(m, f);
    if (v < 0) v = 0;
    if (v > mx) v = mx;
    int i;
    switch (f) {
    case F_SPECIES:
        switch (m->fmt) {
        case PKF_CK3:
        case PKF_XK3:
            wbe16(d, v ? gen3_internal(v) : 0);
            break;
        case PKF_PK3:
            wle16(d + 0x20, v ? gen3_internal(v) : 0);
            d[0x13] = (d[0x13] & ~2) | (v ? 2 : 0); /* the "has species" flag */
            break;
        case PKF_BK4:
            wbe16(d + 8, v);
            break;
        default:
            wle16(d + 8, v);
            break;
        }
        return;
    case F_HELD:
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0x88, v);
            break;
        case PKF_XK3:
            wbe16(d + 2, v);
            break;
        case PKF_PK3:
            wle16(d + 0x22, v);
            break;
        case PKF_BK4:
            wbe16(d + 0x0A, v);
            break;
        default:
            wle16(d + 0x0A, v);
            break;
        }
        return;
    case F_EXP:
        switch (m->fmt) {
        case PKF_CK3:
            wbe32(d + 0x5C, v);
            break;
        case PKF_XK3:
            wbe32(d + 0x20, v);
            break;
        case PKF_PK3:
            wle32(d + 0x24, v);
            break;
        case PKF_BK4:
            wbe32(d + 0x10, v);
            break;
        default:
            wle32(d + 0x10, v);
            break;
        }
        {
            int o = stored_level_off(m);
            if (o >= 0) d[o] = pk_level_for(pk_growth(m), v);
        }
        return;
    case F_LEVEL: {
        int o = stored_level_off(m);
        uint32_t e = pk_exp_for(pk_growth(m), v < 1 ? 1 : v);
        pk_set(m, F_EXP, e);
        if (o >= 0) d[o] = v < 1 ? 1 : v;
        return;
    }
    case F_PID:
        switch (m->fmt) {
        case PKF_CK3:
            wbe32(d + 4, v);
            break;
        case PKF_XK3:
            wbe32(d + 0x28, v);
            break;
        case PKF_PK3:
        case PKF_RK4:
            wle32(d, v);
            break;
        default:
            wbe32(d, v);
            break;
        }
        return;
    case F_TID:
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0x16, v);
            break;
        case PKF_XK3:
            wbe16(d + 0x26, v);
            break;
        case PKF_PK3:
            wle16(d + 4, v);
            break;
        case PKF_BK4:
            wbe16(d + 0x0E, v);
            break;
        default:
            wle16(d + 0x0C, v);
            break;
        }
        return;
    case F_SID:
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0x14, v);
            break;
        case PKF_XK3:
            wbe16(d + 0x24, v);
            break;
        case PKF_PK3:
            wle16(d + 6, v);
            break;
        case PKF_BK4:
            wbe16(d + 0x0C, v);
            break;
        default:
            wle16(d + 0x0E, v);
            break;
        }
        return;
    case F_FRIEND:
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0xB0, v);
            break;
        case PKF_XK3:
            wbe16(d + 6, v);
            break;
        case PKF_PK3:
            d[0x29] = v;
            break;
        default:
            d[0x14] = v;
            break;
        }
        return;
    case F_EGG:
        switch (m->fmt) {
        case PKF_CK3:
            d[0xCB] = v ? 1 : 0;
            break;
        case PKF_XK3:
            d[0x1D] = (d[0x1D] & ~0x80) | (v ? 0x80 : 0);
            break;
        case PKF_PK3:
            set_iv32(m, (iv32(m) & ~(1u << 30)) | (v ? 1u << 30 : 0));
            break;
        case PKF_BK4:
            set_iv32(m, (iv32(m) & ~2u) | (v ? 2u : 0));
            break;
        default:
            set_iv32(m, (iv32(m) & ~(1u << 30)) | (v ? 1u << 30 : 0));
            break;
        }
        return;
    case F_ABILITY:
        switch (m->fmt) {
        case PKF_CK3:
            d[0xCC] = v ? 1 : 0;
            break;
        case PKF_XK3:
            d[0x1D] = (d[0x1D] & ~0x40) | (v ? 0x40 : 0);
            break;
        case PKF_PK3:
            set_iv32(m, (iv32(m) & 0x7FFFFFFFu) | (v ? 0x80000000u : 0));
            break;
        default:
            d[0x15] = v;
            break;
        }
        return;
    default:
        break;
    }
    if (f >= F_MOVE && f < F_PP) {
        i = f - F_MOVE;
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0x78 + 4 * i, v);
            break;
        case PKF_XK3:
            wbe16(d + 0x80 + 4 * i, v);
            break;
        case PKF_PK3:
            wle16(d + 0x2C + 2 * i, v);
            break;
        case PKF_BK4:
            wbe16(d + 0x28 + 2 * i, v);
            break;
        default:
            wle16(d + 0x28 + 2 * i, v);
            break;
        }
    } else if (f >= F_PP && f < F_PPUP) {
        i = f - F_PP;
        switch (m->fmt) {
        case PKF_CK3:
            d[0x7A + 4 * i] = v;
            break;
        case PKF_XK3:
            d[0x82 + 4 * i] = v;
            break;
        case PKF_PK3:
            d[0x34 + i] = v;
            break;
        default:
            d[0x30 + i] = v;
            break;
        }
    } else if (f >= F_PPUP && f < F_IV) {
        i = f - F_PPUP;
        switch (m->fmt) {
        case PKF_CK3:
            d[0x7B + 4 * i] = v;
            break;
        case PKF_XK3:
            d[0x83 + 4 * i] = v;
            break;
        case PKF_PK3:
            d[0x28] = (d[0x28] & ~(3 << (2 * i))) | (v << (2 * i));
            break;
        default:
            d[0x34 + i] = v;
            break;
        }
    } else if (f >= F_IV && f < F_EV) {
        i = f - F_IV;
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0xA4 + 2 * i, v);
            break;
        case PKF_XK3:
            d[0xA8 + i] = v;
            break;
        case PKF_BK4:
            set_iv32(m, (iv32(m) & ~(31u << IVSH_BK[i])) | ((uint32_t)v << IVSH_BK[i]));
            break;
        default:
            set_iv32(m, (iv32(m) & ~(31u << IVSH_LE[i])) | ((uint32_t)v << IVSH_LE[i]));
            break;
        }
    } else if (f >= F_EV && f < F_COUNT) {
        i = f - F_EV;
        switch (m->fmt) {
        case PKF_CK3:
            wbe16(d + 0x98 + 2 * i, v);
            break;
        case PKF_XK3:
            wbe16(d + 0x9C + 2 * i, v);
            break;
        case PKF_PK3:
            d[0x38 + EVB[i]] = v;
            break;
        default:
            d[0x18 + EVB[i]] = v;
            break;
        }
    }
}

/* ----------------------------------------------------------- experience, stats */
uint32_t pk_exp_for(int growth, int level)
{
    uint64_t n = level, n3 = n * n * n;
    if (level <= 1) return 0;
    switch (growth) {
    case 0:
        return n3;
    case 1:
        if (n <= 50) return n3 * (100 - n) / 50;
        if (n <= 68) return n3 * (150 - n) / 100;
        if (n <= 98) return n3 * ((1911 - 10 * n) / 3) / 500;
        return n3 * (160 - n) / 100;
    case 2:
        if (n <= 15) return n3 * ((n + 1) / 3 + 24) / 50;
        if (n <= 35) return n3 * (n + 14) / 50;
        return n3 * (n / 2 + 32) / 50;
    case 3:
        return (uint32_t)(6 * n3 / 5 - 15 * n * n + 100 * n - 140);
    case 4:
        return 4 * n3 / 5;
    default:
        return 5 * n3 / 4;
    }
}

int pk_level_for(int growth, uint32_t exp)
{
    int l = 1;
    while (l < 100 && exp >= pk_exp_for(growth, l + 1))
        l++;
    return l;
}

int pk_nature(const mon_t *m)
{
    return (int)(pk_get(m, F_PID) % 25);
}

int pk_gender(const mon_t *m)
{
    int s = (int)pk_get(m, F_SPECIES);
    int ratio = gen4(m) ? personal4[s <= 493 ? s : 0][9] : personal3[s <= 386 ? s : 0][9];
    if (ratio == 255) return 2;
    if (ratio == 254) return 1;
    if (ratio == 0) return 0;
    return (pk_get(m, F_PID) & 0xFF) >= (uint32_t)ratio ? 0 : 1;
}

bool pk_shiny(const mon_t *m)
{
    uint32_t pid = (uint32_t)pk_get(m, F_PID);
    return ((pid >> 16) ^ (pid & 0xFFFF) ^ pk_get(m, F_TID) ^ pk_get(m, F_SID)) < 8;
}

int pk_ability_id(const mon_t *m)
{
    int s = (int)pk_get(m, F_SPECIES);
    if (gen4(m)) return (int)pk_get(m, F_ABILITY);
    const uint8_t *p = personal3[s <= 386 ? s : 0];
    int a = p[7 + (pk_get(m, F_ABILITY) ? 1 : 0)];
    return a ? a : p[7];
}

int pk_stat(const mon_t *m, int i)
{
    int s = (int)pk_get(m, F_SPECIES);
    const uint8_t *p = gen4(m) ? personal4[s <= 493 ? s : 0] : personal3[s <= 386 ? s : 0];
    static const int col[6] = {0, 1, 2, 4, 5, 3}; /* personal order is HP Atk Def Spe SpA SpD */
    int base = p[col[i]];
    int lv = (int)pk_get(m, F_LEVEL);
    int iv = (int)pk_get(m, F_IV + i), ev = (int)pk_get(m, F_EV + i);
    int v = (2 * base + iv + ev / 4) * lv / 100;
    if (i == 0) return base == 1 ? 1 : v + lv + 10; /* Shedinja */
    v += 5;
    static const int sidx[5] = {1, 2, 5, 3, 4}; /* the stat each nature column raises / lowers */
    int n = pk_nature(m), up = sidx[n / 5], dn = sidx[n % 5];
    if (up != dn) {
        if (i == up)
            v = v * 110 / 100;
        else if (i == dn)
            v = v * 90 / 100;
    }
    return v;
}

bool pk_has_stats(const mon_t *m)
{
    return m->fmt == PKF_CK3 || m->fmt == PKF_XK3 || (m->fmt == PKF_BK4 && m->size > 136);
}

void pk_recalc(mon_t *m)
{
    uint8_t *d = m->d;
    int st[6];
    for (int i = 0; i < 6; i++)
        st[i] = pk_stat(m, i);
    switch (m->fmt) {
    case PKF_CK3:
        wbe16(d + 0x8A, st[0]);
        wbe16(d + 0x8C, st[0]);
        wbe16(d + 0x8E, st[1]);
        wbe16(d + 0x90, st[2]);
        wbe16(d + 0x92, st[3]);
        wbe16(d + 0x94, st[4]);
        wbe16(d + 0x96, st[5]);
        break;
    case PKF_XK3:
        wbe16(d + 4, st[0]);
        wbe16(d + 0x90, st[0]);
        wbe16(d + 0x92, st[1]);
        wbe16(d + 0x94, st[2]);
        wbe16(d + 0x96, st[3]);
        wbe16(d + 0x98, st[4]);
        wbe16(d + 0x9A, st[5]);
        break;
    case PKF_BK4:
        if (m->size > 136) {
            wbe16(d + 0x8E, st[0]);
            wbe16(d + 0x90, st[0]);
            wbe16(d + 0x92, st[1]);
            wbe16(d + 0x94, st[2]);
            wbe16(d + 0x96, st[5]);
            wbe16(d + 0x98, st[3]);
            wbe16(d + 0x9A, st[4]);
        }
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------- text */
static const char GBA_PUNCT[] =
    " !?.-,/"; /* the Gen 3 (international) bytes we can write: 0x00 0xAB 0xAC 0xAD 0xAE 0xB8 0xBA */
static const uint8_t GBA_PUNCT_B[] = {0x00, 0xAB, 0xAC, 0xAD, 0xAE, 0xB8, 0xBA};

static char gba_to_ascii(uint8_t b)
{
    if (b >= 0xA1 && b <= 0xAA) return '0' + (b - 0xA1);
    if (b >= 0xBB && b <= 0xD4) return 'A' + (b - 0xBB);
    if (b >= 0xD5 && b <= 0xEE) return 'a' + (b - 0xD5);
    for (int i = 0; i < 7; i++)
        if (b == GBA_PUNCT_B[i]) return GBA_PUNCT[i];
    return 0;
}
static int ascii_to_gba(char c)
{
    if (c >= '0' && c <= '9') return 0xA1 + (c - '0');
    if (c >= 'A' && c <= 'Z') return 0xBB + (c - 'A');
    if (c >= 'a' && c <= 'z') return 0xD5 + (c - 'a');
    for (int i = 0; i < 7; i++)
        if (c == GBA_PUNCT[i]) return GBA_PUNCT_B[i];
    return -1;
}

typedef struct {
    int off, bytes, maxch;
} tfield_t;
static tfield_t tfield(const mon_t *m, pktext_t w)
{
    switch (m->fmt) {
    case PKF_CK3:
        return w == T_NICK ? (tfield_t){0x44, 22, 10} : (tfield_t){0x18, 22, 10};
    case PKF_XK3:
        return w == T_NICK ? (tfield_t){0x64, 22, 10} : (tfield_t){0x38, 22, 10};
    case PKF_PK3:
        return w == T_NICK ? (tfield_t){0x08, 10, 10} : (tfield_t){0x14, 7, 7};
    default:
        return w == T_NICK ? (tfield_t){0x48, 22, 10} : (tfield_t){0x68, 16, 7};
    }
}

int pk_max_text(const mon_t *m, pktext_t w)
{
    return tfield(m, w).maxch;
}

static uint16_t u16at(const mon_t *m, int o)
{
    return m->fmt == PKF_RK4 ? le16(m->d + o) : be16(m->d + o);
}

/* Decodes into out; returns false when something couldn't be shown faithfully. */
static bool decode_text(const mon_t *m, pktext_t w, char *out, size_t n)
{
    tfield_t t = tfield(m, w);
    size_t k = 0;
    bool ok = true;
    if (m->fmt == PKF_PK3) {
        if (m->d[0x12] == 1) ok = false; /* Japanese */
        for (int i = 0; i < t.bytes && m->d[t.off + i] != 0xFF && k + 1 < n; i++) {
            char c = gba_to_ascii(m->d[t.off + i]);
            if (!c) {
                c = '?';
                ok = false;
            }
            out[k++] = c;
        }
    } else if (gen4(m)) {
        for (int i = 0; i < t.bytes; i += 2) {
            uint16_t v = u16at(m, t.off + i);
            if (v == 0xFFFF) break;
            if (k + 1 >= n) break;
            char c = v < g4_table_len ? g4_to_ascii[v] : 0;
            if (!c) {
                c = '?';
                ok = false;
            }
            out[k++] = c;
        }
    } else {
        for (int i = 0; i < t.bytes; i += 2) {
            uint16_t v = be16(m->d + t.off + i);
            if (!v) break;
            if (k + 1 >= n) break;
            if (v < 32 || v > 126) {
                out[k++] = '?';
                ok = false;
            } else
                out[k++] = (char)v;
        }
    }
    out[k] = 0;
    return ok;
}

void pk_get_text(const mon_t *m, pktext_t w, char *out, size_t n)
{
    decode_text(m, w, out, n);
}
bool pk_text_ok(const mon_t *m, pktext_t w)
{
    char b[40];
    return decode_text(m, w, b, sizeof b);
}

void pk_set_text(mon_t *m, pktext_t w, const char *s)
{
    tfield_t t = tfield(m, w);
    uint8_t *p = m->d + t.off;
    int n = 0;
    uint16_t units[16];
    uint8_t gba[12];
    for (; s[n] && n < t.maxch; n++) {
        unsigned char c = s[n];
        if (m->fmt == PKF_PK3) {
            int g = ascii_to_gba(c);
            gba[n] = g < 0 ? 0xAC : g;
        } else if (gen4(m)) {
            units[n] = c < 128 && ascii_to_g4[c] != 0xFFFF ? ascii_to_g4[c]
                       : ascii_to_g4['?'] != 0xFFFF        ? ascii_to_g4['?']
                                                           : 0x1DE;
        } else
            units[n] = c >= 32 && c < 127 ? c : '?';
    }
    if (m->fmt == PKF_PK3) {
        memset(p, 0xFF, t.bytes);
        memcpy(p, gba, n);
    } else {
        memset(p, gen4(m) ? 0xFF : 0, t.bytes);
        for (int i = 0; i < n; i++) {
            if (m->fmt == PKF_RK4)
                wle16(p + 2 * i, units[i]);
            else
                wbe16(p + 2 * i, units[i]);
        }
        if (n * 2 < t.bytes) {
            if (m->fmt == PKF_RK4)
                wle16(p + 2 * n, 0xFFFF);
            else if (m->fmt == PKF_BK4)
                wbe16(p + 2 * n, 0xFFFF);
        }
        if (w == T_NICK && m->fmt == PKF_RK4) wle32(m->d + 0x38, le32(m->d + 0x38) | 0x80000000u); /* "is nicknamed" */
        if (w == T_NICK && m->fmt == PKF_BK4) wbe32(m->d + 0x38, be32(m->d + 0x38) | 1u);
        if (w == T_NICK && (m->fmt == PKF_CK3 || m->fmt == PKF_XK3)) { /* the displayed copy */
            memcpy(m->d + (m->fmt == PKF_CK3 ? 0x2E : 0x4E), p, t.bytes);
        }
    }
}

bool pk_nicknamed(const mon_t *m)
{
    if (m->fmt == PKF_RK4) return (le32(m->d + 0x38) >> 31) & 1;
    if (m->fmt == PKF_BK4) return be32(m->d + 0x38) & 1;
    char nick[40];
    int s = (int)pk_get(m, F_SPECIES);
    decode_text(m, T_NICK, nick, sizeof nick);
    return strcasecmp(nick, s >= 0 && s < n_species ? species_names[s] : "") != 0;
}

void pk_reset_nick(mon_t *m)
{
    int s = (int)pk_get(m, F_SPECIES);
    char nm[40];
    snprintf(nm, sizeof nm, "%s", s > 0 && s < n_species ? species_names[s] : "");
    if (m->fmt == PKF_PK3)
        for (char *c = nm; *c; c++)
            *c = toupper((unsigned char)*c);
    pk_set_text(m, T_NICK, nm);
    if (m->fmt == PKF_RK4) wle32(m->d + 0x38, le32(m->d + 0x38) & 0x7FFFFFFFu);
    if (m->fmt == PKF_BK4) wbe32(m->d + 0x38, be32(m->d + 0x38) & ~1u);
}

/* ----------------------------------------------------------- files */
const char *pk_ext(pkfmt_t f)
{
    static const char *const E[] = {"ck3", "xk3", "pk3", "bk4", "rk4"};
    return E[f];
}

int pk_to_plain(const mon_t *m, uint8_t *out)
{
    memcpy(out, m->d, m->size);
    switch (m->fmt) {
    case PKF_PK3:
        wle16(out + 0x1C, sum16(out + 32, 48, false));
        break;
    case PKF_BK4:
        wbe16(out + 6, sum16(out + 8, 128, true));
        break;
    case PKF_RK4:
        wle16(out + 6, sum16(out + 8, 128, false));
        break;
    default:
        break;
    }
    return m->size;
}

bool pk_from_plain(mon_t *m, pkfmt_t f, const uint8_t *b, size_t n, bool party)
{
    int want = pk_slot_size(f, party);
    if (f == PKF_PK3 && n == 100) n = 80; /* PKHeX's party-size .pk3: the stored part is the first 80 bytes */
    if (f == PKF_BK4 && n == 220 && !party) n = 136;
    if (f == PKF_BK4 && n == 136 && party) { /* a box Pokemon going into the party: no battle stats yet */
        memset(m, 0, sizeof *m);
        m->fmt = f;
        m->size = 220;
        memcpy(m->d, b, 136);
    } else {
        if ((int)n != want) return false;
        memset(m, 0, sizeof *m);
        m->fmt = f;
        m->size = want;
        memcpy(m->d, b, want);
    }
    int s = (int)pk_get(m, F_SPECIES);
    if (s < 1 || s > pk_max(m, F_SPECIES)) return false;
    if (f == PKF_PK3) m->d[0x13] |= 2;
    if (m->fmt == PKF_BK4 && m->size > 136 && !pk_get(m, F_LEVEL))
        pk_set(m, F_LEVEL, pk_level_for(pk_growth(m), (uint32_t)pk_get(m, F_EXP)));
    if (pk_has_stats(m)) pk_recalc(m);
    return true;
}

bool pk_shadow(const mon_t *m)
{
    if (m->fmt == PKF_CK3) return be16(m->d + 0xD8) != 0;
    if (m->fmt == PKF_XK3) return be16(m->d + 0xBA) != 0;
    return false;
}
