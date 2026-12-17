/* The editing screens: see editors.h. */
#include "editors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "files.h"
#include "ui.h"

static mon_t clip;
static bool have_clip;

/* ----------------------------------------------------------- pickers */
typedef struct {
    const uint16_t *ids;
    const char *(*name)(const pksave_t *, int, void *);
    const pksave_t *s;
    void *ctx;
} pick_t;
static void pick_row(int i, char *out, size_t n, void *c)
{
    pick_t *p = c;
    int id = p->ids ? p->ids[i] : i;
    snprintf(out, n, "%4d  %s", id, p->name(p->s, id, p->ctx));
}
/* Returns the chosen id, or -1 */
static int pick(const char *title, const pksave_t *s, int count, const uint16_t *ids,
                const char *(*name)(const pksave_t *, int, void *), void *ctx, int cur)
{
    int start = 0;
    for (int i = 0; i < count; i++)
        if ((ids ? ids[i] : i) == cur) {
            start = i;
            break;
        }
    pick_t p = {ids, name, s, ctx};
    int r = ui_list(title, count, pick_row, &p, start, "A: Choose  B: Cancel", 0, NULL);
    return r < 0 ? -1 : (ids ? ids[r] : r);
}
static const char *species_name(const pksave_t *s, int id, void *c)
{
    (void)s;
    (void)c;
    return id >= 0 && id < n_species ? species_names[id] : "?";
}
static const char *move_name(const pksave_t *s, int id, void *c)
{
    (void)s;
    (void)c;
    return id == 0 ? "(none)" : id < n_moves ? move_names[id] : "?";
}
static const char *item_name_of(const pksave_t *s, int id, void *c)
{
    (void)c;
    if (id == 0) return "(none)";
    if (s->game == G_BR || s->game == G_RANCH) return id < n_items4 && item_names4[id][0] ? item_names4[id] : "?";
    return sv_item_name(s, id);
}
static const char *ability_name_of(const pksave_t *s, int id, void *c)
{
    (void)s;
    (void)c;
    return id >= 0 && id < 124 ? ability_names[id] : "?";
}

/* ----------------------------------------------------------- the Pokemon editor */
enum {
    R_SPECIES,
    R_NICK,
    R_LEVEL,
    R_EXP,
    R_HELD,
    R_MOVE0,
    R_MOVE1,
    R_MOVE2,
    R_MOVE3,
    R_ABILITY,
    R_NATURE,
    R_GENDER,
    R_SHINY,
    R_PID,
    R_IVS,
    R_EVS,
    R_FRIEND,
    R_EGG,
    R_OT,
    R_TID,
    R_SID,
    R_STATS,
    R_EXPORT,
    R_COPY,
    R_COUNT
};
typedef struct {
    const pksave_t *s;
    const mon_t *m;
} mrow_t;

static const char *const STAT[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};

