@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
rc /nologo /fo Palladium.res Palladium.rc
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MT /O2 /source-charset:utf-8 /execution-charset:.932 palladium_main.cpp palladium_util.cpp ffxi_file.cpp effect_renderer.cpp dx11_gfx.cpp sound.cpp effect_elements.cpp effect_data.cpp effect_runtime.cpp effect_channel.cpp panel.cpp Palladium.res /link /SUBSYSTEM:WINDOWS /OUT:palladium.exe
if errorlevel 1 exit /b 1
echo Build OK: palladium.exe
