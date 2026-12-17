/* Saves of the Wii-playable Pokemon games: see save.h. Layouts, crypto and checksums follow PKHeX (GPL-3.0). */
#include "save.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "sha1.h"

#define COLO_SIZE  0x60000u
#define XD_SIZE    0x56000u
#define BOX_SIZE   0x76000u
#define BR_SIZE    0x380000u
#define RANCH_DP   0x54000u
#define RANCH_PT   0x7C000u
#define GCI_HDR    0x40u

#define COLO_SLOT  0x1E000u
#define COLO_START 0x6000u
#define XD_SLOT    0x28000u
#define XD_START   0x6000u
#define BR_HALF    0x1C0000u
#define BR_SLOT    0x6FF00u

void sv_init(pksave_t *s)
{
    memset(s, 0, sizeof *s);
}
void sv_free(pksave_t *s)
{
    free(s->cont);
    free(s->work);
    memset(s, 0, sizeof *s);
}

/* ----------------------------------------------------------- crypto */
static void genius_adv(uint16_t k[4])
{
    uint32_t k3 = k[3] + 0x13u, k2 = k[2] + 0x17u, k1 = k[1] + 0x29u, k0 = k[0] + 0x43u;
    k[3] = ((k0 >> 12) & 0xF) | ((k1 >> 8) & 0xF0) | ((k2 >> 4) & 0xF00) | (k3 & 0xF000);
    k[2] = ((k0 >> 8) & 0xF) | ((k1 >> 4) & 0xF0) | (k2 & 0xF00) | ((k3 << 4) & 0xF000);
    k[1] = ((k0 >> 4) & 0xF) | (k1 & 0xF0) | ((k2 << 4) & 0xF00) | ((k3 << 8) & 0xF000);
    k[0] = (k0 & 0xF) | ((k1 << 4) & 0xF0) | ((k2 << 8) & 0xF00) | ((k3 << 12) & 0xF000);
}
/* keys are the 8 bytes at key_off; data runs from d0 for dlen bytes (a multiple of 8) */
static void genius(uint8_t *buf, int key_off, int d0, size_t dlen, int dir)
{
    uint16_t k[4];
    for (int i = 0; i < 4; i++)
        k[i] = be16(buf + key_off + 2 * i);
    for (size_t i = 0; i + 8 <= dlen;) {
        for (int j = 0; j < 4; j++, i += 2) {
            uint16_t v = be16(buf + d0 + i);
            v = dir < 0 ? (uint16_t)(v - k[j]) : (uint16_t)(v + k[j]);
            wbe16(buf + d0 + i, v);
        }
        genius_adv(k);
    }
}

static void sha1_of(const uint8_t *d, size_t n, uint8_t out[20])
{
    sha1_t c;
    sha1_init(&c);
    sha1_update(&c, d, n);
    sha1_final(&c, out);
}

/* Colosseum: SHA-1 chained XOR over the slot */
static void colo_crypt(uint8_t *slot, bool decrypt)
{
    uint8_t dig[20], h[20];
    for (int i = 0; i < 20; i++)
        dig[i] = ~slot[COLO_SLOT - 20 + i];
    uint8_t *p = slot + 0x18;
    size_t left = COLO_SLOT - 20 - 0x18;
    while (left >= 20) {
        if (decrypt) sha1_of(p, 20, h);
        for (int j = 0; j < 20; j++)
            p[j] ^= dig[j];
        if (!decrypt) sha1_of(p, 20, h);
        memcpy(dig, h, 20);
        p += 20;
        left -= 20;
    }
}
static int32_t colo_header_chk(const uint8_t *hdr, const uint8_t *hash)
{
    uint32_t r = 0;
    for (int i = 0; i < 0x18; i += 4)
        r -= be32(hdr + i);
    r -= be32(hdr + 0x18) ^ ~be32(hash);
    r -= be32(hdr + 0x1C) ^ ~be32(hash + 4);
    return (int32_t)r;
}
static void colo_set_chk(uint8_t *d)
{
    wbe32(d + 0x0C, 0);
    sha1_of(d, COLO_SLOT - 40, d + COLO_SLOT - 20);
    wbe32(d + 0x0C, (uint32_t)colo_header_chk(d, d + COLO_SLOT - 20));
}
static void colo_chk_ok(const uint8_t *d, bool *hdr, bool *body)
{
    uint8_t t[0x20], h[20];
    uint8_t *tmp = malloc(COLO_SLOT - 40);
    *hdr = *body = false;
    if (!tmp) return;
    memcpy(t, d, 0x20);
    uint32_t old = be32(d + 0x0C);
    memcpy(tmp, d, COLO_SLOT - 40);
    wbe32(tmp + 0x0C, 0); /* hashed with the header checksum zeroed, as PKHeX does */
    wbe32(t + 0x0C, 0);
    sha1_of(tmp, COLO_SLOT - 40, h);
    free(tmp);
    *hdr = (uint32_t)colo_header_chk(t, h) == old;
    *body = !memcmp(h, d + COLO_SLOT - 20, 20);
}

