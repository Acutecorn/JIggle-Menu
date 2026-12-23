@echo off
setlocal
cd /d "%~dp0" || exit /b 1
where cl.exe >nul 2>&1
if errorlevel 1 (
    echo Run this script from an x64 Native Tools Command Prompt.
    exit /b 1
)
if not exist out mkdir out || exit /b 1
cd out || exit /b 1

set "IMGUI=..\imgui"
set "FLAGS=/nologo /EHsc /std:c++17 /MT /O2 /DNDEBUG /I %IMGUI%"
set "OBJECTS=imgui.obj imgui_draw.obj imgui_tables.obj imgui_widgets.obj imgui_impl_dx11.obj"
set "LIBS=d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib comctl32.lib user32.lib ole32.lib shell32.lib"

cl %FLAGS% /MP /c %IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp %IMGUI%\backends\imgui_impl_dx11.cpp || exit /b 1
if /i "%~1"=="test" (
    cl %FLAGS% /DSELFTEST ..\surface.cpp %OBJECTS% %LIBS% /link /OUT:check.exe || exit /b 1
    check.exe || exit /b 1
) else (
    cl %FLAGS% /LD ..\surface.cpp %OBJECTS% %LIBS% /link /OUT:JigglePanel.dll || exit /b 1
)
