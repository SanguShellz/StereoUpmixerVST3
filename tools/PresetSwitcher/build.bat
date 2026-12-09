@echo off
rem Builds PresetSwitcher.exe with MSVC (run from a "x64 Native Tools Command Prompt for VS").
rem If StereoUpmixer_presets exists in the default XT location, the exe is copied into it.
rc /nologo /fo PresetSwitcher.res PresetSwitcher.rc
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /EHsc /W3 /DUNICODE /D_UNICODE PresetSwitcher.cpp PresetSwitcher.res /Fe:PresetSwitcher.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib comctl32.lib
if errorlevel 1 exit /b 1
del PresetSwitcher.obj PresetSwitcher.res 2>nul
set "PDIR=%LOCALAPPDATA%\EqualizerAPO-XT\config\VSTPlugins\StereoUpmixer_presets"
if exist "%PDIR%" (
  copy /y PresetSwitcher.exe "%PDIR%\" >nul && echo Copied to "%PDIR%"
) else (
  echo Built PresetSwitcher.exe. Copy it into your StereoUpmixer_presets folder.
)
