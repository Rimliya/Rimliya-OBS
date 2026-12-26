@echo off
setlocal
set "OBS_PLUGINS_PATH="
set "OBS_LEGACY_PLUGINS_PATH="
set "OBS_LEGACY_PLUGINS_DATA_PATH="
set "RIMLIYA_QA_BILI="
set "RIMLIYA_NO_NDI="
set "RIMLIYA_MANUAL_OUTPUTS="
if not exist "%~dp0preview\bin\64bit\obs64.exe" (
  powershell.exe -NoLogo -NoProfile -File "%~dp0prepare-preview.ps1"
  if errorlevel 1 (
    pause
    exit /b 1
  )
)
if not exist "%~dp0preview\portable_mode.txt" exit /b 1
if not exist "%~dp0preview\plugins\rimliya-obs\rimliya-obs.dll" exit /b 1
tasklist.exe /FI "IMAGENAME eq obs64.exe" /NH | findstr.exe /i /b "obs64.exe" >nul
if not errorlevel 1 (
  echo OBS Studio is already running. Close it before opening the portable preview.
  pause
  exit /b 1
)
pushd "%~dp0preview\bin\64bit"
start "" "obs64.exe" --portable --disable-updater
popd
endlocal
