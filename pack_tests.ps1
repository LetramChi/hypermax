# Gathers what is needed to test Hyper MAX away from this PC. It only reads; nothing in the game changes.
#   powershell -ExecutionPolicy Bypass -File .\pack_tests.ps1
# Leaves in logs\package:
#   tests.zip.001, .002, ...   Hyper MAX data (of the audio only its tables, no music or voices), translated code, replays
#                              and logs, in parts
#   sizes.txt                  size of each folder
# The package holds game data: it is for private testing, not for publishing.
param([string]$Root = "", [int]$PartMB = 80)
$ErrorActionPreference = "Stop"
if (-not $Root) { $Root = if ((Split-Path $PSScriptRoot -Leaf) -eq "tools") { Split-Path $PSScriptRoot -Parent } else { $PSScriptRoot } }
$Root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Root).TrimEnd("\")
$P = "$Root\logs\package"
if (Test-Path $P) { Get-ChildItem $P -File | Where-Object { $_.Name -like "tests.zip*" -or $_.Name -eq "sizes.txt" } | Remove-Item -Force }
New-Item -ItemType Directory $P -Force | Out-Null

# 1) sizes (without following links)
$lines = @()
foreach ($c in "$Root\game\data\hyper-max", "$Root\game\data\hyper-max\audio", "$Root\graft", "$Root\build\gen", "$Root\media", "$Root\hsfa_out") {
    if (-not (Test-Path $c)) { $lines += "{0,13}  {1}" -f "not found", $c; continue }
    $b = [long]0; $n = 0
    $queue = New-Object System.Collections.Stack; $queue.Push((Get-Item $c -Force))
    while ($queue.Count) {
        foreach ($i in Get-ChildItem -LiteralPath $queue.Pop().FullName -Force -ErrorAction SilentlyContinue) {
            if ($i.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            if ($i.PSIsContainer) { $queue.Push($i) } else { $b += $i.Length; $n++ }
        }
    }
    $lines += "{0,10:N1} MB  {1,7} files  {2}" -f ($b / 1MB), $n, $c
}
$lines | Set-Content "$P\sizes.txt" -Encoding UTF8
$lines | ForEach-Object { Write-Host "  $_" }

# 2) package (tar.exe comes with Windows 10/11 and writes .zip)
$what = @("game/data/hyper-max", "build/gen", "game/replays", "game/config.ini", "game/controls.ini", "logs/hsfa.log") | Where-Object { Test-Path "$Root\$_" }
Write-Host "`nCompressing..."
& "$env:SystemRoot\System32\tar.exe" -a -c -f "$P\tests.zip" -C $Root --exclude "game/data/hyper-max/audio/*.raw" --exclude "game/data/hyper-max/audio/*.adx" @what
if ($LASTEXITCODE -ne 0) { throw "tar ended with an error (code $LASTEXITCODE)" }

# 3) in parts
$source = [IO.File]::OpenRead("$P\tests.zip"); $buffer = New-Object byte[] (4MB); $k = 0
try {
    while ($source.Position -lt $source.Length) {
        $k++; $part = [IO.File]::Create(("{0}\tests.zip.{1:000}" -f $P, $k)); $left = [long]$PartMB * 1MB
        try {
            while ($left -gt 0 -and ($l = $source.Read($buffer, 0, [int][Math]::Min($buffer.Length, $left))) -gt 0) { $part.Write($buffer, 0, $l); $left -= $l }
        } finally { $part.Close() }
    }
} finally { $source.Close() }
Remove-Item "$P\tests.zip"
Write-Host "`nDone: $k part(s) in $P" -ForegroundColor Green
