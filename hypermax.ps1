# HyperSFAMax from scratch, in the folder where this script is.
#
# Builds HyperSFAMax.exe: Hyper Street Fighter Alpha with the 4 Alpha 3 MAX characters and their Arcade mode.
#
# Usage: PowerShell, from this folder. It does not need administrator rights:
#   powershell -ExecutionPolicy Bypass -File .\hypermax.ps1
#   ... -From 4         rebuilds data, code and exe (the usual with new tools)
#   ... -From 6         rebuilds only the exe
#   ... -To 2           stops after step 2
#   ... -Console        exe with a console (diagnostics)
#   ... -Dev            HyperSFAMax-dev.exe instead of HyperSFAMax.exe; on by itself in a folder called ...-dev
#   ... -Player         HyperSFAMax-player.exe: without the translated code, the one that could be shared (being tested)
#   ... -Player -Pack   and the player's package, which asks for the three games: a single exe, in release
#   ... -RebuildGraft   runs HSFA again in step 2, even if there is a saved graft
#   ... -Root folder    works in another folder
#
# Steps:
#   1 folders, checks the games (media) and LLVM-MinGW, own Python environment
#   2 graft: HSFA puts the 4 MAX characters into Hyper, once; the result is saved in graft and HSFA is not used again
#   3 Hyper's audio from the PS2 ISO
#   4 phase 1: Hyper MAX data        5 phase 2: native code        6 phase 3: the exe
#
# Folders it uses, next to this script (if the script is in a folder called tools, next to that folder):
#   media      games (anthology-usa.iso, alpha3-max-usa.iso, sfa3.zip)
#   venv       Python for these scripts          toolchain  LLVM-MinGW
#   graft      saved result of HSFA              endings    MAX characters' endings, from the PSP ISO
#   build      intermediate files                logs       logs
#   game       THE GAME: HyperSFAMax.exe, SDL3.dll, config.ini, controls.ini, data\
#   hsfa, hsfa_out   HSFA and its build: only for step 2, they can be deleted once graft exists
param(
    [string]$Root            = "",          # empty: the folder of this script
    [string]$Repo            = "",          # engine; empty: third_party\alpha-anthology
    # optional: folders to copy from when something is missing (only read)
    [string]$SourceMedia     = "",
    [string]$SourceHsfa      = "",          # empty: third_party\hsfa
    [string]$SourceToolchain = "",
    [int]$From = 1,
    [int]$To = 6,
    [switch]$Console,
    [switch]$Dev,
    [switch]$Player,
    [switch]$Pack,
    [switch]$RebuildGraft,
    # step 2: MAX characters with Arcade mode (26 Eagle, 27 Maki, 2d Yun, 2e Ingrid)
    [string]$ArcadeMax = "26,27,2d,2e"
)
$ErrorActionPreference = "Continue"   # each step checks its own errors (Check)

