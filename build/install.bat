@echo off
rem Install vtmux on Windows so it can be run by name from any prompt. The Windows counterpart of ./install. Run it from a normal prompt:
rem   install.bat            builds it (with m.bat), copies vtmux.exe to %LOCALAPPDATA%\Programs\vtmux and adds that folder to your PATH
rem   install.bat DIR        the same, into DIR
rem   install.bat --remove   take it away again, and its folder off your PATH (from the same place the options above would choose)
rem Only your own PATH is changed (not the system's); open a new terminal afterwards for it to be seen.
setlocal
set "HERE=%~dp0"
cd /d "%HERE%"

set "DIR="
set REMOVE=no
:args
if "%~1"=="" goto args_done
if /i "%~1"=="--remove" (set REMOVE=yes& shift & goto args)
if /i "%~1"=="--uninstall" (set REMOVE=yes& shift & goto args)
if /i "%~1"=="-h" goto usage
if /i "%~1"=="--help" goto usage
set "ARG=%~1"
if "%ARG:~0,1%"=="-" (
    echo install: unknown option %~1 ^(see install.bat --help^)
    exit /b 2
)
set "DIR=%~f1"
shift
goto args
:usage
echo install.bat            build vtmux and install it to %%LOCALAPPDATA%%\Programs\vtmux, on your PATH
echo install.bat DIR        the same, into DIR
echo install.bat --remove   take it away again
exit /b 0
:args_done
if not defined DIR set "DIR=%LOCALAPPDATA%\Programs\vtmux"
if "%DIR:~-1%"=="\" set "DIR=%DIR:~0,-1%"

if "%REMOVE%"=="yes" (
    if exist "%DIR%\vtmux.exe" (
        del /q "%DIR%\vtmux.exe" 2>nul
        if exist "%DIR%\vtmux.exe" (
            echo install: could not remove %DIR%\vtmux.exe ^(is vtmux running?^)
            exit /b 1
        )
        echo removed %DIR%\vtmux.exe
    ) else (
        echo nothing to remove: %DIR%\vtmux.exe does not exist
    )
    if exist "%DIR%\vtmux.exe.old" del /q "%DIR%\vtmux.exe.old" 2>nul
    rmdir "%DIR%" 2>nul
    call :path_remove
    exit /b 0
)

rem build it (m.bat by its full path: Windows may be set not to look in the current folder for programs)
call "%HERE%m.bat"
if errorlevel 1 exit /b 1
if not exist vtmux.exe (
    echo install: the build did not make vtmux.exe
    exit /b 1
)

rem copy it. A running vtmux.exe cannot be overwritten, but it can be renamed: the old one steps aside and the new one goes in.
if not exist "%DIR%" mkdir "%DIR%"
if not exist "%DIR%" (
    echo install: cannot make %DIR%
    exit /b 1
)
if exist "%DIR%\vtmux.exe.old" del /q "%DIR%\vtmux.exe.old" 2>nul
if exist "%DIR%\vtmux.exe" ren "%DIR%\vtmux.exe" vtmux.exe.old
copy /y vtmux.exe "%DIR%\vtmux.exe" >nul
if errorlevel 1 (
    echo install: could not copy vtmux.exe to %DIR%
    exit /b 1
)
if exist "%DIR%\vtmux.exe.old" del /q "%DIR%\vtmux.exe.old" 2>nul
echo installed: %DIR%\vtmux.exe

rem can it be found by name?
call :path_add
exit /b 0

rem ---- your own PATH (HKCU), changed through PowerShell, which neither cuts it short (as setx does) nor expands what is in it
:path_add
set "VTMUX_DIR=%DIR%"
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$d = $env:VTMUX_DIR.TrimEnd('\');" ^
  "$p = [Environment]::GetEnvironmentVariable('Path', 'User');" ^
  "$parts = @(($p -split ';') | Where-Object { $_ });" ^
  "if (@($parts | Where-Object { $_.TrimEnd('\') -ieq $d }).Count -gt 0) { 'run it with:  vtmux'; exit 0 }" ^
  "[Environment]::SetEnvironmentVariable('Path', (($parts + $d) -join ';'), 'User');" ^
  "'added ' + $d + ' to your PATH: open a new terminal, then run it with:  vtmux'"
exit /b 0

:path_remove
set "VTMUX_DIR=%DIR%"
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$d = $env:VTMUX_DIR.TrimEnd('\');" ^
  "$p = [Environment]::GetEnvironmentVariable('Path', 'User');" ^
  "$parts = @(($p -split ';') | Where-Object { $_ });" ^
  "$keep = @($parts | Where-Object { $_.TrimEnd('\') -ine $d });" ^
  "if ($keep.Count -ne $parts.Count) { [Environment]::SetEnvironmentVariable('Path', ($keep -join ';'), 'User'); 'took ' + $d + ' off your PATH' }"
exit /b 0
