# Builds the plugin and the offline test host. Requires Visual Studio 2022 Build Tools (x86).
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio Build Tools not found' }
$out = Join-Path $root 'build\bin'
New-Item -ItemType Directory -Force $out | Out-Null
$flags = '/nologo /O2 /MT /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /std:c++17'
$cmd = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "$out" || exit /b 1
cl $flags /LD "$root\src\plugin\plugin.cpp" /Fe:X3DAudio1_6.dll /link /DEF:"$root\src\plugin\exports.def" user32.lib /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT || exit /b 1
cl $flags "$root\tests\host.cpp" /Fe:host.exe /link X3DAudio1_6.lib || exit /b 1
"@
$bat = Join-Path $out 'build.cmd'
Set-Content -LiteralPath $bat -Value $cmd -Encoding ascii
& cmd /c $bat
if ($LASTEXITCODE) { throw "build failed: $LASTEXITCODE" }
