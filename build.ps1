$ErrorActionPreference = 'Stop'

$kitRoot = $PSScriptRoot
$srcDir  = Join-Path $kitRoot 'src'
$binDir  = Join-Path $kitRoot 'bin'
if (-not (Test-Path -LiteralPath $binDir)) { New-Item -ItemType Directory -Path $binDir | Out-Null }

$zig = Get-Command zig -ErrorAction Stop
Write-Host "Using Zig: $($zig.Source)"

$cflags = @('-target', 'x86_64-windows-gnu', '-std=c11', '-O2', '-s', '-Wall', '-Wextra', '-Werror')
$inFile  = Join-Path $srcDir 'dell_g15_5510_cpu_unlock.c'
$outFile = Join-Path $binDir 'dell-g15-5510-cpu-unlock.exe'

Write-Host "Compiling dell-g15-5510-cpu-unlock.exe..."
& zig cc @cflags $inFile -o $outFile -ladvapi32 -lshell32
if ($LASTEXITCODE -ne 0) { throw "Compilation failed for dell-g15-5510-cpu-unlock.exe" }
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $outFile).Hash
$len  = (Get-Item -LiteralPath $outFile).Length
Write-Host "  OK -> $outFile ($len bytes, SHA-256: $hash)"

$efiFile = Join-Path $binDir 'cpu-ec-unlock.efi'
$efiHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $efiFile).Hash
if ($efiHash -ne 'D718E0C3703D798C9C152EB1771B2BD404EDFEDE4F02FB19928085977B149684') {
    throw "Unexpected cpu-ec-unlock.efi SHA-256: $efiHash"
}
Write-Host "  OK -> $efiFile (SHA-256: $efiHash)"

Write-Host "`n=== Running CPU Unlock Verification (Read-Only Status) ==="
& $outFile status
if ($LASTEXITCODE -ne 0) { throw 'dell-g15-5510-cpu-unlock status failed' }
Write-Host "[PASS] CPU kit build & read-only status passed"
