$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$buildDir = Join-Path $root "build"
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$chasmSources = @(
    "src\main.c",
    "src\core\arena.c",
    "src\core\strpool.c",
    "src\core\diag.c",
    "src\core\symtab.c",
    "src\core\expr.c",
    "src\core\ir.c",
    "src\core\relax.c",
    "src\syntax\mot\mot_expr.c",
    "src\syntax\mot\mot_parse.c",
    "src\cpu\m68k\m68k_ea.c",
    "src\cpu\m68k\m68k_enc.c",
    "src\output\bin\out_bin.c",
    "src\output\hunk\out_hunk.c"
) | ForEach-Object { Join-Path $root $_ }

$chasmExe  = Join-Path $buildDir "chasm.exe"
$chlinkExe = Join-Path $buildDir "chlink.exe"
$chunkExe  = Join-Path $buildDir "chunk.exe"
$chlibExe  = Join-Path $buildDir "chlib.exe"
$chlinkSrc = Join-Path $root "src\link\chlink.c"
$chunkSrc  = Join-Path $root "src\tools\chunk.c"
$chlibSrc  = Join-Path $root "src\tools\chlib.c"

$vcvars = @(
    "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $vcvars) {
    throw "Could not find Visual Studio vcvars64.bat"
}

$cflags = "/nologo /std:c11 /W4 /O2 /D_CRT_SECURE_NO_WARNINGS"
$srcList = ($chasmSources | ForEach-Object { "`"$_`"" }) -join " "
$cmd = "`"$vcvars`" >nul && " +
       "cl $cflags /Fo`"$buildDir\\`" /Fe`"$chasmExe`" $srcList && " +
       "cl $cflags /Fo`"$buildDir\\`" /Fe`"$chlinkExe`" `"$chlinkSrc`" && " +
       "cl $cflags /Fo`"$buildDir\\`" /Fe`"$chunkExe`" `"$chunkSrc`" && " +
       "cl $cflags /Fo`"$buildDir\\`" /Fe`"$chlibExe`" `"$chlibSrc`""

cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Built: $chasmExe, $chlinkExe, $chunkExe, $chlibExe"