/* XD */
static void xd_set_chk(uint8_t *d, uint32_t sub0)
{
    uint32_t hc = 0;
    for (int i = 0; i < 8; i++)
        hc += d[i];
    wbe32(d + 0xA8 + sub0 + 0x38, hc);
    memset(d + 0x10, 0, 0x10);
    uint32_t chk[4];
    uint32_t dt = 8;
    for (int i = 0; i < 4; i++) {
        uint32_t v = 0, end = dt + 0x9FF4;
        for (uint32_t j = dt; j < end; j += 2)
            v += be16(d + j);
        dt = end;
        chk[i] = v;
    }
    uint16_t nc[8];
    for (int i = 0; i < 4; i++) {
        nc[i * 2] = chk[i] >> 16;
        nc[i * 2 + 1] = chk[i];
    }
    for (int i = 0; i < 8; i++)
        wbe16(d + 0x10 + 2 * i, nc[7 - i]);
}
static void xd_chk_ok(const uint8_t *d, uint32_t sub0, bool *hdr, bool *body)
{
    uint8_t *t = malloc(XD_SLOT);
    *hdr = *body = false;
    if (!t) return;
    memcpy(t, d, XD_SLOT);
    xd_set_chk(t, sub0);
    *hdr = be32(t + 0xA8 + sub0 + 0x38) == be32(d + 0xA8 + sub0 + 0x38);
    *body = !memcmp(t + 0x10, d + 0x10, 0x10);
    free(t);
}

/* Battle Revolution: per-bit counts of the big-endian u16s */
static void br_sums(const uint8_t *p, size_t n, uint32_t c[16])
{
    memset(c, 0, 16 * sizeof c[0]);
    for (size_t i = 0; i + 2 <= n; i += 2) {
        uint32_t v = be16(p + i);
        for (int b = 0; b < 16; b++)
            c[b] += (v >> b) & 1;
    }
}
static bool br_verify(uint8_t *c, size_t off, size_t len, size_t chk)
{
    uint32_t orig[16], now[16];
    for (int i = 0; i < 16; i++)
        orig[i] = be32(c + chk + 4 * i);
    memset(c + chk, 0, 64);
    br_sums(c + off, len, now);
    for (int i = 0; i < 16; i++)
        wbe32(c + chk + 4 * i, orig[i]);
    return !memcmp(orig, now, sizeof orig);
}
static void br_set(uint8_t *c, size_t off, size_t len, size_t chk)
{
    uint32_t now[16];
    memset(c + chk, 0, 64);
    br_sums(c + off, len, now);
    for (int i = 0; i < 16; i++)
        wbe32(c + chk + 4 * i, now[i]);
}
static bool br_part_ok(uint8_t *c, size_t base)
{
    return br_verify(c, base, 0x100, base + 8) && br_verify(c, base, BR_HALF, base + BR_HALF - 0x80);
}

/* Box R/S block checksum: 16-bit sum, then its complement from 0xF004 */
static uint32_t box_chk(const uint8_t *p)
{
    uint32_t s = 0;
    for (int i = 0; i < 0x1FF8; i += 2)
        s += be16(p + i);
    s &= 0xFFFF;
    return (s << 16) | ((0xF004u - s) & 0xFFFF);
}

/* ----------------------------------------------------------- load */
static const char *const NAMES[] = {"",
                                    "Pokemon Colosseum",
                                    "Pokemon XD: Gale of Darkness",
                                    "Pokemon Box Ruby & Sapphire",
                                    "Pokemon Battle Revolution",
                                    "My Pokemon Ranch"};
const char *sv_game_name(const pksave_t *s)
{
    return NAMES[s->game];
}

pkfmt_t sv_fmt(const pksave_t *s)
{
    switch (s->game) {
    case G_COLO:
        return PKF_CK3;
    case G_XD:
        return PKF_XK3;
    case G_BOX:
        return PKF_PK3;
    case G_BR:
        return PKF_BK4;
    default:
        return PKF_RK4;
    }
}

static uint32_t xd_trainer(const pksave_t *s)
{
    return s->sub[1] + 0xA8;
}
static uint32_t xd_config(const pksave_t *s)
{
    return s->sub[0] + 0xA8;
}

static bool xd_bounds(pksave_t *s)
{
    uint64_t t = (uint64_t)s->sub[1] + 0xA8, box = (uint64_t)s->sub[2] + 0xA8, cfg = (uint64_t)s->sub[0] + 0xA8;
    return t + 0x30 + 6 * 196 <= XD_SLOT && t + 0x8F0 <= XD_SLOT && t + 0x4C8 + 0x328 + 60 * 4 <= XD_SLOT &&
           box + 8 * (30 * 196 + 0x14) <= XD_SLOT && cfg + 0x40 <= XD_SLOT;
}

static bool load_xd_layout(pksave_t *s)
{
    for (int i = 0; i < 16; i++) {
        s->sublen[i] = be16(s->work + 0x20 + 2 * i);
        s->sub[i] = be16(s->work + 0x40 + 4 * i) | (uint32_t)be16(s->work + 0x40 + 4 * i + 2) << 16;
    }
    s->jp = s->sublen[7] == 0x1E00;
    return xd_bounds(s);
}

