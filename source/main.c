/* PKHeX for the Wii: a save editor for the Pokemon games a Wii can play (Colosseum, XD, Pokemon Box Ruby & Sapphire,
 * Battle Revolution, My Pokemon Ranch). A port of PKHeX by Kurt (kwsch); GUI and file handling after actoolkit-wii. */
#include <ogc/system.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "data.h"
#include "editors.h"
#include "files.h"
#include "inspector.h"
#include "mcard.h"
#include "save.h"
#include "ui.h"
#include <wiiupdate.h>

#define VERSION "1.0.0"

typedef enum { SRC_NONE, SRC_FILE, SRC_NAND, SRC_CARD, SRC_DATABIN } src_t;

static pksave_t g_save;
static src_t g_src;
static char g_path[320]; /* SRC_FILE, SRC_NAND (with the "nand:" prefix) */
static int g_chn;
static mc_save_t g_mc;
static bool g_backed;    /* the file this save came from is already copied to the SD card */
static char g_note[360]; /* what the last save did about a backup, shown in its confirmation */

static void unload(void)
{
    sv_free(&g_save);
    g_src = SRC_NONE;
}

static void opened(pksave_t *s, src_t src, const char *path)
{
    unload();
    g_save = *s;
    g_src = src;
    g_backed = false;
    snprintf(g_path, sizeof g_path, "%s", path ? path : "");
    char info[300], b[400];
    bool ok = sv_checksums_ok(&g_save, info, sizeof info);
    snprintf(b, sizeof b, "%s%s\n%s", sv_game_name(&g_save), g_save.jp ? " (Japan: text can't be edited)" : "",
             ok ? "All checksums are valid." : "Some checksums don't match (they're fixed when you save):");
    if (!ok) strncat(b, info, sizeof b - strlen(b) - 1);
    ui_message("Opened", b);
}

static void open_file(void)
{
    char path[320], err[160];
    pksave_t s;
    bool databin;
    sv_init(&s);
    if (!browse_file("Open a save (.gci .bin .sav, or a Wii data.bin)", path, sizeof path)) return;
    ui_busy("Reading the save...");
    if (!load_any(&s, path, err, sizeof err, &databin)) {
        ui_message("Can't open", err);
        return;
    }
    opened(&s, databin ? SRC_DATABIN : SRC_FILE, databin ? "" : path);
    if (databin)
        ui_message(
            "From a data.bin",
            "This was a Wii save backup. The Wii only accepts a data.bin signed by the console, so this copy can be saved as a plain file (Save as...), not back into the data.bin.");
}

static void open_nand(void)
{
    char paths[4][96], err[160], m[640];
    int n = nand_find_br(paths);
    if (!n) {
        const char *hint =
            nand_full
                ? "No Battle Revolution save is installed on this NAND (the game has never saved, or it is a different region)."
                : "Error -102 means the IOS permission patch could not be applied, so the app can't read another title's data. Start the app from the Homebrew Channel (its meta.xml asks for full hardware access with <ahb_access/>); if that still fails, relaunch under a cIOS set up for NAND/title access.";
        snprintf(m, sizeof m, "No Battle Revolution save could be opened from the Wii's NAND.\n\n%s\n%s", nand_diag,
                 hint);
        ui_message("NAND", m);
        return;
    }
    const char *names[4];
    for (int i = 0; i < n; i++)
        names[i] = paths[i];
    int r = n == 1 ? 0 : ui_menu("Which save?", names, n, 0);
    if (r < 0) return;
    char full[400];
    bool databin;
    pksave_t s;
    sv_init(&s);
    snprintf(full, sizeof full, NAND_PREFIX "%s", paths[r]);
    ui_busy("Reading the save from the NAND...");
    if (!load_any(&s, full, err, sizeof err, &databin)) {
        ui_message("Can't open", err);
        return;
    }
    opened(&s, SRC_NAND, full);
}

static void card_row(int i, char *out, size_t n, void *ctx)
{
    snprintf(out, n, "%-36.36s %s %uKB", ((mc_save_t *)ctx)[i].name, ((mc_save_t *)ctx)[i].game,
             (unsigned)(((mc_save_t *)ctx)[i].len / 1024));
}

