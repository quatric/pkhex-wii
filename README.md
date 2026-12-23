# pkhex-wii

A save editor for the Pokémon games a Wii can run, for the Wii itself. A port of [PKHeX](https://github.com/kwsch/PKHeX) by Kurt (kwsch), with the interface and file handling of actoolkit-wii.

| Game | Save | Where from |
|---|---|---|
| Pokémon Colosseum | `.gci` / raw 0x60000 | SD/USB, memory card |
| Pokémon XD | `.gci` / raw 0x56000 | SD/USB, memory card |
| Pokémon Box Ruby & Sapphire | `.gci` / raw 0x76000 | SD/USB, memory card |
| Pokémon Battle Revolution | raw 0x380000 | SD/USB, Wii NAND, data.bin |
| My Pokémon Ranch | raw (DP 0x54000 / Pt 0x7C000) | SD/USB, data.bin |

Edits: trainer (name, IDs, money/coupons, play time), party and boxes (species, nickname, level/EXP, held item, moves/PP, ability, PID, IVs/EVs, friendship, egg, OT; copy/paste/delete/import/export `.ck3 .xk3 .pk3 .bk4 .rk4`), Colosseum/XD bag, Battle Revolution's four save slots.

**What changed** opens the save inspector: the decrypted save in hex, with every byte that differs from the stored save in red (**+** / **-** jump between them), the party or box slot under the cursor named along with the Pokémon in it, and u8 / u16 / u32 editing. Checksums and encryption are redone when you save.

## Safety
Layouts, crypto and checksums are ported from PKHeX and cross-checked against PKHeX.Core (`tools/crosscheck.sh /path/to/PKHeX`: saves made by PKHeX are read here, edited, written, and read back by PKHeX with valid checksums). Every save is re-encrypted, reloaded and compared before anything is written, and the original is copied to the SD card first.

**It has not been tried on a real console or real saves.** Back up your saves yourself too.

## Limits
- Japanese text isn't editable; Shadow Pokémon species/PID/IVs are locked; no conversion between games' formats.
- Ranch can edit existing Pokémon only (no add/delete); it can't be read from the NAND.
- Battle Revolution's save lives under another title, so a stock IOS refuses to read it from the NAND (error -102). The app handles this the way GodModeWii does: `meta.xml` carries `<ahb_access/>` so the Homebrew Channel leaves `HW_AHBPROT` off (if some other loader didn't, it is cleared through `/dev/sha`), and the ISFS permission check in the running IOS is patched in memory. No cIOS is needed — just launch from the Homebrew Channel. It looks for 0x380000-byte files under `/title/00010000/RPB?/data`.
- The Pokédex, Colosseum/XD shadow tables and other save parts aren't edited.

## Build
`export DEVKITPRO=/opt/devkitpro DEVKITPPC=$DEVKITPRO/devkitPPC; make` (libogc2). `make host-test` runs the host checks.

GPL-3.0, like PKHeX. Credits: PKHeX (kwsch and contributors), actoolkit-wii, GodModeWii. The save inspector uses [Dear ImGui](https://github.com/ocornut/imgui) with the GX backend from [imgui_gx_backend](https://github.com/theDtubeTeam/imgui_gx_backend) (MIT, in `libs/imgui`).

---

More open-source projects from [quatric software](https://quatricsoftware.com/).