static int latest_slot(const uint8_t *c, size_t start, size_t size, int count)
{
    int ctr = -1, idx = -1;
    for (int i = 0; i < count; i++) {
        int v = (int32_t)be32(c + start + i * size + 4);
        if (v <= ctr) continue;
        ctr = v;
        idx = i;
    }
    return idx;
}

static bool load_colo(pksave_t *s, char *err, size_t en)
{
    for (int i = 0; i < 3; i++)
        if (le32(s->cont + COLO_START + i * COLO_SLOT) != 0x101) {
            snprintf(err, en, "Not a Colosseum save");
            return false;
        }
    s->slot = latest_slot(s->cont, COLO_START, COLO_SLOT, 3);
    if (s->slot < 0) {
        snprintf(err, en, "Not a Colosseum save");
        return false;
    }
    s->wlen = COLO_SLOT;
    s->work = malloc(s->wlen);
    if (!s->work) return false;
    memcpy(s->work, s->cont + COLO_START + s->slot * COLO_SLOT, COLO_SLOT);
    colo_crypt(s->work, true);
    s->jp = s->cont[0] == 0x83;
    return true;
}

static bool load_xd(pksave_t *s, char *err, size_t en)
{
    for (int i = 0; i < 2; i++)
        if ((le32(s->cont + XD_START + i * XD_SLOT) & 0xFFFEFFFFu) != 0x101) {
            snprintf(err, en, "Not an XD save");
            return false;
        }
    s->slot = latest_slot(s->cont, XD_START, XD_SLOT, 2);
    if (s->slot < 0) {
        snprintf(err, en, "Not an XD save");
        return false;
    }
    s->wlen = XD_SLOT;
    s->work = malloc(s->wlen);
    if (!s->work) return false;
    memcpy(s->work, s->cont + XD_START + s->slot * XD_SLOT, XD_SLOT);
    genius(s->work, 8, 0x10, 0x27FD8 - 0x10, -1);
    if (!load_xd_layout(s)) {
        snprintf(err, en, "This XD save's layout looks damaged");
        return false;
    }
    return true;
}

static bool load_box(pksave_t *s, char *err, size_t en)
{
    const uint8_t *c = s->cont;
    uint32_t first = box_chk(c + 0x2004);
    if (first != be32(c + 0x2000)) {
        snprintf(err, en, "Not a Pokemon Box Ruby & Sapphire save");
        return false;
    }
    s->jp = c[0] == 0x83;
    uint32_t cnt[46], best = 0;
    int bi = 0;
    for (int i = 0; i < 46; i++) { /* the two main halves decide which is newest */
        cnt[i] = be32(c + 0x2000 + i * 0x2000 + 8);
        if (cnt[i] > best) {
            best = cnt[i];
            bi = i;
        }
    }
    int act = bi / 23;
    s->nblk = 0;
    for (int pass = 0; pass < 2; pass++) {
        int from = pass == 0 ? act * 23 : 46, n = pass == 0 ? 23 : 12;
        for (int id = 0; id < n; id++) { /* sorted by block id */
            int found = -1;
            for (int i = from; i < from + n; i++)
                if ((int)be32(c + 0x2000 + i * 0x2000 + 4) == id) {
                    found = i;
                    break;
                }
            if (found < 0) {
                snprintf(err, en, "A box block is missing (damaged save)");
                return false;
            }
            s->blk[s->nblk].off = 0x2000 + found * 0x2000;
            s->blk[s->nblk].id = id;
            s->blk[s->nblk].extra = pass == 1;
            s->nblk++;
        }
    }
    s->wlen = 58 * 0x2000;
    s->work = calloc(1, s->wlen);
    if (!s->work) return false;
    for (int i = 0; i < s->nblk; i++) {
        size_t o = (size_t)s->blk[i].id * 0x1FF0 + (s->blk[i].extra ? 23 * 0x2000 : 0);
        memcpy(s->work + o, c + s->blk[i].off + 0xC, 0x1FF0);
    }
    return true;
}

static bool load_br(pksave_t *s, char *err, size_t en)
{
    for (size_t o = 0; o < BR_SIZE; o += BR_HALF)
        genius(s->cont + o, 0, 8, BR_HALF - 8, -1);
    uint32_t a = be32(s->cont + 0x4C), b = be32(s->cont + BR_HALF + 0x4C);
    bool av = br_part_ok(s->cont, 0), bv = br_part_ok(s->cont, BR_HALF);
    if (bv && (!av || b > a))
        s->part = 1;
    else if (av)
        s->part = 0;
    else {
        snprintf(err, en, "Not a Battle Revolution save (checksums don't match)");
        return false;
    }
    s->wlen = BR_SLOT;
    s->work = calloc(1, s->wlen);
    if (!s->work) return false;
    s->slot = -1;
    for (int i = 0; i < 4 && s->slot < 0; i++) {
        const uint8_t *p = s->cont + s->part * BR_HALF + i * BR_SLOT;
        if (be16(p + 0x390)) s->slot = i;
    }
    if (s->slot < 0) s->slot = 0;
    memcpy(s->work, s->cont + s->part * BR_HALF + s->slot * BR_SLOT, BR_SLOT);
    return true;
}