$Tools = $PSScriptRoot
if (-not $Root) { $Root = if ((Split-Path $Tools -Leaf) -eq "tools") { Split-Path $Tools -Parent } else { $Tools } }
if (-not $Repo) { $Repo = "$Tools\third_party\alpha-anthology" }
if (-not $SourceHsfa) { $SourceHsfa = "$Tools\third_party\hsfa" }
$Root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Root).TrimEnd("\")
if (-not $PSBoundParameters.ContainsKey("Dev")) { $Dev = (Split-Path $Tools -Leaf) -like "*-dev" }   # -Dev:$false turns it off
$ExeName = if ($Dev) { "HyperSFAMax-dev.exe" } else { "HyperSFAMax.exe" }
$Media = "$Root\media"; $Graft = "$Root\graft"; $Toolchain = "$Root\toolchain\llvm-mingw"
$Build = "$Root\build"; $Game = "$Root\game"; $Logs = "$Root\logs"
$Hsfa = "$Root\hsfa"; $HsfaOut = "$Root\hsfa_out"; $HsfaWork = "$HsfaOut\hsfa-travail"
$Python = "$Root\venv\Scripts\python.exe"; $HsfaPython = "$Hsfa\venv\Scripts\python.exe"
$Games = "anthology-usa.iso", "alpha3-max-usa.iso", "sfa3.zip"

function Step($n, $text) { if ($n -lt $From -or $n -gt $To) { return $false }; Write-Host "`n=== $n/6 $text" -ForegroundColor Cyan; return $true }
function Check($what) { if ($LASTEXITCODE -ne 0) { throw "$what ended with an error (code $LASTEXITCODE)" } }
# Python 3.13+ creates its temporary folders with permissions only for whoever runs the script. If that was an
# administrator, anything moved from there is invisible to the exe opened normally. /reset inherits the folder's again.
function Reset-Permissions($folder) { if (Test-Path $folder) { icacls $folder /reset /T /Q | Out-Null; $global:LASTEXITCODE = 0 } }
function Warn($text) { Write-Host "  WARNING: $text" -ForegroundColor Yellow }
function Copy-Folder($source, $target, [string[]]$exclude = @()) {
    $x = @(); if ($exclude) { $x = @("/XD") + $exclude }
    robocopy $source $target /E /NFL /NDL /NJH /NJS /NP @x /XF *.orig_l3 *.l2 | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $source -> $target failed (code $LASTEXITCODE)" }
    $global:LASTEXITCODE = 0
}
function New-Venv($target, $requirements) {
    $system = (Get-Command python -ErrorAction Stop).Source
    & $system -m venv $target; Check "python -m venv"
    & "$target\Scripts\python.exe" -m pip install --upgrade pip | Out-Null
    & "$target\Scripts\python.exe" -m pip install -r $requirements; Check "pip install"
}
function Save-Graft {
    & $HsfaPython "$Tools\save_graft.py" --hsfa-work $HsfaWork --hsfa-src $Hsfa --out $Graft; Check "save_graft.py (to build the graft again: -From 2 -RebuildGraft)"
    Reset-Permissions $Graft
}
if ($From -lt 1 -or $To -gt 6 -or $From -gt $To) { throw "There are 6 steps: use -From and -To between 1 and 6" }

if (-not (Test-Path "$Repo\src\mix_media.h")) { throw "Cannot find the engine in ${Repo}: this repository is incomplete" }

New-Item -ItemType Directory $Media, $Build, $Game, $Logs -Force | Out-Null

if (Step 1 "Folders, games, LLVM-MinGW and Python") {
    foreach ($f in $Games) {
        if ((Test-Path "$Media\$f") -or -not $SourceMedia -or -not (Test-Path "$SourceMedia\$f")) { continue }
        Write-Host "  copying $f"; Copy-Item "$SourceMedia\$f" $Media
    }
    if (-not (Test-Path "$Toolchain\bin") -and $SourceToolchain) { Write-Host "  copying LLVM-MinGW"; Copy-Folder $SourceToolchain $Toolchain }
    # everything missing is said at once
    $missing = @($Games | Where-Object { -not (Test-Path "$Media\$_") } | ForEach-Object { "$Media\$_" })
    if (-not (Test-Path "$Toolchain\bin")) { $missing += "$Toolchain (LLVM-MinGW, with its bin folder)" }
    if ($missing) { throw "Missing files. Put them here and run this again:`n  " + ($missing -join "`n  ") }
}
if (-not (Test-Path $Python)) {
    Write-Host "  creating the Python environment ($Root\venv)"
    try { New-Venv "$Root\venv" "$Tools\requirements.txt" } catch {
        if (-not (Test-Path $Python)) { throw }
        Warn "could not install Pillow, only needed by review_replays.py ($($_.Exception.Message))"; $global:LASTEXITCODE = 0
    }
}

$saved = Test-Path "$Graft\graft.json"
$built = Test-Path "$HsfaWork\travail\greffe_arcade\constructions\ro9a41_max_fige\b9\ext_liste.txt"
if ($RebuildGraft -and $From -gt 2) { throw "-RebuildGraft needs step 2: use -From 2" }
if (Step 2 "Graft of the 4 MAX characters") {
    if ($saved -and -not $RebuildGraft) { Write-Host "  already saved in $Graft (-RebuildGraft makes it again)" }
    elseif ($built -and -not $RebuildGraft) { Write-Host "  saving the existing HSFA build"; Save-Graft }
    else {
        Write-Host "  building with HSFA (the first time in a new folder takes much longer than 8 minutes)"
        foreach ($f in $Games) { if (-not (Test-Path "$Media\$f")) { throw "$Media\$f is missing" } }
        if ($Root -match " ") { throw "HSFA does not work in a folder with spaces in its path: $Root. Move it or use -Root" }
        # always: it brings the changes of a new version and undoes what an interrupted run left. What is the same is skipped
        Write-Host "  copying HSFA (without venv or caches)"; Copy-Folder $SourceHsfa $Hsfa @("venv", "__pycache__")
        if (-not (Test-Path $HsfaPython)) { Write-Host "  creating HSFA's Python environment"; New-Venv "$Hsfa\venv" "$Hsfa\requirements.txt" }
        if ($ArcadeMax -notmatch '^26(,(27|2d|2e))*$') { throw "-ArcadeMax: 26 first and then 27, 2d or 2e (e.g. 26,27,2d,2e)" }
        $recipe = "$Hsfa\tools\greffe-arcade\construction\ro9a41\greffe\vars_ro9a45_max_140.txt"
        if (Select-String -Path $recipe -Pattern "MAX_ARCADE=1" -Quiet) { throw "The recipe already has the Arcade settings (interrupted run): restore it from $recipe.l2" }
        Copy-Item $recipe "$recipe.l2" -Force
        Push-Location $Hsfa
        try {
            & $HsfaPython "$Tools\patch_hsfa.py" $Hsfa; Check "patch_hsfa.py"
            Write-Host "  Arcade for: $ArcadeMax"
            if (-not $env:HSFA_REJEU_ISO -and -not (Get-Command g++ -ErrorAction SilentlyContinue)) {
                # HSFA compiles a small program of its own with g++; without one, LLVM-MinGW does it
                $tool = "$Build\hsfa_rejeu_iso.exe"; $source = "$Hsfa\tools\son-hyper"
                & "$Toolchain\bin\x86_64-w64-mingw32-clang++.exe" -O2 -std=c++11 -static -s -I "$source\tests" -o $tool "$source\rejeu_iso\rejeu_iso.cpp"; Check "hsfa_rejeu_iso"
                $env:HSFA_REJEU_ISO = $tool
            }
            # X2_BUDGET: with the 4 MAX characters the X2 tables go over the 112 KB HSFA set for itself (its own choice, not
            # a limit of the game): 120 KB. HSFA still checks the real limits.
            # The first five put the four fighters in: HSFA's own recipe only has Eagle.
            Add-Content $recipe " MAX_PERSOS=26,27,2d,2e MAX_MARKED_GRID=1 MAX_FULL_ROSTER=1 MAX_ALL_COMBAT=1 MAX_CPU=1 MAX_ARCADE=1 X2_VALEURS=$ArcadeMax MAX_SEUIL_ARCADE=0 CONV_JUMEAU=1 MAX_BIO=1 X2_BUDGET=1E000" -NoNewline
            # Without --etape, HSFA does the missing stages (ISO, Upper, Hyper, MAX...) and skips those up to date.
            & $HsfaPython scripts\construction\hsfa_build.py --anthology "$Media\anthology-usa.iso" --psp-iso "$Media\alpha3-max-usa.iso" `
                --arcade "$Media\sfa3.zip" --jeux hyperarcademax --sortie $HsfaOut --flux-format adx --oui 2>&1 |
                Tee-Object "$Logs\hsfa.log"
            Check "hsfa_build.py"
            if (Select-String -Path "$Logs\hsfa.log" -Pattern "ECHEC" -Quiet) { throw "HSFA reported ECHEC (failure): check $HsfaWork\journaux" }
        } catch {
            # Diagnostics in a single file: graft logs and the converter's small data (routes, dialogues, tables; text, no
            # graphics or game code). With this the error can be studied without another build.
            $d = "$Logs\hsfa_failure"; Remove-Item $d -Recurse -Force -ErrorAction SilentlyContinue; New-Item -ItemType Directory $d | Out-Null
            Copy-Item "$Logs\hsfa.log", "$HsfaWork\journaux\greffe_hyperarcademax.log", "$HsfaWork\cache\greffe_ha_max\greffe_ha.log" $d -ErrorAction SilentlyContinue
            Copy-Item "$Tools\patch_hsfa.py", "$Hsfa\tools\greffe-arcade\construction\ro9a41\greffe\etape3\x2_tables.tsv" $d -ErrorAction SilentlyContinue
            # without following max_regen's link to itself (home\.cache\sfa3max), which made endless names
            Get-ChildItem "$HsfaWork\cache" -Recurse -Depth 8 -Include *.json, *.s, *.tsv, *.txt -ErrorAction SilentlyContinue |
                Where-Object { $_.Length -lt 3MB -and $_.FullName -match '\\(arcade|converti|prep)\\' -and $_.FullName -notmatch '\\home\\' -and $_.FullName.Length -lt 240 } |
                ForEach-Object { $t = Join-Path $d ($_.FullName.Substring("$HsfaWork\cache".Length + 1) -replace '[\\:]', '__'); Copy-Item $_.FullName $t -ErrorAction SilentlyContinue }
            try { Compress-Archive "$d\*" "$Logs\hsfa_failure.zip" -Force } catch { Warn "could not compress: send the folder $d" }
            Write-Host "`nDiagnostics: $Logs\hsfa_failure.zip" -ForegroundColor Yellow
            throw
        } finally {
            Copy-Item "$recipe.l2" $recipe -Force; Remove-Item "$recipe.l2" -Force
            & $HsfaPython "$Tools\patch_hsfa.py" $Hsfa --undo
            Pop-Location
        }
        Save-Graft
    }
}
# -From 3 or later on an installation whose HSFA build was never saved: it is saved now, without building anything
if ($To -ge 4 -and -not (Test-Path "$Graft\graft.json")) {
    if (-not $built) { throw "There is no saved graft in ${Graft}: run step 2 (-From 2)" }
    Write-Host "`n=== Saving the existing HSFA build in $Graft (only this once)" -ForegroundColor Cyan
    Save-Graft
}

# Up to v0.1.0 the data was in data\hyper-max. It is moved, not made again
function Move-Into($from, $to) {
    New-Item -ItemType Directory $to -Force | Out-Null
    foreach ($item in @(Get-ChildItem -LiteralPath $from -Force)) {
        $target = Join-Path $to $item.Name
        if (-not (Test-Path -LiteralPath $target)) { Move-Item -LiteralPath $item.FullName $target }
        elseif ($item.PSIsContainer) { Move-Into $item.FullName $target }
    }
    if (-not (Get-ChildItem -LiteralPath $from -Force)) { Remove-Item -LiteralPath $from -Force }
}
if ($To -ge 3 -and (Test-Path "$Game\data\hyper-max")) { Write-Host "`nMoving data\hyper-max to data"; Move-Into "$Game\data\hyper-max" "$Game\data" }

if (Step 3 "Hyper's audio (PS2 ISO, about 1.7 GB)") {
    if (Test-Path "$Game\data\audio\commands.bin") { Write-Host "  already there" }
    else { & $Python "$Tools\prepare_hypermax_audio.py" --repo $Repo --iso "$Media\anthology-usa.iso" --out "$Game\data\audio"; Check "prepare_hypermax_audio.py" }
}

if (Step 4 "Phase 1: Hyper MAX data") {
    $Endings = "$Root\endings\raw"
    if (-not (Test-Path "$Endings\end27_u.pac") -and (Test-Path "$Media\alpha3-max-usa.iso")) {
        & $Python "$Tools\extract_endings.py" --iso "$Media\alpha3-max-usa.iso" --out "$Root\endings"; Check "extract_endings.py"
    }
    & $Python "$Tools\prepare_hypermax_data.py" --graft $Graft --out "$Game\data" --endings $Endings; Check "prepare_hypermax_data.py"
}

if (Step 5 "Phase 2: native code") {
    & $Python "$Tools\hypersfa\generate_hypermax_native.py" --repo $Repo --graft $Graft --data "$Game\data" --out "$Build\gen"
    Check "generate_hypermax_native.py"
}

if (Step 6 "Phase 3: the exe") {
    $extra = @()
    if ($Console) { $extra += "--console" }
    if ($Dev) { $extra += "--dev" }
    if ($Player) { $extra += "--player"; $ExeName = "HyperSFAMax-player.exe" }
    & $Python "$Tools\hypersfa\build_hypersfa.py" --repo $Repo --vendor "$Tools\third_party\windows" --gen "$Build\gen" --toolchain $Toolchain --out $Game --work "$Build\exe" @extra
    Check "build_hypersfa.py"
    if (-not (Test-Path "$Game\data\audio\commands.bin")) { Warn "Hyper MAX has no audio (step 3)" }
    Reset-Permissions $Game
    Write-Host "`nDone: $Game\$ExeName" -ForegroundColor Green
    if ($Pack) {
        if (-not $Player) { throw "-Pack goes with -Player: the normal exe cannot be shared" }
        Write-Host "`n=== The player's package" -ForegroundColor Cyan
        & $Python "$Tools\setup\pack_player.py" --game $Game --toolchain $Toolchain --downloads "$Build\downloads" --out "$Root\release"
        Check "pack_player.py"
        Reset-Permissions "$Root\release"
    }
}
