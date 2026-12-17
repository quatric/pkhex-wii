/* Host-side checks of the Pokemon and save code (no Wii needed).
 *   host_test                 self-contained checks
 *   host_test mons.txt        also compares every Pokemon in a vector file made by tools/crosscheck (PKHeX) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "pk.h"
#include "save.h"

static int fails, checks;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) {                                                                                                    \
            if (fails++ < 40) {                                                                                        \
                printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                            \
                printf(__VA_ARGS__);                                                                                   \
                printf("\n");                                                                                          \
            }                                                                                                          \
        }                                                                                                              \
    } while (0)

static int hexval(char c)
{
    return c <= '9' ? c - '0' : (c | 32) - 'a' + 10;
}

static void vectors(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        printf("can't open %s\n", path);
        fails++;
        return;
    }
    static char line[4096];
    int n = 0;
    while (fgets(line, sizeof line, f)) {
        char fmts[8], *hex, *p;
        long v[64] = {0};
        if (sscanf(line, "%7s", fmts) != 1) continue;
        pkfmt_t fmt = !strcmp(fmts, "CK3")   ? PKF_CK3
                      : !strcmp(fmts, "XK3") ? PKF_XK3
                      : !strcmp(fmts, "PK3") ? PKF_PK3
                      : !strcmp(fmts, "BK4") ? PKF_BK4
                                             : PKF_RK4;
        hex = line + strlen(fmts) + 1;
        size_t hl = strcspn(hex, " ");
        uint8_t raw[PK_MAX];
        for (size_t i = 0; i < hl / 2; i++)
            raw[i] = hexval(hex[2 * i]) << 4 | hexval(hex[2 * i + 1]);
        p = hex + hl;
        int nv = 0;
        for (; nv < 37; nv++) { /* exactly the numeric fields: a nickname may start with a digit */
            char *e;
            long x = strtol(p, &e, 10);
            if (e == p) break;
            v[nv] = x;
            p = e;
        }
        char nick[64] = "", ot[64] = "";
        sscanf(p, " %63s %63s", nick, ot);
        mon_t m;
        CHECK(pk_decode(&m, fmt, raw, (int)(hl / 2)), "%s #%d: decode refused size %zu", fmts, n, hl / 2);
        CHECK(pk_present(fmt, raw), "%s #%d: not present", fmts, n);
        int k = 0;
        CHECK(pk_get(&m, F_SPECIES) == v[k], "%s #%d species %lld vs %ld", fmts, n, (long long)pk_get(&m, F_SPECIES),
              v[k]);
        k++;
        CHECK(pk_get(&m, F_HELD) == v[k], "%s #%d held %lld vs %ld", fmts, n, (long long)pk_get(&m, F_HELD), v[k]);
        k++;
        CHECK(pk_get(&m, F_EXP) == v[k], "%s #%d exp %lld vs %ld", fmts, n, (long long)pk_get(&m, F_EXP), v[k]);
        k++;
        CHECK(pk_get(&m, F_LEVEL) == v[k], "%s #%d level %lld vs %ld (exp %lld growth %d)", fmts, n,
              (long long)pk_get(&m, F_LEVEL), v[k], (long long)pk_get(&m, F_EXP), pk_growth(&m));
        k++;
        CHECK(pk_get(&m, F_PID) == (uint32_t)v[k], "%s #%d pid", fmts, n);
        k++;
        CHECK(pk_get(&m, F_TID) == v[k], "%s #%d tid", fmts, n);
        k++;
        CHECK(pk_get(&m, F_SID) == v[k], "%s #%d sid", fmts, n);
        k++;
        CHECK(pk_get(&m, F_FRIEND) == v[k], "%s #%d friend", fmts, n);
        k++;
        CHECK(pk_get(&m, F_EGG) == v[k], "%s #%d egg", fmts, n);
        k++;
        CHECK(pk_get(&m, F_ABILITY) == v[k], "%s #%d ability %lld vs %ld", fmts, n, (long long)pk_get(&m, F_ABILITY),
              v[k]);
        k++;
        for (int i = 0; i < 4; i++, k++)
            CHECK(pk_get(&m, F_MOVE + i) == v[k], "%s #%d move%d", fmts, n, i);
        for (int i = 0; i < 4; i++, k++)
            CHECK(pk_get(&m, F_PP + i) == v[k], "%s #%d pp%d", fmts, n, i);
        for (int i = 0; i < 4; i++, k++)
            CHECK(pk_get(&m, F_PPUP + i) == v[k], "%s #%d ppup%d", fmts, n, i);
        for (int i = 0; i < 6; i++, k++)
            CHECK(pk_get(&m, F_IV + i) == v[k], "%s #%d iv%d %lld vs %ld", fmts, n, i, (long long)pk_get(&m, F_IV + i),
                  v[k]);
        for (int i = 0; i < 6; i++, k++)
            CHECK(pk_get(&m, F_EV + i) == v[k], "%s #%d ev%d", fmts, n, i);
        CHECK(pk_nature(&m) == v[k], "%s #%d nature", fmts, n);
        k++;
        CHECK(pk_gender(&m) == v[k], "%s #%d gender %d vs %ld", fmts, n, pk_gender(&m), v[k]);
        k++;
        CHECK(pk_shiny(&m) == v[k], "%s #%d shiny", fmts, n);
        k++;
        char t[64];
        pk_get_text(&m, T_NICK, t, sizeof t);
        /* PKHeX shows a Gen 3 egg's name in the nickname slot, so only compare that for hatched Pokemon */
        if (fmt != PKF_PK3 || !pk_get(&m, F_EGG))
            CHECK(!strcmp(t, nick), "%s #%d nickname '%s' vs '%s'", fmts, n, t, nick);
        pk_get_text(&m, T_OT, t, sizeof t);
        CHECK(!strcmp(t, ot), "%s #%d ot '%s' vs '%s'", fmts, n, t, ot);
        /* re-encoding must give back the bytes PKHeX wrote */
        uint8_t back[PK_MAX];
        pk_encode(&m, back);
        CHECK(!memcmp(back, raw, hl / 2), "%s #%d re-encode differs", fmts, n);
        n++;
    }
    fclose(f);
    printf("%d Pokemon compared with PKHeX\n", n);
}

