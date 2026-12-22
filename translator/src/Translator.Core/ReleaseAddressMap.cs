using System.Globalization;

namespace Translator.Core;

/// <summary>
/// The canonical -> release guest address map of a project that translates another release of the game the runtime
/// was written for (recomp.yml <c>runtime.address_map</c>, written by tools/release-port.mjs). The runtime names guest
/// addresses by their canonical address; its registrations are scanned in canonical addresses and mapped here, and the
/// runtime maps its own addresses through the same table (emitted into RuntimeConfig.h). Addresses outside
/// [<see cref="CanonicalDolStart"/>, <see cref="CanonicalDolEnd"/>) are the same in every release.
/// </summary>
public sealed class ReleaseAddressMap
{
    private readonly Dictionary<uint, uint> _map;

    private ReleaseAddressMap(Dictionary<uint, uint> map, uint canonicalDolEnd)
    {
        _map = map;
        CanonicalDolEnd = canonicalDolEnd;
        var ordered = map.OrderBy(static pair => pair.Key).ToArray();
        Canonical = ordered.Select(static pair => pair.Key).ToArray();
        Release = ordered.Select(static pair => pair.Value).ToArray();
    }

    public const uint CanonicalDolStart = 0x80004000u;

    /// <summary>End of the canonical main.dol (bss end). Must match GuestRegion::kCanonicalDolEnd.</summary>
    public uint CanonicalDolEnd { get; }

    /// <summary>Ascending canonical addresses.</summary>
    public IReadOnlyList<uint> Canonical { get; }

    /// <summary>The release address of each <see cref="Canonical"/> row.</summary>
    public IReadOnlyList<uint> Release { get; }

    public int Count => _map.Count;

    /// <summary>The release address of <paramref name="canonical"/>, or null when the release has no counterpart.</summary>
    public uint? Map(uint canonical)
    {
        if (canonical < CanonicalDolStart || canonical >= CanonicalDolEnd) return canonical;
        return _map.TryGetValue(canonical, out var mapped) ? mapped : null;
    }

    /// <summary>
    /// Reads <c>PAL&lt;TAB&gt;RELEASE[&lt;TAB&gt;kind&lt;TAB&gt;evidence]</c> rows ('#' comments). A release address may
    /// be the counterpart of one canonical address only.
    /// </summary>
    public static ReleaseAddressMap Load(string path, uint canonicalDolEnd = 0x806909A8u)
    {
        if (!File.Exists(path)) throw new FileNotFoundException("Release address map not found.", path);
        var map = new Dictionary<uint, uint>();
        var reverse = new Dictionary<uint, uint>();
        var lineNumber = 0;
        foreach (var raw in File.ReadLines(path))
        {
            lineNumber++;
            var line = raw.TrimEnd('\r');
            if (line.Length == 0 || line.StartsWith('#')) continue;
            var columns = line.Split('\t');
            if (columns.Length < 2 ||
                !uint.TryParse(columns[0], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var canonical) ||
                !uint.TryParse(columns[1], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var release))
            {
                throw new InvalidDataException($"{path}:{lineNumber}: expected 'CANONICAL<TAB>RELEASE' hex addresses.");
            }
            if (!map.TryAdd(canonical, release))
                throw new InvalidDataException($"{path}:{lineNumber}: canonical 0x{canonical:X8} is mapped twice.");
            if (!reverse.TryAdd(release, canonical))
                throw new InvalidDataException(
                    $"{path}:{lineNumber}: release 0x{release:X8} is the counterpart of 0x{reverse[release]:X8} and 0x{canonical:X8}.");
        }
        return new ReleaseAddressMap(map, canonicalDolEnd);
    }
}

