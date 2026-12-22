$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$chasm  = Join-Path $root "build\chasm.exe"
$chlink = Join-Path $root "build\chlink.exe"
$tmpDir = Join-Path $root "build\test_out\hunk"
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

$srcA = Join-Path $PSScriptRoot "hunk_a.s"
$srcB = Join-Path $PSScriptRoot "hunk_b.s"

& $chasm -Fhunk -m68020 -linedebug -quiet -o (Join-Path $tmpDir "a_chasm.o") $srcA
if ($LASTEXITCODE -ne 0) { throw "chasm hunk_a failed" }
& $chasm -Fhunk -m68020 -linedebug -quiet -o (Join-Path $tmpDir "b_chasm.o") $srcB
if ($LASTEXITCODE -ne 0) { throw "chasm hunk_b failed" }
& $chlink -bamigahunk -o (Join-Path $tmpDir "exe_chasm") (Join-Path $tmpDir "a_chasm.o") (Join-Path $tmpDir "b_chasm.o")
if ($LASTEXITCODE -ne 0) { throw "chlink failed" }

# Also test -Fhunkexe directly
& $chasm -Fhunkexe -m68020 -quiet -o (Join-Path $tmpDir "direct_chasm") (Join-Path $PSScriptRoot "fixtures\phase1_basic.s")
if ($LASTEXITCODE -ne 0) { throw "chasm -Fhunkexe failed" }

$cLen = (Get-Item (Join-Path $tmpDir "exe_chasm")).Length
Write-Host "[PASS] Amiga Hunk object + chlink + -Fhunkexe succeeded (exe=$cLen bytes)" -ForegroundColor Green
