using System.Buffers.Binary;

namespace OpuaRecomp.Setup.Common.Disc;

/// <summary>
/// The lagged Fibonacci generator of GameCube / Wii junk data, which RVZ stores as its 68-byte seed. Ported from nod
/// <c>nod/src/util/lfg.rs</c> (the reading half); reference: Dolphin <c>docs/WiaAndRvz.md</c> and
/// <c>LaggedFibonacciGenerator.cpp</c>.
/// </summary>
internal sealed class LaggedFibonacci
{
    private const int K = 521;
    private const int J = 32;
    public const int SeedSize = 17;
    public const int SeedSizeBytes = SeedSize * 4;
    private const int KBytes = K * 4;

    // Each word already holds the output transform ((x & 0xFF00FFFF) | ((x >> 2) & 0x00FF0000)) and is emitted
    // big-endian; the XOR steps of Forward work the same on transformed words.
    private readonly uint[] _buffer = new uint[K];
    private readonly byte[] _bytes = new byte[KBytes];
    private int _position;

    /// <summary>Initializes from a big-endian seed (RVZ packed junk).</summary>
    public void InitWithSeed(ReadOnlySpan<byte> seed)
    {
        for (var i = 0; i < SeedSize; i++) _buffer[i] = BinaryPrimitives.ReadUInt32BigEndian(seed[(i * 4)..]);
        Init();
    }

    /// <summary>
    /// Initializes with the standard junk seed of a disc: game id (4 bytes), disc number and the 0x8000-byte sector
    /// of the junk (nod <c>LaggedFibonacci::generate_seed</c>; NKit <c>NJunk.Stage1Seed</c> / <c>Stage2BaseJunk</c>,
    /// which for Wii partitions counts sectors in the partition's data space).
    /// </summary>
    public void InitForSector(ReadOnlySpan<byte> gameId, byte discNumber, uint sector)
    {
        var seed = ((uint)gameId[2] << 24 | (uint)gameId[1] << 16 | (uint)(byte)(gameId[3] + gameId[2]) << 8 |
                    (byte)(gameId[0] + gameId[1])) ^ discNumber;
        var n = unchecked(seed * 0x260BCD5u ^ sector * 0x1EF29123u);
        for (var i = 0; i < SeedSize; i++)
        {
            uint value = 0;
            for (var bit = 0; bit < 32; bit++)
            {
                n = unchecked(n * 0x5D588B65u + 1);
                value = (value >> 1) | (n & 0x80000000);
            }
            _buffer[i] = value;
        }
        _buffer[16] ^= (_buffer[0] >> 9) ^ (_buffer[16] << 23);
        Init();
    }

    private void Init()
    {
        _position = 0;
        for (var i = SeedSize; i < K; i++)
            _buffer[i] = (_buffer[i - SeedSize] << 23) ^ (_buffer[i - SeedSize + 1] >> 9) ^ _buffer[i - 1];
        for (var i = 0; i < K; i++)
        {
            var x = _buffer[i];
            _buffer[i] = (x & 0xFF00FFFF) | ((x >> 2) & 0x00FF0000);
        }
        for (var i = 0; i < 4; i++) Forward();
        UpdateBytes();
    }

    private void Forward()
    {
        for (var i = 0; i < J; i++) _buffer[i] ^= _buffer[i + K - J];
        for (var i = J; i < K; i++) _buffer[i] ^= _buffer[i - J];
    }

    private void UpdateBytes()
    {
        for (var i = 0; i < K; i++) BinaryPrimitives.WriteUInt32BigEndian(_bytes.AsSpan(i * 4), _buffer[i]);
    }

    public void Skip(int count)
    {
        _position += count;
        if (_position < KBytes) return;
        while (_position >= KBytes)
        {
            Forward();
            _position -= KBytes;
        }
        UpdateBytes();
    }

    public void Fill(Span<byte> output)
    {
        while (!output.IsEmpty)
        {
            if (_position >= KBytes)
            {
                while (_position >= KBytes)
                {
                    Forward();
                    _position -= KBytes;
                }
                UpdateBytes();
            }
            var length = Math.Min(output.Length, KBytes - _position);
            _bytes.AsSpan(_position, length).CopyTo(output);
            _position += length;
            output = output[length..];
        }
    }
}