public static class RuntimeNativeIndexReleaseMapping
{
    /// <summary>
    /// The index in the release's addresses. A registration whose canonical address has no counterpart is dropped:
    /// the runtime does not register it either (GuestRegion::NativeAddress), so the release's base translation runs.
    /// </summary>
    public static RuntimeNativeIndex MapToRelease(this RuntimeNativeIndex index, ReleaseAddressMap? map, TextWriter? diagnostics = null)
    {
        if (map is null) return index;
        var dropped = new SortedSet<string>(StringComparer.Ordinal);
        var registrations = index.Registrations
            .Select(registration =>
            {
                if (map.Map(registration.Address) is { } address) return registration with { Address = address };
                dropped.Add($"0x{registration.Address:X8} {registration.Symbol} ({registration.SourceFile})");
                return null;
            })
            .OfType<RuntimeNativeRegistration>()
            .ToArray();
        var abis = index.VoidStubAbis
            .Select(entry => map.Map(entry.Address) is { } address ? entry with { Address = address } : null)
            .OfType<RuntimeNativeAbiEntry>()
            .ToArray();
        var effects = index.Effects
            .Select(entry => map.Map(entry.Address) is { } address ? entry with { Address = address } : null)
            .OfType<RuntimeNativeEffectEntry>()
            .ToArray();
        if (dropped.Count > 0 && diagnostics is not null)
        {
            diagnostics.WriteLine($"[translator] {dropped.Count} runtime registrations have no counterpart in this release (base translation runs):");
            foreach (var line in dropped) diagnostics.WriteLine("  " + line);
        }
        return new RuntimeNativeIndex(
            registrations.OrderBy(static r => r.Address).ThenBy(static r => r.Symbol, StringComparer.Ordinal).ToArray(),
            abis.OrderBy(static a => a.Address).ToArray(),
            effects.OrderBy(static e => e.Address).ToArray());
    }
}

public static partial class RuntimeNativeIndexReleaseFeatures
{
    /// <summary>The gate line of a runtime file whose natives belong to one release feature (guest_abi/guest_region.h).</summary>
    [System.Text.RegularExpressions.GeneratedRegex(@"^[ \t]*#define[ \t]+OPUA_NATIVE_GATE[ \t]+OPUA_RELEASE_FEATURE\((?<feature>[A-Za-z_][A-Za-z0-9_]*)\)",
        System.Text.RegularExpressions.RegexOptions.Multiline | System.Text.RegularExpressions.RegexOptions.CultureInvariant)]
    private static partial System.Text.RegularExpressions.Regex GatePattern();

    /// <summary>
    /// The index without the registrations of runtime files gated on a feature the release does not have
    /// (recomp.yml <c>runtime.disabled_features</c>). The runtime skips the same registrations
    /// (OPUA_NATIVE_GATE), so the base translation stays the winner at their addresses on both sides.
    /// Run before <see cref="RuntimeNativeIndexReleaseMapping.MapToRelease"/>: it reads the canonical source files.
    /// </summary>
    public static RuntimeNativeIndex WithoutDisabledFeatures(this RuntimeNativeIndex index,
        IReadOnlyList<string>? disabledFeatures, string nativeSourceDirectory, TextWriter? diagnostics = null)
    {
        if (disabledFeatures is null || disabledFeatures.Count == 0) return index;
        var disabled = disabledFeatures.ToHashSet(StringComparer.Ordinal);
        var root = Path.GetFullPath(nativeSourceDirectory);
        var gatedFiles = new Dictionary<string, string?>(StringComparer.Ordinal);
        string? FeatureOf(string relativePath)
        {
            if (gatedFiles.TryGetValue(relativePath, out var cached)) return cached;
            var path = Path.Combine(root, relativePath);
            string? feature = null;
            if (File.Exists(path))
            {
                var match = GatePattern().Match(File.ReadAllText(path));
                if (match.Success) feature = match.Groups["feature"].Value;
            }
            else
            {
                throw new FileNotFoundException(
                    $"The runtime source of a registration is missing, so its release feature gate cannot be read.", path);
            }
            gatedFiles[relativePath] = feature;
            return feature;
        }

        var dropped = index.Registrations
            .Where(registration => FeatureOf(registration.SourceFile) is { } feature && disabled.Contains(feature))
            .ToArray();
        if (dropped.Length == 0) return index;
        var droppedSet = dropped.ToHashSet();
        var kept = index.Registrations.Where(registration => !droppedSet.Contains(registration)).ToArray();
        var keptAddresses = kept.Select(static registration => registration.Address).ToHashSet();
        var droppedAddresses = dropped.Select(static registration => registration.Address)
            .Where(address => !keptAddresses.Contains(address)).ToHashSet();
        diagnostics?.WriteLine(
            $"[translator] release features off ({string.Join(", ", disabled.Order(StringComparer.Ordinal))}): " +
            $"{dropped.Length} runtime registrations in {dropped.Select(static r => r.SourceFile).Distinct().Count()} file(s) are not used.");
        return new RuntimeNativeIndex(
            kept,
            index.VoidStubAbis.Where(entry => !droppedAddresses.Contains(entry.Address)).ToArray(),
            index.Effects.Where(entry => !droppedAddresses.Contains(entry.Address)).ToArray());
    }
}
