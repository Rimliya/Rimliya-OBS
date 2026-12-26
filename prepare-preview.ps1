# Local portable preview. Does not run OBS or change installed plugins.
[CmdletBinding()]
param([string]$Obs)
$ErrorActionPreference='Stop'
$base=$PSScriptRoot
if(!$Obs){
    foreach($candidate in @($env:OBS_STUDIO_DIR,'D:\Software\obs-studio',"$env:ProgramFiles\obs-studio")){
        if($candidate -and (Test-Path -LiteralPath "$candidate\bin\64bit\obs64.exe")){
            $Obs=$candidate;break
        }
    }
}
if(!$Obs -or !(Test-Path -LiteralPath "$Obs\bin\64bit\obs64.exe")){throw 'Specify -Obs with the path to OBS Studio 33.0.3 x64.'}
$Obs=(Resolve-Path -LiteralPath $Obs).Path
$version=(Get-Item -LiteralPath "$Obs\bin\64bit\obs64.exe").VersionInfo.ProductVersion
if($version -notlike '33.0.3*'){throw "Preview targets OBS 33.0.3 x64. Found $version"}
$source=Join-Path $base 'plugins\rimliya-obs'
if(!(Test-Path -LiteralPath "$source\rimliya-obs.dll")){$source=Join-Path $base 'stage\plugins\rimliya-obs'}
if(!(Test-Path -LiteralPath "$source\rimliya-obs.dll") -or !(Test-Path -LiteralPath "$source\data\theme\tokens.json")){
    throw 'Missing plugin DLL or data. Build first or extract the complete plugin archive.'
}
$lab=Join-Path $base 'preview'
if(Test-Path -LiteralPath $lab){throw 'preview exists. No files were overwritten. Use a fresh directory to create another preview.'}
if($Obs -eq $lab -or $lab.StartsWith($Obs+'\',[StringComparison]::OrdinalIgnoreCase)){
    throw 'The preview must be created outside the original OBS directory.'
}
if(Get-Process -Name obs64 -ErrorAction SilentlyContinue){throw 'Please close OBS before preparing a new preview.'}
# Whitelist the official core. Never copy profiles, config, plugins, extra DLLs
# from obs-plugins/64bit, account state or tests from any OBS installation.
$core='aja','aja-output-ui','coreaudio-encoder','decklink','decklink-captions','decklink-output-ui','frontend-tools',
'image-source','nv-filters','obs-browser','obs-ffmpeg','obs-filters','obs-nvenc','obs-outputs','obs-qsv11','obs-text',
'obs-transitions','obs-vst','obs-webrtc','obs-websocket','obs-x264','rtmp-services','text-freetype2','vlc-video',
'win-capture','win-dshow','win-wasapi'
$items=@('bin','data\libobs','data\obs-scripting','data\obs-studio')
foreach($name in $core){$items+="core\$name";$items+="data\obs-plugins\$name"}
$tmp=Join-Path $base ('.preview-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path "$tmp\plugins" -Force | Out-Null
foreach($item in $items){
    if(!(Test-Path -LiteralPath "$Obs\$item")){continue}
    robocopy.exe "$Obs\$item" "$tmp\$item" /E /XJ /XF *.pdb /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
    if($LASTEXITCODE -ge 8){throw "Failed to copy $item to the new preview"}
}
Copy-Item -LiteralPath $source -Destination "$tmp\plugins" -Recurse
$pluginFiles=@(Get-ChildItem -LiteralPath "$tmp\plugins" -File -Filter *.dll -Recurse)
if($pluginFiles.Count -ne 1 -or $pluginFiles[0].Name -ne 'rimliya-obs.dll'){throw 'Expected one plugin DLL.'}
$checks=@(Get-Item -LiteralPath "$Obs\bin\64bit\obs64.exe","$Obs\bin\64bit\obs.dll")
$checks+=Get-ChildItem -LiteralPath "$Obs\core\win-capture" -File -Recurse | Where-Object Extension -in '.dll','.exe'
foreach($f in $checks) {
    $relative=$f.FullName.Substring($Obs.Length+1)
    if((Get-FileHash -LiteralPath $f.FullName).Hash -ne (Get-FileHash -LiteralPath "$tmp\$relative").Hash){
        throw "Copied file differs from source $relative"
    }
}
# Portable mode and an empty profile, independent of the user's production settings.
Set-Content -LiteralPath "$tmp\portable_mode.txt" -Encoding ascii -Value ''
$cfg="$tmp\config\obs-studio"
New-Item -ItemType Directory -Force -Path "$cfg\basic\profiles\Studio","$cfg\basic\scenes" | Out-Null
@"
[General]
LastVersion=553648131
Language=zh-CN
EnableAutoUpdates=false
FirstRun=true
"@ | Set-Content "$cfg\global.ini" -Encoding ascii
@"
[General]
FirstRun=true
Language=zh-CN
EnableAutoUpdates=false
[Basic]
Profile=Studio
ProfileDir=Studio
SceneCollection=Studio
SceneCollectionFile=Studio
[BasicWindow]
PreviewEnabled=true
"@ | Set-Content "$cfg\user.ini" -Encoding ascii
@"
[General]
Name=Studio
[Video]
BaseCX=1920
BaseCY=1080
OutputCX=1920
OutputCY=1080
FPSCommon=60
FPSType=0
[SimpleOutput]
RecFormat2=mkv
RecQuality=Small
[Output]
Mode=Simple
"@ | Set-Content "$cfg\basic\profiles\Studio\basic.ini" -Encoding ascii
# Rename only the new local working directory. Never replace an existing one.
if((Resolve-Path -LiteralPath $tmp).Path -ne $tmp -or (Split-Path -Parent $tmp) -ne $base){throw 'Unexpected preview location.'}
Rename-Item -LiteralPath $tmp -NewName 'preview'
Write-Output "Independent portable OBS prepared at $lab ($($checks.Count) host binaries checked)"