static void mon_row(int i, char *out, size_t n, void *c)
{
    mrow_t *r = c;
    const mon_t *m = r->m;
    char t[48];
    int sp = (int)pk_get(m, F_SPECIES);
    switch (i) {
    case R_SPECIES:
        snprintf(out, n, "Species        %03d %s%s", sp, species_name(0, sp, 0), pk_shadow(m) ? "  (Shadow)" : "");
        break;
    case R_NICK:
        pk_get_text(m, T_NICK, t, sizeof t);
        snprintf(out, n, "Nickname       %s", t);
        break;
    case R_LEVEL:
        snprintf(out, n, "Level          %lld", (long long)pk_get(m, F_LEVEL));
        break;
    case R_EXP:
        snprintf(out, n, "Experience     %lld", (long long)pk_get(m, F_EXP));
        break;
    case R_HELD:
        snprintf(out, n, "Held item      %s", item_name_of(r->s, (int)pk_get(m, F_HELD), 0));
        break;
    case R_MOVE0:
    case R_MOVE1:
    case R_MOVE2:
    case R_MOVE3: {
        int k = i - R_MOVE0;
        snprintf(out, n, "Move %d         %-14.14s PP %2lld (+%lld)", k + 1,
                 move_name(0, (int)pk_get(m, F_MOVE + k), 0), (long long)pk_get(m, F_PP + k),
                 (long long)pk_get(m, F_PPUP + k));
        break;
    }
    case R_ABILITY: {
        int a = pk_ability_id(m);
        snprintf(out, n, "Ability        %s", ability_name_of(0, a, 0));
        break;
    }
    case R_NATURE:
        snprintf(out, n, "Nature         %s  (from the PID)", nature_names[pk_nature(m)]);
        break;
    case R_GENDER:
        snprintf(out, n, "Gender         %s  (from the PID)",
                 pk_gender(m) == 0   ? "Male"
                 : pk_gender(m) == 1 ? "Female"
                                     : "Genderless");
        break;
    case R_SHINY:
        snprintf(out, n, "Shiny          %s", pk_shiny(m) ? "Yes" : "No");
        break;
    case R_PID:
        snprintf(out, n, "PID            %08llX", (unsigned long long)pk_get(m, F_PID));
        break;
    case R_IVS:
        snprintf(out, n, "IVs   %lld/%lld/%lld/%lld/%lld/%lld", (long long)pk_get(m, F_IV),
                 (long long)pk_get(m, F_IV + 1), (long long)pk_get(m, F_IV + 2), (long long)pk_get(m, F_IV + 3),
                 (long long)pk_get(m, F_IV + 4), (long long)pk_get(m, F_IV + 5));
        break;
    case R_EVS:
        snprintf(out, n, "EVs   %lld/%lld/%lld/%lld/%lld/%lld", (long long)pk_get(m, F_EV),
                 (long long)pk_get(m, F_EV + 1), (long long)pk_get(m, F_EV + 2), (long long)pk_get(m, F_EV + 3),
                 (long long)pk_get(m, F_EV + 4), (long long)pk_get(m, F_EV + 5));
        break;
    case R_FRIEND:
        snprintf(out, n, "Friendship     %lld", (long long)pk_get(m, F_FRIEND));
        break;
    case R_EGG:
        snprintf(out, n, "Egg            %s", pk_get(m, F_EGG) ? "Yes" : "No");
        break;
    case R_OT:
        pk_get_text(m, T_OT, t, sizeof t);
        snprintf(out, n, "Original trainer  %s", t);
        break;
    case R_TID:
        snprintf(out, n, "Trainer ID     %lld", (long long)pk_get(m, F_TID));
        break;
    case R_SID:
        snprintf(out, n, "Secret ID      %lld", (long long)pk_get(m, F_SID));
        break;
    case R_STATS:
        if (pk_has_stats(m)) {
            snprintf(out, n, "Stats (calc)   %d/%d/%d/%d/%d/%d", pk_stat(m, 0), pk_stat(m, 1), pk_stat(m, 2),
                     pk_stat(m, 3), pk_stat(m, 4), pk_stat(m, 5));
        } else
            snprintf(out, n, "Stats          worked out by the game");
        break;
    case R_EXPORT:
        snprintf(out, n, "Export this Pokemon to a .%s file", pk_ext(m->fmt));
        break;
    default:
        snprintf(out, n, "Copy this Pokemon");
        break;
    }
}

/* a move's PP with its PP Ups, from the game's base PP */
static int move_pp(const mon_t *m, int id, int ups)
{
    bool g4 = m->fmt == PKF_BK4 || m->fmt == PKF_RK4;
    int base = id < (g4 ? 468 : 355) ? (g4 ? move_pp4 : move_pp3)[id] : 0;
    return base * (5 + ups) / 5;
}

static void changed(mon_t *m)
{
    if (pk_has_stats(m)) pk_recalc(m);
}