static bool load_ranch(pksave_t *s, char *err, size_t en)
{
    s->wlen = s->clen;
    s->work = malloc(s->wlen);
    if (!s->work) return false;
    memcpy(s->work, s->cont, s->wlen);
    uint64_t cofs = (uint64_t)be32(s->work + 0x34) + 4, endm = (uint64_t)be32(s->work + 0x3C);
    if (cofs + 8 > s->wlen || endm + 4 > s->wlen) {
        snprintf(err, en, "Not a My Pokemon Ranch save");
        return false;
    }
    s->rcount = (int)be32(s->work + cofs);
    s->rbox = (int)cofs + 4;
    if (s->rcount < 0 || (uint64_t)s->rbox + (uint64_t)s->rcount * 164 > s->wlen) {
        snprintf(err, en, "Not a My Pokemon Ranch save");
        return false;
    }
    uint8_t h[20];
    sha1_of(s->work + 20, s->wlen - 20, h);
    if (memcmp(h, s->work, 20)) {
        snprintf(err, en, "My Pokemon Ranch checksum doesn't match");
        return false;
    }
    return true;
}

bool sv_load(pksave_t *s, const uint8_t *buf, size_t len, char *err, size_t en)
{
    sv_init(s);
    err[0] = 0;
    static const struct {
        size_t size;
        pkgame_t g;
    } K[] = {{COLO_SIZE, G_COLO}, {XD_SIZE, G_XD},     {BOX_SIZE, G_BOX},
             {BR_SIZE, G_BR},     {RANCH_DP, G_RANCH}, {RANCH_PT, G_RANCH}};
    size_t hdr = 0;
    pkgame_t g = G_NONE;
    for (int i = 0; i < 6 && g == G_NONE; i++) {
        if (len == K[i].size)
            g = K[i].g;
        else if (len == K[i].size + GCI_HDR && K[i].g >= G_COLO && K[i].g <= G_BOX) {
            g = K[i].g;
            hdr = GCI_HDR;
        }
    }
    if (g == G_NONE) {
        snprintf(err, en, "Not a supported Pokemon save (size 0x%zX)", len);
        return false;
    }
    if (hdr) {
        const char *gc = (const char *)buf;
        bool ok = (g == G_COLO && !memcmp(gc, "GC6", 3)) || (g == G_XD && !memcmp(gc, "GXX", 3)) ||
                  (g == G_BOX && !memcmp(gc, "GPX", 3));
        if (!ok) {
            snprintf(err, en, "This .gci is not a save of that game");
            return false;
        }
        memcpy(s->hdr, buf, hdr);
    }
    s->hdrlen = hdr;
    s->game = g;
    s->clen = len - hdr;
    s->cont = malloc(s->clen);
    if (!s->cont) {
        snprintf(err, en, "Out of memory");
        return false;
    }
    memcpy(s->cont, buf + hdr, s->clen);
    bool ok = g == G_COLO  ? load_colo(s, err, en)
              : g == G_XD  ? load_xd(s, err, en)
              : g == G_BOX ? load_box(s, err, en)
              : g == G_BR  ? load_br(s, err, en)
                           : load_ranch(s, err, en);
    if (!ok) {
        if (!err[0]) snprintf(err, en, "Can't read this save");
        sv_free(s);
        return false;
    }
    return true;
}

bool sv_checksums_ok(const pksave_t *s, char *info, size_t n)
{
    bool h = true, b = true;
    switch (s->game) {
    case G_COLO:
        colo_chk_ok(s->work, &h, &b);
        break;
    case G_XD:
        xd_chk_ok(s->work, s->sub[0], &h, &b);
        break;
    case G_BOX:
        for (int i = 0; i < s->nblk; i++)
            if (box_chk(s->cont + s->blk[i].off + 4) != be32(s->cont + s->blk[i].off)) b = false;
        break;
    case G_BR:
        break; /* load only succeeds when they match */
    default:
        break; /* Ranch: likewise */
    }
    if (info)
        snprintf(info, n, "Header checksum %s, body checksum %s.", h ? "valid" : "INVALID", b ? "valid" : "INVALID");
    return h && b;
}

/* ----------------------------------------------------------- export */
static void save_back(pksave_t *s, uint8_t *c)
{
    switch (s->game) {
    case G_COLO: {
        uint8_t *slot = c + COLO_START + s->slot * COLO_SLOT;
        colo_set_chk(s->work);
        memcpy(slot, s->work, COLO_SLOT);
        colo_crypt(slot, false);
        break;
    }
    case G_XD: {
        uint8_t *slot = c + XD_START + s->slot * XD_SLOT;
        xd_set_chk(s->work, s->sub[0]);
        memcpy(slot, s->work, XD_SLOT);
        genius(slot, 8, 0x10, 0x27FD8 - 0x10, +1);
        break;
    }
    case G_BOX:
        for (int i = 0; i < s->nblk; i++) {
            size_t o = (size_t)s->blk[i].id * 0x1FF0 + (s->blk[i].extra ? 23 * 0x2000 : 0);
            memcpy(c + s->blk[i].off + 0xC, s->work + o, 0x1FF0);
            wbe32(c + s->blk[i].off, box_chk(c + s->blk[i].off + 4));
        }
        break;
    case G_BR: {
        memcpy(c + s->part * BR_HALF + s->slot * BR_SLOT, s->work, BR_SLOT);
        uint8_t *p = c + s->part * BR_HALF;
        br_set(p, 0, 0x100, 8);
        br_set(p, 0, BR_HALF, BR_HALF - 0x80);
        for (size_t o = 0; o < BR_SIZE; o += BR_HALF)
            genius(c + o, 0, 8, BR_HALF - 8, +1);
        break;
    }
    default: {
        memcpy(c, s->work, s->wlen);
        sha1_of(c + 20, s->wlen - 20, c);
        break;
    }
    }
}

