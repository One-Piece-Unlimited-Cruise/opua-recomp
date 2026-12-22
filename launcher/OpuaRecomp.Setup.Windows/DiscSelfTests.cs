using System.Buffers.Binary;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using OpuaRecomp.Setup.Common.Disc;

namespace OpuaRecomp.Setup.Windows;

/// <summary>
/// Self-tests of the setup's disc reader (Common/Disc) without game data: a small Wii disc is built in memory (disc
/// header, partition table, ticket with a title key encrypted by the retail common key, AES-encrypted partition
/// sectors, an FST with a Shift-JIS name and a file of pure junk) and extracted from ISO, CISO, GCZ and a legacy NKit
/// image of the same disc (files packed together, encoded gap words, a junk file), which must give the same tree.
/// </summary>
internal static class DiscSelfTests
{
    private const int Sector = 0x8000;
    private const int SectorData = 0x7C00;
    private const long PartitionOffset = 0x50000;
    private const long DataOffset = 0x20000; // relative to the partition
    private const int DataSectors = 4;
    private const int FstOffset = 0x3000;
    private const int FirstOffset = 0x4000, JunkOffset = 0xD100, SecondOffset = 0xE000;
    private const int JunkLength = 0x234, JunkNulls = 0x1C;

    private static readonly byte[] RetailCommonKey =
        [0xeb, 0xe4, 0x2a, 0x22, 0x5e, 0x85, 0x93, 0xe4, 0x48, 0xd9, 0xc5, 0x45, 0x73, 0x81, 0xaa, 0xf7];

    public static void TestShiftJisNames()
    {
        // The full-width names of ROUJAF's FST (sound/msn_ｌｓｔ_100.brstm), half-width katakana and an invalid pair.
        Check(ShiftJis.Decode([.. "msn_"u8, 0x82, 0x8C, 0x82, 0x93, 0x82, 0x94, .. "_100.brstm"u8]), "msn_ｌｓｔ_100.brstm");
        Check(ShiftJis.Decode([0xB1, 0xB2]), "ｱｲ");
        Check(ShiftJis.Decode([0x82, 0x9A]), "ｚ");
        Check(ShiftJis.Decode([0x85, 0x40]), "\uFFFD@"); // unmapped lead with an ASCII trail: the trail is kept
        static void Check(string actual, string expected)
        {
            if (actual != expected) throw new Exception($"Shift-JIS decoded \"{actual}\", expected \"{expected}\".");
        }
    }

    public static void TestJunkGenerator()
    {
        // Junk of the ROUJAF revision 1 data partition right after its FST (partition data offset 0x6126E4), as read
        // from the disc: the generator NKit and RVZ rebuild junk with must reproduce it.
        var junk = new LaggedFibonacci();
        junk.InitForSector("RIUJ"u8, 0, 0x6126E4 / Sector);
        junk.Skip(0x6126E4 % Sector);
        var bytes = new byte[16];
        junk.Fill(bytes);
        if (Convert.ToHexStringLower(bytes) != "23d5a27e0835d353c01e45416c293f9a")
            throw new Exception($"The junk generator produced {Convert.ToHexStringLower(bytes)}.");
    }

