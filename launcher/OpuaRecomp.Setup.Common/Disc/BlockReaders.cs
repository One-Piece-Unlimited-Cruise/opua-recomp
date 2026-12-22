using System.Buffers;
using System.Buffers.Binary;
using System.IO.Compression;

namespace OpuaRecomp.Setup.Common.Disc;

/// <summary>What a block read produced (nod <c>BlockKind</c>).</summary>
internal enum BlockKind
{
    /// <summary>Past the end of the image.</summary>
    None,
    /// <summary>All zeroes (not stored).</summary>
    Zero,
    /// <summary>Disc bytes as on the disc: 0x8000 per sector, Wii partition sectors encrypted with their hashes.</summary>
    Raw,
    /// <summary>Wii partition data decrypted and without hashes: 0x7C00 per sector (WIA / RVZ).</summary>
    PartDecrypted,
}

/// <summary>A run of sectors a block read filled.</summary>
internal readonly record struct Block(uint Sector, uint Count, BlockKind Kind)
{
    public bool Contains(uint sector) => sector >= Sector && sector - Sector < Count;
}

/// <summary>
/// One disc image container (nod <c>nod/src/io/block.rs</c> <c>BlockReader</c>). A block holds whole 0x8000-byte
/// disc sectors; <see cref="ReadBlock"/> fills the block containing <c>sector</c>. Implementations only read the
/// file at offsets and allocate their own scratch space, so blocks can be read from several threads.
/// </summary>
internal interface IBlockReader : IDisposable
{
    /// <summary>Bytes per block (a multiple of the 0x8000 sector size); the output buffer must hold one.</summary>
    int BlockSize { get; }

    /// <summary>The size of the disc the image holds, when the container records it.</summary>
    long? DiscSize { get; }

    Block ReadBlock(byte[] output, uint sector);
}

internal static class BlockReader
{
    public const int SectorSize = 0x8000;
    public const uint WiiMagic = 0x5D1C9EA3;
    public const uint GameCubeMagic = 0xC2339F3D;

    /// <summary>Opens an image by its leading magic (nod <c>detect_internal</c>); TGC and NFS are GameCube /
    /// Wii U containers this setup never needs and are left out.</summary>
    public static IBlockReader Open(string path)
    {
        var file = SplitFile.Open(path);
        try
        {
            Span<byte> magic = stackalloc byte[0x20];
            if (file.Length < magic.Length) throw new InvalidDataException("disc format error: Unknown disc format");
            file.ReadExactly(0, magic);
            IBlockReader reader = BinaryPrimitives.ReadUInt32BigEndian(magic) switch
            {
                0x4349534F => new CisoReader(file), // "CISO"
                0x01C00BB1 => new GczReader(file),
                0x57424653 => new WbfsReader(file), // "WBFS"
                0x57494101 => new WiaReader(file, rvz: false), // "WIA\1"
                0x52565A01 => new WiaReader(file, rvz: true), // "RVZ\1"
                _ when BinaryPrimitives.ReadUInt32BigEndian(magic[0x18..]) == WiiMagic ||
                       BinaryPrimitives.ReadUInt32BigEndian(magic[0x1C..]) == GameCubeMagic => new IsoReader(file),
                _ => throw new InvalidDataException("disc format error: Unknown disc format"),
            };
            if (reader.BlockSize % SectorSize != 0)
                throw new InvalidDataException(
                    $"disc format error: Block size {reader.BlockSize} is not a multiple of sector size {SectorSize}");
            return reader;
        }
        catch
        {
            file.Dispose();
            throw;
        }
    }

    public static Block ForBlock(uint blockIndex, int blockSize, BlockKind kind)
    {
        var sectorsPerBlock = (uint)(blockSize / SectorSize);
        return new Block(blockIndex * sectorsPerBlock, sectorsPerBlock, kind);
    }

    public static uint BlockIndex(uint sector, int blockSize) => (uint)((ulong)sector * SectorSize / (ulong)blockSize);
}

/// <summary>A plain disc image (ISO / GCM); nod <c>nod/src/io/iso.rs</c>.</summary>
internal sealed class IsoReader(SplitFile file) : IBlockReader
{
    public int BlockSize => BlockReader.SectorSize;
    public long? DiscSize => file.Length;

    public Block ReadBlock(byte[] output, uint sector)
    {
        var offset = (long)sector * BlockReader.SectorSize;
        if (offset >= file.Length) return new Block(sector, 1, BlockKind.None);
        var length = (int)Math.Min(BlockReader.SectorSize, file.Length - offset);
        file.ReadExactly(offset, output.AsSpan(0, length));
        output.AsSpan(length, BlockReader.SectorSize - length).Clear();
        return new Block(sector, 1, BlockKind.Raw);
    }

    public void Dispose() => file.Dispose();
}

