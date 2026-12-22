using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;

namespace OpuaRecomp.Setup.Common.Disc;

/// <summary>The disc header facts the setup checks a disc by.</summary>
/// <param name="GameId">Header bytes 0-5, e.g. ROUPAF.</param>
/// <param name="Title">The game title at 0x20.</param>
/// <param name="DiscNumber">Header byte 6.</param>
/// <param name="Revision">Header byte 7, the disc version ("Revision" in nodtool info).</param>
public sealed record DiscInfo(string GameId, string Title, int DiscNumber, int Revision);

/// <summary>
/// Reads the user's GameCube / Wii disc image in the setup itself: the parts of nod (encounter/nod v2.0.0-alpha.10,
/// MIT OR Apache-2.0) that the setup used through the bundled nodtool, ported to C#. Containers: ISO/GCM (also
/// split), CISO, GCZ, WBFS (also split), WIA and RVZ (<see cref="BlockReader.Open"/>).
/// <see cref="ExtractDataPartition"/> writes the same tree as <c>nodtool extract &lt;image&gt; &lt;dir&gt;</c>:
/// <c>sys/</c> (boot.bin, bi2.bin, apploader.img, fst.bin, main.dol), <c>files/</c>, <c>disc/</c> (header.bin,
/// region.bin), ticket.bin, tmd.bin, cert.bin and h3.bin.
/// Legacy Wii NKit images (<c>NKIT v01</c>, .nkit.iso / .nkit.gcz) are read too, which nod does not do: their files
/// are the disc's own, and the layout NKit compacted (FST offsets, NKit markers, header flags) is restored as NKit
/// does it (Nanook/NKit, MIT, <c>NKit/Containers/NKitAsIso.Wii.cs</c>), so the tree is the clean disc's.
/// </summary>
public static class DiscImage
{
    /// <summary>The disc header of an image (nodtool info's disc-level Title / Game ID / Disc N, Revision R).</summary>
    public static DiscInfo ReadInfo(string imagePath)
    {
        using var disc = DiscReader.Open(imagePath);
        return disc.Info;
    }

    /// <summary>
    /// Extracts the data partition of a Wii disc image into <paramref name="outputDirectory"/>, as
    /// <c>nodtool extract -q</c> did. <paramref name="progress"/> receives (bytes written, total bytes).
    /// </summary>
    public static void ExtractDataPartition(string imagePath, string outputDirectory,
        Action<long, long>? progress = null, CancellationToken cancellationToken = default)
    {
        using var disc = DiscReader.Open(imagePath);
        disc.ExtractDataPartition(Path.GetFullPath(outputDirectory), progress, cancellationToken);
    }
}

/// <summary>A Wii partition (nod <c>common.rs</c> PartitionInfo).</summary>
internal sealed class WiiPartition
{
    public required int Index { get; init; }
    public required uint Kind { get; init; } // 0 data, 1 update, 2 channel
    public required long Offset { get; init; }
    public required uint DataStartSector { get; init; }
    public required uint DataEndSector { get; init; }
    public required byte[] Header { get; init; } // ticket + offsets, 0x2C0 bytes
    public required Aes Cipher { get; init; }
    public required bool HasEncryption { get; init; }
    public required bool HasHashes { get; init; }

    private uint HeaderWord(int offset) => BinaryPrimitives.ReadUInt32BigEndian(Header.AsSpan(offset));
    public long TmdSize => HeaderWord(0x2A4);
    public long TmdOffset => (long)HeaderWord(0x2A8) << 2;
    public long CertChainSize => HeaderWord(0x2AC);
    public long CertChainOffset => (long)HeaderWord(0x2B0) << 2;
    public long H3TableOffset => (long)HeaderWord(0x2B4) << 2;
    public long DataOffset => (long)HeaderWord(0x2B8) << 2;
    public long DataSize => (long)HeaderWord(0x2BC) << 2;
}

/// <summary>Disc-level reading over one container (nod <c>nod/src/disc/reader.rs</c>, <c>wii.rs</c>, <c>gcn.rs</c>).</summary>
internal sealed class DiscReader : IDisposable
{
    private const int SectorSize = BlockReader.SectorSize;
    private const int HashesSize = 0x400;
    private const int SectorDataSize = SectorSize - HashesSize; // 0x7C00
    private const int BootSize = 0x440;
    private const int Bi2Size = 0x2000;
    private const int RegionSize = 0x20;
    private const long RegionOffset = 0x4E000;
    private const long PartitionGroupOffset = 0x40000;
    private const int PartitionHeaderSize = 0x2C0;
    private const int H3TableSize = 0x18000;