uint8_t *sv_export(pksave_t *s, size_t *len, char *err, size_t en)
{
    uint8_t *out = malloc(s->hdrlen + s->clen);
    if (!out) {
        snprintf(err, en, "Out of memory");
        return NULL;
    }
    memcpy(out, s->hdr, s->hdrlen);
    uint8_t *c = out + s->hdrlen;
    memcpy(c, s->cont, s->clen);
    save_back(s, c);
    /* Read it back: the result must open, and show what is in memory */
    pksave_t t;
    char e2[120] = "";
    if (!sv_load(&t, out, s->hdrlen + s->clen, e2, sizeof e2)) {
        snprintf(err, en, "Self-check failed: %s", e2);
        free(out);
        return NULL;
    }
    if (s->game == G_BR) sv_select_slot(&t, s->slot);
    bool same = t.game == s->game && t.wlen == s->wlen;
    if (same && s->game == G_RANCH)
        same = !memcmp(t.work + 20, s->work + 20, s->wlen - 20);
    else if (same)
        same = !memcmp(t.work, s->work, s->wlen);
    bool ok = same && sv_checksums_ok(&t, NULL, 0);
    sv_free(&t);
    if (!ok) {
        snprintf(err, en, "Self-check failed: the written save doesn't read back the same");
        free(out);
        return NULL;
    }
    *len = s->hdrlen + s->clen;
    return out;
}

/* ----------------------------------------------------------- storage */
static uint32_t party_off(const pksave_t *s)
{
    switch (s->game) {
    case G_COLO:
        return 0xA8;
    case G_XD:
        return xd_trainer(s) + 0x30;
    default:
        return 0x44C; /* BR */
    }
}
static uint32_t box_base(const pksave_t *s, int box)
{
    switch (s->game) {
    case G_COLO:
        return 0xB90 + 0x24A4 * box + 0x14;
    case G_XD:
        return s->sub[2] + 0xA8 + (30 * 196 + 0x14) * box + 0x14;
    default:
        return 0x978 + 136 * 30 * box; /* BR */
    }
}

int sv_party_max(const pksave_t *s)
{
    return s->game == G_COLO || s->game == G_XD || s->game == G_BR ? 6 : 0;
}

static int slot_bytes(const pksave_t *s, bool party)
{
    return pk_slot_size(sv_fmt(s), party);
}

int sv_party_count(const pksave_t *s)
{
    int n = 0;
    for (int i = 0; i < sv_party_max(s); i++)
        if (pk_present(sv_fmt(s), s->work + party_off(s) + i * slot_bytes(s, true)))
            n++;
        else
            break;
    return n;
}

int sv_box_count(const pksave_t *s)
{
    switch (s->game) {
    case G_COLO:
        return 3;
    case G_XD:
        return 8;
    case G_BOX:
        return 50;
    case G_BR:
        return 18;
    default:
        return (s->rcount + 29) / 30;
    }
}
int sv_box_slots(const pksave_t *s, int box)
{
    (void)s;
    (void)box;
    return 30;
}

static uint8_t *slot_ptr(const pksave_t *s, int box, int slot, int *size)
{
    if (box < 0) {
        *size = slot_bytes(s, true);
        return s->work + party_off(s) + slot * *size;
    }
    if (s->game == G_BOX) {
        int row = slot / 6, col = slot % 6 + (box % 2 ? 6 : 0);
        *size = 80;
        return s->work + 8 + 84 * (box & ~1) * 30 + (row * 12 + col) * 84;
    }
    if (s->game == G_RANCH) {
        *size = 164;
        return s->work + s->rbox + (box * 30 + slot) * 164;
    }
    *size = slot_bytes(s, false);
    return s->work + box_base(s, box) + slot * *size;
}

size_t sv_slot_off(const pksave_t *s, int box, int slot, int *size)
{
    return (size_t)(slot_ptr(s, box, slot, size) - s->work);
}

bool sv_get(const pksave_t *s, int box, int slot, mon_t *m)
{
    int sz;
    uint8_t *p = slot_ptr(s, box, slot, &sz);
    if (s->game == G_RANCH && box * 30 + slot >= s->rcount) {
        pk_clear(m, PKF_RK4, 164);
        return false;
    }
    if (!pk_present(sv_fmt(s), p)) {
        pk_clear(m, sv_fmt(s), sz);
        return false;
    }
    return pk_decode(m, sv_fmt(s), p, sz);
}

