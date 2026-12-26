[CmdletBinding()]
param([string]$Obs='D:\Software\obs-studio',[int]$Jobs=8,[switch]$WithTests,[switch]$Offline,[switch]$Clean)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
$root=$PSScriptRoot
$cache=Join-Path $root '.cache'
$vswhere="${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$install=& $vswhere -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath
if(!$install){throw 'Missing MSVC x64 tools'}
$vc=(Get-ChildItem -Directory "$install\VC\Tools\MSVC" | Sort-Object Name -Descending | Select-Object -First 1).FullName
if(!(Test-Path -LiteralPath "$Obs\bin\64bit\obs64.exe")){throw "OBS missing at $Obs"}
if((Get-Item "$Obs\bin\64bit\obs64.exe").VersionInfo.ProductVersion -notlike '33.0.3*'){throw 'This build pins OBS 33.0.3 x64'}
if(!(Test-Path 'tools\fetch.py')){throw 'Missing dependency lock utility'}
if($Offline){python tools/fetch.py --offline}else{python tools/fetch.py}
if($LASTEXITCODE){throw 'Dependency check failed'}
$sdk="$cache\sdk\c"
$inc="$sdk\Include\10.0.26100.0"
$env:INCLUDE="$vc\include;$inc\ucrt;$inc\shared;$inc\um;$inc\winrt;$inc\cppwinrt"
$env:LIB="$vc\lib\x64;$cache\sdklib\c\ucrt\x64;$cache\sdklib\c\um\x64"
$env:PATH="$vc\bin\Hostx64\x64;$sdk\bin\10.0.26100.0\x64;$cache\cmake\cmake\data\bin;$cache\ninja\ninja-1.13.0.data\scripts;$cache\qt\bin;$env:PATH"
python tools/prepare.py "$Obs"
if($LASTEXITCODE){throw 'Source preparation failed'}
$flag=if($WithTests){'ON'}else{'OFF'}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DRIM_TESTS=$flag" "-DCMAKE_PREFIX_PATH=$cache\qt" -DCMAKE_CXX_COMPILER=cl -DCMAKE_C_COMPILER=cl
if($LASTEXITCODE){throw 'Configuration failed'}
if($Clean){cmake --build build --target clean; if($LASTEXITCODE){throw 'Could not clear build outputs'}}
cmake --build build --parallel $Jobs
if($LASTEXITCODE){throw 'Build failed'}
cmake --install build --prefix "$root\stage"
if($LASTEXITCODE){throw 'Staging failed'}