    public static void TestSyntheticWiiDisc()
    {
        var layout = BuildDisc();
        var root = Path.Combine(Path.GetTempPath(), "opua-disc-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var nkit = ToNkit(layout);
            foreach (var (name, bytes) in new[]
                     {
                         ("disc.iso", layout.Disc), ("disc.ciso", ToCiso(layout.Disc)), ("disc.gcz", ToGcz(layout.Disc, Sector)),
                         ("disc.nkit.iso", nkit), ("disc.nkit.gcz", ToGcz(nkit, 0x4000)),
                     })
            {
                var image = Path.Combine(root, name);
                File.WriteAllBytes(image, bytes);
                var info = DiscImage.ReadInfo(image);
                if (info is not { GameId: "RTSTAF", Revision: 1, DiscNumber: 0, Title: "SELF TEST DISC" })
                    throw new Exception($"{name}: the disc header read back as {info}.");
                var output = Path.Combine(root, name + ".out");
                DiscImage.ExtractDataPartition(image, output);
                foreach (var (relative, content) in layout.Expected)
                {
                    var path = Path.Combine(output, relative);
                    if (!File.Exists(path)) throw new Exception($"{name}: {relative} was not extracted.");
                    if (!File.ReadAllBytes(path).AsSpan().SequenceEqual(content))
                        throw new Exception($"{name}: {relative} differs from the disc.");
                }
                var count = Directory.GetFiles(output, "*", SearchOption.AllDirectories).Length;
                if (count != layout.Expected.Count)
                    throw new Exception($"{name}: {count} files extracted, expected {layout.Expected.Count}.");
            }
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    private sealed record DiscLayout(byte[] Disc, byte[] PartitionHeader, byte[] User, byte[] Fst,
        Dictionary<string, byte[]> Expected);

    private static void Node(byte[] fst, int index, byte kind, int nameOffset, uint offset, uint length)
    {
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(index * 12), (uint)(kind << 24 | nameOffset));
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(index * 12 + 4), offset);
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(index * 12 + 8), length);
    }

    private static DiscLayout BuildDisc()
    {
        var random = new Random(1234);
        byte[] Bytes(int length) { var b = new byte[length]; random.NextBytes(b); return b; }
        var dataStart = PartitionOffset + DataOffset;
        var disc = new byte[dataStart + DataSectors * Sector];

        // Disc header, partition table, region.
        var header = disc.AsSpan(0, 0x440);
        "RTSTAF"u8.CopyTo(header);
        header[7] = 1;
        BinaryPrimitives.WriteUInt32BigEndian(header[0x18..], 0x5D1C9EA3);
        "SELF TEST DISC"u8.CopyTo(header[0x20..]);
        BinaryPrimitives.WriteUInt32BigEndian(disc.AsSpan(0x40000), 1);
        BinaryPrimitives.WriteUInt32BigEndian(disc.AsSpan(0x40004), 0x40020 >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(disc.AsSpan(0x40020), (uint)(PartitionOffset >> 2));
        var region = Bytes(0x20);
        region.CopyTo(disc, 0x4E000);

        // Partition header: ticket (retail issuer, encrypted title key), TMD, cert chain, H3, data.
        var partition = disc.AsSpan((int)PartitionOffset);
        Encoding.ASCII.GetBytes("Root-CA00000001-XS00000003").CopyTo(partition[0x140..]);
        var titleId = Bytes(8);
        titleId.CopyTo(partition[0x1DC..]);
        var titleKey = Bytes(16);
        using (var common = Aes.Create())
        {
            common.Key = RetailCommonKey;
            var iv = new byte[16];
            titleId.CopyTo(iv, 0);
            common.EncryptCbc(titleKey, iv, PaddingMode.None).CopyTo(partition[0x1BF..]);
        }
        var tmd = Bytes(0x208);
        var cert = Bytes(0xA00);
        var h3 = Bytes(0x18000);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2A4..], (uint)tmd.Length);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2A8..], 0x2C0 >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2AC..], (uint)cert.Length);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2B0..], 0x4E0 >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2B4..], 0x8000 >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2B8..], (uint)(DataOffset >> 2));
        BinaryPrimitives.WriteUInt32BigEndian(partition[0x2BC..], DataSectors * Sector >> 2);
        tmd.CopyTo(partition[0x2C0..]);
        cert.CopyTo(partition[0x4E0..]);
        h3.CopyTo(partition[0x8000..]);
        var ticket = partition[..0x2A4].ToArray();

        // Partition user data: boot, bi2, apploader, DOL, FST and three files (one crosses a sector boundary, one is
        // pure junk: 0x1C zeroes, then the disc's junk at its offset).
        var user = new byte[DataSectors * SectorData];
        var boot = user.AsSpan(0, 0x440);
        header[..0x100].CopyTo(boot);
        var bi2 = Bytes(0x2000);
        bi2.CopyTo(user, 0x440);
        var apploader = Bytes(0x20 + 0x180);
        BinaryPrimitives.WriteUInt32BigEndian(apploader.AsSpan(0x14), 0x180);
        BinaryPrimitives.WriteUInt32BigEndian(apploader.AsSpan(0x18), 0);
        apploader.CopyTo(user, 0x2440);
        const int dolOffset = 0x2800;
        var dol = Bytes(0x100 + 0x400);
        dol.AsSpan(0, 0x100).Clear();
        BinaryPrimitives.WriteUInt32BigEndian(dol.AsSpan(0), 0x100); // text0 offset
        BinaryPrimitives.WriteUInt32BigEndian(dol.AsSpan(0x90), 0x400); // text0 size
        dol.CopyTo(user, dolOffset);
        var first = Bytes(0x9000);
        var second = Bytes(0x300);
        var junkFile = new byte[JunkLength];
        var lfg = new LaggedFibonacci();
        for (var k = JunkNulls; k < JunkLength; k++)
        {
            var fs = (uint)(JunkOffset + k);
            lfg.InitForSector("RTST"u8, 0, fs / Sector);
            lfg.Skip((int)(fs % Sector));
            lfg.Fill(junkFile.AsSpan(k, 1));
        }
        first.CopyTo(user, FirstOffset);
        junkFile.CopyTo(user, JunkOffset);
        second.CopyTo(user, SecondOffset);
        // Nodes: root, "a.bin", "j.bin", "sub/", "sub/ｌ.brstm" (Shift-JIS 0x82 0x8C).
        var names = new List<byte>();
        int Name(byte[] name) { var offset = names.Count; names.AddRange(name); names.Add(0); return offset; }
        var fst = new byte[5 * 12];
        Node(fst, 0, 1, Name([]), 0, 5);
        Node(fst, 1, 0, Name("a.bin"u8.ToArray()), FirstOffset / 4, (uint)first.Length);
        Node(fst, 2, 0, Name("j.bin"u8.ToArray()), JunkOffset / 4, JunkLength);
        Node(fst, 3, 1, Name("sub"u8.ToArray()), 0, 5);
        Node(fst, 4, 0, Name([0x82, 0x8C, .. ".brstm"u8]), SecondOffset / 4, (uint)second.Length);
        fst = [.. fst, .. names];
        fst = fst.AsSpan().ToArray().Concat(new byte[(4 - fst.Length % 4) % 4]).ToArray(); // 4-aligned, as extracted
        fst.CopyTo(user, FstOffset);
        BinaryPrimitives.WriteUInt32BigEndian(boot[0x420..], dolOffset >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(boot[0x424..], FstOffset >> 2);
        BinaryPrimitives.WriteUInt32BigEndian(boot[0x428..], (uint)fst.Length >> 2);

        // Encrypt: per sector, 0x400 bytes standing in for the encrypted hashes, then the data with IV = bytes 0x3D0.
        using (var cipher = Aes.Create())
        {
            cipher.Key = titleKey;
            for (var s = 0; s < DataSectors; s++)
            {
                var raw = disc.AsSpan((int)(dataStart + s * Sector), Sector);
                random.NextBytes(raw[..0x400]);
                cipher.EncryptCbc(user.AsSpan(s * SectorData, SectorData), raw.Slice(0x3D0, 16), raw[0x400..], PaddingMode.None);
            }
        }

        var expected = new Dictionary<string, byte[]>
        {
            [Path.Combine("sys", "boot.bin")] = boot.ToArray(),
            [Path.Combine("sys", "bi2.bin")] = bi2,
            [Path.Combine("sys", "apploader.img")] = apploader,
            [Path.Combine("sys", "fst.bin")] = fst,
            [Path.Combine("sys", "main.dol")] = dol,
            [Path.Combine("disc", "header.bin")] = disc.AsSpan(0, 0x100).ToArray(),
            [Path.Combine("disc", "region.bin")] = region,
            ["ticket.bin"] = ticket,
            ["tmd.bin"] = tmd,
            ["cert.bin"] = cert,
            ["h3.bin"] = h3,
            [Path.Combine("files", "a.bin")] = first,
            [Path.Combine("files", "j.bin")] = junkFile,
            [Path.Combine("files", "sub", "ｌ.brstm")] = second,
        };
        return new DiscLayout(disc, disc.AsSpan((int)PartitionOffset, (int)DataOffset).ToArray(), user, fst, expected);
    }

    /// <summary>
    /// The same disc as a legacy NKit image: header flags "no hashes, no encryption", "NKIT v01" at 0x200 of the
    /// disc and of the partition's boot.bin (+0x10: the hashed partition size / 4), the partition data stored plain
    /// with the files packed after the FST and the hash-flag words, each followed by its encoded gap.
    /// </summary>
    private static byte[] ToNkit(DiscLayout clean)
    {
        var fstEnd = FstOffset + clean.Fst.Length;
        const int flagsLength = 4; // one 2 MiB hash group
        var aOffset = fstEnd + flagsLength + 4;              // after the first-gap word
        var jOffset = aOffset + 0x9000 + 4;                  // after a.bin's gap word
        var lOffset = jOffset + 12;                          // after j.bin's junk-file words and its gap word
        var end = lOffset + 0x300 + 4;                       // after the last file's gap word

        var fs = new byte[(end + Sector - 1) / Sector * Sector];
        clean.User.AsSpan(0, FstOffset).CopyTo(fs);
        "NKIT v01"u8.CopyTo(fs.AsSpan(0x200));
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(0x210), DataSectors * Sector / 4);
        var fst = (byte[])clean.Fst.Clone();
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(1 * 12 + 4), (uint)aOffset / 4);
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(2 * 12 + 4), (uint)jOffset / 4);
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(2 * 12 + 8), 0); // a junk file has no data in NKit
        BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(4 * 12 + 4), (uint)lOffset / 4);
        fst.CopyTo(fs, FstOffset);
        // Gap words: type in the low 2 bits (0 all junk, 3 junk file: nulls << 2, then the file size).
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(fstEnd + flagsLength), (uint)(FirstOffset - fstEnd));
        clean.User.AsSpan(FirstOffset, 0x9000).CopyTo(fs.AsSpan(aOffset));
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(aOffset + 0x9000), (uint)(JunkOffset - (FirstOffset + 0x9000)));
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(jOffset), JunkNulls << 2 | 3);
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(jOffset + 4), JunkLength);
        BinaryPrimitives.WriteUInt32BigEndian(fs.AsSpan(jOffset + 8), (uint)(SecondOffset - (JunkOffset + ((JunkLength + 3) & ~3))));
        clean.User.AsSpan(SecondOffset, 0x300).CopyTo(fs.AsSpan(lOffset));

        var image = new byte[PartitionOffset + DataOffset + fs.Length];
        clean.Disc.AsSpan(0, (int)PartitionOffset).CopyTo(image);
        image[0x60] = image[0x61] = 1;
        "NKIT v01"u8.CopyTo(image.AsSpan(0x200));
        clean.PartitionHeader.CopyTo(image, PartitionOffset);
        BinaryPrimitives.WriteUInt32BigEndian(image.AsSpan((int)PartitionOffset + 0x2BC), (uint)fs.Length >> 2);
        fs.CopyTo(image, PartitionOffset + DataOffset);
        return image;
    }

    private static byte[] ToCiso(byte[] disc)
    {
        var header = new byte[Sector];
        "CISO"u8.CopyTo(header);
        BinaryPrimitives.WriteUInt32LittleEndian(header.AsSpan(4), Sector);
        var blocks = new List<byte>(header);
        for (var b = 0; b < disc.Length / Sector; b++)
        {
            var block = disc.AsSpan(b * Sector, Sector);
            if (!block.ContainsAnyExcept((byte)0)) continue; // absent blocks read as zeroes
            header[8 + b] = 1;
            blocks.AddRange(block.ToArray());
        }
        var result = blocks.ToArray();
        header.CopyTo(result, 0);
        return result;
    }

    /// <summary>GCZ with <paramref name="blockSize"/>-byte blocks (NKit writes 16 KiB ones).</summary>
    private static byte[] ToGcz(byte[] disc, int blockSize)
    {
        var count = (disc.Length + blockSize - 1) / blockSize;
        var data = new MemoryStream();
        var pointers = new ulong[count];
        var hashes = new uint[count];
        for (var b = 0; b < count; b++)
        {
            var block = new byte[blockSize];
            disc.AsSpan(b * blockSize, Math.Min(blockSize, disc.Length - b * blockSize)).CopyTo(block);
            var compressed = new MemoryStream();
            using (var zlib = new ZLibStream(compressed, CompressionLevel.Fastest, leaveOpen: true)) zlib.Write(block);
            // Odd blocks are stored as they are, flagged by the top bit of their pointer.
            var stored = b % 2 == 1 || compressed.Length >= blockSize ? block : compressed.ToArray();
            pointers[b] = (ulong)data.Length | (ReferenceEquals(stored, block) ? 1UL << 63 : 0);
            hashes[b] = Adler32(stored);
            data.Write(stored);
        }
        var result = new byte[32 + count * 12 + data.Length];
        BinaryPrimitives.WriteUInt32LittleEndian(result, 0xB10BC001);
        BinaryPrimitives.WriteUInt32LittleEndian(result.AsSpan(4), 1);
        BinaryPrimitives.WriteUInt64LittleEndian(result.AsSpan(8), (ulong)data.Length);
        BinaryPrimitives.WriteUInt64LittleEndian(result.AsSpan(16), (ulong)disc.Length);
        BinaryPrimitives.WriteUInt32LittleEndian(result.AsSpan(24), (uint)blockSize);
        BinaryPrimitives.WriteUInt32LittleEndian(result.AsSpan(28), (uint)count);
        for (var b = 0; b < count; b++)
        {
            BinaryPrimitives.WriteUInt64LittleEndian(result.AsSpan(32 + b * 8), pointers[b]);
            BinaryPrimitives.WriteUInt32LittleEndian(result.AsSpan(32 + count * 8 + b * 4), hashes[b]);
        }
        data.ToArray().CopyTo(result, 32 + count * 12);
        return result;
    }

    private static uint Adler32(ReadOnlySpan<byte> data)
    {
        uint a = 1, b = 0;
        foreach (var value in data)
        {
            a = (a + value) % 65521;
            b = (b + a) % 65521;
        }
        return (b << 16) | a;
    }
}
