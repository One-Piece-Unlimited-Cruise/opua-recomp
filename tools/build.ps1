# One Piece: Recompiled Adventure: static recompilation pipeline. One project per supported release: projects/opua
# (NTSC-U RIPEAF, the canonical release the runtime names its addresses by, the default) and projects/opua-jp (NTSC-J
# RIPJAF, data/extract_jp/DATA).
#   powershell -File tools/build.ps1 [-Stage all|map|port|rebind|translate|configure|compile] [-Jobs N] [-Project opua]
# Stages (each one reruns the ones after it with -Stage all):
#   map        projects/<Project>/MAP.txt from Ghidra names + Dolphin SDK signatures (tools/build-function-map.mjs)
#   port       (non-canonical releases) projects/<Project>/address_map.tsv and the ported SDK rows (tools/release-port.mjs)
#   rebind     re-point the vendored runtime's HLE bindings at the project's addresses (tools/rebind-runtime.mjs)
#   translate  translator: translate-recursive, generate-data-init, emit-build-shards -> generated/
#   configure  product icon from the dump (tools/make-icon.mjs -> build/icon), then CMake + Ninja with LLVM-MinGW clang -> build/native
#   compile    ninja -> build/native/opua-recomp.exe (product target name comes from runtime/CMakeLists.txt)
# Inputs come from data/ at the repo root (a folder or a directory link, never committed): the extracted disc is the DATA
# folder above the project's inputs.dol.path (data/extract/DATA for NTSC-U, data/extract_jp/DATA for NTSC-J), data/totaldb.dsy
# Dolphin's signature DB (or OPUA_DOLPHIN_DSY).
# Logs go to build/logs/<stage>.log. Exit code is non-zero on the first failing stage.
param(
    [ValidateSet('all', 'map', 'port', 'rebind', 'translate', 'configure', 'compile')] [string] $Stage = 'all',
    [int] $Jobs = 8,
    [string] $Target = '',
    [string] $Project = 'opua'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path -replace '\\', '/'
$data = "$root/data"
$env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
$llvm = $env:OPUA_LLVM_MINGW
if (-not $llvm) {
    $llvm = (Get-ChildItem "$env:LOCALAPPDATA/Microsoft/WinGet/Packages/MartinStorsjo.LLVM-MinGW.UCRT*/llvm-mingw-*/bin" -Directory |
        Sort-Object Name -Descending | Select-Object -First 1).FullName
}
$llvm = $llvm -replace '\\', '/'
$env:Path = ($llvm -replace '/', '\') + ';' + $env:Path
$dolphinDb = if ($env:OPUA_DOLPHIN_DSY) { $env:OPUA_DOLPHIN_DSY } else { "$data/totaldb.dsy" }
$translator = "$root/translator/src/Translator.Cli/bin/Release/net11.0/Translator.Cli.dll"
$proj = "$root/projects/$Project"
if (-not (Test-Path "$proj/recomp.yml")) { throw "missing $proj/recomp.yml" }
$projectYml = "$proj/recomp.yml"
# The extracted disc of this release: inputs.dol.path is <DATA>/sys/main.dol relative to the repo root.
$dolRel = (Select-String -Path $projectYml -Pattern '^\s+path:\s*(\S+main\.dol)\s*$' | Select-Object -First 1).Matches[0].Groups[1].Value
$dol = "$root/$dolRel"
$dvdData = Split-Path (Split-Path $dol -Parent) -Parent
$dvdData = $dvdData -replace '\\', '/'
$isCanonical = -not (Select-String -Path $projectYml -Pattern '^\s+address_map:' -Quiet)
$logs = "$root/build/logs"
New-Item -ItemType Directory -Force $logs | Out-Null

function Invoke-Step([string] $name, [scriptblock] $body) {
    $log = "$logs/$name.log"
    Write-Host "[opua-recomp] $name ..."
    $sw = [Diagnostics.Stopwatch]::StartNew()
    # Windows PowerShell turns native stderr lines into terminating errors under 'Stop'; keep going and judge by
    # the exit code. Logs are UTF-8 so grep can read them.
    $ErrorActionPreference = 'Continue'
    & $body 2>&1 | ForEach-Object { "$_" } | Out-File -Encoding utf8 $log
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    Write-Host ("[opua-recomp] {0} exit={1} ({2:n1}s) log={3}" -f $name, $code, $sw.Elapsed.TotalSeconds, $log)
    if ($code -ne 0) { Get-Content $log -Tail 30; exit $code }
}

$stages = @('map', 'port', 'rebind', 'translate', 'configure', 'compile')
$from = if ($Stage -eq 'all') { 0 } else { [array]::IndexOf($stages, $Stage) }
$run = if ($Stage -eq 'all') { $stages } else { @($Stage) }

foreach ($s in $run) {
    switch ($s) {
        'map' {
            Invoke-Step 'dsy-match' { node "$root/tools/dsy-match.mjs" $dol $dolphinDb "$proj/ghidra_functions.txt" "$proj/dsy_matches.txt" }
            # A non-canonical release ports its SDK names first (sdk_names.tsv feeds the map).
            if (-not $isCanonical) { Invoke-Step 'port' { node "$root/tools/release-port.mjs" --release $Project } }
            Invoke-Step 'map' { node "$root/tools/build-function-map.mjs" $dol "$proj/ghidra_functions.txt" "$proj/dsy_matches.txt" "$proj/MAP.txt" "$proj/map_report.json" }
        }
        'port' {
            if ($isCanonical) { Write-Host "[opua-recomp] port: $Project is the canonical release; nothing to port" }
            else { Invoke-Step 'port' { node "$root/tools/release-port.mjs" --release $Project } }
        }
        'rebind' {
            # rebind re-points the runtime's canonical (NTSC-U) addresses; other releases map them through address_map.tsv.
            if ($isCanonical) { Invoke-Step 'rebind' { node "$root/tools/rebind-runtime.mjs" $root --project $Project } }
        }
        'translate' {
            if (-not (Test-Path $translator)) { Invoke-Step 'translator-build' { dotnet build "$root/translator/src/Translator.Cli/Translator.Cli.csproj" -c Release } }
            Push-Location $root
            try {
                Invoke-Step 'translate' { dotnet $translator translate-recursive 0x8000403C --project $projectYml --outdir generated/functions --output-metadata generated/base_translation_output.json --production-source-bundle generated/base_translation_sources.bin --no-function-files --prune-stale --threads 12 }
                Invoke-Step 'datainit' { dotnet $translator generate-data-init --project $projectYml }
                Invoke-Step 'shards' { dotnet $translator emit-build-shards --project $projectYml --base-metadata generated/base_translation_output.json --base-functions-dir generated/functions --native-source-dir runtime/src --out generated/build_shards }
            } finally { Pop-Location }
        }
        'configure' {
            # Product icon from the user's dump (save icon in memcard/banner.tpl) -> build/icon
            Invoke-Step 'icon' { node "$root/tools/make-icon.mjs" --dvd $dvdData --out "$root/build/icon" }
            Invoke-Step 'configure' {
                cmake -S "$root/runtime" -B "$root/build/native" -G Ninja -DCMAKE_BUILD_TYPE=Release `
                    "-DCMAKE_C_COMPILER=$llvm/clang.exe" "-DCMAKE_CXX_COMPILER=$llvm/clang++.exe" "-DCMAKE_RC_COMPILER=$llvm/llvm-windres.exe" `
                    "-DMKW_AURORA_DIR=$root/third_party/aurora" "-DMKW_TRANSLATED_COMPILE_JOBS=$Jobs" "-DOPUA_ICON_DIR=$root/build/icon"
            }
        }
        'compile' {
            $targetArgs = if ($Target) { @('--target', $Target) } else { @() }
            Invoke-Step 'compile' { cmake --build "$root/build/native" --parallel $Jobs @targetArgs }
        }
    }
}