    // The Wii common keys by ticket issuer and common key index (nod wii.rs RETAIL_COMMON_KEYS / DEBUG_COMMON_KEYS).
    private static readonly byte[][] RetailCommonKeys =
    [
        [0xeb, 0xe4, 0x2a, 0x22, 0x5e, 0x85, 0x93, 0xe4, 0x48, 0xd9, 0xc5, 0x45, 0x73, 0x81, 0xaa, 0xf7],
        [0x63, 0xb8, 0x2b, 0xb4, 0xf4, 0x61, 0x4e, 0x2e, 0x13, 0xf2, 0xfe, 0xfb, 0xba, 0x4c, 0x9b, 0x7e],
        [0x30, 0xbf, 0xc7, 0x6e, 0x7c, 0x19, 0xaf, 0xbb, 0x23, 0x16, 0x33, 0x30, 0xce, 0xd7, 0xc2, 0x8d],
    ];
    private static readonly byte[][] DebugCommonKeys =
    [
        [0xa1, 0x60, 0x4a, 0x6a, 0x71, 0x23, 0xb5, 0x29, 0xae, 0x8b, 0xec, 0x32, 0xc8, 0x16, 0xfc, 0xaa],
        [0x67, 0x45, 0x8b, 0x6b, 0xc6, 0x23, 0x7b, 0x32, 0x69, 0x98, 0x3c, 0x64, 0x73, 0x48, 0x33, 0x66],
        [0x2f, 0x5c, 0x1b, 0x29, 0x44, 0xe7, 0xfd, 0x6f, 0xc3, 0x97, 0x96, 0x4b, 0x05, 0x76, 0x91, 0xfa],
    ];

    private readonly IBlockReader _io;
    private byte[] _block;
    private Block _cached;
    private bool _hasCached;
    private readonly byte[] _sector = new byte[SectorSize];
    private (int Partition, uint Sector) _decrypted = (-1, 0);

    // Blocks read ahead on worker threads while files are extracted in disc order (nod's preloader does the same
    // with 4 threads): compressed containers then decompress in parallel. Plain ISO sectors are not worth it.
    private readonly List<(uint Sector, Task<(Block Block, byte[] Buffer)> Read)> _prefetch = [];
    private readonly List<Task> _retired = [];
    private readonly int _prefetchDepth;

    private DiscReader(IBlockReader io)
    {
        _io = io;
        _block = new byte[io.BlockSize];
        _prefetchDepth = io.BlockSize > SectorSize ? Math.Clamp(Environment.ProcessorCount - 1, 0, 4) : 0;
    }

    public byte[] Boot { get; private set; } = [];
    public byte[] Region { get; private set; } = [];
    public List<WiiPartition> Partitions { get; } = [];
    public bool IsWii => BinaryPrimitives.ReadUInt32BigEndian(Boot.AsSpan(0x18)) == BlockReader.WiiMagic;
    private bool IsGameCube => BinaryPrimitives.ReadUInt32BigEndian(Boot.AsSpan(0x1C)) == BlockReader.GameCubeMagic;
    private bool HasPartitionHashes => Boot[0x60] == 0;
    private static ReadOnlySpan<byte> NkitMagic => "NKIT v01"u8;

    /// <summary>A legacy NKit image: "NKIT v01" at 0x200 of the disc header (NKit WiiConsts.NKitHeaderPos).</summary>
    private bool IsNkit => IsWii && Boot.AsSpan(0x200, 8).SequenceEqual(NkitMagic);
    private bool HasPartitionEncryption => Boot[0x61] == 0;

    public DiscInfo Info => new(Encoding.ASCII.GetString(Boot, 0, 6), CString(Boot.AsSpan(0x20, 0x40)), Boot[6], Boot[7]);

    public static DiscReader Open(string path)
    {
        var io = BlockReader.Open(path);
        var reader = new DiscReader(io);
        try
        {
            reader.Load();
            return reader;
        }
        catch
        {
            reader.Dispose();
            throw;
        }
    }