static void edit_stat_list(mon_t *m, bool ev)
{
    int cur = 0;
    for (;;) {
        char rows[8][40];
        const char *names[8];
        for (int i = 0; i < 6; i++) {
            snprintf(rows[i], sizeof rows[i], "%-4s %lld", STAT[i],
                     (long long)pk_get(m, (pkfield_t)((ev ? F_EV : F_IV) + i)));
            names[i] = rows[i];
        }
        names[6] = ev ? "Clear all" : "All 31";
        names[7] = ev ? "252 / 252 in Atk and Spe, 6 in HP" : "All 0";
        int r = ui_menu(ev ? "EVs" : "IVs", names, 8, cur);
        if (r < 0) return;
        cur = r;
        if (r < 6) {
            int64_t v = pk_get(m, (pkfield_t)((ev ? F_EV : F_IV) + r));
            if (ui_number(STAT[r], ev ? "EV" : "IV", &v, 0, ev ? 255 : 31))
                pk_set(m, (pkfield_t)((ev ? F_EV : F_IV) + r), v);
        } else if (r == 6) {
            for (int i = 0; i < 6; i++)
                pk_set(m, (pkfield_t)((ev ? F_EV : F_IV) + i), ev ? 0 : 31);
        } else if (ev) {
            static const int v[6] = {6, 252, 0, 0, 0, 252};
            for (int i = 0; i < 6; i++)
                pk_set(m, (pkfield_t)(F_EV + i), v[i]);
        } else {
            for (int i = 0; i < 6; i++)
                pk_set(m, (pkfield_t)(F_IV + i), 0);
        }
        changed(m);
    }
}

static void export_mon(const pksave_t *s, const mon_t *m)
{
    char dir[200], path[320], msg[384];
    uint8_t buf[PK_MAX];
    (void)s;
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("No drive", "No SD card or USB drive was found.");
        return;
    }
    int n = pk_to_plain(m, buf);
    snprintf(path, sizeof path, "%s/%03d-%08llX.%s", dir, (int)pk_get(m, F_SPECIES),
             (unsigned long long)pk_get(m, F_PID), pk_ext(m->fmt));
    if (write_whole(path, buf, n))
        snprintf(msg, sizeof msg, "Saved %s\n\nThe file is the same decrypted layout PKHeX uses.", path);
    else
        snprintf(msg, sizeof msg, "Couldn't write %s", path);
    ui_message("Export", msg);
}

static void held_list(const pksave_t *s, uint16_t *ids, int *count)
{
    const uint16_t *src = s->game == G_BR ? held_dp : s->game == G_RANCH ? held_pt : held_rs;
    int n = s->game == G_BR ? n_held_dp : s->game == G_RANCH ? n_held_pt : n_held_rs;
    ids[0] = 0;
    for (int i = 0; i < n; i++)
        ids[i + 1] = src[i];
    *count = n + 1;
}