/// <summary>CISO: a presence map of fixed-size blocks, little-endian; nod <c>nod/src/io/ciso.rs</c>.</summary>
internal sealed class CisoReader : IBlockReader
{
    private const int MapSize = BlockReader.SectorSize - 8;
    private readonly SplitFile _file;
    private readonly int _blockSize;
    private readonly ushort[] _map = new ushort[MapSize];

    public CisoReader(SplitFile file)
    {
        _file = file;
        var header = new byte[BlockReader.SectorSize];
        file.ReadExactly(0, header);
        _blockSize = (int)BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(4));
        ushort block = 0;
        for (var i = 0; i < MapSize; i++) _map[i] = header[8 + i] == 1 ? block++ : ushort.MaxValue;
        var fileSize = BlockReader.SectorSize + (long)block * _blockSize;
        if (fileSize > file.Length)
            throw new InvalidDataException(
                $"disc format error: CISO file size mismatch: expected at least {fileSize} bytes, got {file.Length}");
    }

    public int BlockSize => _blockSize;
    public long? DiscSize => null;

    public Block ReadBlock(byte[] output, uint sector)
    {
        var index = BlockReader.BlockIndex(sector, _blockSize);
        if (index >= MapSize) return BlockReader.ForBlock(index, _blockSize, BlockKind.None);
        var physical = _map[index];
        if (physical == ushort.MaxValue) return BlockReader.ForBlock(index, _blockSize, BlockKind.Zero);
        _file.ReadExactly(BlockReader.SectorSize + (long)physical * _blockSize, output.AsSpan(0, _blockSize));
        return BlockReader.ForBlock(index, _blockSize, BlockKind.Raw);
    }

    public void Dispose() => _file.Dispose();
}

/// <summary>
/// GCZ (Dolphin's zlib-compressed blocks, little-endian); nod <c>nod/src/io/gcz.rs</c>. nod refuses blocks smaller
/// than a disc sector; NKit writes GCZ with 16 KiB blocks, so here a sector is assembled from as many stored
/// blocks as it spans (block sizes that divide 0x8000), as Dolphin reads them.
/// </summary>
internal sealed class GczReader : IBlockReader
{
    private const int HeaderSize = 32;
    private readonly SplitFile _file;
    private readonly ulong _compressedSize;
    private readonly long _discSize;
    private readonly int _blockSize;
    private readonly ulong[] _map;
    private readonly uint[] _hashes;
    private readonly long _dataOffset;

    public GczReader(SplitFile file)
    {
        _file = file;
        Span<byte> header = stackalloc byte[HeaderSize];
        file.ReadExactly(0, header);
        _compressedSize = BinaryPrimitives.ReadUInt64LittleEndian(header[8..]);
        _discSize = (long)BinaryPrimitives.ReadUInt64LittleEndian(header[16..]);
        _blockSize = (int)BinaryPrimitives.ReadUInt32LittleEndian(header[24..]);
        var blockCount = (int)BinaryPrimitives.ReadUInt32LittleEndian(header[28..]);
        var tables = new byte[blockCount * 12];
        file.ReadExactly(HeaderSize, tables);
        _map = new ulong[blockCount];
        _hashes = new uint[blockCount];
        for (var i = 0; i < blockCount; i++)
        {
            _map[i] = BinaryPrimitives.ReadUInt64LittleEndian(tables.AsSpan(i * 8));
            _hashes[i] = BinaryPrimitives.ReadUInt32LittleEndian(tables.AsSpan(blockCount * 8 + i * 4));
        }
        _dataOffset = HeaderSize + (long)blockCount * 12;
        if (_blockSize <= 0 || (_blockSize < BlockReader.SectorSize && BlockReader.SectorSize % _blockSize != 0))
            throw new InvalidDataException($"disc format error: GCZ block size {_blockSize} is not usable");
    }

    public int BlockSize => Math.Max(_blockSize, BlockReader.SectorSize);
    public long? DiscSize => _discSize;

    public Block ReadBlock(byte[] output, uint sector)
    {
        if (_blockSize >= BlockReader.SectorSize)
        {
            var index = BlockReader.BlockIndex(sector, _blockSize);
            if (index >= _map.Length) return BlockReader.ForBlock(index, _blockSize, BlockKind.None);
            ReadStoredBlock(index, output);
            return BlockReader.ForBlock(index, _blockSize, BlockKind.Raw);
        }

        // Small blocks: one sector from consecutive stored blocks; past the last block the sector reads zeroes.
        var perSector = BlockReader.SectorSize / _blockSize;
        var first = (long)sector * perSector;
        if (first >= _map.Length) return new Block(sector, 1, BlockKind.None);
        for (var k = 0; k < perSector; k++)
        {
            var slice = output.AsSpan(k * _blockSize, _blockSize);
            if (first + k < _map.Length) ReadStoredBlock((uint)(first + k), slice);
            else slice.Clear();
        }
        return new Block(sector, 1, BlockKind.Raw);
    }