bool sv_can_put(const pksave_t *s, int box, int slot)
{
    if (s->game == G_RANCH) return box * 30 + slot < s->rcount;
    if (box < 0) return slot <= sv_party_count(s) && slot < 6;
    return true;
}
bool sv_can_add(const pksave_t *s)
{
    return s->game != G_RANCH;
}

void sv_put(pksave_t *s, int box, int slot, const mon_t *m)
{
    int sz;
    uint8_t *p = slot_ptr(s, box, slot, &sz);
    if (m->size != sz) return;
    pk_encode(m, p);
    if (s->game == G_BOX) memcpy(p + 80, m->d + 4, 4); /* the depositor's TID / SID, from the OT */
    s->modified = true;
}

void sv_remove(pksave_t *s, int box, int slot)
{
    int sz;
    if (s->game == G_RANCH) return;
    if (box < 0) {
        int n = sv_party_count(s);
        for (int i = slot; i < 5; i++) {
            uint8_t *a = slot_ptr(s, -1, i, &sz), *b = slot_ptr(s, -1, i + 1, &sz);
            memcpy(a, b, sz);
        }
        memset(slot_ptr(s, -1, 5, &sz), 0, sz);
        (void)n;
    } else {
        memset(slot_ptr(s, box, slot, &sz), 0, sz + (s->game == G_BOX ? 4 : 0));
    }
    s->modified = true;
}

/* ----------------------------------------------------------- text helpers for the save's own strings */
static void u16be_text(const uint8_t *p, int bytes, char *out, size_t n)
{
    size_t k = 0;
    for (int i = 0; i + 2 <= bytes && k + 1 < n; i += 2) {
        uint16_t v = be16(p + i);
        if (!v || v == 0xFFFF) break;
        out[k++] = v >= 32 && v < 127 ? (char)v : '?';
    }
    out[k] = 0;
}
static void u16be_put(uint8_t *p, int bytes, const char *s, int maxch)
{
    memset(p, 0, bytes);
    for (int i = 0; s[i] && i < maxch && i * 2 + 2 <= bytes - 2; i++)
        wbe16(p + 2 * i, (unsigned char)s[i] >= 32 && (unsigned char)s[i] < 127 ? (unsigned char)s[i] : '?');
}

void sv_box_name(const pksave_t *s, int box, char *out, size_t n)
{
    switch (s->game) {
    case G_COLO:
        u16be_text(s->work + 0xB90 + 0x24A4 * box, 16, out, n);
        break;
    case G_XD:
        u16be_text(s->work + s->sub[2] + 0xA8 + (30 * 196 + 0x14) * box, 16, out, n);
        break;
    case G_BR:
        u16be_text(s->work + 0x58674 + 0x28 * box, 0x28, out, n);
        break;
    default:
        out[0] = 0;
        break;
    }
    if (!out[0]) snprintf(out, n, "BOX %d", box + 1);
}
int sv_box_name_max(const pksave_t *s)
{
    return s->game == G_BR ? 10 : s->game == G_COLO || s->game == G_XD ? 8 : 0;
}
bool sv_set_box_name(pksave_t *s, int box, const char *name)
{
    int mx = sv_box_name_max(s);
    if (!mx) return false;
    switch (s->game) {
    case G_COLO:
        u16be_put(s->work + 0xB90 + 0x24A4 * box, 16, name, mx);
        break;
    case G_XD:
        u16be_put(s->work + s->sub[2] + 0xA8 + (30 * 196 + 0x14) * box, 16, name, mx);
        break;
    default:
        u16be_put(s->work + 0x58674 + 0x28 * box, 0x28, name, mx);
        break;
    }
    s->modified = true;
    return true;
}

/* ----------------------------------------------------------- trainer */
static double play_get(const pksave_t *s)
{
    union
    {
        uint32_t u;
        float f;
    } fl;
    union
    {
        uint64_t u;
        double d;
    } db;
    switch (s->game) {
    case G_COLO:
        fl.u = be32(s->work + 0x28);
        return fl.f;
    case G_XD:
        if (s->jp) {
            fl.u = be32(s->work + xd_config(s) + 0x20);
            return fl.f;
        }
        db.u = (uint64_t)be32(s->work + xd_config(s) + 0x30) << 32 | be32(s->work + xd_config(s) + 0x34);
        return db.d;
    case G_BR:
        db.u = (uint64_t)be32(s->work + 0x388) << 32 | be32(s->work + 0x38C);
        return db.d;
    default:
        return 0;
    }
}
static void play_set(pksave_t *s, double v)
{
    union
    {
        uint32_t u;
        float f;
    } fl;
    union
    {
        uint64_t u;
        double d;
    } db;
    if (v < 0 || v != v) v = 0;
    switch (s->game) {
    case G_COLO:
        fl.f = (float)v;
        wbe32(s->work + 0x28, fl.u);
        break;
    case G_XD:
        if (s->jp) {
            fl.f = (float)v;
            wbe32(s->work + xd_config(s) + 0x20, fl.u);
            break;
        }
        db.d = v;
        wbe32(s->work + xd_config(s) + 0x30, db.u >> 32);
        wbe32(s->work + xd_config(s) + 0x34, (uint32_t)db.u);
        break;
    case G_BR:
        db.d = v;
        wbe32(s->work + 0x388, db.u >> 32);
        wbe32(s->work + 0x38C, (uint32_t)db.u);
        break;
    default:
        break;
    }
}

