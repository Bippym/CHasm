$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$chasm = Join-Path $root "build\chasm.exe"
$vasm = if ($env:VASM) { $env:VASM } else { (Get-Command vasmm68k_mot -ErrorAction SilentlyContinue).Source }

if (-not $vasm -or -not (Test-Path $vasm)) {
    Write-Host "[SKIP] vasmm68k_mot not found (set `$env:VASM to run differential tests against vasm)" -ForegroundColor Yellow
    exit 0
}

$tmpDir = Join-Path $root "build\test_out"
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

$fixtures = Get-ChildItem (Join-Path $PSScriptRoot "fixtures\*.s")
$passed = 0
$failed = 0

foreach ($f in $fixtures) {
    $base = $f.BaseName
    $chasmOut = Join-Path $tmpDir "$base.chasm.bin"
    $vasmOut  = Join-Path $tmpDir "$base.vasm.bin"

    $cpuFlag = if ($base -match "060") { "-m68060" } elseif ($base -match "040") { "-m68040" } elseif ($base -match "030") { "-m68030" } elseif ($base -match "020") { "-m68020" } else { "-m68000" }
    $commonArgs = @("-Fbin", $cpuFlag, "-quiet")
    if ($base -notmatch "_opt") { $commonArgs += "-no-opt" }

    & $chasm @commonArgs -o $chasmOut $f.FullName
    if ($LASTEXITCODE -ne 0) {
        Write-Host "[FAIL] $base : chasm failed" -ForegroundColor Red
        $failed++
        continue
    }

    & $vasm @commonArgs -o $vasmOut $f.FullName
    if ($LASTEXITCODE -ne 0) {
        Write-Host "[FAIL] $base : vasm failed" -ForegroundColor Red
        $failed++
        continue
    }

    $b1 = [System.IO.File]::ReadAllBytes($chasmOut)
    $b2 = [System.IO.File]::ReadAllBytes($vasmOut)

    if ($b1.Length -ne $b2.Length) {
        Write-Host "[FAIL] $base : size mismatch (chasm=$($b1.Length), vasm=$($b2.Length))" -ForegroundColor Red
        $failed++
        continue
    }

    $diffIdx = -1
    for ($i = 0; $i -lt $b1.Length; $i++) {
        if ($b1[$i] -ne $b2[$i]) { $diffIdx = $i; break }
    }

    if ($diffIdx -ge 0) {
        Write-Host ("[FAIL] {0} : first byte mismatch at offset 0x{1:X} (chasm=0x{2:X2}, vasm=0x{3:X2})" -f $base, $diffIdx, $b1[$diffIdx], $b2[$diffIdx]) -ForegroundColor Red
        $failed++
    } else {
        Write-Host "[PASS] $base ($($b1.Length) bytes identical to vasmm68k_mot)" -ForegroundColor Green
        $passed++
    }
}

Write-Host ""
Write-Host "Summary: $passed passed, $failed failed"
if ($failed -gt 0) { exit 1 }
