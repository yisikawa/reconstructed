@echo off
setlocal
cd /d "%~dp0.."
if not defined DXSDK_DIR set "DXSDK_DIR=C:\Program Files (x86)\Microsoft DirectX SDK (June 2010)\"
if not exist "%DXSDK_DIR%Include\d3d9.h" (
  echo DirectX SDK not found. Set DXSDK_DIR to the June 2010 SDK folder.
  exit /b 1
)
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
set "INCLUDE=%INCLUDE%;%DXSDK_DIR%Include"
set "LIB=%DXSDK_DIR%Lib\x86;%LIB%"
cl /nologo /EHsc /MT /O2 /source-charset:utf-8 /execution-charset:.932 /Fe:tests\engine_tests.exe ^
   tests\engine_tests.cpp effect_channel.cpp ffxi_file.cpp palladium_util.cpp ^
   effect_data.cpp effect_runtime.cpp effect_elements.cpp d3d_gfx.cpp effect_renderer.cpp sound.cpp ^
   /link /SUBSYSTEM:CONSOLE d3d9.lib d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib
if errorlevel 1 exit /b 1
echo Build OK: engine_tests.exe
tests\engine_tests.exe
if errorlevel 1 exit /b 1