    private void Load()
    {
        Boot = new byte[BootSize];
        ReadRaw(0, Boot);
        if (IsWii)
        {
            if (!IsNkit && Boot.AsSpan(0x200, 4).SequenceEqual("NKIT"u8))
                throw Format($"NKit format \"{Encoding.ASCII.GetString(Boot, 0x200, 8)}\" is not supported (only NKIT v01)");
            if (HasPartitionEncryption && !HasPartitionHashes)
                throw Format("Wii disc is encrypted but has no partition hashes");
            Region = new byte[RegionSize];
            ReadRaw(RegionOffset, Region);
            ReadPartitionInfo();
        }
        else if (!IsGameCube)
        {
            throw Format("Invalid disc header");
        }
    }

    private static InvalidDataException Format(string reason) => new("disc format error: " + reason);

    private static string CString(ReadOnlySpan<byte> bytes)
    {
        var end = bytes.IndexOf((byte)0);
        return ShiftJis.Decode(end < 0 ? bytes : bytes[..end]);
    }

    private Block LoadBlock(uint sector)
    {
        if (_hasCached && _cached.Contains(sector)) return _cached;
        _hasCached = false;
        Block block;
        var index = _prefetch.FindIndex(p =>
            p.Sector == sector || (p.Read.IsCompletedSuccessfully && p.Read.Result.Block.Contains(sector)));
        if (index >= 0)
        {
            (block, var buffer) = _prefetch[index].Read.GetAwaiter().GetResult();
            _prefetch.RemoveAt(index);
            _block = buffer;
        }
        else
        {
            block = _io.ReadBlock(_block, sector);
        }
        if (block.Kind != BlockKind.None && !block.Contains(sector))
            throw new InvalidDataException($"Block read for sector {sector} returned sectors {block.Sector}+{block.Count}");
        _cached = block;
        _hasCached = true;
        Prefetch(block);
        return block;
    }

    /// <summary>Starts reads of the blocks after <paramref name="current"/>; drops read-ahead the reader left behind.</summary>
    private void Prefetch(Block current)
    {
        if (_prefetchDepth == 0 || current.Kind == BlockKind.None) return;
        var end = current.Sector + current.Count;
        var step = (uint)(_io.BlockSize / SectorSize);
        var horizon = end + step * (uint)_prefetchDepth * 2;
        _retired.RemoveAll(task => task.IsCompleted);
        foreach (var (sector, read) in _prefetch)
            if (sector < end || sector >= horizon) _retired.Add(read);
        _prefetch.RemoveAll(p => p.Sector < end || p.Sector >= horizon);
        for (var next = end; _prefetch.Count < _prefetchDepth; next += step)
        {
            if (_prefetch.Exists(p => p.Sector == next)) continue;
            var request = next;
            var io = _io;
            var buffer = new byte[io.BlockSize];
            _prefetch.Add((request, Task.Run(() => (io.ReadBlock(buffer, request), buffer))));
        }
    }

    /// <summary>Disc bytes as on the disc, outside Wii partition data.</summary>
    public void ReadRaw(long offset, Span<byte> destination)
    {
        while (!destination.IsEmpty)
        {
            var sector = (uint)(offset / SectorSize);
            var inSector = (int)(offset % SectorSize);
            var length = Math.Min(destination.Length, SectorSize - inSector);
            var block = LoadBlock(sector);
            switch (block.Kind)
            {
                case BlockKind.None:
                    throw new EndOfStreamException($"The disc image ends before offset {offset:N0}.");
                case BlockKind.Zero:
                    destination[..length].Clear();
                    break;
                case BlockKind.Raw:
                    _block.AsSpan((int)(sector - block.Sector) * SectorSize + inSector, length).CopyTo(destination);
                    break;
                default:
                    throw Format($"offset {offset:X} lies in decrypted partition data");
            }
            destination = destination[length..];
            offset += length;
        }
    }

