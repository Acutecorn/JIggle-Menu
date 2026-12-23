# Jiggle Menu

Jiggle Menu is an in-game physics editor for Stellar Blade. This repository contains the native source for `JigglePanel.dll`. The panel uses Dear ImGui, Direct3D 11, and DirectComposition. A UE4SS Lua script loads the DLL and exchanges menu commands and state through local files.

## Build on Windows

Install Visual Studio Build Tools with the Desktop development with C++ workload and a Windows SDK. From an **x64 Native Tools Command Prompt**, open this repository and run:

```cmd
build.cmd
```

The output is `out\JigglePanel.dll`. To build and run the native panel self-test, use `build.cmd test`.

The Dear ImGui 1.92.5 sources used by the panel are included under [imgui](imgui). See the [Dear ImGui license](imgui/LICENSE.txt).
