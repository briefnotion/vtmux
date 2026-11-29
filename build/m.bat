@echo off
rem Build (or rebuild) vtmux on Windows, with Visual C++ (Visual Studio 2019 or later, "Desktop development
rem with C++", which brings CMake and Ninja too). The Windows counterpart of ./m. Run it from a normal prompt:
rem   m.bat          build vtmux (configures first if needed)
rem   m.bat test     build everything, including the tests, and run them
rem   m.bat clean    remove what was built (this script stays)
rem The program ends up here as vtmux.exe. It needs Windows 10 1809 or later; Windows Terminal is the place to run it.
setlocal
cd /d "%~dp0"

if /i "%~1"=="clean" (
    for /d %%d in (*) do rmdir /s /q "%%d"
    for %%f in (*) do if /i not "%%f"=="m" if /i not "%%f"=="m.bat" if /i not "%%f"=="install" del /q "%%f"
    echo cleaned
    exit /b 0
)

if not exist ..\vtscreen\vtscreen.h (
    git -C .. submodule update --init --recursive --depth 1
    if not exist ..\vtscreen\vtscreen.h (
        echo m: ..\vtscreen is missing ^(clone with: git clone --recursive https://github.com/briefnotion/vtmux.git^)
        exit /b 1
    )
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
where cl >nul 2>nul
if errorlevel 1 (
    if not exist "%VSWHERE%" (
        echo m: Visual C++ not found. Install Visual Studio with "Desktop development with C++",
        echo    or run this from an "x64 Native Tools Command Prompt".
        exit /b 1
    )
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
)
if defined VSDIR call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul
if errorlevel 1 (
    echo m: could not set up the Visual C++ compiler
    exit /b 1
)
where cmake >nul 2>nul
if errorlevel 1 (
    echo m: cmake not found ^(it comes with Visual Studio's "C++ CMake tools for Windows"^)
    exit /b 1
)

rem Visual C++, whatever CC and CXX say (they may name another compiler)
set "CC=cl"
set "CXX=cl"
if not exist CMakeCache.txt (
    where ninja >nul 2>nul
    if errorlevel 1 (cmake -S .. -B . -DCMAKE_BUILD_TYPE=Release >nul) else (cmake -S .. -B . -G Ninja -DCMAKE_BUILD_TYPE=Release >nul)
    if errorlevel 1 (
        if exist CMakeCache.txt del CMakeCache.txt
        exit /b 1
    )
)

if /i "%~1"=="test" (
    cmake --build . --config Release
    if errorlevel 1 exit /b 1
    ctest --output-on-failure -C Release
    exit /b
)
cmake --build . --config Release --target vtmux
if errorlevel 1 exit /b 1
echo.
echo built: %CD%\vtmux.exe
