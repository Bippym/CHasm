$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$chasm  = Join-Path $root "build\chasm.exe"
$chlink = Join-Path $root "build\chlink.exe"
$chunk  = Join-Path $root "build\chunk.exe"
$chlib  = Join-Path $root "build\chlib.exe"
$tmpDir = Join-Path $root "build\test_out\suite"
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

Write-Host "=== 1. Fixture Assembly Tests ===" -ForegroundColor Cyan
foreach ($f in (Get-ChildItem (Join-Path $PSScriptRoot "fixtures\*.s"))) {
    $base = $f.BaseName
    $cpuFlag = if ($base -match "060") { "-m68060" } elseif ($base -match "040") { "-m68040" } elseif ($base -match "030") { "-m68030" } elseif ($base -match "020") { "-m68020" } else { "-m68000" }
    $outBin = Join-Path $tmpDir "$base.bin"
    & $chasm -Fbin $cpuFlag -quiet -o $outBin $f.FullName
    if ($LASTEXITCODE -ne 0) { throw "chasm failed on $base" }
    Write-Host "[PASS] $base ($((Get-Item $outBin).Length) bytes)" -ForegroundColor Green
}

Write-Host "`n=== 2. Optional Differential Tests vs vasmm68k_mot ===" -ForegroundColor Cyan
& (Join-Path $PSScriptRoot "diff_test.ps1")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n=== 3. Amiga Hunk Object & Executable Tests ===" -ForegroundColor Cyan
& (Join-Path $PSScriptRoot "hunk_test.ps1")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n=== 4. Listing (-L), CHlib (.lib), CHlink (-gc-sections), CHunk (-d) ===" -ForegroundColor Cyan
$lstPath = Join-Path $tmpDir "hunk_a.lst"
& $chasm -Fhunk -m68020 -L $lstPath -quiet -o (Join-Path $tmpDir "a.o") (Join-Path $PSScriptRoot "hunk_a.s")
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $lstPath)) { throw "chasm -L failed" }
& $chasm -Fhunk -m68020 -quiet -o (Join-Path $tmpDir "b.o") (Join-Path $PSScriptRoot "hunk_b.s")
if ($LASTEXITCODE -ne 0) { throw "chasm hunk_b failed" }

$libPath = Join-Path $tmpDir "helper.lib"
& $chlib c $libPath (Join-Path $tmpDir "b.o")
if ($LASTEXITCODE -ne 0) { throw "chlib c failed" }
& $chlib t $libPath
if ($LASTEXITCODE -ne 0) { throw "chlib t failed" }

$libExe = Join-Path $tmpDir "linked_from_lib"
& $chlink -bamigahunk -gc-sections -o $libExe (Join-Path $tmpDir "a.o") $libPath
if ($LASTEXITCODE -ne 0) { throw "chlink with .lib + -gc-sections failed" }

& $chunk -d $libExe | Select-Object -First 20
if ($LASTEXITCODE -ne 0) { throw "chunk -d failed" }
Write-Host "[PASS] -L listing, chlib, chlink (.lib + -gc-sections), and chunk -d verified!" -ForegroundColor Green

Write-Host "`nALL CHASM TOOLCHAIN TESTS PASSED!" -ForegroundColor Green
