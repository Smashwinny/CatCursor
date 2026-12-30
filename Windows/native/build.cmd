@echo off
setlocal
cd /d "%~dp0"
if not defined VCToolsInstallDir (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat"
)
set OUT=..\..\dist\native
if not exist "%OUT%" mkdir "%OUT%"
if /i not "%1"=="quick" node bake.cjs "%OUT%" || exit /b 1
fxc /nologo /O3 /T ps_5_0 /E pixel /Fh "%OUT%\pixel.h" /Vn catPixel cat.hlsl || exit /b 1
fxc /nologo /O3 /T vs_5_0 /E vertex /Fh "%OUT%\vertex.h" /Vn catVertex cat.hlsl || exit /b 1
rc /nologo /fo "%OUT%\app.res" app.rc || exit /b 1
set ENTRY=main
set EXE=CatCursor
set KIND=WINDOWS
if /i "%1"=="test" (
 set ENTRY=tests
 set EXE=tests
 set KIND=CONSOLE
)
cl /nologo /O2 /std:c++17 /utf-8 /W4 /EHsc /MT /DUNICODE /D_UNICODE /I"%OUT%" /Fo"%OUT%\%ENTRY%.obj" /Fe"%OUT%\%EXE%.exe" %ENTRY%.cpp "%OUT%\app.res" user32.lib advapi32.lib gdi32.lib shell32.lib ole32.lib shcore.lib d3d11.lib dcomp.lib dxgi.lib dwmapi.lib /link /SUBSYSTEM:%KIND% /MANIFEST:NO /OPT:REF /OPT:ICF