static void open_card(void)
{
    static const char *const slots[] = {"Memory Card Slot A", "Memory Card Slot B"};
    int chn = ui_menu("Memory card", slots, 2, 0);
    if (chn < 0) return;
    static mc_save_t list[MC_MAX];
    char note[80], err[160];
    ui_busy("Reading the memory card...");
    int n = mc_scan(chn, list, MC_MAX, note, sizeof note);
    if (n <= 0) {
        ui_message("Memory card", n < 0 ? note : "There's no Pokemon save on this card.");
        return;
    }
    int r = ui_list("Pokemon saves on the card", n, card_row, list, 0, "A: Open  B: Back", 0, NULL);
    if (r < 0) return;
    size_t len;
    uint8_t *img = mc_read_gci(chn, &list[r], &len);
    if (!img) {
        ui_message("Memory card", "Couldn't read that save.");
        return;
    }
    pksave_t s;
    sv_init(&s);
    bool ok = sv_load(&s, img, len, err, sizeof err);
    free(img);
    if (!ok) {
        ui_message("Memory card", err);
        return;
    }
    g_chn = chn;
    g_mc = list[r];
    opened(&s, SRC_CARD, "");
}

static void stamp(char *out, size_t n)
{
    time_t t = time(NULL);
    strftime(out, n, "%Y%m%d-%H%M%S", localtime(&t));
}

/* The bytes the save came from, as they are on the card / NAND / drive right now (malloc'd). */
static uint8_t *source_bytes(size_t *len)
{
    int e;
    if (g_src == SRC_FILE) return read_whole(g_path, len);
    if (g_src == SRC_NAND) return nand_read(g_path + strlen(NAND_PREFIX), len, &e);
    if (g_src == SRC_CARD) return mc_read_gci(g_chn, &g_mc, len);
    return NULL;
}

/* Copies what is stored now (the save as it was opened, until the first save) to PKHeX-Wii/backup-<date>.<ext>. */
static bool backup_original(bool show)
{
    char dir[200], path[300], st[32];
    size_t len;
    if (g_src == SRC_DATABIN || g_src == SRC_NONE) {
        if (show) ui_message("Backup", "This save was opened from a copy; the original is untouched.");
        return false;
    }
    if (!sd_dir(dir, sizeof dir)) {
        if (show) ui_message("Backup", "No SD card or USB drive is mounted.");
        return false;
    }
    uint8_t *b = source_bytes(&len);
    if (!b) {
        if (show) ui_message("Backup", "Couldn't read the original to copy it.");
        return false;
    }
    stamp(st, sizeof st);
    snprintf(path, sizeof path, "%s/backup-%s.%s", dir, st,
             g_src == SRC_CARD   ? "gci"
             : g_src == SRC_NAND ? "bin"
             : g_save.hdrlen     ? "gci"
                                 : "bin");
    bool ok = write_whole(path, b, len);
    free(b);
    if (!ok) {
        if (show) ui_message("Backup", "Couldn't write the backup file.");
        return false;
    }
    g_backed = true;
    snprintf(g_note, sizeof g_note, "The original was backed up to\n%s", path);
    if (show) {
        char m[360];
        snprintf(m, sizeof m, "The save as it is stored now is backed up to\n%s", path);
        ui_message("Backup", m);
    }
    return true;
}

/* The save inspector's names for the party and box slots, and the Pokemon in the one under the cursor. */
typedef struct {
    insp_region_t *rg;
    char (*names)[32];
    int n;
} slots_t;

static void slot_note(size_t off, char *out, size_t n, void *ctx)
{
    const slots_t *t = ctx;
    for (int i = 0; i < t->n; i++) {
        if (off < t->rg[i].off || off - t->rg[i].off >= t->rg[i].len) continue;
        int box = i < sv_party_max(&g_save) ? -1 : (i - sv_party_max(&g_save)) / 30;
        int slot = box < 0 ? i : (i - sv_party_max(&g_save)) % 30;
        mon_t m;
        if (!sv_get(&g_save, box, slot, &m)) {
            snprintf(out, n, "(empty slot)");
            return;
        }
        int sp = (int)pk_get(&m, F_SPECIES);
        char nick[24];
        pk_get_text(&m, T_NICK, nick, sizeof nick);
        snprintf(out, n, "%s (%s), level %d", nick, sp > 0 && sp < n_species ? species_names[sp] : "?",
                 (int)pk_get(&m, F_LEVEL));
        return;
    }
}

