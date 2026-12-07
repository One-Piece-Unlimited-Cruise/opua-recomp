namespace OpuaRecomp.Setup.Common;

/// <summary>
/// The names every setup host, script, and the runtime agree on. The file-system name is the runtime's
/// <c>kApplicationDirectoryName</c> (runtime/include/runtime_config.h): it names the per-user data directory,
/// so the two must never drift apart.
/// </summary>
public static class ProductNames
{
    public const string DisplayName = "One Piece: Unlimited Recompilation Adventure";
    public const string FileSystemName = "One Piece Unlimited Recompilation Adventure";

    /// <summary>
    /// The per-user folder every One Piece Unlimited Recompilation episode shares for its managed NAND (the runtime's
    /// <c>kSharedDataDirectoryName</c>), so one game finds the other's save. Config.toml stays in <see cref="FileSystemName"/>.
    /// </summary>
    public const string SharedFileSystemName = "One Piece Unlimited Recompilation";
    public const string TechnicalId = "opua-recomp";

    /// <summary>The translated game executable without extension (CMake target <c>opua_recomp</c>).</summary>
    public const string GameExecutableBaseName = "opua-recomp";

    public const string SetupBaseName = "opua-recomp-setup";

    /// <summary>The only supported disc: One Piece Unlimited Adventure, NTSC-U.</summary>
    public const string GameId = "RIPEAF";
    public const string GameTitle = "One Piece Unlimited Adventure";

    public static string GameExecutableFileName =>
        OperatingSystem.IsWindows() ? GameExecutableBaseName + ".exe" : GameExecutableBaseName;
}
