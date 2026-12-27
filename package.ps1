# Collects the plugin, data and licences into dist\<name>. Run build.ps1 and tools\build_dat.py first.
param([string]$Data = 'build\data\SWTFU_CN.dat', [string]$Name = 'SWTFU_CN', [string]$Readme = 'docs\TESTING.md')
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$out = "dist\$Name"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force "$out\SWTFU_CN" | Out-Null
Copy-Item build\bin\X3DAudio1_6.dll $out
Copy-Item $Data "$out\SWTFU_CN\SWTFU_CN.dat"
Copy-Item $Readme "$out\SWTFU_CN\README.txt"
Copy-Item LICENSE "$out\SWTFU_CN\LICENSE.txt"
Copy-Item LICENSE-translations.md, licenses\NotoSansSC-OFL.txt "$out\SWTFU_CN"
Compress-Archive -Force "$out\*" "dist\$Name.zip"
Get-FileHash "dist\$Name.zip" | Format-List Hash, Path