/* Opens the save inspector on the decrypted save, with what differs from the stored copy in red. */
static void show_changes(void)
{
    size_t len;
    uint8_t *b = source_bytes(&len);
    pksave_t old;
    char err[120];
    sv_init(&old);
    bool have_old = b && sv_load(&old, b, len, err, sizeof err) && old.wlen == g_save.wlen;
    free(b);
    if (!have_old)
        ui_message(
            "What changed",
            "Nothing to compare with (opened from a copy, or the stored save can't be read or differs in layout).\n\nThe save opens without changes marked.");

    int np = sv_party_max(&g_save), nb = sv_box_count(&g_save), max = np + nb * 30;
    slots_t t = {malloc(max * sizeof *t.rg), malloc(max * sizeof *t.names), 0};
    if (t.rg && t.names) {
        for (int box = -1; box < nb && t.n < max; box++)
            for (int slot = 0; slot < (box < 0 ? np : sv_box_slots(&g_save, box)) && t.n < max; slot++) {
                int sz;
                size_t off = sv_slot_off(&g_save, box, slot, &sz);
                if (off + sz > g_save.wlen) continue;
                if (box < 0)
                    snprintf(t.names[t.n], sizeof t.names[0], "Party %d", slot + 1);
                else
                    snprintf(t.names[t.n], sizeof t.names[0], "Box %d slot %d", box + 1, slot + 1);
                t.rg[t.n] = (insp_region_t){t.names[t.n], off, (size_t)sz};
                t.n++;
            }
    }
    if (inspector_run("What changed", g_save.work, g_save.wlen, have_old ? old.work : NULL, have_old ? old.wlen : 0,
                      t.rg, t.rg && t.names ? t.n : 0, t.rg && t.names ? slot_note : NULL, &t))
        g_save.modified = true;
    free(t.rg);
    free(t.names);
    sv_free(&old);
}

/* Writes data over the NAND save at nandpath (no "nand:" prefix), backing the current one up to the SD card first. */
static bool nand_put(const char *nandpath, const uint8_t *data, size_t len)
{
    char dir[200], bk[300], stampb[32];
    int err, e2;
    size_t olen;
    g_note[0] = 0;
    uint8_t *old = nand_read(nandpath, &olen, &e2);
    if (!old) {
        ui_message("Save", "Can't reach the save on the NAND, nothing was written.");
        return false;
    }
    if (sd_dir(dir, sizeof dir)) {
        stamp(stampb, sizeof stampb);
        snprintf(bk, sizeof bk, "%s/BR-%s.bak", dir, stampb);
        if (write_whole(bk, old, olen)) {
            snprintf(g_note, sizeof g_note, "The old save was backed up to\n%s", bk);
        } else if (!ui_confirm("No backup", "The backup could not be written. Write the save anyway?")) {
            free(old);
            return false;
        }
    } else if (!ui_confirm("No backup", "There's no SD card or USB drive to back the old save up to. Write anyway?")) {
        free(old);
        return false;
    }
    bool same = olen == len;
    free(old);
    if (!same) {
        ui_message("Save",
                   "The save on the NAND is a different size from the one being written, so nothing was written.");
        return false;
    }
    if (!g_note[0]) snprintf(g_note, sizeof g_note, "No backup was made.");
    if (!nand_write(nandpath, data, len, &err)) {
        char m[240];
        snprintf(m, sizeof m,
                 "Writing to the NAND failed (error %d). %sUse Save as... to put it on the SD card instead.", err,
                 err == -102 ? "This IOS doesn't let the app write to the save folder. " : "");
        ui_message("Save", m);
        return false;
    }
    uint8_t *chk =
        nand_read(nandpath, &olen, &e2); /* read it back: a bad write would otherwise only show up in the game */
    bool good = chk && olen == len && !memcmp(chk, data, len);
    free(chk);
    if (!good) {
        ui_message(
            "Save",
            "The NAND didn't keep what was written (it reads back different). Restore the backup before starting the game.");
        return false;
    }
    return true;
}

