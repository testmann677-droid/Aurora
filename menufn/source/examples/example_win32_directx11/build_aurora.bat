@echo off
setlocal
rem Authoritative Aurora build. Finds the MSVC x64 toolchain through vswhere
rem first, then falls back to the known Visual Studio 18 and 2022 locations.
set "VCVARS="
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do (
    if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS if exist "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (
    echo ERROR: Visual Studio C++ build tools ^(vcvars64.bat^) were not found.
    exit /b 1
)
call "%VCVARS%"
if errorlevel 1 exit /b 1
pushd "%~dp0"
if not exist obj mkdir obj
rc /nologo /fo obj\aurora.res aurora.rc
if errorlevel 1 goto :fail
cl /nologo /MD /O2 /std:c++17 /EHsc /DNOMINMAX /DUNICODE /D_UNICODE /I..\.. /I..\..\backends ^
    main.cpp aurora_pages.cpp aurora_crosshair.cpp aurora_sharecode.cpp aurora_audio.cpp aurora_system.cpp aurora_suspend.cpp aurora_dragmacro.cpp aurora_prefire.cpp aurora_utility.cpp ^
    aurora_sequence.cpp aurora_feature_ui.cpp aurora_perf.cpp aurora_updater.cpp ^
    KeyUtils.cpp ColorMatcher.cpp ScreenCapture.cpp DxgiSnapshot.cpp InputSimulator.cpp ^
    MacroEngine.cpp ScanBoxOverlay.cpp ScanBoxEditor.cpp PrefireStatusOverlay.cpp ScreenColorPicker.cpp ^
    obj\aurora.res ^
    ..\..\backends\imgui_impl_dx11.cpp ..\..\backends\imgui_impl_win32.cpp ^
    ..\..\imgui.cpp ..\..\imgui_draw.cpp ..\..\imgui_tables.cpp ..\..\imgui_widgets.cpp ^
    /Foobj\ /Fdobj\aurora.pdb ^
    /link d3d11.lib dxgi.lib d3dcompiler.lib ole32.lib oleaut32.lib windowscodecs.lib dwmapi.lib winmm.lib gdi32.lib user32.lib pdh.lib psapi.lib wbemuuid.lib shell32.lib advapi32.lib ^
    /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /OUT:..\..\..\aurora.exe
if errorlevel 1 goto :fail
popd
endlocal
exit /b 0
:fail
popd
endlocal
exit /b 1