bool sv_has(const pksave_t *s, trfield_t f)
{
    switch (s->game) {
    case G_COLO:
    case G_XD:
        return f != TR_COUNT;
    case G_BR:
        return f == TR_OT || f == TR_TID || f == TR_SID || f == TR_MONEY || f == TR_HOURS || f == TR_MINUTES ||
               f == TR_SECONDS;
    default:
        return false;
    }
}

static int trainer_base(const pksave_t *s)
{
    return s->game == G_XD ? (int)xd_trainer(s) : 0;
}

int64_t sv_tr_get(const pksave_t *s, trfield_t f)
{
    const uint8_t *d = s->work;
    int t = trainer_base(s);
    switch (f) {
    case TR_TID:
        return s->game == G_COLO ? be16(d + 0xA6)
               : s->game == G_XD ? be16(d + t + 0x2E)
                                 : (d[0x12867] << 8) | d[0x12860];
    case TR_SID:
        return s->game == G_COLO ? be16(d + 0xA4)
               : s->game == G_XD ? be16(d + t + 0x2C)
                                 : (d[0x12865] << 8) | d[0x12866];
    case TR_MONEY:
        return s->game == G_COLO ? be32(d + 0xAFC)
               : s->game == G_XD ? be32(d + t + 0x8E4)
                                 : (d[0x12861] << 16) | (d[0x12862] << 8) | d[0x12863];
    case TR_COUPONS:
        return s->game == G_COLO ? be32(d + 0xB00) : be32(d + t + 0x8E8);
    case TR_HOURS:
        return (int64_t)(play_get(s) / 3600);
    case TR_MINUTES:
        return (int64_t)(play_get(s) / 60) % 60;
    case TR_SECONDS:
        return (int64_t)play_get(s) % 60;
    default:
        return 0;
    }
}
int64_t sv_tr_max(const pksave_t *s, trfield_t f)
{
    switch (f) {
    case TR_TID:
    case TR_SID:
        return 65535;
    case TR_MONEY:
        return s->game == G_BR ? 999999 : 9999999;
    case TR_COUPONS:
        return 999999;
    case TR_HOURS:
        return 9999;
    default:
        return 59;
    }
}
void sv_tr_set(pksave_t *s, trfield_t f, int64_t v)
{
    uint8_t *d = s->work;
    int t = trainer_base(s);
    if (v < 0) v = 0;
    if (v > sv_tr_max(s, f)) v = sv_tr_max(s, f);
    switch (f) {
    case TR_TID:
        if (s->game == G_COLO)
            wbe16(d + 0xA6, v);
        else if (s->game == G_XD)
            wbe16(d + t + 0x2E, v);
        else {
            d[0x12867] = v >> 8;
            d[0x12860] = v;
        }
        break;
    case TR_SID:
        if (s->game == G_COLO)
            wbe16(d + 0xA4, v);
        else if (s->game == G_XD)
            wbe16(d + t + 0x2C, v);
        else {
            d[0x12865] = v >> 8;
            d[0x12866] = v;
        }
        break;
    case TR_MONEY:
        if (s->game == G_COLO)
            wbe32(d + 0xAFC, v);
        else if (s->game == G_XD)
            wbe32(d + t + 0x8E4, v);
        else {
            d[0x12861] = v >> 16;
            d[0x12862] = v >> 8;
            d[0x12863] = v;
        }
        break;
    case TR_COUPONS:
        if (s->game == G_COLO)
            wbe32(d + 0xB00, v);
        else
            wbe32(d + t + 0x8E8, v);
        break;
    case TR_HOURS:
        play_set(s, v * 3600.0 + sv_tr_get(s, TR_MINUTES) * 60 + sv_tr_get(s, TR_SECONDS));
        break;
    case TR_MINUTES:
        play_set(s, sv_tr_get(s, TR_HOURS) * 3600.0 + v * 60 + sv_tr_get(s, TR_SECONDS));
        break;
    case TR_SECONDS:
        play_set(s, sv_tr_get(s, TR_HOURS) * 3600.0 + sv_tr_get(s, TR_MINUTES) * 60 + v);
        break;
    default:
        return;
    }
    s->modified = true;
}

int sv_ot_max(const pksave_t *s)
{
    return s->game == G_BR ? 7 : 7;
}
void sv_ot_get(const pksave_t *s, char *out, size_t n)
{
    switch (s->game) {
    case G_COLO:
        u16be_text(s->work + 0x78, 20, out, n);
        break;
    case G_XD:
        u16be_text(s->work + xd_trainer(s), 20, out, n);
        break;
    case G_BR:
        u16be_text(s->work + 0x390, 16, out, n);
        break;
    default:
        out[0] = 0;
        break;
    }
}
bool sv_ot_set(pksave_t *s, const char *name)
{
    switch (s->game) {
    case G_COLO:
        u16be_put(s->work + 0x78, 20, name, 7);
        u16be_put(s->work + 0x8C, 20, name, 7); /* the second copy */
        break;
    case G_XD:
        u16be_put(s->work + xd_trainer(s), 20, name, 7);
        break;
    case G_BR:
        u16be_put(s->work + 0x390, 16, name, 7);
        break;
    default:
        return false;
    }
    s->modified = true;
    return true;
}