static void own(void)
{
    /* experience: known values from the games */
    CHECK(pk_exp_for(0, 100) == 1000000, "medium fast 100");
    CHECK(pk_exp_for(4, 100) == 800000, "fast 100");
    CHECK(pk_exp_for(5, 100) == 1250000, "slow 100");
    CHECK(pk_exp_for(3, 100) == 1059860, "medium slow 100");
    CHECK(pk_exp_for(1, 100) == 600000, "erratic 100");
    CHECK(pk_exp_for(2, 100) == 1640000, "fluctuating 100");
    CHECK(pk_level_for(0, 999999) == 99 && pk_level_for(0, 1000000) == 100, "level boundaries");
    /* PK3 round trip and text */
    mon_t m;
    pk_clear(&m, PKF_PK3, 80);
    pk_set(&m, F_SPECIES, 25);
    pk_set(&m, F_PID, 0x12345678);
    pk_set_text(&m, T_NICK, "Pika-Chu");
    pk_set_text(&m, T_OT, "ASH");
    pk_set(&m, F_IV + 2, 31);
    uint8_t raw[80];
    mon_t m2;
    pk_encode(&m, raw);
    CHECK(pk_present(PKF_PK3, raw), "PK3 present flag");
    CHECK(pk_decode(&m2, PKF_PK3, raw, 80) && pk_get(&m2, F_SPECIES) == 25 && pk_get(&m2, F_IV + 2) == 31,
          "PK3 round trip");
    char t[40];
    pk_get_text(&m2, T_NICK, t, sizeof t);
    CHECK(!strcmp(t, "Pika-Chu"), "PK3 nick '%s'", t);
    /* stats: a level 50 Pikachu with 31 IVs and no EVs, hardy: HP 110 / Atk 63? checked against the formula by hand */
    pk_clear(&m, PKF_CK3, 312);
    pk_set(&m, F_SPECIES, 25);
    pk_set(&m, F_PID, 25 * 7); /* nature 0, Hardy */
    pk_set(&m, F_LEVEL, 50);
    for (int i = 0; i < 6; i++)
        pk_set(&m, F_IV + i, 31);
    CHECK(pk_stat(&m, 0) == (2 * 35 + 31) * 50 / 100 + 60, "pikachu HP %d", pk_stat(&m, 0));
    CHECK(pk_stat(&m, 5) == (2 * 90 + 31) * 50 / 100 + 5, "pikachu Spe %d", pk_stat(&m, 5));
    CHECK(pk_get(&m, F_LEVEL) == 50 && pk_get(&m, F_EXP) == pk_exp_for(pk_growth(&m), 50), "set level");
}

int main(int argc, char **argv)
{
    own();
    if (argc > 1) vectors(argv[1]);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