/* Edits m in place. Returns true when something was changed (the caller writes it back). */
static bool edit_mon(pksave_t *s, mon_t *m, bool in_party)
{
    bool dirty = false;
    int cur = 0;
    (void)in_party;
    for (;;) {
        mrow_t ctx = {s, m};
        u32 key = 0;
        char title[96], t[48];
        pk_get_text(m, T_NICK, t, sizeof t);
        snprintf(title, sizeof title, "%s%s", pk_get(m, F_EGG) ? "Egg: " : "",
                 t[0] ? t : species_name(0, (int)pk_get(m, F_SPECIES), 0));
        int r = ui_list(title, R_COUNT, mon_row, &ctx, cur, "A: Edit  B: Back", 0, &key);
        if (r < 0) return dirty;
        cur = r;
        bool shadow = pk_shadow(m);
        switch (r) {
        case R_SPECIES: {
            if (shadow) {
                ui_message("Shadow Pokemon",
                           "A Shadow Pokemon's species is tied to the game's shadow data and can't be changed here.");
                break;
            }
            int sp =
                pick("Species", s, (int)pk_max(m, F_SPECIES) + 1, NULL, species_name, NULL, (int)pk_get(m, F_SPECIES));
            if (sp < 1) break;
            bool nicked = pk_nicknamed(m);
            pk_set(m, F_SPECIES, sp);
            if (m->fmt == PKF_BK4 || m->fmt == PKF_RK4)
                pk_set(m, F_ABILITY, personal4[sp][7]);
            else
                pk_set(m, F_ABILITY, 0);
            pk_set(m, F_EXP, pk_get(m, F_EXP)); /* the growth rate may differ: refresh the stored level */
            if (!nicked) pk_reset_nick(m);
            changed(m);
            dirty = true;
            break;
        }
        case R_NICK:
            if (!pk_text_ok(m, T_NICK)) {
                ui_message(
                    "Nickname",
                    "This nickname has characters this editor can't show (or the Pokemon is Japanese), so it isn't edited here.");
                break;
            }
            pk_get_text(m, T_NICK, t, sizeof t);
            if (ui_text("Nickname", t, pk_max_text(m, T_NICK))) {
                if (t[0])
                    pk_set_text(m, T_NICK, t);
                else
                    pk_reset_nick(m);
                dirty = true;
            }
            break;
        case R_LEVEL: {
            int64_t v = pk_get(m, F_LEVEL);
            if (ui_number("Level", "Level", &v, 1, 100)) {
                pk_set(m, F_LEVEL, v);
                changed(m);
                dirty = true;
            }
            break;
        }
        case R_EXP: {
            int64_t v = pk_get(m, F_EXP);
            if (ui_number("Experience", "Experience points", &v, 0, 1640000)) {
                pk_set(m, F_EXP, v);
                changed(m);
                dirty = true;
            }
            break;
        }
        case R_HELD: {
            static uint16_t ids[400];
            int cnt;
            held_list(s, ids, &cnt);
            int id = pick("Held item", s, cnt, ids, item_name_of, NULL, (int)pk_get(m, F_HELD));
            if (id >= 0) {
                pk_set(m, F_HELD, id);
                dirty = true;
            }
            break;
        }
        case R_MOVE0:
        case R_MOVE1:
        case R_MOVE2:
        case R_MOVE3: {
            int k = r - R_MOVE0;
            static const char *const items[] = {"Change the move", "Set PP", "Set PP Ups", "Set PP to its maximum"};
            int a = ui_menu("Move", items, 4, 0);
            if (a == 0) {
                int id = pick("Move", s, (int)pk_max(m, F_MOVE) + 1, NULL, move_name, NULL, (int)pk_get(m, F_MOVE + k));
                if (id >= 0) {
                    pk_set(m, F_MOVE + k, id);
                    pk_set(m, F_PPUP + k, 0);
                    pk_set(m, F_PP + k, move_pp(m, id, 0));
                    dirty = true;
                }
            } else if (a == 1) {
                int64_t v = pk_get(m, F_PP + k);
                if (ui_number("PP", "Current PP", &v, 0, 99)) {
                    pk_set(m, F_PP + k, v);
                    dirty = true;
                }
            } else if (a == 2) {
                int64_t v = pk_get(m, F_PPUP + k);
                if (ui_number("PP Ups", "PP Ups used", &v, 0, 3)) {
                    pk_set(m, F_PPUP + k, v);
                    pk_set(m, F_PP + k, move_pp(m, (int)pk_get(m, F_MOVE + k), (int)v));
                    dirty = true;
                }
            } else if (a == 3) {
                pk_set(m, F_PP + k, move_pp(m, (int)pk_get(m, F_MOVE + k), (int)pk_get(m, F_PPUP + k)));
                dirty = true;
            }
            break;
        }
        case R_ABILITY:
            if (m->fmt == PKF_BK4 || m->fmt == PKF_RK4) {
                static uint16_t ids[124];
                for (int i = 0; i < 124; i++)
                    ids[i] = i;
                int id = pick("Ability", s, 124, ids, ability_name_of, NULL, pk_ability_id(m));
                if (id >= 0) {
                    pk_set(m, F_ABILITY, id);
                    dirty = true;
                }
            } else {
                int sp = (int)pk_get(m, F_SPECIES);
                const uint8_t *p = personal3[sp <= 386 ? sp : 0];
                if (!p[8] || p[8] == p[7]) {
                    ui_message("Ability", "This species has only one ability.");
                    break;
                }
                char a0[48], a1[48];
                snprintf(a0, sizeof a0, "%s", ability_names[p[7]]);
                snprintf(a1, sizeof a1, "%s", ability_names[p[8]]);
                const char *names[2] = {a0, a1};
                int v = (int)pk_get(m, F_ABILITY);
                if (ui_choice("Ability", names, 2, &v)) {
                    pk_set(m, F_ABILITY, v);
                    dirty = true;
                }
            }
            break;
        case R_PID: {
            if (shadow) {
                ui_message("Shadow Pokemon",
                           "A Shadow Pokemon's PID is tied to the game's shadow data and can't be changed here.");
                break;
            }
            uint32_t v = (uint32_t)pk_get(m, F_PID);
            if (ui_hex("PID", "Personality value (sets nature, gender and shininess)", &v, 8)) {
                pk_set(m, F_PID, v);
                changed(m);
                dirty = true;
            }
            break;
        }
        case R_IVS:
            if (shadow) {
                ui_message("Shadow Pokemon",
                           "A Shadow Pokemon's IVs are tied to the game's shadow data and can't be changed here.");
                break;
            }
            edit_stat_list(m, false);
            dirty = true;
            break;
        case R_EVS:
            edit_stat_list(m, true);
            dirty = true;
            break;
        case R_FRIEND: {
            int64_t v = pk_get(m, F_FRIEND);
            if (ui_number("Friendship", "Friendship", &v, 0, 255)) {
                pk_set(m, F_FRIEND, v);
                dirty = true;
            }
            break;
        }
        case R_EGG: {
            int v = (int)pk_get(m, F_EGG);
            const char *names[2] = {"No", "Yes"};
            if (ui_choice("Egg", names, 2, &v)) {
                pk_set(m, F_EGG, v);
                dirty = true;
            }
            break;
        }
        case R_OT:
            if (!pk_text_ok(m, T_OT)) {
                ui_message(
                    "Trainer name",
                    "This name has characters this editor can't show (or the Pokemon is Japanese), so it isn't edited here.");
                break;
            }
            pk_get_text(m, T_OT, t, sizeof t);
            if (ui_text("Original trainer", t, pk_max_text(m, T_OT))) {
                pk_set_text(m, T_OT, t);
                dirty = true;
            }
            break;
        case R_TID:
        case R_SID: {
            int64_t v = pk_get(m, r == R_TID ? F_TID : F_SID);
            if (ui_number(r == R_TID ? "Trainer ID" : "Secret ID", "ID", &v, 0, 65535)) {
                pk_set(m, r == R_TID ? F_TID : F_SID, v);
                dirty = true;
            }
            break;
        }
        case R_EXPORT:
            export_mon(s, m);
            break;
        case R_COPY:
            clip = *m;
            have_clip = true;
            ui_message("Copied", "Use Paste on another slot to put a copy there.");
            break;
        default:
            break;
        }
    }
}