/* ----------------------------------------------------------- Battle Revolution save slots */
int sv_slot_count(const pksave_t *s)
{
    return s->game == G_BR ? 4 : 1;
}
void sv_slot_name(const pksave_t *s, int slot, char *out, size_t n)
{
    const uint8_t *p = slot == s->slot ? s->work : s->cont + s->part * BR_HALF + slot * BR_SLOT;
    u16be_text(p + 0x390, 16, out, n);
    if (!out[0]) snprintf(out, n, "(empty %d)", slot + 1);
}
void sv_select_slot(pksave_t *s, int slot)
{
    if (s->game != G_BR || slot == s->slot || slot < 0 || slot > 3) return;
    memcpy(s->cont + s->part * BR_HALF + s->slot * BR_SLOT, s->work, BR_SLOT);
    s->slot = slot;
    memcpy(s->work, s->cont + s->part * BR_HALF + slot * BR_SLOT, BR_SLOT);
}

/* ----------------------------------------------------------- bags */
typedef struct {
    const char *name;
    int off, n, max;
    const char *list;
} pouch_t;
static const pouch_t COLO_P[] = {{"Items", 0x000, 20, 99, "General"},    {"Key items", 0x050, 43, 1, "Key"},
                                 {"Poke Balls", 0x0FC, 16, 99, "Balls"}, {"TMs", 0x13C, 64, 99, "TM"},
                                 {"Berries", 0x23C, 46, 999, "Berry"},   {"Cologne", 0x2F4, 3, 99, "Cologne"}};
static const pouch_t XD_P[] = {{"Items", 0x000, 30, 999, "General"},         {"Key items", 0x078, 43, 1, "Key"},
                               {"Poke Balls", 0x124, 16, 999, "Balls"},      {"TMs", 0x164, 64, 999, "TM"},
                               {"Berries", 0x264, 46, 999, "Berry"},         {"Cologne", 0x31C, 3, 999, "Cologne"},
                               {"Disc / battle items", 0x328, 60, 1, "Disc"}};

static const pouch_t *pouches(const pksave_t *s, int *n)
{
    if (s->game == G_COLO) {
        *n = 6;
        return COLO_P;
    }
    if (s->game == G_XD) {
        *n = 7;
        return XD_P;
    }
    *n = 0;
    return NULL;
}
static uint8_t *bag_base(const pksave_t *s)
{
    return s->work + (s->game == G_COLO ? 0x7F8 : xd_trainer(s) + 0x4C8);
}

int sv_pouch_count(const pksave_t *s)
{
    int n;
    pouches(s, &n);
    return n;
}
const char *sv_pouch_name(const pksave_t *s, int p)
{
    int n;
    return pouches(s, &n)[p].name;
}
int sv_pouch_size(const pksave_t *s, int p)
{
    int n;
    return pouches(s, &n)[p].n;
}
int sv_pouch_maxcount(const pksave_t *s, int p)
{
    int n;
    return pouches(s, &n)[p].max;
}
void sv_pouch_get(const pksave_t *s, int p, int i, int *item, int *count)
{
    int n;
    const uint8_t *b = bag_base(s) + pouches(s, &n)[p].off + 4 * i;
    *item = be16(b);
    *count = be16(b + 2);
}
void sv_pouch_set(pksave_t *s, int p, int i, int item, int count)
{
    int n;
    const pouch_t *q = &pouches(s, &n)[p];
    uint8_t *b = bag_base(s) + q->off + 4 * i;
    if (count < 0) count = 0;
    if (count > q->max) count = q->max;
    if (!item || !count) item = count = 0;
    wbe16(b, item);
    wbe16(b + 2, count);
    s->modified = true;
}
const uint16_t *sv_pouch_allowed(const pksave_t *s, int p, int *cnt)
{
    static uint16_t tms[50];
    int n;
    const pouch_t *q = &pouches(s, &n)[p];
    if (!strcmp(q->list, "TM")) {
        for (int i = 0; i < 50; i++)
            tms[i] = 289 + i; /* TM01 to TM50 */
        *cnt = 50;
        return tms;
    }
    const char *tag = s->game == G_COLO ? "colo" : "xd";
    const char *want = !strcmp(q->list, "Berry") ? "Berry" : q->list;
    for (const pouch_items_t *e = pouch_items; e->game; e++)
        if (!strcmp(e->game, tag) && !strcmp(e->pouch, want)) {
            *cnt = e->n;
            return e->items;
        }
    *cnt = 0;
    return NULL;
}
const char *sv_item_name(const pksave_t *s, int id)
{
    int n = s->game == G_COLO ? n_items_colo : s->game == G_XD ? n_items_xd : n_items3;
    const char *const *names = s->game == G_COLO ? item_names_colo : s->game == G_XD ? item_names_xd : item_names3;
    return id >= 0 && id < n && names[id][0] ? names[id] : "?";
}
