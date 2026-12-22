namespace OpuaRecomp.Setup.Common;

/// <summary>
/// The names every setup host, script, and the runtime agree on. The file-system name is the runtime's
/// <c>kApplicationDirectoryName</c> (runtime/include/runtime_config.h): it names the per-user data directory,
/// so the two must never drift apart.
/// </summary>
public static class ProductNames
{
    public const string DisplayName = "One Piece: Recompiled Adventure";
    public const string FileSystemName = "One Piece Recompiled Adventure";

    public const string TechnicalId = "opua-recomp";

    /// <summary>The translated game executable without extension (CMake target <c>opua_recomp</c>).</summary>
    public const string GameExecutableBaseName = "opua-recomp";

    public const string SetupBaseName = "opua-recomp-setup";

    /// <summary>
    /// The supported discs of One Piece Unlimited Adventure, one per projects/*/recomp.yml (Test-PinnedFacts.ps1):
    /// NTSC-U (the canonical release the runtime names its guest addresses by) and NTSC-J.
    /// </summary>
    public static readonly IReadOnlyList<string> SupportedGameIds = ["RIPEAF", "RIPJAF"];

    /// <summary>The supported discs for messages.</summary>
    public const string SupportedReleasesText = "NTSC-U RIPEAF or NTSC-J RIPJAF";

    /// <summary>
    /// A release as messages name it: the region and game id, plus the disc revision when it is not 0
    /// ("NTSC-J (RIPJAF revision 1)"). <paramref name="region"/> is the region name of the game id.
    /// </summary>
    public static string DescribeRelease(string region, string gameId, int discRevision) =>
        discRevision == 0 ? $"{region} ({gameId})" : $"{region} ({gameId} revision {discRevision})";

    /// <summary>The disc of an installation whose state predates the recorded game id (only NTSC-U existed then).</summary>
    public const string LegacyGameId = "RIPEAF";

    public static bool IsSupportedGameId(string gameId) => SupportedGameIds.Contains(gameId, StringComparer.Ordinal);

    /// <summary>The NTSC-J release (game id region letter J): Japanese text only.</summary>
    public static bool IsJapaneseRelease(string? gameId) => gameId is { Length: >= 4 } && gameId[3] == 'J';

    public const string GameTitle = "One Piece Unlimited Adventure";

    public static string GameExecutableFileName =>
        OperatingSystem.IsWindows() ? GameExecutableBaseName + ".exe" : GameExecutableBaseName;
}