/* ----------------------------------------------------------- party and boxes */
typedef struct {
    const pksave_t *s;
    int box;
} slotctx_t;

static void slot_row(int i, char *out, size_t n, void *c)
{
    slotctx_t *x = c;
    mon_t m;
    if (!sv_get(x->s, x->box, i, &m)) {
        snprintf(out, n, "%2d  -", i + 1);
        return;
    }
    char nick[40];
    pk_get_text(&m, T_NICK, nick, sizeof nick);
    int sp = (int)pk_get(&m, F_SPECIES);
    snprintf(out, n, "%2d  %-10.10s %-11.11s Lv%-3lld%s%s", i + 1, nick, species_name(0, sp, 0),
             (long long)pk_get(&m, F_LEVEL),
             pk_get(&m, F_EGG) ? " egg"
             : pk_shiny(&m)    ? " *"
                               : "",
             pk_shadow(&m) ? " shadow" : "");
}

/* Fits a Pokemon read from another slot or a file to where it's going (Battle Revolution's party has battle stats) */
static bool fit(const pksave_t *s, mon_t *m, int box)
{
    if (m->fmt != sv_fmt(s)) return false;
    int want = pk_slot_size(m->fmt, box < 0);
    if (m->size == want) return true;
    if (m->fmt == PKF_BK4 && m->size == 136 && want == 220) {
        m->size = 220;
        memset(m->d + 136, 0, 84);
        pk_set(m, F_LEVEL, pk_level_for(pk_growth(m), (uint32_t)pk_get(m, F_EXP)));
        pk_recalc(m);
        return true;
    }
    if (m->fmt == PKF_BK4 && m->size == 220 && want == 136) {
        m->size = 136;
        memset(m->d + 136, 0, sizeof m->d - 136);
        return true;
    }
    return false;
}

static void paste_into(pksave_t *s, int box, int slot)
{
    if (!have_clip) {
        ui_message("Nothing copied", "Copy a Pokemon first (1 on a slot, or Copy in the editor).");
        return;
    }
    mon_t m = clip;
    if (!fit(s, &m, box)) {
        ui_message("Can't paste", "That Pokemon is from a different game.");
        return;
    }
    sv_put(s, box, slot, &m);
}