    private void ReadStoredBlock(uint index, Span<byte> output)
    {
        const ulong uncompressedBit = 1UL << 63;
        var fileOffset = _map[index];
        var compressed = (fileOffset & uncompressedBit) == 0;
        fileOffset &= ~uncompressedBit;
        var next = index + 1 < _map.Length ? _map[index + 1] : _compressedSize;
        var compressedSize = (int)((next & ~uncompressedBit) - fileOffset);
        if (compressedSize > _blockSize)
            throw new InvalidDataException(
                $"Compressed block size exceeds block size: {compressedSize} > {_blockSize}");
        if (!compressed && compressedSize != _blockSize)
            throw new InvalidDataException(
                $"Uncompressed block size does not match block size: {compressedSize} != {_blockSize}");

        var buffer = ArrayPool<byte>.Shared.Rent(compressedSize);
        try
        {
            _file.ReadExactly(_dataOffset + (long)fileOffset, buffer.AsSpan(0, compressedSize));
            var checksum = Adler32(buffer.AsSpan(0, compressedSize));
            if (checksum != _hashes[index])
                throw new InvalidDataException(
                    $"Block {index} checksum mismatch: {checksum:x8} != {_hashes[index]:x8}");
            if (compressed)
            {
                using var zlib = new ZLibStream(new MemoryStream(buffer, 0, compressedSize), CompressionMode.Decompress);
                var total = 0;
                int read;
                while (total < _blockSize && (read = zlib.Read(output[total.._blockSize])) > 0) total += read;
                if (total != _blockSize)
                    throw new InvalidDataException(
                        $"Block {index} decompression failed: in: {compressedSize}, out: {total}");
            }
            else
            {
                buffer.AsSpan(0, _blockSize).CopyTo(output);
            }
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
        }
    }

    private static uint Adler32(ReadOnlySpan<byte> data)
    {
        uint a = 1, b = 0;
        while (!data.IsEmpty)
        {
            var chunk = data[..Math.Min(data.Length, 5552)];
            foreach (var value in chunk)
            {
                a += value;
                b += a;
            }
            a %= 65521;
            b %= 65521;
            data = data[chunk.Length..];
        }
        return (b << 16) | a;
    }

    public void Dispose() => _file.Dispose();
}

/// <summary>A single-disc WBFS file (big-endian); nod <c>nod/src/io/wbfs.rs</c>.</summary>
internal sealed class WbfsReader : IBlockReader
{
    private const int DiscHeaderSize = 0x100;
    private const uint NumWiiSectors = 143432 * 2; // double layer discs
    private readonly SplitFile _file;
    private readonly int _blockSize;
    private readonly ushort[] _map;

    public WbfsReader(SplitFile file)
    {
        _file = file;
        Span<byte> header = stackalloc byte[12];
        file.ReadExactly(0, header);
        var numSectors = BinaryPrimitives.ReadUInt32BigEndian(header[4..]);
        var sectorSizeShift = header[8];
        var blockSizeShift = header[9];
        var sectorSize = 1 << sectorSizeShift;
        _blockSize = 1 << blockSizeShift;
        var expectedLength = (long)numSectors * sectorSize;
        if (file.Length != expectedLength)
            throw new InvalidDataException(
                $"disc format error: Invalid WBFS file size: {file.Length}, expected {expectedLength}");
        var discTable = new byte[sectorSize - 12];
        file.ReadExactly(12, discTable);
        if (discTable[0] != 1) throw new InvalidDataException("disc format error: WBFS doesn't contain a disc");
        if (discTable.AsSpan(1).ContainsAnyExcept((byte)0))
            throw new InvalidDataException("disc format error: Only single WBFS discs are supported");
        var maxBlocks = (int)(NumWiiSectors >> (blockSizeShift - 15));
        var map = new byte[maxBlocks * 2];
        file.ReadExactly(sectorSize + DiscHeaderSize, map);
        _map = new ushort[maxBlocks];
        for (var i = 0; i < maxBlocks; i++) _map[i] = BinaryPrimitives.ReadUInt16BigEndian(map.AsSpan(i * 2));
    }

    public int BlockSize => _blockSize;
    public long? DiscSize => null;

    public Block ReadBlock(byte[] output, uint sector)
    {
        var index = BlockReader.BlockIndex(sector, _blockSize);
        if (index >= _map.Length) return BlockReader.ForBlock(index, _blockSize, BlockKind.None);
        var physical = _map[index];
        if (physical == 0) return BlockReader.ForBlock(index, _blockSize, BlockKind.Zero);
        _file.ReadExactly((long)_blockSize * physical, output.AsSpan(0, _blockSize));
        return BlockReader.ForBlock(index, _blockSize, BlockKind.Raw);
    }

    public void Dispose() => _file.Dispose();
}