static void save_as(void)
{
    char dir[200], name[40], path[260], err[160];
    size_t len;
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Save as", "No SD card or USB drive is mounted.");
        return;
    }
    snprintf(name, sizeof name, "%s", g_save.hdrlen ? "save.gci" : "save.bin");
    if (!ui_text("File name (saved in PKHeX-Wii/)", name, 30) || !name[0]) return;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    uint8_t *out = sv_export(&g_save, &len, err, sizeof err);
    if (!out) {
        ui_message("Save as", err);
        return;
    }
    bool ok = write_whole(path, out, len);
    free(out);
    if (!ok) {
        ui_message("Save as", "Couldn't write the file.");
        return;
    }
    char m[300];
    snprintf(m, sizeof m, "Saved to\n%s", path);
    ui_message("Save as", m);
}

static void do_save(void)
{
    char err[160];
    size_t len;
    if (g_src == SRC_DATABIN) {
        save_as();
        return;
    }
    if (!g_backed && !backup_original(false) &&
        !ui_confirm("No backup", "Couldn't back up the original save. Write anyway?"))
        return;
    uint8_t *out = sv_export(&g_save, &len, err, sizeof err); /* nothing is written unless this self-checks */
    if (!out) {
        ui_message("Save", err);
        return;
    }
    bool ok = false;
    if (g_src == SRC_NAND)
        ok = nand_put(g_path + strlen(NAND_PREFIX), out, len);
    else if (g_src == SRC_CARD) {
        const char *e = "";
        ok = mc_write_gci(g_chn, &g_mc, out, len, &e);
        if (!ok) ui_message("Save", e);
    } else {
        ok = write_whole(g_path, out, len);
        if (!ok) ui_message("Save", "Couldn't write the file.");
    }
    free(out);
    if (!ok) return;
    g_save.modified = false;
    char m[440];
    snprintf(m, sizeof m, "Saved. Checksums updated.\n\n%s", g_note[0] ? g_note : "No backup was made.");
    ui_message("Save", m);
}

