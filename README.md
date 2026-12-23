# Jiggle Menu

Jiggle Menu is an in-game physics editor for Stellar Blade. This repository contains the native source for `JigglePanel.dll`. The panel uses Dear ImGui, Direct3D 11, and DirectComposition. A UE4SS Lua script loads the DLL and exchanges menu commands and state through local files.

## Build on Windows

Install Visual Studio Build Tools with the Desktop development with C++ workload and a Windows SDK. From an **x64 Native Tools Command Prompt**, open this repository and run:

```cmd
if not exist out mkdir out
cd out
cl /nologo /EHsc /std:c++17 /MT /O2 /DNDEBUG /MP /I ..\imgui /LD ^
    ..\surface.cpp ..\imgui\imgui.cpp ..\imgui\imgui_draw.cpp ^
    ..\imgui\imgui_tables.cpp ..\imgui\imgui_widgets.cpp ..\imgui\backends\imgui_impl_dx11.cpp ^
    /link /OUT:JigglePanel.dll d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib ^
    comctl32.lib user32.lib ole32.lib shell32.lib
```

The DLL is written to `out\JigglePanel.dll`.
To build the standalone self-test from the same prompt, change `/LD` to `/DSELFTEST` and `/OUT:JigglePanel.dll` to `/OUT:check.exe`, then run `check.exe` from `out`.

The Dear ImGui 1.92.5 sources used by the panel are included under [imgui](imgui). See the [Dear ImGui license](imgui/LICENSE.txt).