    private void ReadPartitionInfo()
    {
        Span<byte> groups = stackalloc byte[32];
        ReadRaw(PartitionGroupOffset, groups);
        for (var groupIndex = 0; groupIndex < 4; groupIndex++)
        {
            var count = (int)BinaryPrimitives.ReadUInt32BigEndian(groups[(groupIndex * 8)..]);
            if (count == 0) continue;
            var entriesOffset = (long)BinaryPrimitives.ReadUInt32BigEndian(groups[(groupIndex * 8 + 4)..]) << 2;
            var entries = new byte[count * 8];
            ReadRaw(entriesOffset, entries);
            for (var partIndex = 0; partIndex < count; partIndex++)
            {
                var offset = (long)BinaryPrimitives.ReadUInt32BigEndian(entries.AsSpan(partIndex * 8)) << 2;
                var kind = BinaryPrimitives.ReadUInt32BigEndian(entries.AsSpan(partIndex * 8 + 4));
                var header = new byte[PartitionHeaderSize];
                ReadRaw(offset, header);
                var key = DecryptTitleKey(header);
                if (offset % SectorSize != 0)
                    throw Format($"Partition {groupIndex}:{partIndex} offset is not sector aligned");
                var dataStart = offset + ((long)BinaryPrimitives.ReadUInt32BigEndian(header.AsSpan(0x2B8)) << 2);
                var dataSize = (long)BinaryPrimitives.ReadUInt32BigEndian(header.AsSpan(0x2BC)) << 2;
                var dataEnd = dataStart + dataSize;
                if (dataStart % SectorSize != 0 || dataEnd % SectorSize != 0)
                    throw Format($"Partition {groupIndex}:{partIndex} data is not sector aligned");
                var cipher = Aes.Create();
                cipher.Key = key;
                var partition = new WiiPartition
                {
                    Index = Partitions.Count,
                    Kind = kind,
                    Offset = offset,
                    DataStartSector = (uint)(dataStart / SectorSize),
                    DataEndSector = (uint)(dataEnd / SectorSize),
                    Header = header,
                    Cipher = cipher,
                    HasEncryption = HasPartitionEncryption,
                    HasHashes = HasPartitionHashes,
                };
                Partitions.Add(partition);

                // As in nod: a partition whose boot header is a Wii one must have an FST within its data.
                var boot = new byte[BootSize];
                ReadPartition(partition, 0, boot);
                if (BinaryPrimitives.ReadUInt32BigEndian(boot.AsSpan(0x18)) != BlockReader.WiiMagic) continue;
                var fst = ReadPartition(partition, (long)Word(boot, 0x424) << 2, (int)(Word(boot, 0x428) << 2));
                var maxOffset = 0L;
                foreach (var node in FstNodes(fst))
                    if (node.IsFile) maxOffset = Math.Max(maxOffset, node.Offset + node.Length);
                if (maxOffset > dataSize && dataSize != 0)
                    throw Format($"Partition {groupIndex}:{partIndex} FST exceeds data size");
            }
        }
    }

