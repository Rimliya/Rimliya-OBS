[CmdletBinding()]
param([string]$Obs='D:\Software\obs-studio',[switch]$NoNdi,[string]$Case='start',[int]$Timeout=42,[string]$Scale='1',[switch]$Wide,[switch]$Roundtrip,[switch]$Control,[switch]$OfflineBili,[switch]$Steady,[switch]$NdiLoop,[switch]$Chat,[Int64]$PublicRoom=0,[switch]$Narrow,[string]$PluginRoot)
$ErrorActionPreference='Stop'
Set-Location (Join-Path $PSScriptRoot '..')
if($Case -notmatch '^[a-zA-Z0-9_-]{1,48}$'){throw 'Invalid test name'}
$root=(Get-Location).Path
if(!$PluginRoot){$PluginRoot="$root\stage\plugins\rimliya-obs"}
if(!$Control -and !$OfflineBili -and (!(Test-Path -LiteralPath "$PluginRoot\rimliya-obs.dll") -or (Split-Path $PluginRoot -Leaf) -ne 'rimliya-obs')){
    throw 'Invalid suite directory'
}
$exe='bin\64bit\obs64.exe'
if(Get-Process obs64 -ErrorAction SilentlyContinue){throw 'OBS is already running; refusing to touch any session.'}
$lab=Join-Path $root '.cache\portable-33'
if($Control){$lab=Join-Path $root '.cache\control-33'}
if($OfflineBili){
    if($Roundtrip -or $Control){throw 'Offline Bili needs a separate lab'}
    $lab=Join-Path $root '.cache\bili-33'
}
if($NdiLoop){
    if($Roundtrip -or $Control -or $OfflineBili -or $NoNdi){throw 'NDI loopback needs a separate lab'}
    $lab=Join-Path $root '.cache\loop-33'
    $env:NDI_CONFIG_DIR="$lab\ndi-test"
    $env:RIMLIYA_QA_NDI='RIM'+[guid]::NewGuid().ToString('N').Substring(0,9).ToUpperInvariant()
    New-Item -ItemType Directory -Force -Path $env:NDI_CONFIG_DIR | Out-Null
    $key=$env:RIMLIYA_QA_NDI
    @{ndi=@{machinename=$key;networks=@{ips='127.0.0.1,';discovery='127.0.0.1:59001'};
        adapters=@{allowed=@('127.0.0.1')};groups=@{send=$key;recv=$key};
        sourcefilter=@{regex="^$key .*"};multicast=@{send=@{enable=$false};recv=@{enable=$false}}}} |
        ConvertTo-Json -Depth 7 | Set-Content -LiteralPath "$env:NDI_CONFIG_DIR\ndi-config.v1.json" -Encoding ascii
}else{$env:RIMLIYA_QA_NDI=$null}
$results=Join-Path $root "evidence\$Case"
foreach($d in $lab,$results,"$lab\plugins\rim-qa","$lab\config\obs-studio\basic\profiles\Lab","$lab\config\obs-studio\basic\scenes","$lab\core","$lab\media"){
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}
if(!(Test-Path "$lab\$exe")){
    $items=@('bin','data')
    $items+=Get-ChildItem -Directory "$Obs\core" | Where-Object {$_.Name -notin 'win-capture','win-dshow','win-wasapi'} | ForEach-Object {"core\$($_.Name)"}
    foreach($item in $items){
        New-Item -ItemType Directory -Force -Path "$lab\$item" | Out-Null
        robocopy.exe "$Obs\$item" "$lab\$item" /E /XF *.pdb /NFL /NDL /NJH /NJS /NP | Out-Null
        if($LASTEXITCODE -ge 8){throw "Failed to create lab ($item)"}
    }
}
$profiles="$lab\config\obs-studio"
if(!(Test-Path "$profiles\global.ini")){
    @"
[General]
LastVersion=553648131
Language=zh-CN
EnableAutoUpdates=false
FirstRun=true
"@ | Set-Content -Encoding utf8 "$profiles\global.ini"
    @"
[General]
FirstRun=true
Language=zh-CN
EnableAutoUpdates=false
[Basic]
Profile=Lab
ProfileDir=Lab
SceneCollection=Lab
SceneCollectionFile=Lab
[BasicWindow]
PreviewEnabled=true
WarnBeforeStoppingRecord=false
"@ | Set-Content -Encoding utf8 "$profiles\user.ini"
    @"
[General]
Name=Lab
[Video]
BaseCX=1920
BaseCY=1080
OutputCX=1920
OutputCY=1080
FPSCommon=60
FPSType=0
[SimpleOutput]
FilePath=$($lab.Replace('\','/'))/media
RecFormat2=mkv
RecQuality=Small
RecEncoder=nvenc
StreamEncoder=nvenc
[Output]
Mode=Simple
"@ | Set-Content -Encoding utf8 "$profiles\basic\profiles\Lab\basic.ini"
}
Set-Content "$lab\portable_mode.txt" '' -Encoding ascii
if($OfflineBili){
    $plugin="$lab\plugins\rimliya-obs"
    New-Item -ItemType Directory -Force -Path $plugin | Out-Null
    Copy-Item -LiteralPath '.\stage\plugins\rimliya-obs\data' -Destination $plugin -Recurse -Force
    Copy-Item -LiteralPath '.\build\offline\rimliya-obs.dll' -Destination $plugin -Force
    $dummy="$profiles\plugin_config\rimliya-obs\credentials.bin"
    if(Test-Path -LiteralPath $dummy){Move-Item -LiteralPath $dummy -Destination "$dummy.$([guid]::NewGuid()).fixture"}
}elseif(!$Control){Copy-Item -LiteralPath $PluginRoot -Destination "$lab\plugins" -Recurse -Force}
Copy-Item -LiteralPath '.\build\rim-qa.dll' -Destination "$lab\plugins\rim-qa" -Force
if(Test-Path "$lab\core\win-capture"){throw 'Unwanted module'}
if($PublicRoom -gt 0 -and (!$Chat -or $OfflineBili)){throw 'Use -Chat to opt into a public-room test'}
$env:RIMLIYA_QA_CHAT=if($Chat){'1'}else{$null}
$env:RIMLIYA_PUBLIC_CHAT=if($PublicRoom -gt 0){$PublicRoom.ToString()}else{$null}
$env:RIMLIYA_QA_OUT=$results
$env:RIMLIYA_QA_CONTROL=if($Control){'1'}else{$null}
$env:RIMLIYA_QA_BILI=if($OfflineBili){'1'}else{$null}
$env:RIMLIYA_QA_STEADY=if($Steady){'1'}else{$null}
$env:RIMLIYA_MANUAL_OUTPUTS=1
$env:RIMLIYA_NO_NDI=if($NoNdi){'1'}else{$null}
$env:RIMLIYA_QA_ROUNDTRIP=if($Roundtrip){'1'}else{$null}
$env:RIMLIYA_QA_NARROW=if($Narrow){'1'}else{$null}
$env:RIMLIYA_QA_WIDE=if($Wide){'1'}else{$null}
$env:QT_SCALE_FACTOR=$Scale
$env:OBS_PLUGINS_PATH=$null
$env:OBS_LEGACY_PLUGINS_PATH=$null
$env:OBS_LEGACY_PLUGINS_DATA_PATH=$null
if(!$Control){(Get-FileHash -LiteralPath "$lab\plugins\rimliya-obs\rimliya-obs.dll").Hash | Set-Content -LiteralPath "$results\plugin.sha256" -Encoding ascii}
Set-Content "$results\status.txt" '' -Encoding utf8
$process=Start-Process -FilePath "$lab\$exe" -WorkingDirectory "$lab\bin\64bit" -ArgumentList '--portable','--disable-updater','--multi','--verbose' -WindowStyle Hidden -PassThru
if(!$process.WaitForExit($Timeout*1000)){
    if(!$process.HasExited){
        $null=$process.CloseMainWindow()
        if(!$process.WaitForExit(3500) -and $process.Path -eq "$lab\$exe"){Stop-Process -InputObject $process -Force}
    }
    throw 'Lab timeout'
}
$log=Get-ChildItem "$profiles\logs" -Filter '*.txt' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$logLines=Get-Content -LiteralPath $log.FullName
$logLines | Where-Object { $_ -match 'rimliya|rim-qa|rim-test|spout|NDI (Main|Preview)|obs-nvenc:|frames output|drawn frames|lagged frames|skipped frames|Leaks|memory leaks|^.+Shutdown|Loaded Modules|D3D11 loaded|\\Lab\.json' } | Set-Content -Encoding utf8 "$results\obs.txt"
Get-Content "$results\status.txt"
Get-Content "$results\obs.txt" | Select-Object -Last 12
if($process.ExitCode -ne 0 -or !(Select-String -Quiet -Path "$results\status.txt" -Pattern '^OK suite')){throw "Lab failed ($($process.ExitCode))"}
