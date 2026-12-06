// Writes test vectors made by PKHeX for tests/host_test.c, and checks saves that pkhex-wii wrote.
//   crosscheck mons <out.txt>            random Pokemon in every format, with the fields PKHeX reads from them
using System.Text;
using PKHeX.Core;

var rng = new Random(12345);
string cmd = args.Length > 0 ? args[0] : "";
if (cmd == "mons") { Mons(args[1]); return; }
if (cmd == "held")
{
    // the held items PKHeX allows (Legal.HeldItems_*), for tools/gen_held.py
    var legal = typeof(PKM).Assembly.GetType("PKHeX.Core.Legal");
    foreach (var n in new[] { "HeldItems_RS", "HeldItems_DP", "HeldItems_Pt" })
    {
        var v = (ushort[])legal.GetField(n, System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Public).GetValue(null);
        Console.WriteLine(n + " " + string.Join(' ', v.Where(x => x != 0).OrderBy(x => x).Distinct()));
    }
    foreach (var (n, ctx, count) in new[] { ("PP3", EntityContext.Gen3, 355), ("PP4", EntityContext.Gen4, 468) })
        Console.WriteLine(n + " " + string.Join(' ', Enumerable.Range(0, count).Select(m => MoveInfo.GetPP(ctx, (ushort)m))));
    return;
}
if (cmd == "make") { File.WriteAllBytes(args[2], Make(args[1])); return; }
if (cmd == "info") { Info(args[1], File.ReadAllBytes(args[2])); return; }
Console.Error.WriteLine("usage: crosscheck mons <out.txt> | make <colo|xd|box|br|ranch> <out> | info <game> <file>");