static void import_into(pksave_t *s, int box, int slot)
{
    char dir[200], path[320];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("No drive", "No SD card or USB drive was found.");
        return;
    }
    strncat(dir, "/", sizeof dir - strlen(dir) - 1);
    char title[80];
    snprintf(title, sizeof title, "Open a .%s file", pk_ext(sv_fmt(s)));
    if (!browse_file_at(title, dir, path, sizeof path)) return;
    size_t len;
    uint8_t *b = read_whole(path, &len);
    mon_t m;
    if (!b) {
        ui_message("Import", "Can't read the file.");
        return;
    }
    bool ok = pk_from_plain(&m, sv_fmt(s), b, len, box < 0);
    free(b);
    if (!ok) {
        ui_message("Import", "That isn't a Pokemon file for this game (wrong size, or no valid species).");
        return;
    }
    sv_put(s, box, slot, &m);
}

static void slot_action(pksave_t *s, int box, int slot)
{
    mon_t m;
    if (sv_get(s, box, slot, &m)) {
        if (edit_mon(s, &m, box < 0)) sv_put(s, box, slot, &m);
        return;
    }
    if (!sv_can_put(s, box, slot)) {
        ui_message("Empty", box < 0 ? "Party slots fill in order: use the first empty one."
                                    : "This slot isn't used by the save.");
        return;
    }
    if (!sv_can_add(s)) {
        ui_message("Empty",
                   "My Pokemon Ranch keeps its own count of Pokemon, so only the ones in the save can be edited.");
        return;
    }
    static const char *const items[] = {"Paste the copied Pokemon", "Import a Pokemon file"};
    int a = ui_menu("Empty slot", items, 2, 0);
    if (a == 0)
        paste_into(s, box, slot);
    else if (a == 1)
        import_into(s, box, slot);
}

static void list_slots(pksave_t *s, int box)
{
    int cur = 0;
    char title[96], name[40];
    for (;;) {
        slotctx_t c = {s, box};
        u32 key = 0;
        if (box < 0)
            snprintf(title, sizeof title, "Party");
        else {
            sv_box_name(s, box, name, sizeof name);
            snprintf(title, sizeof title, "%s", name);
        }
        int count = box < 0 ? sv_party_max(s) : sv_box_slots(s, box);
        int r = ui_list(title, count, slot_row, &c, cur, "A: Edit  1: Copy  2: Paste  -: Delete  +: Rename",
                        UI_ONE | UI_TWO | UI_MINUS | UI_PLUS, &key);
        if (r < 0) return;
        cur = r;
        mon_t m;
        if (key & UI_ONE) {
            if (sv_get(s, box, r, &m)) {
                clip = m;
                have_clip = true;
                ui_message("Copied", "Use 2 on another slot to paste it.");
            }
        } else if (key & UI_TWO) {
            if (!sv_can_put(s, box, r))
                ui_message("Can't paste", "That slot isn't available.");
            else if (!sv_can_add(s) && !sv_get(s, box, r, &m))
                ui_message("Can't paste", "My Pokemon Ranch only lets you edit the Pokemon already in it.");
            else if (!sv_get(s, box, r, &m) || ui_confirm("Replace", "Replace the Pokemon in this slot with the copy?"))
                paste_into(s, box, r);
        } else if (key & UI_MINUS) {
            if (!sv_can_add(s))
                ui_message("Delete", "My Pokemon Ranch keeps its own count of Pokemon, so they can't be removed here.");
            else if (sv_get(s, box, r, &m) &&
                     ui_confirm("Delete", "Delete this Pokemon from the save? (The copy buffer isn't touched.)"))
                sv_remove(s, box, r);
        } else if (key & UI_PLUS) {
            if (box >= 0 && sv_box_name_max(s)) {
                sv_box_name(s, box, name, sizeof name);
                if (ui_text("Box name", name, sv_box_name_max(s))) sv_set_box_name(s, box, name);
            }
        } else {
            slot_action(s, box, r);
        }
    }
}