/* Puts a backup made by this app (backup-*, BR-*.bak) back on a memory card or the NAND, or opens it. */
static void restore_backup(void)
{
    char dir[200], start[210], path[320], m[400], err[160];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Restore", "No SD card or USB drive is mounted.");
        return;
    }
    snprintf(start, sizeof start, "%s/", dir);
    if (!browse_file_at("Pick a backup", start, path, sizeof path)) return;
    size_t len;
    uint8_t *img = read_whole(path, &len);
    pksave_t t;
    sv_init(&t);
    if (!img || !sv_load(&t, img, len, err, sizeof err)) {
        free(img);
        ui_message("Restore", "That isn't a save backup this editor knows.");
        return;
    }
    bool br = t.game == G_BR;
    bool gci = t.hdrlen != 0;
    static const char *const dest_br[] = {"Write it back to the Wii NAND", "Open it in the editor"};
    static const char *const dest_gc[] = {"Write it back to a memory card", "Open it in the editor"};
    static const char *const dest_only[] = {"Open it in the editor"};
    int nd = br || gci ? 2 : 1;
    int d = ui_menu("Restore this backup", br ? dest_br : gci ? dest_gc : dest_only, nd, 0);
    if (d < 0) {
        free(img);
        sv_free(&t);
        return;
    }
    if (d == nd - 1) { /* an editable copy; Save as... puts it somewhere */
        if (g_src != SRC_NONE && g_save.modified &&
            !ui_confirm("Unsaved changes", "Close the open save without saving?")) {
            free(img);
            sv_free(&t);
            return;
        }
        free(img);
        opened(&t, SRC_DATABIN, "");
        return;
    }
    if (br) {
        char paths[4][96];
        int n = nand_find_br(paths);
        if (!n) {
            free(img);
            sv_free(&t);
            snprintf(m, sizeof m, "No Battle Revolution save could be opened on the NAND.\n\n%s", nand_diag);
            ui_message("Restore", m);
            return;
        }
        const char *names[4];
        for (int i = 0; i < n; i++)
            names[i] = paths[i];
        int r = n == 1 ? 0 : ui_menu("Which save to replace?", names, n, 0);
        if (r < 0) {
            free(img);
            sv_free(&t);
            return;
        }
        snprintf(m, sizeof m, "Replace the NAND save\n%s\nwith this backup? The current one is backed up first.",
                 paths[r]);
        if (ui_confirm("Restore", m) && nand_put(paths[r], img, len)) {
            snprintf(m, sizeof m, "Restored.\n\n%s", g_note);
            ui_message("Restore", m);
        }
        free(img);
        sv_free(&t);
        return;
    }
    sv_free(&t);
    static const char *const slots[] = {"Memory Card Slot A", "Memory Card Slot B"};
    int chn = ui_menu("Memory card", slots, 2, 0);
    if (chn < 0) {
        free(img);
        return;
    }
    static mc_save_t list[MC_MAX];
    char note[80];
    ui_busy("Reading the memory card...");
    int n = mc_scan(chn, list, MC_MAX, note, sizeof note);
    if (n <= 0) {
        free(img);
        ui_message("Memory card", n < 0 ? note : "There's no Pokemon save on this card to replace.");
        return;
    }
    int r = ui_list("Which save to replace?", n, card_row, list, 0, "A: Replace  B: Back", 0, NULL);
    if (r < 0) {
        free(img);
        return;
    }
    if (!ui_confirm(
            "Restore",
            "Replace that save on the card with this backup? The current one is copied to the SD card first.")) {
        free(img);
        return;
    }
    size_t olen;
    uint8_t *cur = mc_read_gci(chn, &list[r], &olen);
    char bk[300], st[32];
    stamp(st, sizeof st);
    snprintf(bk, sizeof bk, "%s/before-restore-%s.gci", dir, st);
    if (!cur || !write_whole(bk, cur, olen)) {
        free(cur);
        if (!ui_confirm("No backup", "The current save could not be backed up. Write anyway?")) {
            free(img);
            return;
        }
        snprintf(g_note, sizeof g_note, "No backup of the replaced save was made.");
    } else {
        free(cur);
        snprintf(g_note, sizeof g_note, "The replaced save was backed up to\n%s", bk);
    }
    const char *e = "";
    if (!mc_write_gci(chn, &list[r], img, len, &e))
        ui_message("Restore", e);
    else {
        snprintf(m, sizeof m, "Restored.\n\n%s", g_note);
        ui_message("Restore", m);
    }
    free(img);
}

/* Looks for a newer release at start-up (B skips). True when one was installed and the app should exit. */
static bool update_check(void)
{
    if (WIIUPDATE_Start("quatric", "pkhex-wii", VERSION) != 0) return false;
    for (int f = 0; WIIUPDATE_State() == WIIUPDATE_CHECKING && f < 60 * 15; f++) {
        u32 k = ui_begin();
        k |= ui_page("PKHeX for Wii " VERSION, "B: Skip");
        ui_label(ui_screen_w() / 2 - ui_text_w("Checking for updates...", 20) / 2, 200, 20, 0xECF0F8FF,
                 "Checking for updates...");
        ui_end();
        if (k & UI_B) {
            WIIUPDATE_Cancel();
            return false;
        }
    }
    if (WIIUPDATE_State() != WIIUPDATE_AVAILABLE) return false;
    char m[240];
    snprintf(m, sizeof m, "%s%s", WIIUPDATE_Message(),
             WIIUPDATE_CanInstall() ? "\n\nInstall it now over this copy?" : "\n\nGet it from the releases page.");
    if (!WIIUPDATE_CanInstall() || !ui_confirm("Update available", m) || WIIUPDATE_Install() != 0) return false;
    while (WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DOWNLOADING ||
           WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_EXTRACTING) {
        ui_begin();
        ui_page("Updating", "");
        int w = 400, x = (ui_screen_w() - w) / 2, pr = WIIUPDATE_Progress();
        ui_label(x, 190, 20, 0xECF0F8FF, "%s",
                 WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DOWNLOADING ? "Downloading..." : "Unpacking...");
        ui_fill(x, 230, w, 24, 14, 18, 36);
        ui_fill(x, 230, w * pr / 100, 24, 255, 216, 96);
        ui_box(x, 230, w, 24, 90, 108, 170);
        ui_end();
    }
    if (WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DONE) return true;
    snprintf(m, sizeof m, "The update failed (%s). This copy is unchanged.", WIIUPDATE_InstallError());
    ui_message("Update", m);
    return false;
}

