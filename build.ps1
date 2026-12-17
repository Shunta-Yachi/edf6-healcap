$ErrorActionPreference = "Stop"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -property installationPath
}
if (-not $vsPath) {
    $fallback = "C:\Program Files\Microsoft Visual Studio\2022\Community"
    if (Test-Path $fallback) { $vsPath = $fallback }
}
if (-not $vsPath) { throw "Visual Studio not found" }

$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
$root = $PSScriptRoot
$outDir = Join-Path $root "build"
$distDir = Join-Path $root "dist\Mods\Plugins"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $distDir | Out-Null

$cmd = @"
call "$vcvars" >nul
cl /nologo /std:c++17 /O2 /W4 /EHsc /MT /LD "$root\src\EDF6HealCap.cpp" /Fo:"$outDir\EDF6HealCap.obj" /Fe:"$outDir\EDF6HealCap.dll" /link /DLL /IMPLIB:"$outDir\EDF6HealCap.lib"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /O2 /W4 /EHsc /MT "$root\test\test_codecave.cpp" /Fo:"$outDir\test_codecave.obj" /Fe:"$outDir\test_codecave.exe"
if errorlevel 1 exit /b %errorlevel%
"@

$batPath = Join-Path $outDir "do_build.bat"
Set-Content -Path $batPath -Value $cmd -Encoding ASCII
& cmd.exe /c $batPath
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }

Copy-Item "$outDir\EDF6HealCap.dll" "$distDir\EDF6HealCap.dll" -Force
Copy-Item "$root\EDF6HealCap.ini" "$distDir\EDF6HealCap.ini" -Force

Write-Output "=== Build succeeded ==="
Write-Output "DLL: $distDir\EDF6HealCap.dll"
Write-Output "=== Running Unit Tests ==="
& "$outDir\test_codecave.exe"
if ($LASTEXITCODE -ne 0) { throw "Unit tests failed" }

Write-Output "=== Verifying DLL Exports ==="
$dumpbin = Get-ChildItem (Join-Path $vsPath "VC\Tools\MSVC") -Filter dumpbin.exe -Recurse | Where-Object { $_.FullName -match "Hostx64\\x64" } | Select-Object -First 1 -ExpandProperty FullName
& $dumpbin /EXPORTS "$outDir\EDF6HealCap.dll"