    private static uint Word(byte[] data, int offset) => BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(offset));

    /// <summary>The ticket's title key, decrypted with the common key of its issuer (nod Ticket::decrypt_title_key).</summary>
    private static byte[] DecryptTitleKey(byte[] header)
    {
        var issuerBytes = header.AsSpan(0x140, 64);
        var end = issuerBytes.IndexOf((byte)0);
        if (end < 0) throw Format("failed to parse certificate issuer");
        var issuer = Encoding.ASCII.GetString(issuerBytes[..end]);
        var keys = issuer switch
        {
            "Root-CA00000001-XS00000003" => RetailCommonKeys,
            "Root-CA00000002-XS00000006" => DebugCommonKeys,
            _ => throw Format($"unknown certificate issuer \"{issuer}\""),
        };
        var keyIndex = header[0x1F1];
        if (keyIndex >= keys.Length) throw Format($"unknown common key index {keyIndex}");
        Span<byte> iv = stackalloc byte[16];
        iv.Clear();
        header.AsSpan(0x1DC, 8).CopyTo(iv);
        using var common = Aes.Create();
        common.Key = keys[keyIndex];
        var titleKey = new byte[16];
        common.DecryptCbc(header.AsSpan(0x1BF, 16), iv, titleKey, PaddingMode.None);
        return titleKey;
    }

    private byte[] ReadPartition(WiiPartition partition, long position, int length)
    {
        var data = new byte[length];
        ReadPartition(partition, position, data);
        return data;
    }

    /// <summary>Decrypted partition data without hashes (nod PartitionReaderWii).</summary>
    public void ReadPartition(WiiPartition partition, long position, Span<byte> destination)
    {
        var sectorData = partition.HasHashes ? SectorDataSize : SectorSize;
        while (!destination.IsEmpty)
        {
            var partSector = (uint)(position / sectorData);
            var inSector = (int)(position % sectorData);
            var absolute = partition.DataStartSector + partSector;
            if (absolute >= partition.DataEndSector)
                throw new EndOfStreamException($"Partition data ends before offset {position:N0}.");
            var length = Math.Min(destination.Length, sectorData - inSector);
            var block = LoadBlock(absolute);
            switch (block.Kind)
            {
                case BlockKind.None:
                    throw new EndOfStreamException($"The disc image ends before sector {absolute}.");
                case BlockKind.Zero:
                    destination[..length].Clear();
                    break;
                case BlockKind.PartDecrypted:
                    if (!partition.HasHashes) throw Format("decrypted partition data of a disc without hashes");
                    _block.AsSpan((int)(absolute - block.Sector) * SectorDataSize + inSector, length).CopyTo(destination);
                    break;
                case BlockKind.Raw:
                    DecryptedSector(partition, absolute, block).Slice(inSector, length).CopyTo(destination);
                    break;
            }
            destination = destination[length..];
            position += length;
        }
    }

    /// <summary>The user data of one raw partition sector: AES-128-CBC over 0x400-0x8000 with the IV at 0x3D0.</summary>
    private ReadOnlySpan<byte> DecryptedSector(WiiPartition partition, uint absolute, Block block)
    {
        var sectorData = partition.HasHashes ? SectorDataSize : SectorSize;
        if (_decrypted == (partition.Index, absolute)) return _sector.AsSpan(0, sectorData);
        var raw = _block.AsSpan((int)(absolute - block.Sector) * SectorSize, SectorSize);
        if (!partition.HasHashes) raw.CopyTo(_sector);
        else if (!partition.HasEncryption) raw[HashesSize..].CopyTo(_sector);
        else partition.Cipher.DecryptCbc(raw[HashesSize..], raw.Slice(0x3D0, 16), _sector, PaddingMode.None);
        _decrypted = (partition.Index, absolute);
        return _sector.AsSpan(0, sectorData);
    }

    private readonly record struct FstNode(int Index, bool IsDirectory, bool IsFile, uint NameOffset, long Offset, long Length);

    private static IEnumerable<FstNode> FstNodes(byte[] fst)
    {
        if (fst.Length < 12) throw Format("FST root node not found");
        var count = (int)Word(fst, 8);
        if ((long)count * 12 > fst.Length) throw Format("FST string table out of bounds");
        for (var i = 1; i < count; i++)
        {
            var kind = fst[i * 12];
            var offset = Word(fst, i * 12 + 4);
            yield return new FstNode(i, kind == 1, kind == 0, Word(fst, i * 12) & 0xFFFFFF,
                kind == 0 ? (long)offset * 4 : offset, Word(fst, i * 12 + 8));
        }
    }

    public void ExtractDataPartition(string outputDirectory, Action<long, long>? progress, CancellationToken cancellationToken)
    {
        if (!IsWii) throw Format("not a Wii disc");
        var partition = Partitions.FirstOrDefault(p => p.Kind == 0) ?? throw Format("Partition type Data not found");

        // Partition meta (nod gcn.rs read_part_meta, wii.rs PartitionReaderWii::meta).
        var boot = ReadPartition(partition, 0, BootSize);
        var bi2 = ReadPartition(partition, BootSize, Bi2Size);
        var apploaderHeader = ReadPartition(partition, BootSize + Bi2Size, 0x20);
        var apploader = ReadPartition(partition, BootSize + Bi2Size,
            checked(0x20 + (int)Word(apploaderHeader, 0x14) + (int)Word(apploaderHeader, 0x18)));
        var fst = ReadPartition(partition, (long)Word(boot, 0x424) << 2, (int)(Word(boot, 0x428) << 2));
        var dolOffset = (long)Word(boot, 0x420) << 2;
        var dolHeader = ReadPartition(partition, dolOffset, 0x100);
        uint dolSize = 0;
        for (var i = 0; i < 7; i++) dolSize = Math.Max(dolSize, Word(dolHeader, i * 4) + Word(dolHeader, 0x90 + i * 4));
        for (var i = 0; i < 11; i++) dolSize = Math.Max(dolSize, Word(dolHeader, 0x1C + i * 4) + Word(dolHeader, 0xAC + i * 4));
        var dol = ReadPartition(partition, dolOffset, (int)Math.Max(dolSize, 0x100));
        byte[]? tmd = partition.TmdSize == 0 ? null : ReadRawArray(partition.Offset + partition.TmdOffset, partition.TmdSize);
        byte[]? cert = partition.CertChainSize == 0
            ? null
            : ReadRawArray(partition.Offset + partition.CertChainOffset, partition.CertChainSize);
        // An NKit partition is stored decrypted and without hashes, but keeps the disc's H3 table in its header.
        byte[]? h3 = partition.HasHashes || IsNkit
            ? ReadRawArray(partition.Offset + partition.H3TableOffset, H3TableSize)
            : null;
        var discHeader = Boot.AsSpan(0, 0x100).ToArray();

        // Files are read where the image keeps them (the NKit FST); the FST written out is the disc's.
        var nodes = FstNodes(fst).ToList();
        var nkit = IsNkit ? RestoreNkitLayout(partition, boot, fst) : null;
        if (nkit is not null)
        {
            boot = nkit.Boot;
            fst = nkit.Fst;
            discHeader[0x60] = discHeader[0x61] = 0; // NKit marked the partitions decrypted and hashless
        }
        long FileLength(FstNode node) =>
            nkit is not null && nkit.JunkFiles.TryGetValue(node.Index, out var junk) ? junk.Length : node.Length;
        var total = nodes.Where(n => n.IsFile).Sum(FileLength) + boot.Length + bi2.Length + apploader.Length +
                    fst.Length + dol.Length;
        long done = 0;
        void Write(string path, byte[] bytes)
        {
            File.WriteAllBytes(path, bytes);
            done += bytes.Length;
            progress?.Invoke(done, total);
        }

        var sys = Path.Combine(outputDirectory, "sys");
        Directory.CreateDirectory(sys);
        Write(Path.Combine(sys, "boot.bin"), boot);
        Write(Path.Combine(sys, "bi2.bin"), bi2);
        Write(Path.Combine(sys, "apploader.img"), apploader);
        Write(Path.Combine(sys, "fst.bin"), fst);
        Write(Path.Combine(sys, "main.dol"), dol);
        var discDirectory = Path.Combine(outputDirectory, "disc");
        Directory.CreateDirectory(discDirectory);
        File.WriteAllBytes(Path.Combine(discDirectory, "header.bin"), discHeader);
        File.WriteAllBytes(Path.Combine(discDirectory, "region.bin"), Region);
        File.WriteAllBytes(Path.Combine(outputDirectory, "ticket.bin"), partition.Header.AsSpan(0, 0x2A4).ToArray());
        if (tmd is not null) File.WriteAllBytes(Path.Combine(outputDirectory, "tmd.bin"), tmd);
        if (cert is not null) File.WriteAllBytes(Path.Combine(outputDirectory, "cert.bin"), cert);
        if (h3 is not null) File.WriteAllBytes(Path.Combine(outputDirectory, "h3.bin"), h3);

        // files/: FST order, nested by each directory's end index (nod FstIter).
        var files = Path.Combine(outputDirectory, "files");
        Directory.CreateDirectory(files);
        var filesRoot = Path.GetFullPath(files) + Path.DirectorySeparatorChar;
        var stringTable = fst.AsSpan((int)Word(fst, 8) * 12); // after the root's node count (checked by FstNodes)
        var segments = new List<(string Name, int End)>();
        var buffer = new byte[1 << 20];
        foreach (var node in nodes)
        {
            cancellationToken.ThrowIfCancellationRequested();
            var keep = 0;
            while (keep < segments.Count && segments[keep].End != node.Index) keep++;
            segments.RemoveRange(keep, segments.Count - keep);
            var name = node.NameOffset < stringTable.Length ? CString(stringTable[(int)node.NameOffset..]) : "<invalid>";
            segments.Add((name, node.IsDirectory ? (int)node.Length : node.Index + 1));

            // An FST name is one path component; anything that would leave files/ is refused.
            if (name is "" or "." or ".." || name.IndexOfAny(['/', '\\', '\0']) >= 0)
                throw Format($"FST entry {node.Index} has an unusable name \"{name}\"");
            var path = Path.GetFullPath(Path.Combine(files, Path.Combine(segments.Select(s => s.Name).ToArray())));
            if (!path.StartsWith(filesRoot, StringComparison.Ordinal))
                throw Format($"FST entry {node.Index} points outside files/");

            if (node.IsDirectory)
            {
                Directory.CreateDirectory(path);
                continue;
            }
            if (!node.IsFile) continue;
            using var output = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 16);
            if (nkit is not null && nkit.JunkFiles.TryGetValue(node.Index, out var junkFile))
            {
                // A file of pure junk: NKit kept only its size; regenerate it like the gap around it.
                for (long written = 0; written < junkFile.Length;)
                {
                    var chunk = (int)Math.Min(buffer.Length, junkFile.Length - written);
                    nkit.FillJunkFile(junkFile, written, buffer.AsSpan(0, chunk));
                    output.Write(buffer, 0, chunk);
                    written += chunk;
                    done += chunk;
                    progress?.Invoke(done, total);
                }
                continue;
            }
            var remaining = node.Length;
            var position = node.Offset;
            while (remaining > 0)
            {
                cancellationToken.ThrowIfCancellationRequested();
                var chunk = (int)Math.Min(buffer.Length, remaining);
                ReadPartition(partition, position, buffer.AsSpan(0, chunk));
                output.Write(buffer, 0, chunk);
                position += chunk;
                remaining -= chunk;
                done += chunk;
                progress?.Invoke(done, total);
            }
        }
    }

    /// <summary>A file NKit replaced by its junk: where it starts in the disc's layout, its size, leading zeroes.</summary>
    private sealed record NkitJunkFile(long Offset, long Length, int Nulls);

    /// <summary>The data partition as the disc had it before NKit compacted it.</summary>
    private sealed class NkitLayout(byte[] boot, byte[] fst, Dictionary<int, NkitJunkFile> junkFiles, long junkStart,
        long partitionFsSize)
    {
        public byte[] Boot { get; } = boot;
        public byte[] Fst { get; } = fst;
        public Dictionary<int, NkitJunkFile> JunkFiles { get; } = junkFiles;
        private readonly LaggedFibonacci _junk = new();

        /// <summary>Bytes of a junk file from <paramref name="offset"/> on (NKit NJunk.Fill: junk keyed on the
        /// partition's game id and disc number per 0x8000 bytes of partition data, zero before the first junk
        /// position and in the last partial sector).</summary>
        public void FillJunkFile(NkitJunkFile file, long offset, Span<byte> destination)
        {
            var junkEnd = partitionFsSize - partitionFsSize % SectorSize;
            while (!destination.IsEmpty)
            {
                var fs = file.Offset + offset;
                var length = (int)Math.Min(destination.Length, SectorSize - fs % SectorSize);
                var part = destination[..length];
                if (offset < file.Nulls)
                {
                    length = (int)Math.Min(length, file.Nulls - offset);
                    destination[..length].Clear();
                }
                else if (fs < junkStart || fs >= junkEnd)
                {
                    part.Clear();
                }
                else
                {
                    _junk.InitForSector(Boot.AsSpan(0, 4), Boot[6], (uint)(fs / SectorSize));
                    _junk.Skip((int)(fs % SectorSize));
                    _junk.Fill(part);
                }
                destination = destination[length..];
                offset += length;
            }
        }
    }

    /// <summary>
    /// Rebuilds the data partition layout of a legacy NKit image (Nanook/NKit NKitAsIso.Wii.cs parseWiiPartition /
    /// decodeWiiFsGap). NKit packed the files back to back in their FST order; after each file it keeps an encoded gap
    /// word that says how much junk, filler or data stood there on the disc. Walking the files with an output cursor
    /// that advances by each file's 4-aligned size plus its decoded gap gives the disc's file offsets.
    /// </summary>
    private NkitLayout RestoreNkitLayout(WiiPartition partition, byte[] nkitBoot, byte[] nkitFst)
    {
        if (!nkitBoot.AsSpan(0x200, 8).SequenceEqual(NkitMagic)) throw Format("the NKit data partition has no NKit header");
        var boot = (byte[])nkitBoot.Clone();
        var fst = (byte[])nkitFst.Clone();
        var fstEnd = ((long)Word(boot, 0x424) << 2) + ((long)Word(boot, 0x428) << 2);
        var dolOffset = (long)Word(boot, 0x420) << 2;
        // The partition's hashed size before NKit (partition NKit header +0x10, /4), in hashless data bytes.
        var hashedSize = (long)Word(boot, 0x210) * 4;
        var fsSize = hashedSize / SectorSize * SectorDataSize + Math.Max(0, hashedSize % SectorSize - HashesSize);
        // NKit stores a bitmask of hash groups it kept (1 bit per 2 MiB hashed, in u32s) between the FST and the files.
        var groups = (fsSize / SectorDataSize * SectorSize + 0x1FFFFF) / 0x200000;
        var flagsLength = (groups + 31) / 32 * 4;
        boot.AsSpan(0x200, 0x20).Clear();

        var files = FstNodes(nkitFst).Where(n => n.IsFile)
            .OrderBy(n => n.Offset).ThenBy(n => n.Length != 0).ThenBy(n => n.Index).ToList();
        var junkFiles = new Dictionary<int, NkitJunkFile>();
        var position = fstEnd;
        if (files.Count > 0)
        {
            var firstGap = files[0].Offset - fstEnd - flagsLength;
            if (firstGap > 0) position += DecodeNkitGap(partition, fstEnd + flagsLength, firstGap, out _);
        }
        for (var i = 0; i < files.Count; i++)
        {
            var file = files[i];
            var start = position;
            if (file.Offset == dolOffset) BinaryPrimitives.WriteUInt32BigEndian(boot.AsSpan(0x420), (uint)(start / 4));
            BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(file.Index * 12 + 4), (uint)(start / 4));
            var aligned = (file.Length + 3) & ~3L;
            position += aligned;
            var next = i + 1 < files.Count ? files[i + 1].Offset : fsSize;
            var gap = next - (file.Offset + aligned);
            if (gap <= 0) continue;
            position += DecodeNkitGap(partition, file.Offset + aligned, gap, out var junk);
            if (junk is { } j)
            {
                junkFiles[file.Index] = new NkitJunkFile(start, j.Length, j.Nulls);
                BinaryPrimitives.WriteUInt32BigEndian(fst.AsSpan(file.Index * 12 + 8), (uint)j.Length);
            }
        }
        var junkStart = fstEnd == 0 ? 0 : fstEnd + 0x1C; // NKit WiiConsts.DataNullsCount zeroes follow the FST
        return new NkitLayout(boot, fst, junkFiles, junkStart, fsSize);
    }

    /// <summary>
    /// How many bytes of the disc an NKit gap encoding at <paramref name="source"/> stands for. A word's low 2 bits are
    /// its type (0 all junk, 1 all filled, 2 mixed blocks, 3 a junk file), the rest its size; 0xFFFFFFFC extends the
    /// size by the next word. A junk-file word (nulls in bits 2-7, then the file size) may be followed by the gap
    /// after that file. All other types stand for exactly their size.
    /// </summary>
    private long DecodeNkitGap(WiiPartition partition, long source, long nkitGapLength, out (long Length, int Nulls)? junkFile)
    {
        junkFile = null;
        uint NextWord()
        {
            Span<byte> word = stackalloc byte[4];
            ReadPartition(partition, source, word);
            source += 4;
            return BinaryPrimitives.ReadUInt32BigEndian(word);
        }
        var value = NextWord();
        var type = value & 3;
        long size = value & ~3u;
        if (size == 0xFFFFFFFC) size = 0xFFFFFFFCL + NextWord();
        long length = 0;
        if (type == 3)
        {
            var nulls = (int)((size & 0xFC) >> 2);
            var fileLength = (long)NextWord();
            junkFile = (fileLength, nulls);
            length += (fileLength + 3) & ~3L;
            if (nkitGapLength <= 8) return length;
            size = NextWord() & ~3u;
        }
        return length + size;
    }

    private byte[] ReadRawArray(long offset, long length)
    {
        var data = new byte[length];
        ReadRaw(offset, data);
        return data;
    }

    public void Dispose()
    {
        // Read-ahead still running uses the container; let it finish before the files close.
        foreach (var read in _prefetch.Select(p => (Task)p.Read).Concat(_retired))
        {
            try { read.Wait(); }
            catch (AggregateException) { }
        }
        _prefetch.Clear();
        _retired.Clear();
        foreach (var partition in Partitions) partition.Cipher.Dispose();
        _io.Dispose();
    }
}
