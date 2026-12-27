@echo off
setlocal
if not defined DXSDK_DIR set "DXSDK_DIR=C:\Program Files (x86)\Microsoft DirectX SDK (June 2010)\"
if not exist "%DXSDK_DIR%Include\d3d9.h" (
  echo DirectX SDK not found. Set DXSDK_DIR to the June 2010 SDK folder.
  exit /b 1
)
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
set "INCLUDE=%INCLUDE%;%DXSDK_DIR%Include"
set "LIB=%DXSDK_DIR%Lib\x86;%LIB%"
rc /nologo /fo Palladium.res Palladium.rc
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MT /O2 /source-charset:utf-8 /execution-charset:.932 palladium_main.cpp palladium_util.cpp ffxi_file.cpp d3d_gfx.cpp effect_renderer.cpp sound.cpp effect_elements.cpp effect_data.cpp effect_runtime.cpp effect_channel.cpp panel.cpp Palladium.res /link /SUBSYSTEM:WINDOWS /OUT:palladium.exe
if errorlevel 1 exit /b 1
echo Build OK: palladium.exe