typedef struct {
    const pksave_t *s;
} boxctx_t;
static void box_row(int i, char *out, size_t n, void *c)
{
    const pksave_t *s = ((boxctx_t *)c)->s;
    int party = sv_party_max(s) ? 1 : 0;
    if (party && i == 0) {
        snprintf(out, n, "Party  (%d)", sv_party_count(s));
        return;
    }
    int b = i - party, used = 0;
    char name[40];
    mon_t m;
    for (int k = 0; k < sv_box_slots(s, b); k++)
        if (sv_get(s, b, k, &m)) used++;
    sv_box_name(s, b, name, sizeof name);
    snprintf(out, n, "%-14.14s %2d / %d", name, used, sv_box_slots(s, b));
}

void ed_boxes(pksave_t *s)
{
    boxctx_t c = {s};
    int party = sv_party_max(s) ? 1 : 0, cur = 0;
    for (;;) {
        int r = ui_list("Party and boxes", party + sv_box_count(s), box_row, &c, cur, "A: Open  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        list_slots(s, party && r == 0 ? -1 : r - party);
    }
}

/* ----------------------------------------------------------- trainer */
enum { T_ROW_OT, T_ROW_TID, T_ROW_SID, T_ROW_MONEY, T_ROW_COUPONS, T_ROW_PLAY, T_ROW_N };
static const trfield_t T_MAP[] = {TR_OT, TR_TID, TR_SID, TR_MONEY, TR_COUPONS, TR_HOURS};

static void tr_row(int i, char *out, size_t n, void *c)
{
    const pksave_t *s = c;
    char t[48];
    switch (i) {
    case T_ROW_OT:
        sv_ot_get(s, t, sizeof t);
        snprintf(out, n, "Trainer name   %s", t);
        break;
    case T_ROW_TID:
        snprintf(out, n, "Trainer ID     %lld", (long long)sv_tr_get(s, TR_TID));
        break;
    case T_ROW_SID:
        snprintf(out, n, "Secret ID      %lld", (long long)sv_tr_get(s, TR_SID));
        break;
    case T_ROW_MONEY:
        snprintf(out, n, "Money          %lld", (long long)sv_tr_get(s, TR_MONEY));
        break;
    case T_ROW_COUPONS:
        snprintf(out, n, "Poke Coupons   %lld", (long long)sv_tr_get(s, TR_COUPONS));
        break;
    default:
        snprintf(out, n, "Play time      %lld:%02lld:%02lld", (long long)sv_tr_get(s, TR_HOURS),
                 (long long)sv_tr_get(s, TR_MINUTES), (long long)sv_tr_get(s, TR_SECONDS));
        break;
    }
}

void ed_trainer(pksave_t *s)
{
    int idx[T_ROW_N], n = 0, cur = 0;
    for (int i = 0; i < T_ROW_N; i++)
        if (sv_has(s, T_MAP[i])) idx[n++] = i;
    if (!n) {
        ui_message("Trainer", "This save has no trainer data to edit.");
        return;
    }
    for (;;) {
        /* the menu shows only the rows this game has: idx maps positions back to row ids */
        char rows[T_ROW_N][64];
        const char *names[T_ROW_N];
        for (int i = 0; i < n; i++) {
            tr_row(idx[i], rows[i], sizeof rows[i], s);
            names[i] = rows[i];
        }
        int r = ui_menu("Trainer", names, n, cur);
        if (r < 0) return;
        cur = r;
        switch (idx[r]) {
        case T_ROW_OT: {
            char t[48];
            sv_ot_get(s, t, sizeof t);
            if (ui_text("Trainer name", t, sv_ot_max(s)) && t[0]) sv_ot_set(s, t);
            break;
        }
        case T_ROW_PLAY: {
            int64_t h = sv_tr_get(s, TR_HOURS), m = sv_tr_get(s, TR_MINUTES), sec = sv_tr_get(s, TR_SECONDS);
            if (ui_number("Play time", "Hours", &h, 0, sv_tr_max(s, TR_HOURS)) &&
                ui_number("Play time", "Minutes", &m, 0, 59) && ui_number("Play time", "Seconds", &sec, 0, 59)) {
                sv_tr_set(s, TR_HOURS, h);
                sv_tr_set(s, TR_MINUTES, m);
                sv_tr_set(s, TR_SECONDS, sec);
            }
            break;
        }
        default: {
            trfield_t f = T_MAP[idx[r]];
            int64_t v = sv_tr_get(s, f);
            if (ui_number("Trainer",
                          idx[r] == T_ROW_MONEY     ? "Money"
                          : idx[r] == T_ROW_COUPONS ? "Poke Coupons"
                                                    : "ID",
                          &v, 0, sv_tr_max(s, f)))
                sv_tr_set(s, f, v);
            break;
        }
        }
    }
}

/* ----------------------------------------------------------- bag */
typedef struct {
    const pksave_t *s;
    int p;
} bagctx_t;
static void bag_row(int i, char *out, size_t n, void *c)
{
    bagctx_t *b = c;
    int item, count;
    sv_pouch_get(b->s, b->p, i, &item, &count);
    if (!item)
        snprintf(out, n, "%2d  -", i + 1);
    else
        snprintf(out, n, "%2d  %-28.28s x%d", i + 1, sv_item_name(b->s, item), count);
}

static const char *bag_name(const pksave_t *s, int id, void *c)
{
    (void)c;
    return sv_item_name(s, id);
}

static void edit_pouch(pksave_t *s, int p)
{
    int cur = 0, nallowed;
    const uint16_t *allowed = sv_pouch_allowed(s, p, &nallowed);
    for (;;) {
        bagctx_t b = {s, p};
        int r = ui_list(sv_pouch_name(s, p), sv_pouch_size(s, p), bag_row, &b, cur, "A: Edit  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        int item, count;
        sv_pouch_get(s, p, r, &item, &count);
        if (!nallowed) {
            ui_message("Bag", "No item list for this pocket.");
            continue;
        }
        static uint16_t ids[600];
        if (nallowed > 599) nallowed = 599;
        ids[0] = 0;
        for (int i = 0; i < nallowed; i++)
            ids[i + 1] = allowed[i];
        int id = pick("Item", s, nallowed + 1, ids, bag_name, NULL, item);
        if (id < 0) continue;
        if (id == 0) {
            sv_pouch_set(s, p, r, 0, 0);
            continue;
        }
        int64_t v = id == item ? count : 1;
        if (ui_number("Quantity", sv_item_name(s, id), &v, 1, sv_pouch_maxcount(s, p)))
            sv_pouch_set(s, p, r, id, (int)v);
    }
}

void ed_bag(pksave_t *s)
{
    int n = sv_pouch_count(s);
    if (!n) {
        ui_message("Bag", "This game's bag isn't edited here.");
        return;
    }
    const char *names[8];
    for (int i = 0; i < n; i++)
        names[i] = sv_pouch_name(s, i);
    int cur = 0;
    for (;;) {
        int r = ui_menu("Bag", names, n, cur);
        if (r < 0) return;
        cur = r;
        edit_pouch(s, r);
    }
}

/* ----------------------------------------------------------- Battle Revolution save slots */
typedef struct {
    const pksave_t *s;
} slotsctx_t;
static void slots_row(int i, char *out, size_t n, void *c)
{
    const pksave_t *s = ((slotsctx_t *)c)->s;
    char name[40];
    sv_slot_name(s, i, name, sizeof name);
    snprintf(out, n, "Slot %d  %-10.10s%s", i + 1, name, i == s->slot ? "   (open)" : "");
}

void ed_slots(pksave_t *s)
{
    slotsctx_t c = {s};
    int r = ui_list("Battle Revolution save slots", sv_slot_count(s), slots_row, &c, s->slot,
                    "A: Open this slot  B: Back", 0, NULL);
    if (r >= 0) sv_select_slot(s, r);
}

void ed_summary(const pksave_t *s)
{
    char m[400], ot[48] = "", info[120];
    if (sv_has(s, TR_OT)) sv_ot_get(s, ot, sizeof ot);
    sv_checksums_ok(s, info, sizeof info);
    int used = 0;
    mon_t mn;
    for (int b = sv_party_max(s) ? -1 : 0; b < sv_box_count(s); b++)
        for (int i = 0; i < (b < 0 ? sv_party_max(s) : sv_box_slots(s, b)); i++)
            if (sv_get(s, b, i, &mn)) used++;
    snprintf(m, sizeof m, "%s\n%s%s%s\n%d Pokemon\n%s", sv_game_name(s), ot[0] ? "Trainer: " : "", ot, ot[0] ? "" : "",
             used, info);
    ui_message("This save", m);
}
