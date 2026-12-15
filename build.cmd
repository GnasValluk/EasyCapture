@echo off
setlocal
cd /d "%~dp0"

rem Locate the MSVC x64 environment. Set VCVARS to override the auto-detection.
if defined VCVARS if exist "%VCVARS%" goto :found

set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
)
if defined VSINSTALL if exist "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat"
if defined VCVARS goto :found

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" goto :novs

:found
call "%VCVARS%" >nul
if errorlevel 1 goto :fail

if not exist bin mkdir bin
if not exist obj mkdir obj

echo [1/2] Compiling resources...
rc /nologo /fo obj\app.res src\app.rc
if errorlevel 1 goto :fail

echo [2/2] Compiling EasyCapture...
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /W3 ^
   /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
   /I src ^
   src\audio.cpp src\creds.cpp src\d3d.cpp src\flv.cpp src\live.cpp src\main.cpp ^
   src\mfwriter.cpp src\recorder.cpp src\rtmp.cpp src\scene.cpp src\util.cpp ^
   src\wgc.cpp src\winlist.cpp ^
   obj\app.res ^
   /Fo:obj\ /Fe:bin\EasyCapture.exe ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /OPT:REF /OPT:ICF ^
   user32.lib gdi32.lib gdiplus.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib ^
   d3d11.lib dxgi.lib d3dcompiler.lib mfplat.lib mfuuid.lib mfreadwrite.lib windowsapp.lib ^
   dwmapi.lib comdlg32.lib ws2_32.lib advapi32.lib crypt32.lib wmcodecdspuuid.lib
if errorlevel 1 goto :fail

echo.
echo Build OK: bin\EasyCapture.exe
exit /b 0

:novs
echo [ERROR] Visual Studio Build Tools with the C++ workload were not found.
echo Install "Desktop development with C++", or set VCVARS to your vcvars64.bat path.
exit /b 1

:fail
echo.
echo [ERROR] Build failed.
exit /b 1
