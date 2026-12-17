/* Command line front end to the save code, for tools/crosscheck.sh:
 *   svtool info <file>           what the save says (same lines as `crosscheck info`)
 *   svtool edit <in> <out>       change a few things, export, and reopen the result */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "save.h"

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n);
    if (fread(b, 1, *n, f) != *n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

static void info(const pksave_t *s)
{
    char t[64], o[64];
    printf("game=%d\n", s->game);
    if (sv_has(s, TR_OT)) {
        sv_ot_get(s, t, sizeof t);
        printf("ot=%s\n", t);
    }
    if (sv_has(s, TR_TID))
        printf("tid=%lld sid=%lld money=%lld\n", (long long)sv_tr_get(s, TR_TID), (long long)sv_tr_get(s, TR_SID),
               (long long)sv_tr_get(s, TR_MONEY));
    if (sv_has(s, TR_COUPONS)) printf("coupons=%lld\n", (long long)sv_tr_get(s, TR_COUPONS));
    printf("party=%d\n", sv_party_count(s));
    int shown = 0;
    for (int box = sv_party_max(s) ? -1 : 0; box < sv_box_count(s) && shown < 6; box++)
        for (int i = 0; i < (box < 0 ? sv_party_max(s) : 30) && shown < 6; i++) {
            mon_t m;
            if (!sv_get(s, box, i, &m)) continue;
            pk_get_text(&m, T_NICK, t, sizeof t);
            pk_get_text(&m, T_OT, o, sizeof o);
            printf("mon box=%d slot=%d species=%lld level=%lld exp=%lld pid=%lld nick=%s ot=%s\n", box, i,
                   (long long)pk_get(&m, F_SPECIES), (long long)pk_get(&m, F_LEVEL), (long long)pk_get(&m, F_EXP),
                   (long long)pk_get(&m, F_PID), t, o);
            shown++;
        }
    printf("checksums=%s\n", sv_checksums_ok(s, NULL, 0) ? "valid" : "invalid");
}

int main(int argc, char **argv)
{
    char err[160];
    size_t n;
    if (argc < 3) return 2;
    uint8_t *b = slurp(argv[2], &n);
    pksave_t s;
    if (!b || !sv_load(&s, b, n, err, sizeof err)) {
        printf("load failed: %s\n", b ? err : "no such file");
        return 1;
    }
    if (!strcmp(argv[1], "info")) {
        info(&s);
        return 0;
    }
    if (!strcmp(argv[1], "edit") && argc > 3) {
        if (sv_has(&s, TR_OT)) sv_ot_set(&s, "EDIT");
        if (sv_has(&s, TR_TID)) {
            sv_tr_set(&s, TR_TID, 1111);
            sv_tr_set(&s, TR_SID, 2222);
            sv_tr_set(&s, TR_MONEY, 12345);
        }
        for (int box = sv_party_max(&s) ? -1 : 0; box < sv_box_count(&s); box++)
            for (int i = 0; i < (box < 0 ? sv_party_max(&s) : 30); i++) {
                mon_t m;
                if (!sv_get(&s, box, i, &m)) continue;
                pk_set(&m, F_LEVEL, 55);
                for (int k = 0; k < 6; k++)
                    pk_set(&m, F_IV + k, 31);
                pk_set(&m, F_MOVE, 1);
                pk_set_text(&m, T_NICK, "Edited");
                if (pk_has_stats(&m)) pk_recalc(&m);
                sv_put(&s, box, i, &m);
                box = 99;
                break; /* the first one only */
            }
        size_t on;
        uint8_t *out = sv_export(&s, &on, err, sizeof err);
        if (!out) {
            printf("export failed: %s\n", err);
            return 1;
        }
        FILE *f = fopen(argv[3], "wb");
        fwrite(out, 1, on, f);
        fclose(f);
        return 0;
    }
    return 2;
}