string Hex(ReadOnlySpan<byte> b) => Convert.ToHexString(b);
string Name(int n, string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")
{
    var sb = new StringBuilder();
    for (int i = 0; i < n; i++) sb.Append(alphabet[rng.Next(alphabet.Length)]);
    return sb.ToString();
}

PKM RandomMon(string fmt)
{
    PKM pk = fmt switch { "CK3" => new CK3(), "XK3" => new XK3(), "PK3" => new PK3(), "BK4" => new BK4(), _ => new RK4() };
    bool g4 = fmt is "BK4" or "RK4";
    pk.Species = (ushort)rng.Next(1, (g4 ? 493 : 386) + 1);
    pk.PID = (uint)rng.NextInt64(0, 1L << 32);
    pk.TID16 = (ushort)rng.Next(65536);
    pk.SID16 = (ushort)rng.Next(65536);
    pk.EXP = (uint)rng.Next(1000, 500_000);
    pk.Language = 2;
    pk.OriginalTrainerName = Name(rng.Next(3, 8));
    pk.Nickname = Name(rng.Next(3, 10));
    pk.SetMove(0, (ushort)rng.Next(1, 300));
    pk.Move1_PP = 10;
    if (g4) pk.Gender = EntityGender.GetFromPIDAndRatio(pk.PID, pk.PersonalInfo.Gender);
    if (fmt is "CK3" or "XK3" or "BK4") pk.Stat_Level = (byte)pk.CurrentLevel;
    pk.RefreshChecksum();
    return pk;
}

byte[] Make(string game)
{
    switch (game)
    {
        case "colo":
        {
            var data = new byte[SaveUtil.SIZE_G3COLO];
            int[] counters = { 1, 3, 2 };
            for (int i = 0; i < 3; i++)
            {
                var slot = data.AsSpan(ColoCrypto.SLOT_START + i * ColoCrypto.SLOT_SIZE, ColoCrypto.SLOT_SIZE);
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(slot, 0x101);
                System.Buffers.Binary.BinaryPrimitives.WriteInt32BigEndian(slot[4..], counters[i]);
                ColoCrypto.SetChecksums(slot);
                ColoCrypto.Encrypt(slot);
            }
            var sav = new SAV3Colosseum(data);
            sav.OT = "SEED"; sav.TID16 = 4321; sav.SID16 = 8765; sav.Money = 777; sav.Coupons = 55;
            sav.SetPartySlotAtIndex(RandomMon("CK3"), 0);
            sav.SetPartySlotAtIndex(RandomMon("CK3"), 1);
            sav.SetBoxSlotAtIndex(RandomMon("CK3"), 0, 0);
            var gci = new byte[0x40 + SaveUtil.SIZE_G3COLO];
            "GC6E"u8.CopyTo(gci);
            sav.Write().ToArray().CopyTo(gci, 0x40);
            return gci;
        }
        case "xd":
        {
            var data = new byte[SaveUtil.SIZE_G3XD];
            int[] off = { 0x0, 0x90, 0xA10, 0xC660, 0xC6B0, 0xC780, 0xDF00, 0xE270, 0x10670, 0x10D30, 0x10D40, 0x11140, 0x11940, 0x12940, 0x14940, 0x16BE0 };
            int[] counters = { 4, 2 };
            for (int i = 0; i < 2; i++)
            {
                var slot = data.AsSpan(0x6000 + i * 0x28000, 0x28000);
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(slot, 0x101);
                System.Buffers.Binary.BinaryPrimitives.WriteInt32BigEndian(slot[4..], counters[i]);
                for (int k = 0; k < 16; k++)
                {
                    int len = (k < 15 ? off[k + 1] : 0x233E0) - off[k];
                    System.Buffers.Binary.BinaryPrimitives.WriteUInt16BigEndian(slot[(0x20 + 2 * k)..], (ushort)len);
                    System.Buffers.Binary.BinaryPrimitives.WriteUInt16BigEndian(slot[(0x40 + 4 * k)..], (ushort)off[k]);
                }
                XDCrypto.SetChecksums(slot, off[0]);
                XDCrypto.EncryptSlot(slot);
            }
            var sav = new SAV3XD(data);
            sav.OT = "SEED"; sav.TID16 = 4321; sav.SID16 = 8765; sav.Money = 777; sav.Coupons = 55;
            sav.SetPartySlotAtIndex(RandomMon("XK3"), 0);
            sav.SetBoxSlotAtIndex(RandomMon("XK3"), 1, 3);
            var gci = new byte[0x40 + SaveUtil.SIZE_G3XD];
            "GXXE"u8.CopyTo(gci);
            sav.Write().ToArray().CopyTo(gci, 0x40);
            return gci;
        }
        case "box":
        {
            var data = new byte[SaveUtil.SIZE_G3BOX];
            for (int i = 0; i < 58; i++)
            {
                var blk = data.AsSpan(0x2000 + i * 0x2000, 0x2000);
                int id = i < 46 ? i % 23 : i - 46;
                uint count = i < 23 ? 5u : i < 46 ? 4u : 1u;
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(blk[4..], (uint)id);
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(blk[8..], count);
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(blk, Checksums.CheckSum16BigInvert(blk.Slice(4, 0x1FF8)));
            }
            var sav = new SAV3RSBox(data);
            sav.SetBoxSlotAtIndex(RandomMon("PK3"), 0, 0);
            sav.SetBoxSlotAtIndex(RandomMon("PK3"), 1, 5);
            sav.SetBoxSlotAtIndex(RandomMon("PK3"), 2, 29);
            var gci = new byte[0x40 + SaveUtil.SIZE_G3BOX];
            "GPXE"u8.CopyTo(gci);
            sav.Write().ToArray().CopyTo(gci, 0x40);
            return gci;
        }
        case "br":
        {
            var data = new byte[SaveUtil.SIZE_G4BR];
            System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(data.AsSpan(0x4C), 3);
            System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(data.AsSpan(SAV4BR.SIZE_HALF + 0x4C), 7);
            // the second half is the newer one; give its slot 1 a name so that is the one in use
            for (int k = 0; k < 4; k++) data[SAV4BR.SIZE_HALF + 0x6FF00 + 0x390 + 2 * k + 1] = (byte)"SEED"[k];
            BrChecksums(data, SAV4BR.SIZE_HALF);
            BrChecksums(data, 0);
            var sav = new SAV4BR(data, false);
            sav.TID16 = 4321; sav.SID16 = 8765; sav.Money = 777;
            sav.SetPartySlotAtIndex(RandomMon("BK4"), 0);
            sav.SetBoxSlotAtIndex(RandomMon("BK4"), 0, 0);
            sav.SetBoxSlotAtIndex(RandomMon("BK4"), 3, 7);
            return sav.Write().ToArray();
        }
        default:
        {
            var data = new byte[SaveUtil.SIZE_G4RANCH];
            void be32(int o, int v) => System.Buffers.Binary.BinaryPrimitives.WriteInt32BigEndian(data.AsSpan(o), v);
            be32(0x24, 0xFFC); be32(0x2C, 0x1004); be32(0x34, 0x100C); be32(0x3C, 0x1014 + 3 * 164);
            be32(0x1000, 0); be32(0x1008, 0); be32(0x1010, 3);
            data[0x5A] = 4;   // ranch level
            be32(0x1014 + 3 * 164, 0x28);   // the end marker
            for (int i = 0; i < 3; i++)
            {
                var rk = RandomMon("RK4");
                rk.WriteEncryptedDataStored(data.AsSpan(0x1014 + i * 164, 164));
            }
            System.Security.Cryptography.SHA1.HashData(data.AsSpan(20), data.AsSpan(0, 20));
            return data;
        }
    }
}

void BrChecksums(byte[] data, int baseOff)
{
    void Set(int off, int len, int chk)
    {
        data.AsSpan(baseOff + chk, 64).Clear();
        var c = new uint[16];
        var u = System.Runtime.InteropServices.MemoryMarshal.Cast<byte, ushort>(data.AsSpan(baseOff + off, len));
        var b = new uint[16];
        foreach (var v in u) for (int k = 0; k < 16; k++) b[k] += ((uint)v >> k) & 1;
        for (int k = 0; k < 8; k++) { c[k] = b[k + 8]; c[k + 8] = b[k]; }   // little-endian host, as PKHeX
        for (int k = 0; k < 16; k++) System.Buffers.Binary.BinaryPrimitives.WriteUInt32BigEndian(data.AsSpan(baseOff + chk + 4 * k), c[k]);
    }
    Set(0, 0x100, 8);
    Set(0, SAV4BR.SIZE_HALF, SAV4BR.SIZE_HALF - 0x80);
}

void Info(string game, byte[] file)
{
    SaveFile sav;
    switch (game)
    {
        case "colo": sav = new SAV3Colosseum(file.AsMemory(0x40)); break;
        case "xd": sav = new SAV3XD(file.AsMemory(0x40)); break;
        case "box": sav = new SAV3RSBox(file.AsMemory(0x40)); break;
        case "br": sav = new SAV4BR(file); break;
        default: sav = new SAV4Ranch(file); break;
    }
    Console.WriteLine($"game={game switch { "colo" => 1, "xd" => 2, "box" => 3, "br" => 4, _ => 5 }}");
    if (sav is SAV4BR br) { Console.WriteLine($"ot={br.CurrentOT}"); Console.WriteLine($"tid={br.TID16} sid={br.SID16} money={br.Money}"); }
    else if (sav is SAV3Colosseum or SAV3XD) { Console.WriteLine($"ot={sav.OT}"); Console.WriteLine($"tid={sav.TID16} sid={sav.SID16} money={sav.Money}"); Console.WriteLine($"coupons={(sav is SAV3Colosseum c ? c.Coupons : ((SAV3XD)sav).Coupons)}"); }
    int pc = sav.HasParty ? sav.PartyCount : 0;
    Console.WriteLine($"party={pc}");
    int shown = 0;
    void Show(PKM pk, int box, int slot)
    {
        int lvl = pk is CK3 or XK3 or BK4 && pk.Stat_Level > 0 ? pk.Stat_Level : pk.CurrentLevel;
        Console.WriteLine($"mon box={box} slot={slot} species={pk.Species} level={lvl} exp={pk.EXP} pid={pk.PID} nick={pk.Nickname} ot={pk.OriginalTrainerName}");
        shown++;
    }
    for (int i = 0; i < pc && shown < 6; i++) Show(sav.GetPartySlotAtIndex(i), -1, i);
    for (int b = 0; b < sav.BoxCount && shown < 6; b++)
        for (int i = 0; i < 30 && shown < 6; i++)
        {
            var pk = sav.GetBoxSlotAtIndex(b, i);
            if (pk.Species != 0 && sav.IsPKMPresent(pk.Data)) Show(pk, b, i);
        }
    Console.WriteLine($"checksums={(sav.ChecksumsValid ? "valid" : "invalid")}");
}

void Mons(string path)
{
    using var w = new StreamWriter(path);
    foreach (var fmt in new[] { "CK3", "XK3", "PK3", "BK4", "RK4" })
    {
        for (int n = 0; n < 300; n++)
        {
            PKM pk = fmt switch { "CK3" => new CK3(), "XK3" => new XK3(), "PK3" => new PK3(), "BK4" => new BK4(), _ => new RK4() };
            bool g4 = fmt is "BK4" or "RK4";
            int maxSpecies = g4 ? 493 : 386;
            pk.Species = (ushort)rng.Next(1, maxSpecies + 1);
            pk.PID = (uint)rng.NextInt64(0, 1L << 32);
            pk.TID16 = (ushort)rng.Next(65536);
            pk.SID16 = (ushort)rng.Next(65536);
            pk.EXP = (uint)rng.Next(0, 1_000_000);
            pk.HeldItem = rng.Next(0, g4 ? 467 : 346);
            pk.OriginalTrainerFriendship = (byte)rng.Next(256);
            pk.IsEgg = rng.Next(8) == 0;
            if (g4) pk.Ability = rng.Next(1, 124); else ((G3PKM)pk).AbilityBit = rng.Next(2) == 1;
            for (int i = 0; i < 4; i++)
            {
                pk.SetMove(i, (ushort)rng.Next(0, g4 ? 467 : 354));
                SetPP(pk, i, rng.Next(0, 64), rng.Next(0, 4));
            }
            Span<int> ivs = stackalloc int[6];
            for (int i = 0; i < 6; i++) ivs[i] = rng.Next(32);
            pk.SetIVs(ivs);
            pk.EV_HP = rng.Next(256); pk.EV_ATK = rng.Next(256); pk.EV_DEF = rng.Next(256);
            pk.EV_SPA = rng.Next(256); pk.EV_SPD = rng.Next(256); pk.EV_SPE = rng.Next(256);
            if (fmt is "PK3") pk.Language = 2;
            if (fmt is "BK4" or "RK4") pk.Language = 2;
            string ot = Name(rng.Next(1, 8)), nick = Name(rng.Next(1, 11));
            pk.OriginalTrainerName = ot;
            pk.Nickname = nick;
            if (fmt == "CK3" || fmt == "XK3" || fmt == "BK4") pk.Stat_Level = (byte)pk.CurrentLevel;
            if (g4) pk.Gender = EntityGender.GetFromPIDAndRatio(pk.PID, pk.PersonalInfo.Gender);   // gen 4 stores it
            pk.RefreshChecksum();
            bool party = fmt == "BK4" && rng.Next(2) == 0;
            byte[] raw = new byte[party ? pk.SIZE_PARTY : pk.SIZE_STORED];
            if (party) pk.WriteEncryptedDataParty(raw); else pk.WriteEncryptedDataStored(raw);
            if (fmt == "CK3" || fmt == "XK3") raw = pk.Data.ToArray();
            var m = new int[4]; var pp = new int[4]; var pu = new int[4];
            for (int i = 0; i < 4; i++) { m[i] = pk.GetMove(i); pp[i] = GetPP(pk, i); pu[i] = GetPU(pk, i); }
            int level = pk.CurrentLevel;
            if (fmt is "CK3" or "XK3" or "BK4") level = pk.Stat_Level;
            w.WriteLine(string.Join(' ', fmt, Hex(raw), pk.Species, pk.HeldItem, pk.EXP, level, pk.PID, pk.TID16, pk.SID16,
                pk.OriginalTrainerFriendship, pk.IsEgg ? 1 : 0, g4 ? pk.Ability : (((G3PKM)pk).AbilityBit ? 1 : 0),
                string.Join(' ', m), string.Join(' ', pp), string.Join(' ', pu),
                pk.IV_HP, pk.IV_ATK, pk.IV_DEF, pk.IV_SPA, pk.IV_SPD, pk.IV_SPE,
                pk.EV_HP, pk.EV_ATK, pk.EV_DEF, pk.EV_SPA, pk.EV_SPD, pk.EV_SPE,
                (int)pk.Nature, pk.Gender, pk.IsShiny ? 1 : 0, pk.Nickname, pk.OriginalTrainerName));
        }
    }
}

void SetPP(PKM pk, int i, int pp, int pu)
{
    switch (i)
    {
        case 0: pk.Move1_PP = pp; pk.Move1_PPUps = pu; break;
        case 1: pk.Move2_PP = pp; pk.Move2_PPUps = pu; break;
        case 2: pk.Move3_PP = pp; pk.Move3_PPUps = pu; break;
        default: pk.Move4_PP = pp; pk.Move4_PPUps = pu; break;
    }
}
int GetPP(PKM pk, int i) => i switch { 0 => pk.Move1_PP, 1 => pk.Move2_PP, 2 => pk.Move3_PP, _ => pk.Move4_PP };
int GetPU(PKM pk, int i) => i switch { 0 => pk.Move1_PPUps, 1 => pk.Move2_PPUps, 2 => pk.Move3_PPUps, _ => pk.Move4_PPUps };