static void quit_app(void)
{
    if (g_src != SRC_NONE && g_save.modified && !ui_confirm("Unsaved changes", "Quit without saving?")) return;
    mc_shutdown();
    ui_shutdown();
    exit(0);
}

int main(int argc, char **argv)
{
    static const char *const update_files[] = {"boot.dol", "meta.xml", "icon.png", NULL};
    ui_init();
    files_init();
    if (argc > 0 && argv[0]) WIIUPDATE_SetAppPath(argv[0]);
    WIIUPDATE_SetUpdateFiles(update_files);
    if (update_check()) {
        ui_message("Updated", "PKHeX for Wii was updated. Start it again from the Homebrew Channel.");
        ui_shutdown();
        exit(0);
    }
    ui_message(
        "PKHeX for Wii " VERSION,
        "Save editor for Pokemon Colosseum, XD, Pokemon Box Ruby & Sapphire, Battle Revolution and My Pokemon Ranch.\n\n"
        "A port of PKHeX. Back up your saves: the editor copies the original to the SD card before the first write.\n\n"
        "Point at the screen and press A, or use the D-pad. B goes back.");
    for (;;) {
        static const char *const nofile[] = {"Open a save from SD / USB", "Open Battle Revolution from the Wii NAND",
                                             "Open from a GameCube memory card", "Restore a backup", "Quit"};
        static const char *const loaded[] = {"Trainer",
                                             "Party and boxes",
                                             "Bag",
                                             "Battle Revolution save slots",
                                             "Save",
                                             "Save as...",
                                             "Back up the original save",
                                             "Restore a backup",
                                             "What changed",
                                             "Summary",
                                             "Open another save",
                                             "Quit"};
        char title[160], who[100];
        if (g_src == SRC_NONE) {
            int r = ui_menu("PKHeX for Wii", nofile, 5, 0);
            if (r == 0)
                open_file();
            else if (r == 1)
                open_nand();
            else if (r == 2)
                open_card();
            else if (r == 3)
                restore_backup();
            else if (r == 4 || r == -1)
                quit_app();
            continue;
        }
        snprintf(who, sizeof who, "%s", sv_game_name(&g_save));
        snprintf(title, sizeof title, "%s%s", who, g_save.modified ? "  *modified*" : "");
        static int cur;
        int r = ui_menu(title, loaded, 12, cur);
        if (r >= 0) cur = r;
        switch (r) {
        case 0:
            ed_trainer(&g_save);
            break;
        case 1:
            ed_boxes(&g_save);
            break;
        case 2:
            if (sv_pouch_count(&g_save))
                ed_bag(&g_save);
            else
                ui_message("Bag", "This game's bag isn't edited by this app.");
            break;
        case 3:
            if (sv_slot_count(&g_save) > 1)
                ed_slots(&g_save);
            else
                ui_message("Save slots", "Only Battle Revolution has several save slots.");
            break;
        case 4:
            do_save();
            break;
        case 5:
            save_as();
            break;
        case 6:
            backup_original(true);
            break;
        case 7:
            restore_backup();
            break;
        case 8:
            show_changes();
            break;
        case 9:
            ed_summary(&g_save);
            break;
        case 10:
            if (!g_save.modified || ui_confirm("Unsaved changes", "Close this save without saving?")) unload();
            break;
        case 11:
        case -1:
            quit_app();
            break;
        }
    }
}
