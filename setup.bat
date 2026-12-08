@echo off
rem One-time: download the Steinberg VST3 SDK into .\vst3sdk (needs Git for Windows).
cd /d "%~dp0"
if exist vst3sdk\pluginterfaces\base\funknown.h (
  echo VST3 SDK already present.
  goto :eof
)
where git >nul 2>nul || (echo Git is not installed. Install Git for Windows, then run this again. & exit /b 1)
git clone --depth 1 --recurse-submodules --shallow-submodules https://github.com/steinbergmedia/vst3sdk vst3sdk
if errorlevel 1 (echo Clone failed. & exit /b 1)
echo Done. Now open StereoUpmixer.sln in Visual Studio, choose Release / x64, and press Ctrl+Shift+B.
